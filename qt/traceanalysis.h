// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "elevation.h"

namespace offroad {
struct Analysis {
    std::vector<double> slope, speed;
    double meanAltitude = missing;
    bool estimatedSpeed = false;
    QMap<QString, double> roads, surfaces, smoothness;
};
Analysis analyze(const Track &track, const ElevationProfile &profile);
} // namespace offroad
