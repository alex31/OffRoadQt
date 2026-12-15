// SPDX-License-Identifier: GPL-3.0-or-later
#include "search.h"
#include "basemenu.h"
#include "osmpreview.h"
#include "planner.h"
#include "regions.h"
#include "style.h"
#include "tracepanel.h"
#include <QAction>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QNetworkReply>
#include <QProgressBar>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace offroad {
namespace {
constexpr int worldRole = Qt::UserRole + 1;
constexpr int responseLimit = 1024 * 1024;
QString cachePath() {
    auto folder =
        QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/OffRoadQt/catalogue";
    auto mirror = qgetenv("OFFROAD_OSMAND_URL");
    if (!mirror.isEmpty())
        folder += "-" + QString::fromLatin1(
                            QCryptographicHash::hash(mirror, QCryptographicHash::Sha256).toHex().left(16));
    return folder;
}
} // namespace

PlacePicker::PlacePicker(Planner &planner, QVBoxLayout *layout)
    : QObject(&planner), w(planner), sources(WorldSources::configured()) {
    auto *globe = w.search->addAction(icon("world", theme().brand), QLineEdit::TrailingPosition);
    globe->setObjectName("searchWorld");
    globe->setToolTip("Chercher dans le monde · OpenStreetMap via Photon · Maj+Entrée");
    connect(globe, &QAction::triggered, this, [this] {
        w.search->setFocus();
        worldwide();
    });
    delay.setSingleShot(true);
    connect(&delay, &QTimer::timeout, this, &PlacePicker::submit);
    strip = new QFrame;
    strip->setObjectName("regionDownload");
    auto *row = new QHBoxLayout(strip);
    row->setContentsMargins(18, 3, 18, 3);
    message = label({}, 13, true);
    message->setTextFormat(Qt::PlainText);
    message->setObjectName("regionStatus");
    message->setMinimumWidth(0);
    message->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bar = new QProgressBar;
    bar->setTextVisible(false);
    bar->setRange(0, 1000);
    bar->setFixedSize(175, 10);
    cancel = button("Annuler", "close", "plain");
    cancel->setObjectName("regionCancel");
    retry = button("Réessayer", "loop", "action");
    retry->setObjectName("regionRetry");
    preview = new QCheckBox("Aperçu OSM en ligne");
    preview->setObjectName("osmPreview");
    if (!OsmPreview::available())
        preview->hide();
    preview->setToolTip("Charger uniquement les tuiles visibles sur OpenStreetMap pendant l’installation de "
                        "la carte locale.");
    connect(preview, &QCheckBox::toggled, this,
            [this](bool on) { w.map->previewOSM(on && strip->isVisible()); });
    row->addWidget(message, 1);
    row->addWidget(preview);
    row->addWidget(bar);
    row->addWidget(retry);
    row->addWidget(cancel);
    strip->hide();
    layout->insertWidget(3, strip);
    connect(cancel, &QPushButton::clicked, this, [this] {
        bool running = job;
        cancelDownload();
        w.baseMenu->setRegions(regions, installed, false);
        if (running)
            w.map->flash("Téléchargement annulé · Pour réessayer, ouvrez Fond.");
    });
    connect(retry, &QPushButton::clicked, this, [this] { download(lastRequested); });
    connect(w.baseMenu, &BaseMapMenu::downloadRequested, this, &PlacePicker::download);
}
PlacePicker::~PlacePicker() {
    if (job)
        job->cancel();
    cancelQuery();
}
void PlacePicker::reset() {
    cancelQuery();
    cancelDownload();
    target = {};
    regions.clear();
    installed.clear();
    w.baseMenu->clearTarget();
}

void PlacePicker::cancelQuery() {
    delay.stop();
    pending.clear();
    if (reply) {
        auto *old = reply.data();
        reply.clear();
        disconnect(old, nullptr, this, nullptr);
        old->abort();
        old->deleteLater();
    }
}

void PlacePicker::show(bool online, QString info, bool busy, bool worldFirst) {
    if (!w.search->hasFocus())
        return;
    auto *list = w.suggestions;
    list->clear();
    int index = 0;
    for (auto &m : matches) {
        auto name = m.name + (m.region.isEmpty() ? QString{} : "   ·   " + m.region);
        auto *item = new QListWidgetItem(icon("pin", theme().brand), name, list);
        item->setData(Qt::UserRole, index++);
        item->setToolTip(name.toHtmlEscaped() + " · " + m.point.text());
    }
    if (!info.isEmpty()) {
        auto *status = new QListWidgetItem(info);
        list->insertItem(0, status);
        status->setFlags(Qt::NoItemFlags);
    }
    if (!busy && !parseCoord(w.search->text()) && (!online || !info.isEmpty())) {
        auto title = online ? QString("Réessayer dans le monde") : QString("Chercher dans le monde");
        auto *item = new QListWidgetItem(icon("world", theme().brand),
                                         title + " · OSM via Photon    " +
                                             (matches.empty() || worldFirst ? "Entrée" : "Maj+Entrée"));
        list->insertItem(worldFirst ? 0 : list->count(), item);
        item->setData(worldRole, true);
        item->setToolTip(
            "Envoyer la recherche à Photon puis télécharger la carte régionale OSM du lieu choisi.");
    }
    if (online && !busy) {
        auto *credit = new QListWidgetItem("© Les contributeurs d’OpenStreetMap · ODbL · Photon", list);
        credit->setFlags(Qt::NoItemFlags);
    }
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->flags().testFlag(Qt::ItemIsSelectable)) {
            list->setCurrentRow(i);
            break;
        }
    auto pos = w.search->mapTo(w.centralWidget(), QPoint(0, w.search->height() + 4));
    int width = std::min(w.width() - pos.x() - 12, std::max(online ? 560 : 465, w.search->width()));
    list->setGeometry(pos.x(), pos.y(), width, std::min(w.height() - pos.y() - 15, list->count() * 35 + 16));
    list->show();
    list->raise();
}

void PlacePicker::local(QString issue) {
    bool first = false;
    w.typing.stop();
    matches.clear();
    const auto text = w.search->text().trimmed();
    if (text.size() < 2 || !w.search->hasFocus()) {
        w.suggestions->hide();
        return;
    }
    if (auto g = parseCoord(text))
        matches.push_back({g->text(6), "Coordonnées", *g, 15, {}, false});
    else {
        try {
            auto hits = w.maps->find(text, w.map->view().center, 8);
            for (auto &item : hits)
                matches.push_back({item.name,
                                   item.region,
                                   unproject(item.xy),
                                   item.rank == 0 ? 15 : 14,
                                   {},
                                   false,
                                   baseName(item.sourceFile)});
            // « Paris » peut ne donner que des lieux-dits locaux et « Tokyo »
            // des restaurants. Garder les adresses et communes en tête,
            // proposer le monde par défaut pour les correspondances faibles.
            if (!hits.empty()) {
                const auto &best = hits.front();
                bool cityAbroad = std::any_of(hits.begin(), hits.end(), [&](const Place &p) {
                    return p.sourceFile.isEmpty() && p.name.compare(text, Qt::CaseInsensitive) == 0;
                });
                first = best.rank > 2 &&
                        (cityAbroad || best.sourceFile.isEmpty() || !best.region.contains(" · ") ||
                         best.name.compare(text, Qt::CaseInsensitive) != 0);
            }
        } catch (const std::exception &e) {
            w.map->flash(QString::fromUtf8(e.what()));
        }
    }
    if (!issue.isEmpty())
        show(true, issue);
    else
        show(false, {}, false, first);
}

void PlacePicker::worldwide() {
    w.typing.stop();
    auto text = w.search->text().simplified();
    if (auto g = parseCoord(text)) {
        local();
        choose(0);
        return;
    }
    if (text.size() < 2) {
        w.map->flash("Saisissez un lieu ou une adresse à rechercher dans le monde.");
        return;
    }
    if (text == pending)
        return;
    cancelQuery();
    matches.clear();
    if (auto *hit = recent.object(text.toCaseFolded())) {
        matches = *hit;
        if (matches.empty())
            local("Aucun résultat mondial. Précisez le pays ou la région.");
        else
            show(true);
        return;
    }
    pending = text;
    show(true, "Recherche mondiale sur OpenStreetMap…", true);
    if (lastQuery.isValid() && lastQuery.elapsed() < 1100)
        delay.start(int(1100 - lastQuery.elapsed()));
    else
        submit();
}

void PlacePicker::submit() {
    if (pending.isEmpty() || !w.search->hasFocus())
        return;
    auto url = photonQuery(sources.search, pending);
    if (!worldServiceUrl(url)) {
        pending.clear();
        local("Adresse du serveur Photon invalide.");
        return;
    }
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setRawHeader("User-Agent", worldAgent());
    req.setRawHeader("Accept", "application/geo+json, application/json");
    lastQuery.start();
    auto *request = network.get(req);
    reply = request;
    connect(request, &QNetworkReply::readyRead, this, [request] {
        if (request->bytesAvailable() > responseLimit)
            request->abort();
    });
    connect(request, &QNetworkReply::finished, this, [this, request] {
        request->deleteLater();
        if (reply != request)
            return;
        reply.clear();
        auto text = pending;
        pending.clear();
        if (w.search->text().simplified() != text || !w.search->hasFocus())
            return;
        if (request->error() != QNetworkReply::NoError) {
            local("Monde indisponible. Les résultats locaux restent accessibles.");
            return;
        }
        try {
            matches = photonPlaces(request->readAll());
            recent.insert(text.toCaseFolded(), new std::vector<SearchPlace>(matches));
            if (matches.empty())
                local("Aucun résultat mondial. Précisez le pays ou la région.");
            else
                show(true);
        } catch (const Error &e) {
            local(QString::fromUtf8(e.what()));
        }
    });
}

void PlacePicker::choose(int i) {
    auto *item = w.suggestions->item(i);
    if (!item || !item->flags().testFlag(Qt::ItemIsEnabled))
        return;
    if (item->data(worldRole).toBool()) {
        worldwide();
        return;
    }
    int index = item->data(Qt::UserRole).toInt();
    if (index < 0 || index >= int(matches.size()))
        return;
    auto match = matches.at(index);
    w.typing.stop();
    cancelQuery();
    w.suggestions->hide();
    w.search->clear();
    auto g = match.point;
    if (w.tracePanel->place(g, match.name))
        w.map->locate(g, 15);
    else if (w.edit != -1 && !w.selection) {
        w.add(g, -1, match.name);
        w.map->locate(g, 15);
    } else {
        w.map->locate(g, match.zoom, true);
        w.map->flash("Cliquez sur le repère + pour ajouter " + match.name + ".");
    }
    w.map->setFocus();
    locate(match);
}
void PlacePicker::locate(const SearchPlace &place) {
    cancelDownload();
    target = place;
    preview->setChecked(place.online && OsmPreview::available() && !w.map->isTopographic());
    regions.clear();
    installed.clear();
    if (!place.online) {
        // Une rue affiche le nom de sa ville. Identifier la carte d’origine
        // par son fichier pour garder toutes les recherches locales hors ligne.
        installed = place.localName;
        if (installed.isEmpty() && !QFileInfo::exists(cachePath() + "/regions.ocbf"))
            installed = coveringMap(*w.maps, place.point);
    }
    w.baseMenu->setTarget(place, installed);
    if (installed.isEmpty())
        download();
}
void PlacePicker::cancelDownload() {
    if (job)
        job->cancel();
    job = nullptr;
    w.map->previewOSM(false);
    strip->hide();
}
void PlacePicker::download(QString requested) {
    if (target.name.isEmpty())
        return;
    cancelDownload();
    lastRequested = requested;
    LoadRequest req{sources, w.mapDirectory, cachePath(), target.point, w.maps, requested};
    auto *watcher = new QFutureWatcher<MapLoad>(this);
    job = watcher;
    message->setText("Carte OSM · " + target.name + " · recherche de la région…");
    cancel->setText("Annuler");
    message->setToolTip({});
    retry->hide();
    bar->setValue(0);
    bar->show();
    // L’index en cache répond en général en quelques dizaines de ms.
    // Ne pas faire sauter la carte si le fichier est déjà installé.
    QTimer::singleShot(180, watcher, [this, watcher] {
        if (job != watcher || watcher->isFinished())
            return;
        showProgress();
    });
    w.baseMenu->setRegions(regions, installed, true);
    connect(watcher, &QFutureWatcher<MapLoad>::progressTextChanged, this,
            [this, watcher](const QString &text) {
                if (job == watcher && !text.isEmpty())
                    message->setText(text);
            });
    connect(watcher, &QFutureWatcher<MapLoad>::progressValueChanged, this, [this, watcher](int v) {
        if (job == watcher)
            bar->setValue(v);
    });
    connect(watcher, &QFutureWatcher<MapLoad>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (job != watcher || watcher->isCanceled())
            return;
        job = nullptr;
        finish(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(regionalDownload, std::move(req)));
}
void PlacePicker::showProgress() {
    strip->show();
    w.map->previewOSM(preview->isChecked() && installed.isEmpty());
}
void PlacePicker::finish(const MapLoad &result) {
    regions = result.regions;
    if (!result.error.isEmpty()) {
        bar->hide();
        message->setText(result.error);
        message->setToolTip(result.error.toHtmlEscaped());
        retry->show();
        cancel->setText("Fermer");
        showProgress();
        w.baseMenu->setRegions(regions, installed, false);
        return;
    }
    w.map->previewOSM(false);
    strip->hide();
    if (result.added) {
        auto next = std::make_shared<Atlas>(*w.maps);
        installed = baseName(result.added->fileName);
        if (!installedRegion(*next, installed))
            next->files.push_back(result.added);
        w.maps = next;
        w.map->setMaps(w.maps);
        if (w.result)
            w.chart->setTrack(w.result, w.maps);
        w.catalogue->setText(
            QString(" %1 carte%2").arg(next->routable()).arg(next->routable() == 1 ? "" : "s"));
        w.updateButtons();
    }
    for (auto &candidate : regions)
        if ((lastRequested.isEmpty() || candidate.name == lastRequested) &&
            installedRegion(*w.maps, candidate.name)) {
            if (!regions.empty() && installedRegion(*w.maps, regions.front().name))
                installed = regions.front().name;
            else
                installed = candidate.name;
            w.map->flash("OSM · " + candidate.label + " · disponible hors ligne");
            break;
        }
    w.baseMenu->setRegions(regions, installed, false);
}
} // namespace offroad
