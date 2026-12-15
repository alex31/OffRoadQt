// SPDX-License-Identifier: GPL-3.0-or-later
#include "trackrouting.h"
#include <numeric>

namespace offroad {
namespace {
Ranges spans(const Track &track, const std::vector<unsigned char> &chosen) {
    Ranges result;
    for (int i = 0; i < int(chosen.size()); ++i) {
        if (!chosen[i])
            continue;
        if (result.empty() || track.points[i].newPart || result.back().last + 1 < i)
            result.push_back({i, i});
        else
            result.back().last = i;
    }
    return result;
}
void paint(std::vector<unsigned char> &mask, const Ranges &ranges, unsigned char include) {
    for (auto r : ranges) {
        if (r.first < 0 || r.last < r.first || r.last >= int(mask.size()))
            throw Error("Indice hors de la trace.");
        std::fill(mask.begin() + r.first, mask.begin() + r.last + 1, include);
    }
}
} // namespace
Ranges selectRanges(const Track &track, Ranges prior, Ranges added, SelectionOp operation) {
    std::vector<unsigned char> mask(track.points.size(), 0);
    if (operation != SelectionOp::Replace)
        paint(mask, prior, 1);
    paint(mask, added, operation != SelectionOp::Subtract);
    return spans(track, mask);
}
Ranges pointsInBox(const Track &track, const Bounds &bounds) {
    std::vector<unsigned char> mask(track.points.size());
    for (size_t i = 0; i < mask.size(); ++i)
        mask[i] = bounds.contains(project(track.points[i].geo));
    return spans(track, mask);
}
Ranges complement(const Track &track, const Ranges &ranges) {
    std::vector<unsigned char> mask(track.points.size(), 1);
    paint(mask, ranges, 0);
    return spans(track, mask);
}
bool withinRanges(const Ranges &ranges, int index) {
    auto i =
        std::lower_bound(ranges.begin(), ranges.end(), index, [](TracePart r, int n) { return r.last < n; });
    return i != ranges.end() && index >= i->first;
}
std::optional<WayExclusion> nearestWay(const Atlas &maps, Geo at, double radius, quint64 prefer) {
    auto p = project(at);
    auto box = Bounds::around(p, radius + 1);
    std::optional<WayExclusion> result;
    double best = radius + 1;
    for (auto &file : maps.files) {
        if (!file->coverage.intersects(box))
            continue;
        for (auto &block : file->roads) {
            if (!block.box.intersects(box))
                continue;
            Obf::ways(block, [&](Road &&road) {
                const auto id = road.id >> 6;
                if (!id || road.line.size() < 2 || road.tags.has("osmand_via_copy", "yes") ||
                    (!road.tags.has("highway") && !road.tags.has("route", "ferry")))
                    return;
                double gap = radius + 1;
                XY hit;
                for (size_t j = 1; j < road.line.size(); ++j) {
                    auto a = road.line[j - 1], b = road.line[j];
                    auto q = interpolate(a, b, fraction(p, a, b));
                    auto metres = distance(p, q);
                    if (metres < gap) {
                        gap = metres;
                        hit = q;
                    }
                }
                // Au croisement, départager les voies proches en faveur de la
                // section pointée, sans sélectionner la trace de l'autre côté de la rue.
                double score = gap - (id == prefer ? 1.5 : 0.);
                if (gap > radius || score >= best)
                    return;
                best = score;
                QString label = road.name.isEmpty() ? road.ref : road.name;
                if (label.isEmpty()) {
                    auto kind = road.tags.get("highway");
                    label = kind == "track"     ? "Piste"
                            : kind == "path"    ? "Sentier"
                            : kind == "footway" ? "Chemin piéton"
                                                : "Voie";
                }
                WayExclusion e{id, label, unproject(hit), {}};
                e.line.reserve(road.line.size());
                for (auto point : road.line)
                    e.line.push_back(unproject(point));
                result = std::move(e);
            });
        }
    }
    return result;
}

RouteChange routeRanges(Maps maps, const Track &base, const Ranges &ranges, SectionOptions options,
                        bool shorten, const Stop &cancel) {
    if (ranges.empty())
        throw Error("Sélectionnez une ou plusieurs portions de trace.");
    if (shorten) {
        if (options.direct || options.attach)
            throw Error("Choisissez un profil de routage pour raccourcir.");
        options.profile.shortest = true;
        options.keepStops = false;
        options.orderedVia.reset();
    }
    // Remplacer de droite à gauche : les indices des plages restant à traiter
    // sont toujours les indices du GPX initial, y compris si un détour change de taille.
    RouteChange total;
    total.change.oldToNew.resize(base.points.size());
    std::iota(total.change.oldToNew.begin(), total.change.oldToNew.end(), 0);
    QString lastError;
    auto selected = selectRanges(base, {}, ranges, SelectionOp::Replace);
    for (auto at = selected.rbegin(); at != selected.rend(); ++at) {
        if (cancel && cancel())
            throw Error("Calcul annulé.");
        auto r = *at;
        auto &current = total.change.track.empty() ? base : total.change.track;
        auto gap = distance(current.points[r.first].geo, current.points[r.last].geo);
        if (r.count() < 2 || r.length(current) < 1. || (shorten && gap >= .02 && gap < 1.)) {
            ++total.unchanged;
            lastError = "Choisissez deux bornes distinctes de part et d’autre du détour.";
            continue;
        }
        RouteChange replacement;
        try {
            if (shorten && gap < .02) {
                replacement.action =
                    std::make_shared<const TraceCommand>(TraceCommand::CollapseDetour, r.first, r.last);
                replacement.change = editTrack(current, *replacement.action, cancel);
            } else
                replacement = routeBetween(maps, current, r.first, r.last, options, cancel);
        } catch (const Error &err) {
            if (cancel && cancel())
                throw;
            if (selected.size() == 1 || (!shorten && !options.attach))
                throw;
            lastError = QString::fromUtf8(err.what());
            ++total.unchanged;
            continue;
        }
        if (shorten && replacement.change.track.length() > current.length() - 1.) {
            ++total.unchanged;
            lastError = "Aucun gain d’au moins un mètre sur les voies admises.";
            continue;
        }
        if (selected.size() == 1) {
            replacement.changed = 1;
            return replacement;
        }
        for (int &id : total.change.oldToNew)
            if (id >= 0)
                id = replacement.change.oldToNew.at(id);
        total.attached += replacement.attached;
        total.unmatched += replacement.unmatched;
        total.change.track = std::move(replacement.change.track);
        total.change.selected = r.first;
        ++total.changed;
    }
    if (!total.changed)
        throw Error(lastError.isEmpty() ? "Aucune portion modifiable." : lastError);
    return total;
}
} // namespace offroad
