// SPDX-License-Identifier: GPL-3.0-or-later
#include "adaptation.h"
#include "circuit.h"
#include <numeric>
#include <set>
#include <unordered_map>

namespace offroad {
namespace {
void check(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Adaptation annulée.");
}

// Index spatial de la trace de référence. Les pénalités sont uniquement
// ajoutées aux arcs du graphe routable. Elles ne changent pas la durée
// annoncée ni les règles d’accès. Une cellule fine mémorise chaque coût.
class Corridor {
    double unit;
    double width;
    int coarse, fine;
    std::unordered_map<quint64, std::vector<XY>> cells;
    std::unordered_map<quint64, float> distances;
    static quint64 key(int x, int y) { return (quint64(quint32(x)) << 32) | quint32(y); }

  public:
    Corridor(const Track &track, TracePart part, const Stop &cancel, double scale = 0.) : width(scale) {
        unit = metresPerUnit(project(track.points[part.first].geo).y);
        const double pitch = width > 0 ? width / 10. : 6.;
        coarse = std::max(1, qRound((width > 0 ? 4. * width : 180.) / unit));
        fine = std::max(1, qRound(pitch / unit));
        auto add = [&](XY p) {
            auto &points = cells[key(p.x / coarse, p.y / coarse)];
            if (points.empty() || distance(points.back(), p) >= (width > 0 ? pitch : 4.))
                points.push_back(p);
        };
        auto prev = project(track.points[part.first].geo);
        add(prev);
        for (int i = part.first + 1; i <= part.last; ++i) {
            if (i % 512 == 0)
                check(cancel);
            auto pt = project(track.points[i].geo);
            int steps = std::max(1, int(std::ceil(distance(prev, pt) / std::max(15., pitch))));
            for (int j = 1; j < steps; ++j) {
                if (j % 512 == 0)
                    check(cancel);
                add(interpolate(prev, pt, double(j) / steps));
            }
            add(pt);
            prev = pt;
        }
    }
    double weight(XY p) {
        const auto id = key(p.x / fine, p.y / fine);
        if (auto it = distances.find(id); it != distances.end())
            return it->second;
        int x = p.x / coarse, y = p.y / coarse;
        double squared = double(coarse) * coarse;
        for (int i = x - 1; i <= x + 1; ++i)
            for (int j = y - 1; j <= y + 1; ++j) {
                auto cell = cells.find(key(i, j));
                if (cell == cells.end())
                    continue;
                for (auto q : cell->second) {
                    double dx = p.x - q.x, dy = p.y - q.y;
                    squared = std::min(squared, dx * dx + dy * dy);
                }
            }
        // Tolérer l’erreur ordinaire d’un relevé GPS sur le chemin.
        float cost = width > 0 ? float(squared * unit * unit / (width * width))
                               : float(std::clamp((std::sqrt(squared) * unit - 12.) / 168., 0., 1.));
        if (distances.size() < 600000)
            distances.emplace(id, cost);
        return cost;
    }
};

// Représenter chaque tronçon à pas de distance régulier. L’appariement
// dynamique est monotone (DTW symétrique). Une montée et son retour ne
// peuvent ainsi pas être comparés dans le désordre à un même chemin.
std::vector<QPointF> samples(const Track &track, TracePart part, int count, XY origin, double unit) {
    std::vector<QPointF> result;
    result.reserve(count);
    int i = part.first;
    for (int k = 0; k < count; ++k) {
        auto at = track.points[part.first].metres + part.length(track) * k / (count - 1.);
        while (i < part.last && track.points[i + 1].metres < at)
            ++i;
        auto a = project(track.points[i].geo).point();
        if (i < part.last && at > track.points[i].metres) {
            const auto &next = track.points[i + 1];
            double d = next.metres - track.points[i].metres;
            if (d > 0)
                a += (project(next.geo).point() - a) * std::min(1., (at - track.points[i].metres) / d);
        }
        result.push_back((a - origin.point()) * unit);
    }
    return result;
}
double orderedGap(const Track &t, TracePart part, const Track &other, const Stop &stop) {
    const int count = std::clamp(int(part.length(t) / 35.), 32, 360);
    auto origin = project(t.points[part.first].geo);
    double unit = metresPerUnit(origin.y);
    auto a = samples(t, part, count, origin, unit);
    auto b = samples(other, {0, int(other.points.size()) - 1}, count, origin, unit);
    const auto inf = std::numeric_limits<double>::infinity();
    std::vector<double> prev(count + 1, inf), curr(count + 1, inf);
    prev[0] = 0;
    for (const auto &p : a) {
        check(stop);
        // Après l'échange des lignes, la colonne zéro ne doit pas
        // réintroduire un départ gratuit au milieu de l'un des parcours.
        curr[0] = inf;
        for (int j = 1; j <= count; ++j) {
            const auto v = p - b[j - 1];
            double d = std::hypot(v.x(), v.y());
            curr[j] = std::min({prev[j - 1] + 2 * d, prev[j] + d, curr[j - 1] + d});
        }
        std::swap(prev, curr);
    }
    return prev.back() / (2. * count);
}

struct Strategy {
    double penalty;
    double spacing;
    int loopPoints = 3;
    double phase = 0.;
};
// Échantillonner un éventail de préférences, sans jamais imposer une
// longueur maximale qui empêcherait le contournement d’une voie exclue.
constexpr Strategy strategies[] = {{0, 0, 1}, {3, 0, 2}, {0, 0},     {2, 0},    {9, 0},
                                   {30, 0},   {3, 3800}, {10, 1800}, {25, 900}, {50, 450}};

// Des appuis placés seulement aux extrémités des détours d'un GPX
// tombent fréquemment dans des impasses. Alterner les extrema et des
// appuis régulièrement répartis, décalés d'un tiers de pas. Le départ et
// les passages explicites, eux, sont communs à toutes les propositions.
constexpr Strategy circuitStrategies[] = {
    {0., 0, 0},          {1.5, 0, 1},         {2., 0, 2},          {2., 0, 3},
    {2., 0, 2, 1.},      {6., 0, 2, 2. / 3.}, {2., 0, 3, 1.},      {6., 0, 3, 4. / 3.},
    {2., 0, 4, 2. / 3.}, {6., 0, 4, 4. / 3.}, {2., 0, 5, 1.},      {8., 0, 5, 2. / 3.},
    {2., 0, 5, 4. / 3.}, {6., 0, 7, 1.},      {2., 0, 7, 2. / 3.}, {8., 0, 7, 4. / 3.}};

struct Reference {
    TracePart part;
    std::vector<int> stops;
    std::vector<int> important;
    int denseStops = 0;
    std::shared_ptr<Corridor> corridor, surrounding;
    bool closed = false, returns = false;
    double extent = 0;
    Reference(const Track &t, TracePart p, const Stop &cancel) : part(p) {
        if (p.count() < 2 || p.length(t) < 1.)
            return;
        corridor = std::make_shared<Corridor>(t, p, cancel);
        const auto start = t.points[p.first].geo;
        double chord = distance(start, t.points[p.last].geo);
        for (int i = p.first; i <= p.last; ++i)
            extent = std::max(extent, distance(start, t.points[i].geo));
        // Deux enregistrements pris au même parking ont rarement les
        // mêmes coordonnées. La forme reste indispensable pour une quasi-boucle.
        closed = chord < 1. || chord <= std::min(50., extent * .05);
        returns = closed || chord < .55 * extent;
        // La pénalité fine sature à 180 m. Garder une préférence pour le
        // bon côté de la boucle, même quand les pistes proches sont exclues.
        if (closed)
            surrounding = std::make_shared<Corridor>(t, p, cancel, std::clamp(.055 * extent, 180., 850.));
        for (auto id : routePassages(t))
            if (id > p.first && id < p.last && t.points[id].metres - t.points[p.first].metres > 1. &&
                t.points[p.last].metres - t.points[id].metres > 1.)
                stops.push_back(id);
        // Une route GPX peut contenir des milliers de simples relevés rtept.
        // Dans ce cas les traiter comme le dessin de référence.
        if (stops.size() > 120) {
            denseStops = int(stops.size());
            std::erase_if(stops, [&](int i) { return t.points[i].passage <= 0; });
            denseStops -= int(stops.size());
            if (stops.size() > 120)
                throw Error("Plus de 120 passages imposés sur un tronçon. Scindez-le avant le recalcul.");
        }
        // Découpage progressif au point qui s'écarte le plus de la corde
        // au même avancement. Une boucle fermée a donc aussi des appuis.
        struct Span {
            int a, b, split;
            double deviation;
        };
        std::vector<Span> spans;
        auto add = [&](int a, int b) {
            if (b <= a + 1)
                return;
            double size = t.points[b].metres - t.points[a].metres;
            if (size < 2.)
                return;
            auto origin = project(t.points[a].geo), end = project(t.points[b].geo);
            double best = 0;
            int split = -1;
            for (int i = a + 1; i < b; ++i) {
                if (i % 1024 == 0)
                    check(cancel);
                double x = (t.points[i].metres - t.points[a].metres) / size;
                if (x <= 0.01 || x >= .99)
                    continue;
                double d = distance(project(t.points[i].geo), interpolate(origin, end, x));
                // Éviter les sommets parasites trop près d’une extrémité.
                d += std::min(x, 1. - x) * .04 * size;
                if (d > best) {
                    best = d;
                    split = i;
                }
            }
            if (split >= 0)
                spans.push_back({a, b, split, best});
        };
        add(p.first, p.last);
        auto limit = std::clamp(int(p.length(t) / 400.), 4, 96);
        while (!spans.empty() && int(important.size()) < limit) {
            auto best = std::max_element(spans.begin(), spans.end(),
                                         [](auto &a, auto &b) { return a.deviation < b.deviation; });
            auto [a, b, i, deviation] = *best;
            if (!important.empty() && deviation < 25.)
                break;
            important.push_back(i);
            spans.erase(best);
            add(a, i);
            add(i, b);
        }
    }
    std::vector<int> indices(const Track &t, Strategy strategy) const {
        std::vector<int> ids{part.first, part.last};
        ids.insert(ids.end(), stops.begin(), stops.end());
        int n = strategy.spacing > 0 ? int(std::ceil(part.length(t) / strategy.spacing)) : 0;
        if (returns)
            n = std::max(n, strategy.loopPoints);
        if (closed && stops.empty())
            n = std::max(1, n);
        n = std::min(n, std::min(int(important.size()), 126 - int(stops.size())));
        for (int i = 0; i < n; ++i) {
            int k = important[i];
            if (strategy.phase > 0.) {
                double at = t.points[part.first].metres + part.length(t) * (i + strategy.phase) / (n + 1.);
                auto it = std::lower_bound(t.points.begin() + part.first, t.points.begin() + part.last, at,
                                           [](const Point &pt, double d) { return pt.metres < d; });
                k = int(it - t.points.begin());
            }
            if (std::none_of(ids.begin(), ids.end(), [&](int j) {
                    return std::abs(t.points[k].metres - t.points[j].metres) <
                           std::min(40., part.length(t) * .05);
                }))
                ids.push_back(k);
        }
        std::sort(ids.begin(), ids.end());
        return ids;
    }
};
struct PartResult {
    Track track;
    std::vector<std::pair<int, int>> points;
    double gap = 0, offset = 0, startOffset = 0, endOffset = 0;
    bool alternateJoins = false;
    int skipped = 0;
};
PartResult fitPart(RoutingSession &session, const Track &t, const Reference &ref, const Options &options,
                   Strategy strategy, const Stop &stop, std::optional<std::pair<Geo, Geo>> joins = {},
                   int guide = -1) {
    auto part = ref.part;
    if (!ref.corridor) {
        // Les points isolés forment des tronçons sans arête, sans raccord
        // au suivant. Garder leur position et leurs mesures.
        PartResult alone;
        alone.track.name = t.name;
        alone.track.mode = options.mode;
        alone.track.activity = activityFor(options.mode);
        for (int i = part.first; i <= part.last; ++i) {
            auto p = t.points[i];
            p.newPart = false;
            alone.points.emplace_back(i, int(alone.track.points.size()));
            alone.track.points.push_back(p);
            if (t.annotations.contains(i))
                alone.track.annotations[i - part.first] = t.annotations.value(i);
        }
        alone.track.stops = {0};
        alone.track.summarize(false);
        return alone;
    }
    auto ids = ref.indices(t, strategy);
    if (guide >= 0 && ref.stops.empty())
        ids = {part.first, guide, part.last};
    RouteBias bias;
    if (strategy.penalty > 0)
        bias = [guide = ref.corridor, wider = ref.surrounding, strength = strategy.penalty](XY p) {
            double cost = guide->weight(p);
            if (wider)
                cost = .18 * cost + wider->weight(p);
            return 1. + strength * cost;
        };
    auto optional = [&](size_t k) {
        return k > 0 && k + 1 < ids.size() && !std::binary_search(ref.stops.begin(), ref.stops.end(), ids[k]);
    };
    for (;;) {
        check(stop);
        if (ref.returns && ids.size() < 3)
            throw Error("Aucun point de passage utilisable pour conserver cette boucle.");
        std::vector<Geo> positions;
        for (int i : ids)
            positions.push_back(t.points[i].geo);
        if (joins) {
            positions.front() = joins->first;
            positions.back() = joins->second;
        }
        if (ref.closed)
            positions.back() = positions.front();
        Track result;
        try {
            result = session.calculate(positions, stop, bias);
        } catch (const RouteFailure &e) {
            // Enlever l’appui de forme inaccessible, éventuellement son
            // prédécesseur. Les étapes explicites et extrémités restent fixes.
            if (optional(e.index))
                ids.erase(ids.begin() + e.index);
            else if (e.incoming && e.index > 0 && optional(e.index - 1))
                ids.erase(ids.begin() + e.index - 1);
            else
                throw;
            continue;
        }
        // Sur une boucle, préserver l’appui projeté le plus éloigné du
        // départ. Un appui proche du parking ne doit pas le remplacer
        // simplement parce que la piste au fond de la boucle est exclue.
        size_t far = 0;
        if (ref.returns) {
            double best = 0;
            for (size_t j = 1; j + 1 < ids.size(); ++j) {
                auto d = distance(result.points.front().geo, result.points[result.stops[j]].geo);
                if (d > best) {
                    best = d;
                    far = j;
                }
            }
        }
        bool again = false;
        for (size_t j = ids.size() - 1; j > 0; --j) {
            if (!ref.closed && optional(j) && j != far && result.offsets[j] > 65.) {
                ids.erase(ids.begin() + j);
                again = true;
            }
        }
        if (again)
            continue;
        if (result.hasPrivateAccess() || result.partialRouting)
            throw Error("Le trajet exige un accès privé ou un raccord direct.");
        for (auto &s : result.sections)
            if (options.avoidedWays.contains(s.id) || options.paths.use(view(s.tags)) == TrailUse::Excluded)
                throw Error("La proposition emprunte une voie exclue.");
        if (ref.returns && std::none_of(result.points.begin(), result.points.end(), [&](const Point &p) {
                return distance(result.points.front().geo, p.geo) >= ref.extent * .5;
            }))
            throw Error("La liaison supprimerait l'essentiel de la boucle.");
        if (ref.closed && !isCircuit(result))
            throw Error("Impossible de refermer cette boucle sur les chemins autorisés.");
        PartResult out;
        out.skipped = ref.denseStops;
        out.startOffset = distance(t.points[part.first].geo, result.points.front().geo);
        out.endOffset = distance(t.points[part.last].geo, result.points.back().geo);
        out.alternateJoins = joins.has_value();
        if (std::max(out.startOffset, out.endOffset) > 1000.05)
            throw Error("Le raccord dépasserait un kilomètre.");
        result.offsets.front() = out.startOffset;
        result.offsets.back() = out.endOffset;
        for (size_t j = 0; j < ids.size(); ++j) {
            const auto idx = result.stops.at(j);
            out.points.emplace_back(ids[j], idx);
            // Les appuis utilisés pour reproduire le dessin ne sont pas
            // des étapes imposées par l'utilisateur au prochain recalcul.
            if (optional(j))
                result.points[idx].passage = -1;
            out.offset = std::max(out.offset, result.offsets.at(j));
            if (t.annotations.contains(ids[j]))
                result.annotations[idx] = t.annotations.value(ids[j]);
        }
        result.name = t.name;
        result.summarize(false);
        out.gap = orderedGap(t, part, result, stop);
        out.track = std::move(result);
        return out;
    }
}
// En dernier recours, un parking ou un chemin accessible peut former
// un îlot. Examiner des projections voisines, dans l'ordre de leur écart
// cumulé. Aucune liaison à vol d'oiseau, même au départ et à l'arrivée.
PartResult reconnect(RoutingSession &session, const Track &t, const Reference &ref, const Options &settings,
                     const Stop &stop) {
    const auto part = ref.part;
    if (!ref.corridor)
        return fitPart(session, t, ref, settings, {3, 0, 1}, stop);
    Geo first = t.points[part.first].geo, last = t.points[part.last].geo;
    auto starts = session.projections(first, stop),
         ends = ref.closed ? starts : session.projections(last, stop);
    if (starts.empty() || ends.empty())
        throw Error("Aucun raccord à moins d’un kilomètre du départ ou de l’arrivée.");
    std::vector<std::pair<Geo, Geo>> pairs;
    for (auto a : starts)
        for (auto b : ends) {
            if (ref.closed && a != b)
                continue;
            if (!ref.returns && distance(a, b) < 1.)
                continue;
            pairs.emplace_back(a, b);
        }
    auto cost = [&](const auto &p) { return distance(first, p.first) + distance(last, p.second); };
    std::stable_sort(pairs.begin(), pairs.end(),
                     [&](const auto &a, const auto &b) { return cost(a) < cost(b); });
    if (pairs.size() > 12)
        pairs.resize(12);
    int guide = -1;
    if (ref.returns && ref.stops.empty()) {
        // Choisir le point du réseau qui conserve au mieux l'amplitude
        // de la boucle, même si le fond d'une vallée est inaccessible.
        double best = 0;
        for (int i = part.first + 1; i < part.last; i += std::max(1, part.count() / 40)) {
            check(stop);
            auto v = t.points[i].geo;
            if (distance(first, v) < ref.extent * .35)
                continue;
            auto choices = session.projections(v, stop);
            if (choices.empty())
                continue;
            double extent = distance(starts.front(), choices.front());
            if (extent < ref.extent * .5)
                continue;
            double score = extent - distance(v, choices.front());
            if (score > best) {
                best = score;
                guide = i;
            }
        }
        if (guide < 0)
            throw Error("Le réseau autorisé ne permet pas de conserver l’étendue de la boucle.");
    }
    QString lastError;
    for (auto pair : pairs) {
        check(stop);
        try {
            return fitPart(session, t, ref, settings, {8, 0, 1}, stop, pair, guide);
        } catch (const Error &e) {
            check(stop);
            lastError = QString::fromUtf8(e.what());
        }
    }
    throw Error(lastError.isEmpty() ? QString("Aucune paire de raccords distincts et accessibles.")
                                    : lastError);
}

using CandidatePart = std::shared_ptr<const PartResult>;
AdaptedTrack assemble(const Track &source, const std::vector<CandidatePart> &parts, const Stop &stop) {
    AdaptedTrack out;
    out.oldToNew.assign(source.points.size(), -1);
    Track result;
    for (const auto &ref : parts) {
        check(stop);
        const auto &item = *ref;
        const int base = int(result.points.size());
        for (auto [prior, index] : item.points)
            out.oldToNew.at(prior) = base + index;
        out.maxOffset = std::max(out.maxOffset, item.offset);
        out.startOffset = std::max(out.startOffset, item.startOffset);
        out.endOffset = std::max(out.endOffset, item.endOffset);
        out.alternateJoins |= item.alternateJoins;
        out.skippedStops += item.skipped;
        const double length =
            source.points[item.points.back().first].metres - source.points[item.points.front().first].metres;
        out.shapeError += item.gap * length;
        if (result.empty())
            result = item.track;
        else {
            TraceCommand join(TraceCommand::Append);
            join.other = std::make_shared<const Track>(item.track);
            result = editTrack(result, join, stop).track;
        }
    }
    out.shapeError /= source.length();
    auto adapted = retainTrackDetails(source, std::move(result));
    if (traceParts(adapted).size() != parts.size())
        throw Error("Une coupure de la trace n’a pas été conservée.");
    out.track = std::make_shared<const Track>(std::move(adapted));
    return out;
}
} // namespace

Adaptation adaptTrack(Maps maps, const Track &source, const Options &options, const Stop &cancel,
                      const std::function<void(int, int)> &progress) {
    if (source.length() < 1.)
        throw Error("La trace doit comporter une portion à parcourir.");
    if (!maps || !maps->routable())
        throw Error("Chargez la carte du parcours avant de l’adapter.");
    Adaptation result;
    result.originalLength = source.length();
    std::vector<Reference> refs;
    for (auto bounds : traceParts(source))
        refs.emplace_back(source, bounds, cancel);
    // Chaque tronçon est autonome. L'échec d'une stratégie sur une
    // coupure ne doit pas faire perdre les variantes valides ailleurs.
    result.circuits = int(std::count_if(refs.begin(), refs.end(), [](auto &ref) { return ref.closed; }));
    const size_t total = result.circuits ? std::size(circuitStrategies) : std::size(strategies);
    std::vector<std::vector<CandidatePart>> available(refs.size(), std::vector<CandidatePart>(total));
    const int steps = (int(total) + 1) * int(refs.size()) + int(total);
    int step = 0;
    auto advance = [&] {
        if (progress)
            progress(++step, steps);
    };
    for (size_t i = 0; i < refs.size(); ++i) {
        auto &ref = refs[i];
        auto &choices = available[i];
        RoutingSession session(maps, options);
        if (ref.closed) {
            Bounds area;
            for (int j = ref.part.first; j <= ref.part.last; ++j)
                area.include(project(source.points[j].geo));
            try {
                session.prepareLoop(area, source.points[ref.part.first].geo, ref.extent, cancel);
            } catch (const Error &e) {
                check(cancel);
                throw Error(QString("Boucle du tronçon %1 · %2 Trace conservée.")
                                .arg(i + 1)
                                .arg(QString::fromUtf8(e.what())));
            }
        }
        CandidatePart best;
        for (size_t k = 0; k < choices.size(); ++k) {
            check(cancel);
            if (!ref.closed && k >= std::size(strategies)) {
                advance();
                continue;
            }
            const auto &strategy = ref.closed ? circuitStrategies[k] : strategies[k];
            if (ref.corridor && (ref.returns || strategy.loopPoints >= 3)) {
                try {
                    auto v = std::make_shared<const PartResult>(
                        fitPart(session, source, ref, options, strategy, cancel));
                    // Une même géométrie revient souvent avec plusieurs poids.
                    auto it = std::find_if(choices.begin(), choices.begin() + k, [&](auto &old) {
                        return old && old->track.length() == v->track.length() && old->gap == v->gap &&
                               old->points == v->points;
                    });
                    choices[k] = it == choices.begin() + k ? v : *it;
                    if (!best || choices[k]->gap < best->gap)
                        best = choices[k];
                } catch (const Error &) {
                    check(cancel);
                }
            }
            advance();
        }
        if (!best) {
            try {
                best = std::make_shared<const PartResult>(reconnect(session, source, ref, options, cancel));
            } catch (const Error &e) {
                check(cancel);
                throw Error(QString("Aucun parcours complet en %1 avec ces chemins autorisés. Tronçon %2 · "
                                    "%3 Trace conservée.")
                                .arg(modeLabel(options.mode))
                                .arg(i + 1)
                                .arg(QString::fromUtf8(e.what())));
            }
        }
        for (auto &candidate : choices)
            if (!candidate)
                candidate = best;
        advance();
    }
    const auto lengthDelta = [&](const AdaptedTrack &c) {
        return std::abs(c.track->length() - source.length());
    };
    auto dominates = [&](const AdaptedTrack &a, const AdaptedTrack &b) {
        return lengthDelta(a) <= lengthDelta(b) && a.shapeError <= b.shapeError;
    };
    QString issue;
    for (size_t k = 0; k < total; ++k) {
        check(cancel);
        std::vector<CandidatePart> parts;
        for (const auto &row : available)
            parts.push_back(row[k]);
        bool duplicate = false;
        for (size_t prev = 0; prev < k && !duplicate; ++prev)
            duplicate = std::all_of(available.begin(), available.end(),
                                    [&](const auto &row) { return row[prev] == row[k]; });
        if (!duplicate) {
            try {
                auto candidate = assemble(source, parts, cancel);
                auto discard = [&](const auto &old) {
                    return dominates(old, candidate) ||
                           (std::abs(old.track->length() - candidate.track->length()) < .5 &&
                            std::abs(old.shapeError - candidate.shapeError) < .1);
                };
                if (std::none_of(result.choices.begin(), result.choices.end(), discard)) {
                    std::erase_if(result.choices, [&](auto &old) { return dominates(candidate, old); });
                    result.choices.push_back(std::move(candidate));
                }
            } catch (const Error &e) {
                check(cancel);
                issue = QString::fromUtf8(e.what());
            }
        }
        advance();
    }
    check(cancel);
    if (result.choices.empty())
        throw Error("Assemblage impossible. " + issue + " Trace conservée.");
    std::sort(result.choices.begin(), result.choices.end(), [&](const auto &a, const auto &b) {
        return std::abs(a.track->length() - source.length()) < std::abs(b.track->length() - source.length());
    });
    return result;
}

size_t Adaptation::best(double fidelity) const {
    if (choices.empty())
        throw Error("Aucun parcours à comparer.");
    if (choices.size() == 1)
        return 0;
    auto length = [&](const AdaptedTrack &a) { return std::abs(a.track->length() - originalLength); };
    const auto &closest = choices.front(), &similar = choices.back();
    // Les extrêmes de la frontière de Pareto définissent les deux échelles.
    // 0,5 et 2 choisissent respectivement la longueur et la forme les plus
    // proches. 1 donne le même poids aux deux écarts normalisés.
    double weight = std::clamp(.5 + .5 * std::log2(std::clamp(fidelity, .5, 2.)), 0., 1.);
    double cost = std::numeric_limits<double>::infinity();
    size_t index = 0;
    // Un gain de quelques mètres sur une longue trace ne justifie pas
    // à lui seul un détour de plusieurs kilomètres au réglage équilibré.
    const double lengthScale = std::max(originalLength * .10, length(similar) - length(closest));
    const double shapeScale =
        std::max(std::clamp(originalLength * .005, 25., 120.), closest.shapeError - similar.shapeError);
    for (size_t i = 0; i < choices.size(); ++i) {
        auto &v = choices[i];
        double d = (length(v) - length(closest)) / lengthScale;
        double s = (v.shapeError - similar.shapeError) / shapeScale;
        double value = (1. - weight) * d * d + weight * s * s;
        if (value < cost) {
            cost = value;
            index = i;
        }
    }
    return index;
}
} // namespace offroad
