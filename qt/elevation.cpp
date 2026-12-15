// SPDX-License-Identifier: GPL-3.0-or-later
#include "elevation.h"
#include "terrain.h"
#include <map>

namespace offroad {
std::vector<double> roadHeights(const Road &r) {
    std::vector<double> h(r.line.size(), missing);
    bool ok = false;
    double start = r.tags.get("osmand_ele_start").toDouble(&ok);
    if (!ok)
        return h;
    h[0] = start;
    double end = r.tags.get("osmand_ele_end").toDouble(&ok);
    h.back() = ok ? end : start;
    int previous = 0;
    for (auto &node : r.nodes) {
        if (node.index <= previous || node.index + 1 >= int(r.line.size()))
            continue;
        double dz = node.tags.get("osmand_ele_asc").toDouble(&ok);
        if (!ok)
            dz = -node.tags.get("osmand_ele_desc").toDouble(&ok);
        if (!ok)
            continue;
        h[node.index] = h[previous] + dz;
        previous = node.index;
    }
    previous = 0;
    double total = 0;
    for (int i = 1; i < int(h.size()); ++i) {
        total += distance(r.line[i - 1], r.line[i]);
        if (std::isnan(h[i]))
            continue;
        double walked = 0;
        for (int k = previous + 1; k < i; ++k) {
            walked += distance(r.line[k - 1], r.line[k]);
            h[k] = std::lerp(h[previous], h[i], total > 0 ? walked / total : 0.);
        }
        total = 0;
        previous = i;
    }
    return h;
}

namespace {
// Seules les altitudes manquantes sont recherchées. Indexer les points
// de la trace pour ne lire que les feuilles OBF situées sur son parcours.
struct Sample {
    XY point;
    size_t index;
    double squaredRadius;
};
class Samples {
    static constexpr int shift = 14;
    static constexpr double maxGap = 30.; // mètres entre le point et la voie
    std::map<int, std::map<int, std::vector<Sample>>> cells;
    double margin = 0;

  public:
    void add(Geo at, size_t index) {
        auto p = project(at);
        auto radius = maxGap / metresPerUnit(p.y);
        margin = std::max(margin, radius);
        cells[p.x >> shift][p.y >> shift].push_back({p, index, radius * radius});
    }
    template <typename Visit> bool visit(Bounds area, Visit callback) {
        area = area.expanded(std::ceil(margin));
        for (auto col = cells.lower_bound(area.left >> shift);
             col != cells.end() && col->first <= (area.right >> shift); ++col) {
            auto &rows = col->second;
            for (auto row = rows.lower_bound(area.top >> shift);
                 row != rows.end() && row->first <= (area.bottom >> shift); ++row)
                for (auto &sample : row->second)
                    if (area.contains(sample.point) && callback(sample))
                        return true;
        }
        return false;
    }
    void match(const Road &road, std::vector<double> &profile) {
        if (!road.tags.has("highway") || !road.tags.has("osmand_ele_start"))
            return;
        std::vector<double> altitudes;
        for (size_t i = 1; i < road.line.size(); ++i) {
            auto a = road.line[i - 1], b = road.line[i];
            Bounds box;
            box.include(a);
            box.include(b);
            visit(box, [&](Sample &p) {
                if (p.squaredRadius == 0)
                    return false;
                double f = fraction(p.point, a, b);
                QPointF offset = p.point.point() - a.point() - f * (b.point() - a.point());
                double squared = QPointF::dotProduct(offset, offset);
                if (squared >= p.squaredRadius)
                    return false;
                if (altitudes.empty())
                    altitudes = roadHeights(road);
                double height = std::lerp(altitudes[i - 1], altitudes[i], f);
                if (height > -12000 && height < 10000) {
                    profile[p.index] = height;
                    p.squaredRadius = squared;
                }
                return false;
            });
        }
    }
};
} // namespace

ElevationProfile elevationProfile(const Track &track, const Atlas *maps, const Stop &cancel,
                                  const QString &terrainPath, bool preferTerrain) {
    TerrainSampler terrain(terrainPath);
    ElevationProfile result;
    result.heights.reserve(track.points.size());
    if (!terrainPath.isEmpty())
        result.terrainStep.resize(track.points.size());
    Samples samples;
    const bool lookUp = maps && !track.airLine && maps->routable();
    for (size_t i = 0; i < track.points.size(); ++i) {
        if (i % 512 == 0 && cancel && cancel())
            return {};
        const auto &p = track.points[i];
        double h = p.height;
        if (p.terrainStep && std::isfinite(h)) {
            if (result.terrainStep.empty())
                result.terrainStep.resize(track.points.size());
            result.terrainStep[i] = p.terrainStep;
        }
        if (!terrainPath.isEmpty() && (!std::isfinite(h) || preferTerrain)) {
            auto sample = terrain.sample(p.geo);
            if (sample.step) {
                result.terrainStep[i] = quint8(sample.step);
                h = sample.height;
            }
        }
        if (result.resolution(i))
            ++result.fromTerrain;
        result.heights.push_back(h);
        if (lookUp && !std::isfinite(h))
            samples.add(p.geo, i);
    }
    if (lookUp) {
        for (auto &file : maps->files) {
            if (file->basemap || !samples.visit(file->coverage, [](const Sample &) { return true; }))
                continue;
            for (auto &block : file->roads) {
                if (cancel && cancel())
                    return {};
                if (!samples.visit(block.box, [](const Sample &) { return true; }))
                    continue;
                Obf::ways(block, [&](Road &&road) { samples.match(road, result.heights); });
            }
        }
    }
    // Les extrêmes portent sur tous les tronçons, même sur une mesure
    // isolée. Le dénivelé ne doit pas franchir une coupure ni une lacune.
    for (size_t i = 0; i < result.heights.size(); ++i) {
        if (i % 512 == 0 && cancel && cancel())
            return {};
        double height = result.heights[i];
        if (!std::isfinite(height)) {
            ++result.unknown;
            continue;
        }
        const auto &p = track.points[i];
        if (!std::isfinite(p.height))
            ++result.completable;
        if (!std::isfinite(p.height) || result.resolution(i))
            ++result.estimated;
        if (!result.available())
            result.minimum = result.maximum = height;
        result.minimum = std::min(result.minimum, height);
        result.maximum = std::max(result.maximum, height);
        if (!i || p.newPart || !std::isfinite(result.heights[i - 1]))
            continue;
        double d = p.metres - track.points[i - 1].metres;
        if (d > 0) {
            double diff = height - result.heights[i - 1];
            result.up += std::max(0., diff);
            result.down -= std::min(0., diff);
            result.covered += d;
        }
    }
    return result;
}
} // namespace offroad
