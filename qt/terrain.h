// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "trackedit.h"
#include <QCache>
#include <QUrl>

namespace offroad {
// Dalle kilométrique en Lambert-93. Une rangée de débord de chaque côté
// permet d'interpoler au bord sans avoir à télécharger la dalle voisine.
struct TerrainTile {
    int east = 0, north = 0, step = 5;
    int side() const { return 1000 / step + 2; }
    qsizetype bytes() const { return qsizetype(side()) * side() * 4; }
    bool valid() const;
    QString name() const;
    QUrl url() const;
    bool operator==(const TerrainTile &) const = default;
};
QPointF lambert93(Geo p);
QString defaultTerrainPath();
std::vector<TerrainTile> terrainForTrack(const Track &track, const Ranges &ranges, int step, int margin);
std::vector<TerrainTile> terrainForArea(Bounds bounds, int step);
void saveTerrain(const QString &dir, TerrainTile key, const QByteArray &bil);
bool hasTerrain(const QString &dir, TerrainTile key);

struct TerrainSample {
    double height = missing;
    int step = 0;
};
class TerrainSampler {
    QString directory;
    QCache<QString, QByteArray> cache{32 * 1024};
    QSet<QString> absent;
    const QByteArray *load(TerrainTile key);

  public:
    explicit TerrainSampler(QString path) : directory(std::move(path)) {}
    TerrainSample sample(Geo g);
};
} // namespace offroad
