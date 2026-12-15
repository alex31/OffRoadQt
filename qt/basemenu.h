// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "basemap.h"
#include "topoaccess.h"
#include "world.h"
#include <QObject>
#include <QPointer>
#include <QSet>
#include <atomic>

class QMenu;
class QNetworkAccessManager;
namespace offroad {
class MapWidget;
class TopoTiles;
struct MapChoice {
    enum Type { OSM, Topographic, Local, Scan25, Scan100, Download };
    Type type;
    QString text, key, id;
};
class BaseMapMenu final : public QObject {
    Q_OBJECT
    MapWidget &map;
    bool remember;
    QString current, alternate;
    TopoAccess access;
    TopoTiles *topo;
    void openTopo(bool configure = false);
    QHash<QString, LocalMapPtr> loaded;
    QStringList opened;
    std::shared_ptr<std::atomic_bool> opening;
    void chooseFile();
    void chooseDirectory();
    void open(QString path);
    void cancelOpening();
    void forget(const QString &path);
    void manage();
    void showIgn(bool detailed);
    struct Entry {
        QString path, title, description;
        LocalMap::Kind kind;
    };
    QList<Entry> saved;
    std::shared_ptr<std::atomic_bool> checking;
    QSet<QString> available;
    SearchPlace target;
    std::vector<MapRegion> regions;
    QString osmName;
    bool downloading = false;
    bool offersIgn() const;
    bool supports(const Entry &entry) const;
    void checkSelection();
    void probe();
    void cache(LocalMapPtr);
    void populate(QMenu *menu);
    void save() const;

  public:
    explicit BaseMapMenu(MapWidget &map, bool persistent, QNetworkAccessManager *transport = nullptr);
    ~BaseMapMenu() override;
    void showMenu();
    void setTarget(SearchPlace place, QString localName);
    void clearTarget();
    void setRegions(const std::vector<MapRegion> &maps, QString localName, bool busy);
    bool hasTarget() const;
    QString targetName() const;
    Maps atlas() const;
    QList<MapChoice> choices() const;
    void select(MapChoice choice);
  signals:
    void choicesChanged();
    void downloadRequested(QString name);

  public:
    void previous();
    void activate(LocalMapPtr background, bool selected);
    static void registerFiles(const QList<LocalMapPtr> &sources);
};
} // namespace offroad
