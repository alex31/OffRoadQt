// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "render.h"
#include <QCache>
#include <QNetworkAccessManager>
#include <QSet>
#include <QTimer>
#include <QUrl>

namespace offroad {
class MapWidget;
struct VisibleTile {
    int z, x, y;
    QString key() const;
    QRectF rect(const View &view) const;
};
QList<VisibleTile> visibleTiles(const View &view, int limit = 36);

class OsmPreview final : public QObject {
    MapWidget &map;
    QUrl root;
    QTimer settle;
    QNetworkAccessManager network;
    QCache<QString, QImage> images{72};
    QHash<QString, QNetworkReply *> active;
    QSet<QString> missing;
    bool enabled = false;
    XY anchor;
    void updateRequests();
    void cancel();

  public:
    explicit OsmPreview(MapWidget &map);
    ~OsmPreview() override { cancel(); }
    static bool available();
    void enable(bool on);
    bool showing() const;
    void paint(QPainter &out) const;
};
} // namespace offroad
