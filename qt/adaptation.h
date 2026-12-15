// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "trackrouting.h"

namespace offroad {
// Chaque candidat est entièrement routé sur le réseau du profil.
// Le curseur classe ensuite ces candidats sans relancer le routeur.
struct AdaptedTrack {
    std::shared_ptr<const Track> track;
    std::vector<int> oldToNew;
    double shapeError = 0;
    double maxOffset = 0;
    double startOffset = 0, endOffset = 0;
    bool alternateJoins = false;
    int skippedStops = 0;
};

struct Adaptation {
    double originalLength = 0;
    int circuits = 0;
    std::vector<AdaptedTrack> choices;
    size_t best(double fidelity) const;
};
Adaptation adaptTrack(Maps maps, const Track &source, const Options &options, const Stop &cancel = {},
                      const std::function<void(int, int)> &progress = {});
} // namespace offroad
