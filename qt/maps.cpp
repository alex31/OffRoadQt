// SPDX-License-Identifier: GPL-3.0-or-later
#include "maps.h"
#include "basemenu.h"
#include "style.h"
#include "world.h"
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QScreen>
#include <QScrollBar>
#include <QSet>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <QtEndian>
#include <zlib.h>

namespace offroad {
namespace {
void checkName(const QString &name) {
    if (name == worldMini || regionalMapName(name))
        return;
    throw Error("Nom de carte non pris en charge.");
}
constexpr qint64 limit = 1024LL * 1024 * 1024;
void require(bool ok) {
    if (!ok)
        throw Error("Archive de carte incomplète ou format ZIP non pris en charge.");
}
quint32 u32(const char *p) {
    return qFromLittleEndian<quint32>(p);
}
quint16 u16(const char *p) {
    return qFromLittleEndian<quint16>(p);
}

// Seul le membre OBF demandé peut être extrait. Les chemins et les attributs
// du ZIP ne servent jamais à créer des fichiers dans le dossier utilisateur.
struct Member {
    quint32 pos, crc, packed, size;
    quint16 method;
};
Member findMember(QFile &f, const QByteArray &name) {
    require(f.size() >= 22 && f.size() <= limit);
    qint64 length = std::min<qint64>(65557, f.size());
    require(f.seek(f.size() - length));
    QByteArray tail = f.read(length);
    auto e = tail.lastIndexOf("PK\x05\x06");
    require(e >= 0 && e + 22 <= tail.size());
    const char *entry = tail.constData() + e;
    require(e + 22 + u16(entry + 20) == tail.size() && u32(entry + 4) == 0);
    int count = u16(entry + 10);
    require(count > 0 && count <= 128 && u16(entry + 8) == count);
    require(f.seek(u32(entry + 16)));
    for (int j = 0; j < count; ++j) {
        auto header = f.read(46);
        auto h = header.constData();
        require(header.size() == 46 && u32(h) == 0x02014b50);
        auto member = f.read(u16(h + 28));
        if (member == name) {
            Member result{u32(h + 42), u32(h + 16), u32(h + 20), u32(h + 24), u16(h + 10)};
            require(!(u16(h + 8) & 1) && (result.method == 8 || result.method == 0));
            require(result.size > 0 && result.size <= 2 * limit && result.packed > 0 &&
                    result.packed <= limit);
            require(f.seek(result.pos));
            QByteArray local = f.read(30);
            auto first = local.constData();
            require(local.size() == 30 && u32(first) == 0x04034b50 && u16(first + 8) == result.method);
            require(f.read(u16(first + 26)) == name && f.seek(f.pos() + u16(first + 28)));
            require(f.pos() + result.packed <= f.size());
            return result;
        }
        require(f.seek(f.pos() + u16(h + 30) + u16(h + 32)));
    }
    throw Error("Le fichier OBF attendu est absent de l’archive.");
}
void unpack(QFile &zip, QFile &file, const Member &member, const Stop &canceled) {
    quint32 left = member.packed;
    quint32 crc = crc32(0L, Z_NULL, 0);
    auto write = [&](const char *bytes, qint64 n) {
        require(file.size() + n <= member.size);
        if (file.write(bytes, n) != n)
            throw Error(file.errorString());
        crc = crc32(crc, reinterpret_cast<const Bytef *>(bytes), uInt(n));
    };
    z_stream z{};
    bool compressed = member.method == 8;
    if (compressed)
        require(inflateInit2(&z, -MAX_WBITS) == Z_OK);
    struct End {
        z_stream *s;
        ~End() {
            if (s)
                inflateEnd(s);
        }
    } end{compressed ? &z : nullptr};
    QByteArray buffer(131072, Qt::Uninitialized);
    int status = Z_OK;
    while (left) {
        if (canceled && canceled())
            throw Error("Téléchargement annulé.");
        auto chunk = zip.read(std::min<quint32>(left, 131072));
        require(!chunk.isEmpty());
        left -= chunk.size();
        if (!compressed) {
            write(chunk.constData(), chunk.size());
            continue;
        }
        z.avail_in = uInt(chunk.size());
        z.next_in = reinterpret_cast<Bytef *>(chunk.data());
        while (z.avail_in) {
            z.next_out = reinterpret_cast<Bytef *>(buffer.data());
            z.avail_out = uInt(buffer.size());
            status = inflate(&z, Z_NO_FLUSH);
            require(status == Z_OK || status == Z_STREAM_END);
            write(buffer.constData(), buffer.size() - z.avail_out);
            if (status == Z_STREAM_END)
                require(!z.avail_in && !left);
        }
    }
    require(!compressed || status == Z_STREAM_END);
    require(file.flush() && crc == member.crc && file.size() == member.size);
}
} // namespace

QStringList missingMaps(const Atlas &atlas) {
    QSet<QString> installed;
    bool base = false;
    for (auto &file : atlas.files) {
        if (file->basemap)
            base = true;
        if (!file->roads.empty())
            installed.insert(baseName(file->fileName));
    }
    QStringList names;
    if (!base)
        names << worldMini;
    for (auto it = departments.cbegin(); it != departments.cend(); ++it) {
        auto name = prefix + it.key() + suffix;
        if (!installed.contains(name))
            names << name;
    }
    return names;
}
QUrl downloadUrl(const QString &name) {
    checkName(name);
    QUrl url("https://download.osmand.net/download");
    QUrlQuery query;
    query.addQueryItem("standard", "yes");
    query.addQueryItem("file", name + "_2.obf.zip");
    url.setQuery(query);
    return url;
}
void installArchive(const QString &zipPath, const QString &dir, const QString &name, const Stop &cancel,
                    std::optional<Geo> at) {
    checkName(name);
    QDir folder(dir);
    if (!folder.mkpath("."))
        throw Error("Création du dossier de cartes impossible.");
    QString target = folder.filePath(name + ".obf");
    if (QFileInfo::exists(target) || QFileInfo::exists(folder.filePath(name + "_2.obf")))
        throw Error("Une carte portant ce nom existe déjà. Elle a été conservée.");
    QFile zip(zipPath);
    if (!zip.open(QFile::ReadOnly))
        throw Error(zip.errorString());
    auto member = findMember(zip, (name + "_2.obf").toUtf8());
    QTemporaryFile temp(folder.filePath(".offroad-XXXXXX"));
    if (!temp.open())
        throw Error(temp.errorString());
    unpack(zip, temp, member, cancel);
    {
        Obf map(temp.fileName());
        if (map.levels.empty() || (name == worldMini ? !map.basemap : map.roads.empty()))
            throw Error("La carte téléchargée ne contient pas les index attendus.");
        if (at && !map.coverage.expanded(2500. / metresPerUnit(project(*at).y)).contains(project(*at)))
            throw Error("La carte téléchargée ne correspond pas au lieu demandé.");
    }
    if (cancel && cancel())
        throw Error("Téléchargement annulé.");
    if (!temp.rename(target))
        throw Error(temp.errorString());
    temp.setAutoRemove(false);
}

void downloadMaps(QWidget *owner, const QString &directory, const QStringList &names) {
    if (names.isEmpty())
        return;
    QProgressDialog dialog("Préparation…", "Annuler", 0, 100, owner);
    dialog.setWindowTitle("Cartes OsmAnd");
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setAutoReset(false);
    dialog.setAutoClose(false);
    dialog.setMinimumDuration(0);
    dialog.setMinimumWidth(420);
    QNetworkAccessManager network;
    int index = 0;
    for (auto &name : names) {
        if (dialog.wasCanceled())
            return;
        auto title = QString("%1 / %2   ·   %3").arg(++index).arg(names.size()).arg(mapTitle(name));
        dialog.setLabelText(title);
        dialog.setRange(0, 100);
        dialog.setValue(0);
        QTemporaryFile archive;
        if (!archive.open())
            throw Error(archive.errorString());
        QNetworkRequest req(downloadUrl(name));
        req.setTransferTimeout(60000);
        req.setRawHeader("User-Agent", "OffRoadQt/0.5");
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QEventLoop loop;
        auto *reply = network.get(req);
        reply->setReadBufferSize(512 * 1024);
        QString error;
        auto save = [&] {
            const QByteArray data = reply->readAll();
            if (archive.size() + data.size() > limit || archive.write(data) != data.size()) {
                error = "Archive trop volumineuse ou écriture impossible.";
                reply->abort();
            }
        };
        QObject::connect(&dialog, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
        QObject::connect(reply, &QNetworkReply::readyRead, &loop, save);
        QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&](qint64 n, qint64 total) {
            dialog.setLabelText(title + "    ·    " + QString::number(n / 1048576) + " Mio");
            if (total > 0)
                dialog.setValue(int(100 * n / total));
            else
                dialog.setRange(0, 0);
        });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        if (!reply->isFinished())
            loop.exec();
        if (dialog.wasCanceled())
            return;
        if (reply->bytesAvailable())
            save();
        if (!error.isEmpty())
            throw Error(error);
        if (reply->error() != QNetworkReply::NoError)
            throw Error(reply->errorString());
        reply->deleteLater();
        if (!archive.flush())
            throw Error(archive.errorString());
        archive.close();
        dialog.setLabelText(title + "    ·    Vérification de la carte…");
        dialog.setRange(0, 0);
        std::atomic_bool canceled{false};
        QFutureWatcher<QString> watcher;
        QObject::connect(&dialog, &QProgressDialog::canceled, &watcher, [&] { canceled = true; });
        QObject::connect(&watcher, &QFutureWatcher<QString>::finished, &loop, &QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run([&, file = archive.fileName()] {
            try {
                installArchive(file, directory, name, [&] { return canceled.load(); });
                return QString();
            } catch (const std::exception &e) {
                return QString::fromUtf8(e.what());
            }
        }));
        if (!watcher.isFinished())
            loop.exec();
        error = watcher.result();
        if (dialog.wasCanceled())
            return;
        if (!error.isEmpty())
            throw Error(error);
    }
}
Library manageLibrary(QWidget *parent, Maps initial, QString dir, BaseMapMenu *funds) {
    Library library{initial, dir};
    QDialog d(parent);
    d.setWindowTitle("Cartes et fonds disponibles");
    d.resize(645, std::min(675, parent->screen()->availableSize().height() - 60));
    auto *l = new QVBoxLayout(&d);
    l->setContentsMargins(22, 20, 22, 18);
    l->setSpacing(12);
    QList<MapChoice> options;
    if (funds) {
        d.resize(740, std::min(880, parent->screen()->availableSize().height() - 60));
        auto *title = label({}, 19, true);
        title->setTextFormat(Qt::PlainText);
        title->setText(funds->hasTarget() ? "Fonds pour " + funds->targetName().left(54)
                                          : QString("Fonds de carte"));
        l->addWidget(title);
        auto *near = new QListWidget;
        near->setObjectName("placeMaps");
        near->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto rebuild = [near, funds, &options] {
            near->clear();
            options = funds->choices();
            for (auto &entry : options) {
                auto text = entry.text;
                bool web = entry.type == MapChoice::Scan25 || entry.type == MapChoice::Scan100;
                if (web)
                    text += " · cartes.gouv.fr en ligne";
                bool topo = entry.type == MapChoice::Topographic;
                auto *row =
                    new QListWidgetItem(icon(web || topo ? "world" : "map", theme().brand), text, near);
                row->setSizeHint({300, 31});
                row->setToolTip(topo ? "Afficher le relief et les courbes de niveau · Internet et clé "
                                       "personnelle Tracestrack"
                                : web
                                    ? "Ouvrir cette zone dans le visualiseur officiel. Le centre de la carte "
                                      "est transmis."
                                    : "Double-cliquer pour afficher");
            }
            near->setFixedHeight(6 + std::min(8, int(options.size())) * 31);
        };
        rebuild();
        QObject::connect(funds, &BaseMapMenu::choicesChanged, near, rebuild);
        QObject::connect(near, &QListWidget::itemActivated, &d, [&, near, funds](QListWidgetItem *item) {
            auto choice = options.at(near->row(item));
            d.reject();
            QTimer::singleShot(0, funds, [funds, choice] { funds->select(choice); });
        });
        auto *help = label("Double-cliquez sur un fond pour l’afficher. Les cartes OSM assurent le calcul.",
                           13, false, theme().muted);
        l->addWidget(near);
        l->addWidget(help);
    }
    l->addWidget(label("Cartes OSM hors ligne", 22, true));
    auto *hint = label({}, 14, false, theme().muted);
    hint->setWordWrap(true);
    l->addWidget(hint);
    auto *list = new QListWidget;
    list->setObjectName("mapsList");
    l->addWidget(list, 1);
    auto *status = label({}, 13, false, theme().muted);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status->setWordWrap(true);
    l->addWidget(status);
    auto *actions = new QHBoxLayout;
    l->addLayout(actions);
    auto *open = button(" Dossier…", "open", "outline", "Choisir un dossier de cartes OBF");
    auto *refresh = button(" Actualiser", "loop", "plain", "Relire le dossier sélectionné");
    auto *archive = button(" ZIP…", "plus", "plain", "Ajouter un ZIP régional OsmAnd");
    auto *download =
        button(" Télécharger", "export", "outline", "Télécharger les cartes cochées depuis OsmAnd");
    auto *center = button(" Afficher", "locate", "primary");
    actions->addWidget(open);
    actions->addWidget(archive);
    actions->addWidget(refresh);
    actions->addStretch();
    actions->addWidget(download);
    actions->addWidget(center);
    auto reload = [&] {
        list->clear();
        const auto missing = missingMaps(*library.files);
        for (size_t i = 0; i < library.files->files.size(); ++i) {
            const auto &m = library.files->files[i];
            auto date = QDateTime::fromMSecsSinceEpoch(m->date).date().toString("dd/MM/yyyy");
            auto title = mapTitle(m->fileName) + "    ·    " + QString::number(m->size / 1048576) +
                         " Mio    ·    " + date;
            auto *item = new QListWidgetItem(icon("map", theme().brand), title, list);
            item->setData(Qt::UserRole, int(i));
            item->setToolTip(m->fileName);
            item->setSizeHint({300, 34});
        }
        for (const auto &name : missing) {
            auto *item = new QListWidgetItem(mapTitle(name) + "    ·    à télécharger", list);
            item->setCheckState(Qt::Unchecked);
            item->setData(Qt::UserRole, -1);
            item->setData(Qt::UserRole + 1, name);
            item->setSizeHint({300, 34});
        }
        download->setVisible(!missing.empty());
        download->setEnabled(false);
        hint->setText(missing.empty() ? "Les 13 départements d’Occitanie sont présents. Double-cliquez sur "
                                        "une carte pour la situer."
                                      : "Cochez les cartes manquantes à récupérer sur download.osmand.net. "
                                        "Le téléchargement nécessite Internet.");
        status->setText(library.directory +
                        (library.files->warnings.empty() ? "" : "\n" + library.files->warnings.join("\n")));
        center->setEnabled(!library.files->files.empty());
        if (!library.files->files.empty())
            list->setCurrentRow(0);
    };
    reload();
    auto checked = [&] {
        QStringList names;
        for (int i = 0; i < list->count(); ++i) {
            auto *item = list->item(i);
            if (item->checkState() == Qt::Checked)
                names << item->data(Qt::UserRole + 1).toString();
        }
        return names;
    };
    // Une installation lancée depuis la recherche peut finir pendant
    // l’ouverture du dialogue. Préserver la sélection et les cases cochées.
    if (funds)
        QObject::connect(funds, &BaseMapMenu::choicesChanged, &d, [&] {
            if (library.files != initial || funds->atlas() == initial)
                return;
            auto selected = list->currentRow();
            auto pending = checked();
            auto scroll = list->verticalScrollBar()->value();
            initial = library.files = funds->atlas();
            reload();
            for (int i = 0; i < list->count(); ++i) {
                auto *item = list->item(i);
                if (pending.contains(item->data(Qt::UserRole + 1).toString()))
                    item->setCheckState(Qt::Checked);
            }
            if (selected >= 0 && selected < int(library.files->files.size()))
                list->setCurrentRow(selected);
            list->verticalScrollBar()->setValue(scroll);
        });
    QObject::connect(list, &QListWidget::itemChanged, &d, [&] { download->setEnabled(!checked().empty()); });
    QObject::connect(list, &QListWidget::itemDoubleClicked, &d, [&](QListWidgetItem *item) {
        if (item->data(Qt::UserRole).toInt() >= 0)
            d.accept();
    });
    QObject::connect(list, &QListWidget::currentRowChanged, &d, [&](int i) {
        center->setEnabled(i >= 0 && list->item(i)->data(Qt::UserRole).toInt() >= 0);
    });
    QObject::connect(center, &QPushButton::clicked, &d, &QDialog::accept);
    auto select = [&](QString dir) {
        auto newMaps = std::make_shared<const Atlas>(Atlas::defaultFiles(dir));
        if (newMaps->files.empty() && !newMaps->warnings.empty()) {
            QMessageBox::information(&d, "Cartes", newMaps->warnings.join("\n"));
            return;
        }
        library.files = newMaps;
        library.directory = dir;
        reload();
    };
    QObject::connect(open, &QPushButton::clicked, &d, [&] {
        auto path =
            QFileDialog::getExistingDirectory(&d, "Dossier contenant les cartes OBF", library.directory);
        if (!path.isEmpty())
            select(path);
    });
    QObject::connect(refresh, &QPushButton::clicked, &d, [&] { select(library.directory); });
    QObject::connect(archive, &QPushButton::clicked, &d, [&] {
        auto paths = QFileDialog::getOpenFileNames(&d, "Ajouter des cartes OsmAnd", QDir::homePath(),
                                                   "Cartes OsmAnd (*.obf.zip)");
        if (paths.empty())
            return;
        try {
            for (auto &path : paths)
                installArchive(path, library.directory, baseName(QFileInfo(path).fileName()));
        } catch (const std::exception &e) {
            QMessageBox::warning(&d, "Ajout des cartes", QString::fromUtf8(e.what()));
        }
        select(library.directory);
    });
    QObject::connect(download, &QPushButton::clicked, &d, [&] {
        try {
            downloadMaps(&d, library.directory, checked());
        } catch (const std::exception &e) {
            QMessageBox::warning(&d, "Téléchargement", QString::fromUtf8(e.what()));
        }
        select(library.directory);
    });
    if (d.exec() == QDialog::Accepted && list->currentItem())
        library.selected = list->currentItem()->data(Qt::UserRole).toInt();
    return library;
}
} // namespace offroad
