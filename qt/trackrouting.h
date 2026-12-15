// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "portion.h"
#include "trackedit.h"

namespace offroad {
struct SectionOptions {
    Options profile;
    bool direct = false;
    bool attach = false;
    double tolerance = 30.;
    bool keepStops = true;
    std::optional<std::vector<Geo>> orderedVia{};
    QStringList names{};
};
struct RouteChange {
    TrackChange change;
    std::shared_ptr<const Track> detour;
    Portion part;
    int shift = 0;
    double attached = 0, unmatched = 0;
    int changed = 0, unchanged = 0;
    std::shared_ptr<const TraceCommand> action;
};
RouteChange routeBetween(Maps maps, const Track &base, int first, int last, const SectionOptions &options,
                         const Stop &cancel = {});
struct WayExclusion {
    quint64 id = 0;
    QString name;
    Geo point;
    std::vector<Geo> line;
    bool operator==(const WayExclusion &) const = default;
};
std::optional<WayExclusion> nearestWay(const Atlas &maps, Geo at, double radius, quint64 prefer = 0);
RouteChange routeRanges(Maps maps, const Track &base, const Ranges &ranges, SectionOptions options,
                        bool shorten, const Stop &cancel = {});
TrackChange joinByRoute(Maps maps, const Track &base, int point, const Options &options,
                        const Stop &cancel = {});
TrackChange drawSection(Maps maps, const Track *base, int index, TraceCommand::Type operation,
                        std::vector<Geo> positions, const SectionOptions &options, const Stop &cancel = {});
} // namespace offroad
