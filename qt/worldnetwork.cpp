// SPDX-License-Identifier: GPL-3.0-or-later
#include "worldnetwork.h"
#include "maps.h"
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrlQuery>

namespace offroad {
QByteArray worldAgent() {
    return "OffRoadQt/0.5 (https://github.com/alex31/OffRoadQt)";
}
bool worldServiceUrl(const QUrl &url) {
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty() &&
           (url.scheme() == "https" ||
            (url.scheme() == "http" &&
             (url.host() == "localhost" || url.host() == "127.0.0.1" || url.host() == "::1")));
}
WorldSources WorldSources::configured() {
    WorldSources src;
    auto custom = qEnvironmentVariable("OFFROAD_PHOTON_URL");
    if (!custom.isEmpty())
        src.search = QUrl(custom);
    auto mirror = qEnvironmentVariable("OFFROAD_OSMAND_URL");
    if (!mirror.isEmpty()) {
        if (!mirror.endsWith('/'))
            mirror += '/';
        src.borders = QUrl(mirror + "regions.ocbf");
        src.catalogue = QUrl(mirror + "get_indexes");
        src.download = QUrl(mirror + "download");
    }
    return src;
}

namespace {
constexpr qint64 mib = 1024 * 1024;
void check(const Stop &stop) {
    if (stop && stop())
        throw Error("Téléchargement annulé.");
}
QString sizeText(qint64 bytes) {
    return decimal(bytes / double(mib), 1) + " Mio";
}
using Progress = std::function<void(qint64, qint64)>;
void fetch(QNetworkAccessManager &network, const QUrl &url, QFile &file, qint64 limit, const Stop &stop,
           const Progress &progress) {
    check(stop);
    if (!worldServiceUrl(url))
        throw Error("Serveur de cartes invalide.");
    QNetworkRequest req(url);
    req.setTransferTimeout(60000);
    req.setRawHeader("User-Agent", worldAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QEventLoop loop;
    QTimer timer;
    auto *reply = network.get(req);
    reply->setReadBufferSize(512 * 1024);
    QString error;
    auto read = [&] {
        if (!error.isEmpty())
            return;
        auto chunk = reply->readAll();
        if (file.pos() + chunk.size() > limit)
            error = "Réponse du serveur trop volumineuse.";
        else if (file.write(chunk) != chunk.size())
            error = file.errorString();
        if (!error.isEmpty() && !reply->isFinished())
            reply->abort();
    };
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        if (stop && stop())
            reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, read);
    QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, progress);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(100);
    if (!reply->isFinished())
        loop.exec();
    timer.stop();
    check(stop);
    if (!error.isEmpty())
        throw Error(error);
    if (reply->error() != QNetworkReply::NoError)
        throw Error(QString("Connexion à %1 impossible. %2").arg(url.host(), reply->errorString()));
    if (reply->bytesAvailable())
        read();
    if (!error.isEmpty())
        throw Error(error);
    if (!file.flush() || file.size() == 0)
        throw Error("Fichier reçu incomplet.");
    reply->deleteLater();
}
QByteArray catalogueBytes(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * mib)
        throw Error("Catalogue OsmAnd illisible.");
    return file.readAll();
}
void commit(const QString &name, const QByteArray &data) {
    QSaveFile file(name);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size())
        file.commit();
}

RegionIndex loadIndex(const LoadRequest &request, QNetworkAccessManager &network, QPromise<MapLoad> &progress,
                      const Stop &stop) {
    QDir dir(request.cache);
    if (!dir.mkpath("."))
        throw Error("Création du dossier du catalogue impossible.");
    const auto borders = dir.filePath("regions.ocbf");
    const auto archive = dir.filePath("cartes.xml.gz");
    std::optional<RegionIndex> old;
    if (QFileInfo::exists(archive) && QFileInfo::exists(borders) && QFileInfo(borders).size() < 32 * mib) {
        try {
            old = RegionIndex::read(borders, catalogueBytes(archive), stop);
            const auto deadline = QDateTime::currentDateTimeUtc().addDays(-14);
            if (QFileInfo(borders).lastModified() > deadline && QFileInfo(archive).lastModified() > deadline)
                return std::move(*old);
            // Une carte déjà utilisable hors ligne n’attend jamais une mise à jour réseau.
            const auto areas = old->at(request.point);
            if (!areas.empty() && request.requested.isEmpty() &&
                installedRegion(*request.maps, areas.front().name))
                return std::move(*old);
        } catch (const Error &) {
            check(stop);
        }
    }
    try {
        QTemporaryFile polygons(dir.filePath("regions-XXXXXX"));
        QTemporaryFile names(dir.filePath("catalogue-XXXXXX"));
        if (!polygons.open() || !names.open())
            throw Error("Création du catalogue temporaire impossible.");
        progress.setProgressValueAndText(2, "Recherche de la région OsmAnd…");
        fetch(network, request.sources.borders, polygons, 32 * mib, stop, [](auto, auto) {});
        progress.setProgressValueAndText(5, "Lecture des cartes OSM disponibles…");
        fetch(network, request.sources.catalogue, names, 16 * mib, stop, [](auto, auto) {});
        check(stop);
        auto data = catalogueBytes(names.fileName());
        auto index = RegionIndex::read(polygons.fileName(), data, stop);
        check(stop);
        if (polygons.seek(0))
            commit(borders, polygons.readAll());
        commit(archive, data);
        return index;
    } catch (const Error &) {
        check(stop);
        if (old)
            return std::move(*old);
        throw;
    }
}
} // namespace

void regionalDownload(QPromise<MapLoad> &progress, LoadRequest request) {
    progress.setProgressRange(0, 1000);
    const Stop stop = [&progress] { return progress.isCanceled(); };
    MapLoad out;
    try {
        QNetworkAccessManager network;
        auto index = loadIndex(request, network, progress, stop);
        out.regions = index.at(request.point);
        if (out.regions.empty())
            throw Error("Aucune carte régionale trouvée à cet endroit.");
        auto chosen = out.regions.begin();
        if (!request.requested.isEmpty()) {
            chosen = std::find_if(out.regions.begin(), out.regions.end(),
                                  [&](auto &e) { return e.name == request.requested; });
            if (chosen == out.regions.end())
                throw Error("La carte choisie ne couvre plus ce lieu.");
        }
        check(stop);
        auto name = chosen->name;
        if (!installedRegion(*request.maps, name)) {
            QDir folder(request.directory);
            if (!folder.mkpath("."))
                throw Error("Impossible de créer le dossier de cartes.");
            QString path = folder.filePath(name + ".obf");
            if (!QFileInfo::exists(path) && QFileInfo::exists(folder.filePath(name + "_2.obf")))
                path = folder.filePath(name + "_2.obf");
            if (!QFileInfo::exists(path)) {
                const auto wanted = chosen->archiveBytes, extracted = chosen->contentBytes;
                if (wanted > 1024 * mib || extracted > 2048 * mib)
                    throw Error("Cette carte dépasse la taille maximale prise en charge.");
                QStorageInfo disk(folder.absolutePath());
                if (disk.isValid() && disk.isReady() && disk.bytesAvailable() >= 0 &&
                    disk.bytesAvailable() < wanted + extracted + 16 * mib)
                    throw Error("Espace disque insuffisant pour la carte et son archive.");
                QTemporaryFile zip(folder.filePath(".offroad-zip-XXXXXX"));
                if (!zip.open())
                    throw Error(zip.errorString());
                auto url = request.sources.download;
                url.setQuery(downloadUrl(name).query());
                auto title = QString("OSM · %1").arg(chosen->label);
                progress.setProgressValueAndText(10, title + " · " + sizeText(wanted));
                fetch(network, url, zip, 1024 * mib, stop, [&](qint64 n, qint64 total) {
                    auto expected = total > 0 ? total : wanted;
                    if (n >= 0 && expected > 0)
                        progress.setProgressValueAndText(10 + int(std::min<qint64>(900, 900 * n / expected)),
                                                         title + " · " + sizeText(n) + " / " +
                                                             sizeText(expected));
                });
                check(stop);
                zip.close();
                progress.setProgressValueAndText(920, title + " · vérification et installation…");
                installArchive(zip.fileName(), request.directory, name, stop, request.point);
            }
            progress.setProgressValueAndText(980, "Ouverture de la carte…");
            auto file = std::make_shared<const Obf>(path);
            if (file->basemap || file->levels.empty() || file->roads.empty())
                throw Error("Le fichier OBF existant ne contient pas la carte régionale attendue. Il a été "
                            "conservé.");
            out.added = std::move(file);
        }
        progress.setProgressValue(1000);
    } catch (const std::exception &e) {
        out.error = QString::fromUtf8(e.what());
    }
    if (!progress.isCanceled())
        progress.addResult(std::move(out));
}
} // namespace offroad
