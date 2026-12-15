// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obf.h"
#include <QHash>
#include <QPolygonF>
#include <QUrl>

namespace offroad {
struct SearchPlace {
    QString name, region;
    Geo point;
    int zoom = 14;
    QString country;
    bool online = false;
    QString localName{};
};
QUrl photonQuery(const QUrl &server, const QString &query);
std::vector<SearchPlace> photonPlaces(const QByteArray &response);
bool regionalMapName(const QString &name);
struct MapRegion {
    QString name, label;
    qint64 archiveBytes = 0, contentBytes = 0;
    bool operator==(const MapRegion &) const = default;
};
class RegionIndex {
    struct Polygon {
        QRectF box;
        QPolygonF ring;
    };
    struct Entry {
        MapRegion region;
        std::vector<Polygon> polygons;
        double area = 0.;
    };
    std::vector<Entry> entries;

  public:
    static RegionIndex read(const QString &borders, const QByteArray &indexes, const Stop &stop = {});
    std::vector<MapRegion> at(Geo point) const;
    size_t size() const { return entries.size(); }
};
bool installedRegion(const Atlas &atlas, const QString &name);
QString coveringMap(const Atlas &atlas, Geo point);
bool ignArea(const QString &country, const QString &region);
} // namespace offroad
