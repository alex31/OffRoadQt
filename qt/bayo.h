// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "geo.h"
#include <QImage>

namespace offroad::bayo {
enum class Zone { Mainland, Corsica };
QPointF lambert(Geo pos, Zone zone);
Geo fromLambert(QPointF xy, Zone zone);
inline QPointF lambertII(Geo pos) {
    return lambert(pos, Zone::Mainland);
}
inline Geo fromLambertII(QPointF xy) {
    return fromLambert(xy, Zone::Mainland);
}
constexpr int headerSize = 612;
constexpr int blockHeader = 796;
struct Pyramid {
    int index = 0;
    int factor = 1;
    qint64 offset = 0;
    qint64 bytes = 0;
};
struct Sheet {
    QString name;
    std::vector<Pyramid> levels;
    const Pyramid &best(double ratio) const;
};
struct Grid {
    int side = 0;
    QSize tile;
    bool compressed = false;
    QList<QRgb> palette;
    std::vector<qint64> starts;
};
Sheet readSheet(QByteArrayView header, qint64 total);
Grid readGrid(const Pyramid &level, QByteArrayView metadata);
QImage decode(const Grid &grid, QByteArrayView data);
} // namespace offroad::bayo
