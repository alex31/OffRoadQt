// SPDX-License-Identifier: GPL-3.0-or-later
#include "trackrouting.h"
#include <numeric>
namespace offroad {
namespace {
void check(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Calcul annulé.");
}
void nameStops(Track &t, const QStringList &names, size_t offset) {
    bool changed = false;
    for (int i = 0; i < names.size() && size_t(i) + offset < t.stops.size(); ++i)
        if (!names[i].isEmpty()) {
            t.annotations[t.stops[offset + i]] = names[i];
            changed = true;
        }
    if (changed)
        t.summarize(false);
}
void straightEdge(Track &t, Point end) {
    Segment s;
    s.from = int(t.points.size()) - 1;
    s.to = s.from + 1;
    s.tags = {{"highway", "unmatched"}};
    s.straight = true;
    end.newPart = false;
    t.points.push_back(end);
    t.sections.push_back(std::move(s));
}
Track straight(const Track &t, Portion &p) {
    Track line;
    line.name = "Ligne droite";
    line.mode = t.mode;
    auto first = tracePoint(t, p.start);
    first.newPart = false;
    line.points.push_back(first);
    line.stops.push_back(0);
    for (auto g : p.via) {
        straightEdge(line, {g});
        line.stops.push_back(int(line.points.size()));
        line.points.push_back({g});
    }
    straightEdge(line, tracePoint(t, p.finish));
    line.stops.push_back(int(line.points.size()) - 1);
    line.summarize(false);
    return line;
}

// Écart à la ligne dans les deux sens : un raccourci et une boucle parasite
// doivent tous deux provoquer un nouvel essai sur des portions plus courtes.
bool follows(const std::vector<XY> &a, int i, int j, const std::vector<XY> &b, int k, int l, double limit) {
    for (int u = i; u <= j; ++u) {
        bool close = false;
        for (int v = k; v < l; ++v) {
            double at = fraction(a[u], b[v], b[v + 1]);
            auto nearest = interpolate(b[v], b[v + 1], at);
            if (distance(a[u], nearest) <= limit) {
                close = true;
                break;
            }
        }
        if (!close)
            return false;
    }
    return true;
}

class Matcher {
    const Track &base;
    RoutingSession router;
    std::vector<XY> xy;
    const Stop &cancel;
    double tolerance;
    Track result;
    RouteChange &summary;
    int origin = 0;
    void keep(int index) {
        auto point = base.points[index];
        point.newPart = false;
        if (result.points.back().geo != point.geo)
            straightEdge(result, point);
        else
            result.points.back() = point;
        result.originalSamples[int(result.points.size()) - 1] = index - origin;
    }

    void addPath(const Track &route) {
        if (result.points.empty())
            result.points.push_back(route.points.front());
        if (distance(result.points.back().geo, route.points.front().geo) > 1.)
            straightEdge(result, route.points.front());
        int shift = int(result.points.size()) - 1;
        result.points.insert(result.points.end(), route.points.begin() + 1, route.points.end());
        for (auto section : route.sections) {
            section.from += shift;
            section.to += shift;
            result.sections.push_back(std::move(section));
        }
    }
    bool match(int start, int end) {
        const auto &a = base.points[start], &b = base.points[end];
        if (distance(a.geo, b.geo) < 1.)
            return false;
        try {
            auto path = router.calculate({a.geo, b.geo}, cancel);
            if (path.offsets.front() > tolerance || path.offsets.back() > tolerance ||
                path.length() > 1.6 * (b.metres - a.metres) + 2 * tolerance)
                return false;
            std::vector<XY> line;
            line.reserve(path.points.size());
            for (auto &pt : path.points)
                line.push_back(project(pt.geo));
            if (!follows(xy, start, end, line, 0, int(line.size()) - 1, tolerance) ||
                !follows(line, 0, int(line.size()) - 1, xy, start, end, tolerance))
                return false;
            addPath(path);
            summary.attached += b.metres - a.metres;
            return true;
        } catch (const Error &) {
            check(cancel);
            return false;
        }
    }
    void visit(int start, int end) {
        check(cancel);
        auto &a = base.points[start], &b = base.points[end];
        bool shortEnough = (end - start <= 60 && b.metres - a.metres <= 1000);
        if ((shortEnough || start + 1 == end) && match(start, end))
            return;
        if (start + 1 < end) {
            int middle = (start + end) / 2;
            visit(start, middle);
            visit(middle, end);
        } else {
            // Les points sans correspondance ne doivent pas disparaître
            // ni faire traverser une voie interdite au profil sélectionné.
            keep(start);
            keep(end);
            summary.unmatched += b.metres - a.metres;
        }
    }

  public:
    Matcher(const Track &t, Maps maps, const SectionOptions &o, RouteChange &report, const Stop &stop)
        : base(t), router(std::move(maps), o.profile), cancel(stop), tolerance(o.tolerance), summary(report) {
        if (!std::isfinite(tolerance) || tolerance < 1. || tolerance > 1000.)
            throw Error("Choisissez une tolérance entre 1 et 1 000 m.");
        result.mode = o.profile.mode;
        result.name = base.name;
        xy.reserve(base.points.size());
        for (auto &v : t.points)
            xy.push_back(project(v.geo));
    }
    Track run(int first, int last) {
        origin = first;
        auto initial = base.points[first];
        initial.newPart = false;
        result.points.push_back(initial);
        int at = first;
        for (auto i : base.annotations.keys()) {
            if (i <= first || i >= last)
                continue;
            visit(at, i);
            keep(i);
            at = i;
        }
        visit(at, last);
        auto end = base.points[last];
        if (distance(result.points.back().geo, end.geo) > 1.)
            straightEdge(result, end);
        else
            result.points.back() = end;
        result.stops = {0, int(result.points.size()) - 1};
        result.summarize(true);
        return std::move(result);
    }
};
} // namespace

RouteChange routeBetween(Maps maps, const Track &base, int first, int last, const SectionOptions &o,
                         const Stop &cancel) {
    if (!o.direct && (!maps || !maps->routable()))
        throw Error("Ouvrez une carte régionale pour le routage.");
    RouteChange output;
    output.change.oldToNew.resize(base.points.size());
    std::iota(output.change.oldToNew.begin(), output.change.oldToNew.end(), 0);
    if (base.airLine)
        output.change.track = simplifiedTrack(base);
    auto parts = traceParts(base);
    bool all = first < 0;
    if (!all) {
        auto part = partAt(base, first);
        if (last <= first || last > part.last)
            throw Error("Choisissez deux points du même tronçon.");
        parts = {{first, last}};
    }
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        if (it->count() == 1)
            continue;
        const auto &t = output.change.track.empty() ? base : output.change.track;
        auto p = checkedPortion(t, {double(it->first), double(it->last), {}});
        QStringList names = o.names;
        if (o.orderedVia)
            p.via = *o.orderedVia;
        else if (o.keepStops && !o.attach) {
            for (int i : routePassages(t))
                if (i > p.start && i < p.finish &&
                    distance(t.points[i].geo, t.points[int(p.start)].geo) > 1 &&
                    distance(t.points[i].geo, t.points[int(p.finish)].geo) > 1) {
                    p.via.push_back(t.points[i].geo);
                    names << t.annotations.value(i);
                }
        }
        if (!o.attach && p.via.empty() && distance(t.points[it->first].geo, t.points[it->last].geo) < 1)
            p.via.push_back(t.points[(it->first + it->last) / 2].geo);
        Track path;
        if (o.attach)
            path = Matcher(t, maps, o, output, cancel).run(int(p.start), int(p.finish));
        else if (o.direct)
            path = straight(t, p);
        else
            path = calculateDetour(*maps, t, p, o.profile, cancel);
        // Les GPX composés uniquement de points de route ne conservent
        // pas le détour séparément après la fusion. Le contrôler ici aussi.
        if (o.profile.shortest && !o.attach && !o.direct) {
            if (path.hasPrivateAccess())
                throw Error("Le raccourci emprunterait un accès privé.");
            if (path.partialRouting)
                throw Error(
                    "Le raccourci nécessiterait un raccord hors réseau. Rapprochez les bornes des chemins.");
        }
        nameStops(path, names, 1);
        auto result = spliceDetour(t, p, std::move(path), cancel);
        for (int &id : output.change.oldToNew) {
            if (id >= p.finish)
                id += result.shift;
            else if (id > p.start)
                id = -1;
        }
        for (auto i = result.detour.originalSamples.cbegin(); i != result.detour.originalSamples.cend(); ++i)
            output.change.oldToNew.at(int(p.start) + i.value()) = int(p.start) + i.key();
        if (parts.size() == 1 && !base.airLine) {
            output.part = p;
            output.detour = std::make_shared<const Track>(std::move(result.detour));
            output.shift = result.shift;
        }
        output.change.track = std::move(result.updated);
        output.change.selected = it->first;
    }
    if (o.attach && output.attached <= 0)
        throw Error("Aucun chemin compatible dans cette tolérance. Trace conservée.");
    return output;
}

TrackChange joinByRoute(Maps maps, const Track &base, int point, const Options &options, const Stop &cancel) {
    if (!maps || !maps->routable())
        throw Error("Ouvrez une carte régionale pour calculer le raccord.");
    auto part = partAt(base, point);
    auto joined = editTrack(base, TraceCommand(TraceCommand::Join, point), cancel);
    joined.selected = part.last;
    if (distance(base.points[part.last].geo, base.points[part.last + 1].geo) < 1.)
        return joined;
    auto r = reroute(*maps, joined.track, {double(part.last), double(part.last + 1), {}}, options, cancel);
    for (int &id : joined.oldToNew)
        if (id > part.last)
            id += r.shift;
    joined.track = std::move(r.updated);
    return joined;
}

TrackChange drawSection(Maps maps, const Track *base, int index, TraceCommand::Type type,
                        std::vector<Geo> positions, const SectionOptions &o, const Stop &cancel) {
    using C = TraceCommand;
    if (positions.empty())
        throw Error("Placez d’abord un point sur la carte.");
    C action(type, index);
    if (o.direct) {
        action.positions = std::move(positions);
        action.names = o.names;
        Track blank;
        return editTrack(base ? *base : blank, action, cancel);
    }
    if (!maps || !maps->routable())
        throw Error("Ouvrez une carte régionale pour le routage.");
    if (type == C::NewPart) {
        auto t = route(*maps, positions, o.profile, cancel);
        nameStops(t, o.names, 0);
        if (!base)
            return {std::move(t), {}, 0};
        action.type = C::Append;
        action.other = std::make_shared<const Track>(std::move(t));
        return editTrack(*base, action, cancel);
    }
    if (!base)
        throw Error("Sélectionnez un point de la trace.");
    auto part = partAt(*base, index);
    bool before = type == C::InsertBefore;
    if (before ? index == part.first : index == part.last) {
        auto fixed = base->points[index];
        if (before)
            positions.push_back(fixed.geo);
        else
            positions.insert(positions.begin(), fixed.geo);
        auto path = route(*maps, positions, o.profile, cancel);
        if ((before ? path.offsets.back() : path.offsets.front()) > maxJoinGap)
            throw Error("Raccord trop éloigné du réseau. Choisissez un autre profil ou la ligne droite.");
        fixed.newPart = false;
        (before ? path.points.back() : path.points.front()) = fixed;
        path.summarize(true);
        nameStops(path, o.names, before ? 0 : 1);
        action.type = before ? C::InsertPartBefore : C::InsertPartAfter;
        action.other = std::make_shared<const Track>(std::move(path));
        return editTrack(*base, action, cancel);
    }
    int start = index - (before ? 1 : 0);
    auto range = checkedPortion(*base, {double(start), double(start + 1), std::move(positions)});
    auto path = calculateDetour(*maps, *base, range, o.profile, cancel);
    nameStops(path, o.names, 1);
    auto replacement = spliceDetour(*base, range, std::move(path), cancel);
    TrackChange result;
    result.oldToNew.resize(base->points.size());
    for (int i = 0; i < int(base->points.size()); ++i)
        result.oldToNew[i] = i <= start ? i : i + replacement.shift;
    result.track = std::move(replacement.updated);
    result.selected = start + 1;
    return result;
}
} // namespace offroad
