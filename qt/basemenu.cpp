// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemenu.h"
#include "ignviewer.h"
#include "mapwidget.h"
#include "regions.h"
#include "style.h"
#include "topotiles.h"
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace offroad {
namespace {
// La chaîne vide désigne le rendu OBF standard. Les sources sur disque sont des chemins absolus.
const QString topoId = "tracestrack";
QString registry() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/OffRoadQt/fonds.json";
}
QJsonObject readRegistry() {
    QFile f(registry());
    if (!f.exists())
        return {};
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024)
        throw Error("Liste des fonds illisible.");
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject() || !doc.object().value("sources").isArray() ||
        doc.object().value("version").toInt() != 1)
        throw Error("Liste des fonds non reconnue. Le fichier est conservé.");
    return doc.object();
}
void writeRegistry(QJsonObject obj) {
    auto filename = registry();
    if (!QDir().mkpath(QFileInfo(filename).absolutePath()))
        throw Error("Création du dossier des fonds impossible.");
    QSaveFile f(filename);
    obj["version"] = 1;
    auto bytes = QJsonDocument(obj).toJson();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
        throw Error("Impossible de mémoriser les fonds de carte.");
}
QJsonObject item(QString path, QString title, QString description, LocalMap::Kind kind) {
    return {{"path", path},
            {"name", title},
            {"detail", description},
            {"kind", kind == LocalMap::Carto ? "bayo" : "img"}};
}
QString entryName(QString title, const QString &path) {
    if (title.size() > 56)
        title = title.left(54) + "…";
    return title.isEmpty() ? QFileInfo(path).fileName() : title;
}
} // namespace
void BaseMapMenu::registerFiles(const QList<LocalMapPtr> &sources) {
    auto obj = readRegistry();
    auto entries = obj.value("sources").toArray();
    for (auto &src : sources) {
        if (!src)
            continue;
        auto record = item(src->path, src->title, src->description, src->kind);
        int n = 0;
        for (; n < entries.size(); ++n)
            if (entries.at(n).toObject().value("path") == src->path)
                break;
        if (n == entries.size())
            entries.append(record);
        else
            entries[n] = record;
    }
    obj["sources"] = entries;
    writeRegistry(obj);
}
BaseMapMenu::BaseMapMenu(MapWidget &m, bool persistent, QNetworkAccessManager *transport)
    : QObject(&m), map(m), remember(persistent), topo(new TopoTiles(m, transport)) {
    connect(&map, &MapWidget::backgroundsRequested, this, &BaseMapMenu::showMenu);
    connect(topo, &TopoTiles::failed, this, [this](const QString &reason, bool rejected) {
        if (rejected)
            access.reject();
        if (current != topoId)
            return;
        activate({}, true);
        map.flash(reason + " · Retour à OSM Standard");
    });
    if (!remember)
        return;
    try {
        auto obj = readRegistry();
        const auto entries = obj.value("sources").toArray();
        for (auto r : entries) {
            auto j = r.toObject();
            auto path = j.value("path").toString();
            if (!QDir::isAbsolutePath(path))
                continue;
            saved.push_back({path, entryName(j["name"].toString(), path), j["detail"].toString(),
                             j["kind"].toString() == "bayo" ? LocalMap::Carto : LocalMap::Garmin});
        }
        const auto initial = obj.value("selected").toString();
        alternate = obj.value("previous").toString();
        auto known = [this](QString value) {
            return std::any_of(saved.begin(), saved.end(), [&](auto &e) { return e.path == value; });
        };
        if (alternate != topoId && !known(alternate))
            alternate.clear();
        if (known(initial))
            open(initial);
    } catch (const Error &err) {
        remember = false;
        map.flash(QString::fromUtf8(err.what()));
    }
}
BaseMapMenu::~BaseMapMenu() {
    if (checking)
        *checking = true;
    if (opening)
        *opening = true;
}
void BaseMapMenu::save() const {
    if (!remember)
        return;
    try {
        QJsonArray rows;
        for (auto &r : saved)
            rows.append(item(r.path, r.title, r.description, r.kind));
        // Le prochain démarrage reste hors ligne. F12 permet de reprendre
        // explicitement le fond en ligne sur la zone voulue.
        bool online = current == topoId;
        writeRegistry({{"sources", rows},
                       {"selected", online ? alternate : current},
                       {"previous", online ? topoId : alternate}});
    } catch (const Error &err) {
        map.flash(QString::fromUtf8(err.what()));
    }
}
void BaseMapMenu::cancelOpening() {
    if (opening)
        *opening = true;
    opening.reset();
    map.setBaseLoading({});
}
void BaseMapMenu::activate(LocalMapPtr src, bool selected) {
    cancelOpening();
    auto key = src ? src->path : QString();
    if (src) {
        cache(src);
        auto where = std::find_if(saved.begin(), saved.end(), [&](auto &e) { return e.path == key; });
        Entry row{key, entryName(src->title, key), src->description, src->kind};
        if (where != saved.end())
            *where = row;
        else
            saved.append(row);
    }
    if (selected && current != key)
        alternate = current;
    current = key;
    map.setBaseMap(src);
    if (selected && src && !target.name.isEmpty() && !available.contains(key))
        probe();
    if (selected)
        save();
    if (selected) {
        map.setFocus();
        map.flash(src ? src->title + " · Pistes et routage OSM" : "OpenStreetMap · cartes OBF locales");
    }
}
void BaseMapMenu::openTopo(bool configure) {
    if (map.pulling())
        return;
    if (!configure && current == topoId)
        return;
    const auto result = access.request(&map, remember, configure);
    if (result == TopoAccess::Cancel)
        return;
    if (result == TopoAccess::Forget) {
        topo->clear();
        if (current == topoId)
            activate({}, false);
        if (alternate == topoId)
            alternate.clear();
        save();
        map.flash("Clé Tracestrack oubliée");
        emit choicesChanged();
        return;
    }
    cancelOpening();
    if (configure)
        topo->clear();
    if (current != topoId)
        alternate = current;
    current = topoId;
    map.setBaseMap({}, topo);
    topo->start(access.key());
    map.setFocus();
    save();
    emit choicesChanged();
}
void BaseMapMenu::open(QString path) {
    if (map.pulling())
        return;
    if (path == topoId) {
        openTopo();
        return;
    }
    if (path.isEmpty()) {
        activate({}, true);
        return;
    }
    if (auto source = loaded.value(path)) {
        activate(source, true);
        return;
    }
    const bool restoring = current.isEmpty() && map.isHidden() && !map.baseMap();
    cancelOpening();
    auto flag = opening = std::make_shared<std::atomic_bool>(false);
    auto label = QFileInfo(path).fileName();
    for (auto &r : saved)
        if (r.path == path)
            label = r.title;
    map.setBaseLoading(label);
    struct Answer {
        LocalMapPtr result;
        QString error;
    };
    auto *watcher = new QFutureWatcher<Answer>(this);
    connect(watcher, &QFutureWatcher<Answer>::finished, this, [this, flag, watcher, restoring] {
        watcher->deleteLater();
        if (flag != opening || *flag)
            return;
        auto answer = watcher->result();
        if (!answer.result) {
            cancelOpening();
            map.flash(answer.error);
            return;
        }
        activate(answer.result, !restoring);
    });
    watcher->setFuture(QtConcurrent::run([path, flag] {
        try {
            return Answer{openLocalMap(path, [flag] { return flag->load(); }), {}};
        } catch (const std::exception &e) {
            return Answer{{}, QString::fromUtf8(e.what())};
        }
    }));
}
void BaseMapMenu::previous() {
    if (map.pulling())
        return;
    if (opening) {
        cancelOpening();
        return;
    }
    if (alternate == topoId) {
        openTopo();
        return;
    }
    if (hasTarget()) {
        for (auto &r : saved)
            if (r.path == alternate && supports(r)) {
                open(r.path);
                return;
            }
        if (!current.isEmpty()) {
            open({});
            return;
        }
        for (auto &r : saved)
            if (supports(r)) {
                open(r.path);
                return;
            }
        map.flash(checking ? "Vérification des fonds locaux…" : "Aucun autre fond local disponible ici.");
        return;
    }
    if (current.isEmpty() && alternate.isEmpty()) {
        if (saved.isEmpty()) {
            showMenu();
            return;
        }
        open(saved.first().path);
    } else
        open(alternate);
}
void BaseMapMenu::forget(const QString &path) {
    cancelOpening();
    loaded.remove(path);
    opened.removeAll(path);
    for (qsizetype i = saved.size() - 1; i >= 0; --i)
        if (saved.at(i).path == path)
            saved.removeAt(i);
    if (current == path) {
        current.clear();
        map.setBaseMap({});
    }
    if (alternate == path)
        alternate.clear();
    available.remove(path);
    if (!target.name.isEmpty())
        probe();
    save();
}
void BaseMapMenu::chooseFile() {
    auto p = QFileDialog::getOpenFileName(&map, "Ajouter une carte locale", {},
                                          "Cartes Garmin ou CartoExploreur (*.img *.IMG *.iso *.ISO "
                                          "*.iso.bz2 *.ISO.bz2 *.byo *.BYO);;Tous les fichiers (*)");
    if (!p.isEmpty())
        open(p);
}
void BaseMapMenu::chooseDirectory() {
    auto name = QFileDialog::getExistingDirectory(&map, "Dossier des CD ou des dalles CartoExploreur");
    if (!name.isEmpty())
        open(name);
}
void BaseMapMenu::manage() {
    QDialog d(&map);
    d.setObjectName("manageBackgrounds");
    d.setWindowTitle("Fonds de carte locaux");
    d.resize(900, 480);
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->addWidget(label("Fonds de carte locaux", 21, true));
    auto *help = label("Le fond change l’affichage. Les cartes OBF fournissent les pistes, les accès et le "
                       "routage. F12 alterne entre les deux derniers fonds.",
                       14, false, theme().muted);
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setObjectName("localBackgroundList");
    list->setColumnCount(2);
    list->setHeaderLabels({"Fond", "Source"});
    list->setColumnWidth(0, 252);
    list->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(list, 1);
    auto *description = label({}, 13, false, theme().muted);
    description->setMinimumHeight(40);
    description->setWordWrap(true);
    layout->addWidget(description);
    auto *buttons = new QHBoxLayout;
    auto *use = button("Afficher", "map", "primary"), *reload = button("Relire", "undo", "outline"),
         *remove =
             button("Retirer de la liste", "trash", "outline", "Les fichiers sur disque seront conservés."),
         *close = button("Fermer", "", "plain");
    remove->setObjectName("forgetBackground");
    use->setObjectName("applyBackground");
    buttons->addWidget(use);
    buttons->addWidget(reload);
    buttons->addWidget(remove);
    buttons->addStretch();
    buttons->addWidget(close);
    layout->addLayout(buttons);
    auto select = [&] {
        auto *row = list->currentItem();
        auto key = row ? row->text(1) : QString();
        use->setEnabled(row != nullptr);
        remove->setEnabled(!key.isEmpty());
        reload->setEnabled(!key.isEmpty());
        description->setText(row ? row->data(0, Qt::UserRole).toString() : QString());
    };
    connect(list, &QTreeWidget::currentItemChanged, &d, select);
    auto add = [&](QString text, QString path, QString notes) {
        auto *row = new QTreeWidgetItem(list, QStringList{text, path});
        row->setData(0, Qt::UserRole, notes);
        row->setToolTip(1, path);
        if (path == current)
            list->setCurrentItem(row);
    };
    add("OpenStreetMap", {}, "Les cartes OBF se gèrent avec Ctrl+G.");
    for (auto &r : saved)
        add(r.title, r.path, r.description);
    select();
    connect(close, &QPushButton::clicked, &d, &QDialog::reject);
    connect(use, &QPushButton::clicked, &d, &QDialog::accept);
    connect(list, &QTreeWidget::itemDoubleClicked, &d, &QDialog::accept);
    connect(reload, &QPushButton::clicked, &d, [&] {
        if (list->currentItem())
            loaded.remove(list->currentItem()->text(1));
        d.accept();
    });
    connect(remove, &QPushButton::clicked, &d, [&] {
        auto *row = list->currentItem();
        if (!row || row->text(1).isEmpty())
            return;
        forget(row->text(1));
        delete row;
        select();
    });
    if (d.exec() == QDialog::Accepted && list->currentItem())
        open(list->currentItem()->text(1));
}
void BaseMapMenu::cache(LocalMapPtr src) {
    loaded.insert(src->path, src);
    opened.removeAll(src->path);
    opened.append(src->path);
    while (opened.size() > 3)
        loaded.remove(opened.takeFirst());
}

void BaseMapMenu::clearTarget() {
    if (checking)
        *checking = true;
    checking.reset();
    available.clear();
    regions.clear();
    target = {};
    osmName.clear();
    downloading = false;
    emit choicesChanged();
}
void BaseMapMenu::setTarget(SearchPlace place, QString localName) {
    clearTarget();
    target = std::move(place);
    osmName = std::move(localName);
    if (target.online && current != topoId && (!current.isEmpty() || opening)) {
        alternate = current;
        activate({}, false);
    }
    probe();
}
bool BaseMapMenu::hasTarget() const {
    return !target.name.isEmpty() && map.view().bounds().contains(project(target.point));
}
QString BaseMapMenu::targetName() const {
    return hasTarget() ? target.name : QString{};
}
void BaseMapMenu::setRegions(const std::vector<MapRegion> &maps, QString localName, bool busy) {
    regions = maps;
    osmName = std::move(localName);
    downloading = busy;
    checkSelection();
    emit choicesChanged();
}
Maps BaseMapMenu::atlas() const {
    return map.atlas();
}
bool BaseMapMenu::offersIgn() const {
    return !hasTarget() || ignArea(target.country, regions.empty() ? osmName : regions.front().name);
}
bool BaseMapMenu::supports(const Entry &entry) const {
    if (!hasTarget())
        return true;
    if (!available.contains(entry.path))
        return false;
    return entry.kind != LocalMap::Carto || offersIgn() ||
           (target.country.isEmpty() && osmName.isEmpty() && regions.empty());
}
void BaseMapMenu::checkSelection() {
    // Une carte archivée peut déborder sur un pays voisin.
    if (!hasTarget() || current.isEmpty() || current == topoId || opening || checking || map.pulling())
        return;
    for (const auto &entry : saved)
        if (entry.path == current && supports(entry))
            return;
    alternate = current;
    activate({}, false);
}

void BaseMapMenu::probe() {
    if (checking)
        *checking = true;
    checking.reset();
    if (saved.isEmpty() || target.name.isEmpty()) {
        emit choicesChanged();
        return;
    }
    auto flag = checking = std::make_shared<std::atomic_bool>(false);
    auto point = target.point;
    using Sources = QList<LocalMapPtr>;
    auto *watcher = new QFutureWatcher<Sources>(this);
    connect(watcher, &QFutureWatcher<Sources>::finished, this, [this, flag, watcher] {
        watcher->deleteLater();
        if (checking != flag || *flag)
            return;
        checking.reset();
        available.clear();
        for (auto &src : watcher->result()) {
            available.insert(src->path);
            cache(src);
        }
        checkSelection();
        emit choicesChanged();
    });
    watcher->setFuture(QtConcurrent::run([entries = saved, known = loaded, point, flag] {
        Sources result;
        const Stop stop = [flag] { return flag->load(); };
        for (auto &entry : entries) {
            if (stop())
                break;
            try {
                auto src = known.value(entry.path);
                if (!src)
                    src = openLocalMap(entry.path, stop);
                if (src->covers(point, stop))
                    result.append(src);
            } catch (const std::exception &) {
                // Un disque débranché ne rend pas les autres fonds indisponibles.
            }
        }
        return result;
    }));
}

QList<MapChoice> BaseMapMenu::choices() const {
    const bool local = hasTarget();
    QString name = local ? osmName : QString{};
    QString osm = "OSM Standard · hors ligne";
    if (local) {
        if (!name.isEmpty()) {
            auto title = mapTitle(name);
            for (auto &r : regions)
                if (r.name == name)
                    title = r.label;
            osm = "OSM Standard · " + title + " · hors ligne";
        } else if (downloading)
            osm = "OSM Standard · téléchargement en cours";
        else
            osm = "OSM Standard · fond général";
    }
    QList<MapChoice> items{
        {MapChoice::OSM, osm, {}, "baseOsm"},
        {MapChoice::Topographic, "OSM Topographique · Tracestrack · en ligne", topoId, "baseTopo"}};
    if (local && !downloading) {
        if (regions.empty() && name.isEmpty())
            items.append({MapChoice::Download, "Télécharger la carte OSM de ce lieu", {}, "retryRegion"});
        for (auto &r : regions)
            if (!installedRegion(*map.atlas(), r.name))
                items.append(
                    {MapChoice::Download,
                     QString("Télécharger %1 · %2 Mio").arg(r.label, decimal(r.archiveBytes / 1048576., 1)),
                     r.name, "downloadRegion"});
    }
    for (auto &r : saved) {
        if (!supports(r))
            continue;
        if (r.kind == LocalMap::Carto)
            items.append({MapChoice::Local, r.title, r.path, "baseIgn"});
        else
            items.append({MapChoice::Local, "Garmin · " + r.title, r.path, "baseGarmin"});
    }
    if (offersIgn()) {
        items.append({MapChoice::Scan25, "Cartes IGN · 1:25 000   ·   SCAN 25", {}, "webScan25"});
        items.append({MapChoice::Scan100, "Cartes IGN · 1:100 000   ·   SCAN 100", {}, "webScan100"});
    }
    return items;
}
void BaseMapMenu::select(MapChoice choice) {
    switch (choice.type) {
    case MapChoice::OSM:
        open({});
        break;
    case MapChoice::Topographic:
        openTopo();
        break;
    case MapChoice::Local:
        open(choice.key);
        break;
    case MapChoice::Download:
        emit downloadRequested(choice.key);
        break;
    case MapChoice::Scan25:
        showIgn(true);
        break;
    case MapChoice::Scan100:
        showIgn(false);
        break;
    }
}
void BaseMapMenu::populate(QMenu *menu) {
    menu->clear();
    if (opening)
        menu->addAction("Annuler l’ouverture en cours", this, &BaseMapMenu::cancelOpening);
    menu->addSection(hasTarget() ? "Autour de " + target.name.left(55) : QString("Fonds de carte"));
    bool online = false;
    for (const auto &item : choices()) {
        if (!online && (item.type == MapChoice::Scan25 || item.type == MapChoice::Scan100)) {
            online = true;
            menu->addSection("En ligne · centre transmis à cartes.gouv.fr");
        }
        auto *a =
            menu->addAction(QString(item.text).replace("&", "&&"), this, [this, item] { select(item); });
        a->setObjectName(item.id);
        a->setData(item.key);
        if (item.type == MapChoice::Local || item.type == MapChoice::OSM ||
            item.type == MapChoice::Topographic) {
            a->setCheckable(true);
            a->setChecked(item.key == current);
            if (item.type == MapChoice::Topographic)
                a->setToolTip("Ombrage et courbes de niveau · Internet et clé personnelle Tracestrack");
            else if (!item.key.isEmpty())
                a->setToolTip(item.key);
        }
    }
    if (hasTarget() && checking)
        menu->addAction("Vérification des fonds locaux…")->setEnabled(false);
    menu->addSeparator();
    menu->addAction("Fond précédent    F12", this, &BaseMapMenu::previous)
        ->setEnabled(!opening && (!current.isEmpty() || alternate == topoId ||
                                  std::any_of(saved.begin(), saved.end(),
                                              [this](const Entry &e) { return supports(e); })));
    menu->addAction("Ajouter un dossier CartoExploreur…", this, &BaseMapMenu::chooseDirectory)
        ->setObjectName("addCartoFolder");
    menu->addAction("Ajouter un fichier Garmin ou IGN…", this, &BaseMapMenu::chooseFile)
        ->setObjectName("addBackground");
    menu->addAction("Gérer les fonds locaux…", this, &BaseMapMenu::manage)->setObjectName("manageBases");
    menu->addAction("Clé Tracestrack…", this, [this] { openTopo(true); })->setObjectName("topoSettings");
}
void BaseMapMenu::showMenu() {
    if (map.pulling())
        return;
    auto *menu = new QMenu(&map);
    menu->setObjectName("baseMenu");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    populate(menu);
    connect(
        this, &BaseMapMenu::choicesChanged, menu,
        [this, menu] {
            if (menu->isVisible())
                populate(menu);
        },
        Qt::QueuedConnection);
    menu->popup(map.baseButton()->mapToGlobal(QPoint(0, map.baseButton()->height() + 3)));
}
void BaseMapMenu::showIgn(bool detailed) {
    openIgnViewer(map, detailed);
}
} // namespace offroad
