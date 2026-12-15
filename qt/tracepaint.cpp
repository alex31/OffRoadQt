// SPDX-License-Identifier: GPL-3.0-or-later
#include "tracepaint.h"
namespace offroad {
std::vector<double> slopes(const Track &track, const ElevationProfile &profile) {
    auto n = track.points.size();
    std::vector<double> out(n, missing);
    if (n != profile.heights.size())
        return out;
    // Pente sur une fenêtre d'environ 50 m. Ne pas franchir les trous
    // d'altimétrie ni les coupures entre tronçons.
    for (size_t start = 0, end = 0; start < n; start = end) {
        end = start + 1;
        if (!std::isfinite(profile.heights[start]))
            continue;
        while (end < n && !track.points[end].newPart && std::isfinite(profile.heights[end]))
            ++end;
        size_t a = start, b = start;
        for (size_t i = start; i < end; ++i) {
            double at = track.points[i].metres;
            while (a + 1 < i && track.points[a + 1].metres < at - 25.)
                ++a;
            while (b + 1 < end && track.points[b].metres < at + 25.)
                ++b;
            double d = track.points[b].metres - track.points[a].metres;
            if (d >= 1.)
                out[i] = 100. * (profile.heights[b] - profile.heights[a]) / d;
        }
    }
    return out;
}
namespace {
int accessLevel(const Tags &tags, const QString &vehicle) {
    auto mode = mobileProfile(vehicle);
    QByteArray which = mode == "bicycle"      ? "bicycle"
                       : mode == "pedestrian" ? "foot"
                       : mode == "motorcycle" ? "motorcycle"
                       : mode == "truck"      ? "hgv"
                                              : "motorcar";
    if (tags.has("access", "private"))
        return 4;
    auto v = tags.get(which);
    bool conditional = tags.has("access:conditional") || tags.has(which + ":conditional");
    if (mode != "bicycle" && mode != "pedestrian") {
        if (v.isEmpty())
            v = tags.get("motor_vehicle");
        conditional |= tags.has("motor_vehicle:conditional");
    }
    if (mode != "pedestrian") {
        if (v.isEmpty())
            v = tags.get("vehicle");
        conditional |= tags.has("vehicle:conditional");
    }
    if (v.isEmpty())
        v = tags.get("access");
    if (v == "private")
        return 4;
    if (prohibited(v))
        return 3;
    if (conditional)
        return 2;
    if (v == "yes" || v == "designated" || v == "official" || v == "permissive")
        return 1;
    return v.isEmpty() ? 0 : 2;
}
int difficulty(const Tags &tags) {
    auto level = trailLevel(tags, TrailScale::Mtb);
    if (level > 0)
        return level;
    auto raw = tags.get("mtb:scale");
    if (!raw.isEmpty() && raw[0] >= '0' && raw[0] <= '6')
        return 1 + raw[0] - '0';
    return 0;
}
} // namespace
QString TraceFacts::difficulty() const {
    QStringList items;
    items << (mtb < 0 ? QString("S?") : QString("S%1").arg(mtb));
    items << (grade ? QString("G%1").arg(grade) : QString("G?"));
    return items.join("  ·  ");
}
QString TraceFacts::elevation(bool positive) const {
    auto h = positive ? up : down;
    if (!std::isfinite(h))
        return "—";
    return (estimated ? QString("≈ ") : QString()) + QString::number(qRound(h)) + " m" +
           (partial ? " *" : "");
}
QString TraceFacts::surfacePart(double metres) const {
    if (length <= 0)
        return "—";
    return QString("%1 %").arg(decimal(100. * metres / length, 1));
}
TraceFacts measureTrace(const Track &t, const ElevationProfile &h, const std::vector<Segment> &hints) {
    TraceFacts stats;
    stats.length = t.length();
    if (h.covered > 0) {
        stats.up = h.up;
        stats.down = h.down;
        stats.estimated = h.estimated > 0;
        stats.partial = h.partial();
    }
    stats.paved = t.paved;
    stats.dirt = t.dirt;
    stats.fords = t.fords;
    stats.privateMetres = t.privateMetres;
    stats.privatePoint = t.privatePoint;
    stats.noRoadData = std::none_of(t.sections.begin(), t.sections.end(), [](const Segment &s) {
        return !s.straight && !view(s.tags).has("highway", "unmatched");
    });
    stats.inferred = !hints.empty();
    for (auto *segments : {&t.sections, &hints})
        for (const auto &s : *segments) {
            auto tags = view(s.tags);
            if (segments == &hints) {
                double d = t.points[s.to].metres - t.points[s.from].metres;
                auto ground = surface(tags);
                if (ground == Surface::Paved)
                    stats.paved += d;
                if (ground == Surface::Dirt)
                    stats.dirt += d;
                if (tags.has("access", "private"))
                    stats.privateMetres += d;
            }
            auto rank = difficulty(tags);
            auto grade = trailLevel(tags, TrailScale::Tracks);
            if (grade > 0 && grade <= 5)
                stats.grade = std::max(grade, stats.grade);
            if (rank > 0) {
                stats.mtb = std::max(rank - 1, stats.mtb);
                stats.rated += t.points[s.to].metres - t.points[s.from].metres;
            }
        }
    stats.unknown = std::max(0., stats.length - stats.paved - stats.dirt);
    return stats;
}
TracePaint tracePaint(const Track &t, const ElevationProfile &h, TraceColor mode, const QString &vehicle,
                      const std::vector<Segment> &hints) {
    TracePaint paint;
    paint.mode = mode;
    if (mode == TraceColor::Normal)
        return paint;
    auto &key = paint.legend;
    key.push_back({"Inconnu", qRgb(123, 135, 150)});
    paint.edges.assign(t.points.size(), key[0].rgb);
    if (mode == TraceColor::Slope) {
        key.insert(key.end(), {{"< −10 %", 0xff214398},
                               {"−10 à −4 %", 0xff008bb5},
                               {"−4 à 4 %", 0xff19835a},
                               {"4 à 9 %", 0xffd19213},
                               {"9 à 15 %", 0xffd85517},
                               {"≥ 15 %", 0xff9a1748}});
        if (h.heights.size() != t.points.size())
            return paint;
        auto values = slopes(t, h);
        for (size_t i = 1; i < t.points.size(); ++i) {
            if (t.points[i].newPart || !std::isfinite(values[i - 1]) || !std::isfinite(values[i]))
                continue;
            double v = (values[i - 1] + values[i]) / 2.;
            paint.edges[i - 1] = key[v < -10 ? 1 : v < -4 ? 2 : v < 4 ? 3 : v < 9 ? 4 : v < 15 ? 5 : 6].rgb;
        }
        return paint;
    }
    if (mode == TraceColor::Difficulty) {
        auto &levels = trailGroup(TrailScale::Mtb).levels;
        for (size_t i = 1; i < levels.size(); ++i)
            key.push_back({QString::fromUtf8(levels[i].code), levels[i].color | 0xff000000});
    } else if (mode == TraceColor::Surface)
        key.insert(key.end(), {{"Revêtu", 0xff225bc1}, {"Non revêtu", 0xffb75c18}});
    else
        key.insert(key.end(), {{"Accès indiqué", 0xff168464},
                               {"À vérifier", 0xffd17810},
                               {"Restreint", 0xffa0236c},
                               {"Privé", 0xffcd1835}});
    if (mode == TraceColor::Access) {
        auto profile = vehicle.isEmpty() ? t.mode : vehicle;
        paint.accessProfile = vehicle.isEmpty() && t.mixedProfiles ? "Profils du GPX" : modeLabel(profile);
    }
    paint.estimated = !hints.empty();
    for (auto *segments : {&t.sections, &hints})
        for (const auto &s : *segments) {
            auto tags = view(s.tags);
            auto name = vehicle.isEmpty() ? (s.mode.isEmpty() ? t.mode : s.mode) : vehicle;
            auto rank = mode == TraceColor::Difficulty ? difficulty(tags)
                        : mode == TraceColor::Surface  ? int(surface(tags))
                                                       : accessLevel(tags, name);
            if (s.straight || tags.has("highway", "unmatched"))
                rank = 0;
            std::fill(paint.edges.begin() + s.from, paint.edges.begin() + s.to, key.at(rank).rgb);
            if (mode == TraceColor::Access) {
                for (auto i = s.points.cbegin(); i != s.points.cend(); ++i) {
                    auto level = accessLevel(view(i.value()), name);
                    if (level < 2 || level <= rank)
                        continue;
                    int at = s.from + i.key();
                    if (at > s.from && at <= s.to)
                        paint.edges[at - 1] = key[level].rgb;
                    if (at >= s.from && at < s.to)
                        paint.edges[at] = key[level].rgb;
                }
            }
        }
    return paint;
}
} // namespace offroad
