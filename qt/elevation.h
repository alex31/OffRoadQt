// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"

namespace offroad {
// Les estimations restent dans le profil jusqu’à une demande explicite de copie.
struct ElevationProfile {
    std::vector<double> heights;
    std::vector<quint8> terrainStep;
    size_t fromTerrain = 0, completable = 0;
    int resolution(size_t i) const { return i < terrainStep.size() ? terrainStep[i] : 0; }
    double minimum = missing, maximum = missing;
    double up = 0, down = 0, covered = 0;
    size_t estimated = 0, unknown = 0;
    bool available() const { return std::isfinite(minimum); }
    bool partial() const { return unknown != 0; }
};

std::vector<double> roadHeights(const Road &road);
ElevationProfile elevationProfile(const Track &track, const Atlas *maps = nullptr, const Stop &cancel = {},
                                  const QString &terrainPath = {}, bool preferTerrain = false);
} // namespace offroad
