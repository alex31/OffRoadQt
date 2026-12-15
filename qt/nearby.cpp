// SPDX-License-Identifier: GPL-3.0-or-later
#include "tracepaint.h"
#include <map>

namespace offroad {
namespace {
struct Connection {
    int index;
    XY midpoint, a, b;
    double best = 1e6, next = 1e6;
    quint64 id = 0;
    Rules tags;
};
// Un tronçon importé puis recalculé en partie peut comporter à la fois
// des sections OsmAnd, des relevés GPS intacts et des raccords directs.
// Seuls les relevés GPS sans correspondance acceptent une estimation.
bool unclassified(const Segment &s) {
    return !s.straight && s.turn != "OFFR" && view(s.tags).has("highway", "unmatched");
}
} // namespace
bool needsRoadHints(const Track &track) {
    if (track.airLine || track.points.empty())
        return false;
    int previous = 0;
    for (const auto &s : track.sections) {
        if (unclassified(s) || track.points[s.from].metres > track.points[previous].metres + .5)
            return true;
        previous = s.to;
    }
    return track.length() > track.points[previous].metres + .5;
}
// Lecture informative des bords d'un enregistrement GPS brut. Ne pas déduire
// la voie d'un seul point : vérifier l'orientation et les deux extrémités,
// refuser les voies parallèles trop proches et les grands sauts GPS.
std::vector<Segment> nearbyAttributes(const Track &track, const Atlas &atlas, const Stop &cancel) {
    if (!atlas.routable() || !needsRoadHints(track))
        return {};
    constexpr int shift = 14;
    std::map<int, std::map<int, std::vector<Connection>>> cells;
    double margin = 0.;
    std::vector<int> counts(track.points.size());
    size_t section = 0;
    for (int i = 1; i < int(track.points.size()); ++i) {
        if (i % 1024 == 0 && cancel && cancel())
            return {};
        while (section < track.sections.size() && track.sections[section].to < i)
            ++section;
        if (section < track.sections.size()) {
            const auto &s = track.sections[section];
            if (s.from < i && !unclassified(s))
                continue;
        }
        const auto &pt = track.points[i];
        double d = pt.metres - track.points[i - 1].metres;
        if (pt.newPart || d < .5 || d > 175)
            continue;
        // Un relevé peut sauter plusieurs sommets d’une même voie OSM.
        // Exiger une majorité de correspondances sur une même voie.
        auto start = project(track.points[i - 1].geo), end = project(pt.geo);
        int n = d <= 20 ? 1 : d <= 70 ? 3 : 5;
        counts[i - 1] = n;
        for (int k = 0; k < n; ++k) {
            auto a = interpolate(start, end, double(k) / n), b = interpolate(start, end, double(k + 1) / n);
            if (a == b)
                continue;
            auto m = interpolate(a, b, .5);
            margin = std::max(margin, 12. / metresPerUnit(m.y));
            cells[m.x >> shift][m.y >> shift].push_back({i - 1, m, a, b, 1e6, 1e6, 0, {}});
        }
    }
    if (cells.empty())
        return {};
    auto visit = [&](Bounds bounds, auto process) {
        auto box = bounds.expanded(margin);
        for (auto col = cells.lower_bound(box.left >> shift);
             col != cells.end() && col->first <= box.right >> shift; ++col)
            for (auto row = col->second.lower_bound(box.top >> shift);
                 row != col->second.end() && row->first <= box.bottom >> shift; ++row)
                for (auto &sample : row->second)
                    if (box.contains(sample.midpoint) && process(sample))
                        return true;
        return false;
    };
    for (auto &file : atlas.files) {
        if (file->basemap || !visit(file->coverage, [](auto &) { return true; }))
            continue;
        for (auto &block : file->roads) {
            if (cancel && cancel())
                return {};
            if (!visit(block.box, [](auto &) { return true; }))
                continue;
            Obf::ways(block, [&](Road &&road) {
                if (!road.tags.has("highway") || road.tags.has("osmand_via_copy", "yes"))
                    return;
                const auto way = road.id >> 6;
                if (!way)
                    return;
                for (size_t j = 1; j < road.line.size(); ++j) {
                    auto a = road.line[j - 1], b = road.line[j];
                    if (a == b)
                        continue;
                    Bounds span;
                    span.include(a);
                    span.include(b);
                    visit(span, [&](Connection &sample) {
                        auto u = b.point() - a.point(), v = sample.b.point() - sample.a.point();
                        double cos = std::abs(QPointF::dotProduct(u, v)) /
                                     (std::hypot(u.x(), u.y()) * std::hypot(v.x(), v.y()));
                        if (cos < .90)
                            return false;
                        auto gap = [&](XY p) { return distance(p, interpolate(a, b, fraction(p, a, b))); };
                        double centre = gap(sample.midpoint);
                        if (centre > 9)
                            return false;
                        double ends = std::max(gap(sample.a), gap(sample.b));
                        if (ends > 13)
                            return false;
                        double cost = centre + .25 * ends + 10 * (1 - cos);
                        if (cost < sample.best) {
                            if (sample.id != way) {
                                sample.next = sample.best;
                            }
                            sample.best = cost;
                            sample.id = way;
                            sample.tags.clear();
                            for (auto tag : road.tags)
                                if (!tag->key.startsWith("osmand_"))
                                    sample.tags.push_back(*tag);
                        } else if (way != sample.id && cost < sample.next) {
                            sample.next = cost;
                        }
                        return false;
                    });
                }
            });
        }
    }
    std::vector<std::vector<Connection *>> candidates(track.points.size());
    for (auto &[x, col] : cells)
        for (auto &[y, samples] : col)
            for (auto &sample : samples)
                if (sample.id && sample.next - sample.best >= 2.)
                    candidates[sample.index].push_back(&sample);
    std::vector<Segment> result;
    for (size_t i = 0; i < candidates.size(); ++i) {
        auto &votes = candidates[i];
        if (votes.empty())
            continue;
        Connection *edge = nullptr;
        for (auto *v : votes) {
            if (std::count_if(votes.begin(), votes.end(), [&](auto *p) {
                    return p->id == v->id && p->tags == v->tags;
                }) > counts[i] / 2) {
                edge = v;
                break;
            }
        }
        if (edge) {
            if (!result.empty() && result.back().id == edge->id && result.back().to == edge->index &&
                result.back().tags == edge->tags) {
                ++result.back().to;
                continue;
            }
            auto &s = result.emplace_back();
            s.from = edge->index;
            s.to = s.from + 1;
            s.id = edge->id;
            s.mode = track.mode;
            s.tags = std::move(edge->tags);
        }
    }
    return result;
}
} // namespace offroad
