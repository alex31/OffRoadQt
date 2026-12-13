// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"

namespace offroad {
// Relevé destiné au dessin. Une estimation sur la carte ne remplace jamais
// une mesure du GPX et ne fait pas partie des données exportées dans ce GPX.
struct ElevationProfile {
    std::vector<double> heights;
    double minimum = missing, maximum = missing;
    double up = 0, down = 0, covered = 0;
    size_t estimated = 0, unknown = 0;
    bool available() const { return std::isfinite(minimum); }
    bool partial() const { return unknown != 0; }
};

std::vector<double> roadHeights(const Road &road);
ElevationProfile elevationProfile(const Track &track, const Atlas *maps = nullptr, const Stop &cancel = {});
} // namespace offroad
