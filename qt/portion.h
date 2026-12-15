// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"
#include <optional>

namespace offroad {
// Une abscisse i+f situe une borne sur l'arête i -> i+1. Deux points
// consécutifs qui appartiennent à deux trkseg ne forment jamais une arête.
struct Portion {
    double start = -1, finish = -1;
    std::vector<Geo> via;
    bool complete() const { return start >= 0 && finish > start; }
    bool operator==(const Portion &) const = default;
};
struct Replacement {
    Track updated, detour;
    int shift = 0;
};
Point tracePoint(const Track &track, double index);
std::optional<double> nearestPoint(const Track &track, Geo g, double radiusMetres, double after = -1,
                                   const std::vector<XY> *projected = nullptr, int first = 0, int last = -1);
Portion distanceRange(const Track &track, double from, double to);
Portion checkedPortion(const Track &track, Portion selection);
Track calculateDetour(const Atlas &maps, const Track &track, Portion selection, Options options,
                      const Stop &cancel = {}, RoutingSession *session = nullptr);
Replacement spliceDetour(const Track &track, Portion selection, Track detour, const Stop &cancel = {});
Replacement reroute(const Atlas &maps, const Track &track, Portion selection, Options options,
                    const Stop &cancel = {});
} // namespace offroad
