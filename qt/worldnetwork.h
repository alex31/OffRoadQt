// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "world.h"
#include <QPromise>

namespace offroad {
struct WorldSources {
    QUrl search{"https://photon.komoot.io/api/"};
    QUrl borders{"https://builder.osmand.net/basemap/regions.ocbf"};
    QUrl catalogue{"https://download.osmand.net/get_indexes"};
    QUrl download{"https://download.osmand.net/download"};
    static WorldSources configured();
};

struct MapLoad {
    std::shared_ptr<const Obf> added;
    std::vector<MapRegion> regions;
    QString error;
};

struct LoadRequest {
    WorldSources sources;
    QString directory, cache;
    Geo point;
    Maps maps;
    QString requested;
};
void regionalDownload(QPromise<MapLoad> &progress, LoadRequest request);
QByteArray worldAgent();
bool worldServiceUrl(const QUrl &url);
} // namespace offroad
