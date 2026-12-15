// SPDX-License-Identifier: GPL-3.0-or-later
#include "circuit.h"
#include "elevation.h"
#include <deque>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace offroad {
namespace {
struct Snap {
    double gap = 1001;
    XY p;
    quint64 way = 0;
    int before = -1;
    double fraction = 0;
};
struct Way {
    Road data;
    Travel travel;
    int start;
};
struct Vertex {
    const Way *way;
    int next;            // Autre voie incidente à la même coordonnée OBF.
    float delay, length; // Obstacle au point et longueur depuis le point précédent.
};
struct Label {
    double cost = std::numeric_limits<double>::infinity();
    int previous = -1;
};
struct ViaLabel {
    int edge;
    const Way *viaFrom;
    Label label;
};
struct QueueItem {
    double estimate, cost;
    int state;
    bool operator<(const QueueItem &other) const { return estimate > other.estimate; }
};
struct Piece {
    const Way *way;
    int from, to;
    int exit = 0;
};
using Path = std::vector<Piece>;
using Reservations = std::unordered_map<CircuitEdge, size_t, CircuitEdge::Hash>;
using Penalties = std::unordered_map<CircuitEdge, int, CircuitEdge::Hash>;
struct CircuitLeg {
    const Reservations &used;
    const Penalties &prices;
    const Path &before;
    const Path &after;
    bool diagnose = false;
    const Counterflow *other = nullptr;
};

struct Nearby;
class Network {
    const Atlas &maps;
    Stop cancel;
    Nearby *cache = nullptr;
    std::optional<DragRouting> drag;
    std::optional<quint64> pointed;
    std::unordered_set<unsigned> visited;
    const Profile profile;
    const bool shortest;
    RouteBias bias;
    std::deque<Way> ways;
    std::unordered_set<quint64> known;
    std::unordered_set<const Block *> loaded;
    std::unordered_map<unsigned, std::vector<const Block *>> grid;
    std::unordered_map<quint64, int> heads;
    std::vector<Vertex> vertices;
    std::vector<Snap> snaps;
    static constexpr int shift = 17;
    static unsigned tile(int x, int y) { return (unsigned(x) << 16) | unsigned(y); }

    void check() const {
        if (cancel && cancel())
            throw Error("Calcul annulé.");
    }
    void add(Road &&r, const Travel *evaluated = nullptr);
    void loadBlock(const Block &b);
    void load(XY p);
    XY coord(int i) const {
        const auto *way = vertices[i].way;
        return way->data.line[i - way->start];
    }
    bool canTurn(const Way *from, const Way *viaFrom, const Way *to, int head) const;
    double penalty(int state, int out, int step) const;
    bool isolatedEnd(XY start, XY end, const CircuitLeg *leg);
    Path solve(XY start, XY end, const CircuitLeg *leg = nullptr);
    std::vector<Path> connectLoop();
    std::optional<size_t> forbiddenTurn(const std::vector<Path> &paths) const;
    std::vector<Path> circuitPaths(const std::vector<Geo> &points);
    void roundabouts(Path &path) const;
    std::optional<Snap> projectStop(Geo at, double before, double after, bool pick = false,
                                    std::vector<Geo> *alternatives = nullptr) const;
    std::vector<Snap> locate(const std::vector<Geo> &stops);

  public:
    Network(const Atlas &atlas, const Options &options, const Stop &stop);
    const Profile &vehicle() const { return profile; }
    void restart(Nearby &nearby, const Stop &stop, const std::optional<DragRouting> &gesture,
                 RouteBias guide) {
        bias = std::move(guide);
        cancel = stop;
        drag = gesture;
        pointed.reset();
        cache = &nearby;
        ways.clear();
        known.clear();
        loaded.clear();
        visited.clear();
        heads.clear();
        vertices.clear();
        snaps.clear();
    }
    double joinGap(Geo candidate, Geo neighbour, bool first, const Stop &stop) {
        cancel = stop;
        double d = distance(candidate, neighbour);
        auto snap = projectStop(candidate, first ? 0 : d, first ? d : 0);
        if (!snap || distance(unproject(snap->p), neighbour) < 1.)
            return std::numeric_limits<double>::infinity();
        return distance(candidate, unproject(snap->p));
    }
    std::vector<Geo> projections(Geo at) const {
        std::vector<Geo> result;
        projectStop(at, 0, 0, false, &result);
        return result;
    }
    std::vector<Path> connect(const std::vector<Geo> &points, Track &result);
};

Network::Network(const Atlas &atlas, const Options &options, const Stop &stop)
    : maps(atlas), cancel(stop), profile(options), shortest(options.shortest) {
    // Index léger des feuilles OBF. Les routes ne sont décodées que pendant l'exploration.
    for (auto &file : maps.files)
        for (auto &block : file->roads) {
            auto b = block.box;
            int x0 = b.left >> shift, x1 = b.right >> shift, y0 = b.top >> shift, y1 = b.bottom >> shift;
            if ((x1 - x0 + 1) * (y1 - y0 + 1) > 1024) {
                // Les traversées maritimes peuvent couvrir plusieurs pays.
                grid[0xffffffff].push_back(&block);
            } else {
                for (int x = x0; x <= x1; ++x)
                    for (int y = y0; y <= y1; ++y)
                        grid[tile(x, y)].push_back(&block);
            }
        }
}

// Une impasse raccordée est valide, un îlot de parking isolé ne doit pas faire
// échouer tout le trajet. Tester séparément la sortie et l'entrée du point.
// Cette exploration ne crée aucune liaison et ne change jamais les droits d'accès.
struct Nearby {
    struct Choice {
        Snap snap;
        XY a, b;
        int direction;
        double rank;
    };
    std::vector<Choice> choices;
    std::unique_ptr<CircuitCore> circuit;
    using Neighbours = std::unordered_multimap<quint64, XY>;
    Neighbours out, in;
    void add(XY a, XY b) {
        out.emplace(a.key(), b);
        in.emplace(b.key(), a);
    }
    bool reaches(const Choice &c, bool backward, double radius) const {
        const auto &edges = backward ? in : out;
        std::vector<XY> queue;
        std::unordered_set<quint64> seen;
        int direction = backward ? -c.direction : c.direction;
        if (direction <= 0 || c.snap.p == c.a)
            queue.push_back(c.a);
        if (direction >= 0 || c.snap.p == c.b)
            queue.push_back(c.b);
        for (size_t i = 0; i < queue.size(); ++i) {
            XY p = queue[i];
            if (distance(p, c.snap.p) >= radius)
                return true;
            if (!seen.insert(p.key()).second)
                continue;
            auto [begin, end] = edges.equal_range(p.key());
            for (; begin != end; ++begin)
                queue.push_back(begin->second);
        }
        return false;
    }
    // Pendant un glissement, les points de raccord sont fixes et le passage
    // se déplace souvent dans les mêmes feuilles OBF. Seule la projection et
    // la recherche d'itinéraire doivent être refaites à chaque déplacement.
    struct IndexedWay {
        Road road;
        Travel travel;
        Bounds bounds;
        std::vector<int> blocked;
        bool onlyPointed;
        bool barrier(int index) const {
            return std::find(blocked.begin(), blocked.end(), index) != blocked.end();
        }
    };
    using Bucket = std::vector<IndexedWay>;
    std::unordered_map<const Block *, Bucket> blocks;
    std::unordered_set<quint64> indexed;
    void read(const Block &b, const Profile &profile, RoutingUse use,
              std::vector<std::pair<XY, XY>> *arcs = nullptr, const Bounds &area = {}) {
        if (blocks.contains(&b))
            return;
        Bucket bucket;
        Obf::ways(b, [&](Road &&road) {
            if (profile.avoids(road.id) || !indexed.insert(road.id).second)
                return;
            auto travel = profile.travel(road.tags, use);
            bool onlyPointed = !travel.allowed();
            if (onlyPointed && use == RoutingUse::Drag)
                travel = profile.travel(road.tags, RoutingUse::Pointed);
            // Garder les voies décochées dans le cache du geste pour
            // expliquer le refus. Elles ne doivent jamais alimenter le graphe.
            if (!travel.allowed() && (use != RoutingUse::Drag || !profile.excludesTrail(road.tags)))
                return;
            auto &w = bucket.emplace_back(IndexedWay{std::move(road), travel, {}, {}, onlyPointed});
            for (auto &node : w.road.nodes)
                if (profile.obstacle(node.tags, use) < 0)
                    w.blocked.push_back(node.index);
            const auto &line = w.road.line;
            w.bounds.include(line.front());
            for (int i = 1; i < int(line.size()); ++i) {
                auto a = line[i - 1], dest = line[i];
                w.bounds.include(dest);
                if (onlyPointed || a == dest || w.barrier(i - 1) || w.barrier(i))
                    continue;
                if (arcs) {
                    if (area.contains(a) && area.contains(dest)) {
                        if (travel.direction >= 0)
                            arcs->emplace_back(a, dest);
                        if (travel.direction <= 0)
                            arcs->emplace_back(dest, a);
                    }
                } else if (!circuit) {
                    if (travel.direction >= 0)
                        add(a, dest);
                    if (travel.direction <= 0)
                        add(dest, a);
                }
            }
        });
        blocks.emplace(&b, std::move(bucket));
    }

    std::optional<Snap> projectNear(XY p, const std::vector<const Bucket *> &area, double before,
                                    double after, double radius, std::optional<quint64> pointed,
                                    bool pick = false) {
        choices.clear();
        double excludedDistance = std::numeric_limits<double>::infinity();
        Bounds region = Bounds::around(p, radius * 1.01);
        for (auto *bucket : area)
            for (auto &w : *bucket) {
                if (w.onlyPointed && !pick && w.road.id != pointed)
                    continue;
                if (!w.bounds.intersects(region) || w.road.tags.has("osmand_via_copy", "yes"))
                    continue;
                const auto &line = w.road.line;
                Snap best;
                for (int i = 1; i < int(line.size()); ++i) {
                    XY a = line[i - 1], b = line[i];
                    if (a == b || (circuit && (!circuit->contains(a) || !circuit->contains(b))))
                        continue;
                    double f = fraction(p, a, b);
                    XY q = interpolate(a, b, f);
                    double gap = distance(q, p);
                    if (gap >= best.gap || gap > radius || (q == a && w.barrier(i - 1)) ||
                        (q == b && w.barrier(i)))
                        continue;
                    best = {gap, q, w.road.id, i - 1, f};
                }
                if (best.before < 0)
                    continue;
                if (!w.travel.allowed()) {
                    if (pick)
                        excludedDistance = std::min(excludedDistance, best.gap);
                    continue;
                }
                double rank =
                    pick ? best.gap : std::hypot(best.gap, 5.) * (w.road.tags.has("tunnel", "yes") ? 2 : 1);
                choices.push_back({best, line[best.before], line[best.before + 1], w.travel.direction, rank});
            }
        std::sort(choices.begin(), choices.end(), [](auto &a, auto &b) { return a.rank < b.rank; });
        // Une voie admise au même carrefour reste utilisable. Ne pas
        // rabattre le pointeur sur un chemin parallèle à l'insu de l'utilisateur.
        if (pick && std::isfinite(excludedDistance) &&
            (choices.empty() || excludedDistance + .5 < choices.front().snap.gap))
            throw Error("Chemin décoché pour ce profil · Vérifiez Chemins autorisés.");
        if (pick && !choices.empty())
            return choices.front().snap;
        for (auto &c : choices) {
            if (radius < 1000 && c.rank > radius)
                break;
            if (circuit || ((!before || reaches(c, true, std::min(550., before * .35))) &&
                            (!after || reaches(c, false, std::min(550., after * .35)))))
                return c.snap;
        }
        if (radius == 1000 && !choices.empty())
            return choices.front().snap;
        return {};
    }
};

std::optional<Snap> Network::projectStop(Geo at, double before, double after, bool pick,
                                         std::vector<Geo> *alternatives) const {
    check();
    XY p = project(at);
    auto box = Bounds::around(p, 1700);
    Nearby temporary;
    auto &nearby = cache ? *cache : temporary;
    // La distance de projection est au plus de 1 km et le contrôle de
    // raccordement parcourt 550 m au maximum depuis le point projeté.
    std::vector<const Nearby::Bucket *> area;
    for (auto &file : maps.files) {
        if (!file->coverage.intersects(box))
            continue;
        for (auto &b : file->roads) {
            if (!b.box.intersects(box))
                continue;
            check();
            nearby.read(b, profile, drag ? RoutingUse::Drag : RoutingUse::Normal);
            area.push_back(&nearby.blocks.at(&b));
        }
    }
    if (alternatives) {
        nearby.projectNear(p, area, 0, 0, 1000., {});
        // Sur un chemin isolé, plusieurs arcs adjacents donnent souvent
        // le même point. Présenter des raccords géographiquement distincts.
        for (auto &choice : nearby.choices) {
            auto q = unproject(choice.snap.p);
            if (std::none_of(alternatives->begin(), alternatives->end(),
                             [&](Geo old) { return distance(old, q) < 12.; }))
                alternatives->push_back(q);
            if (alternatives->size() >= 8)
                break;
        }
        return {};
    }
    if (pick)
        if (auto hit = nearby.projectNear(p, area, before, after, drag->pickRadius, {}, true))
            return hit;
    auto best = nearby.projectNear(p, area, before, after, 80., pointed);
    if (!best)
        best = nearby.projectNear(p, area, before, after, 1000., pointed);
    return best;
}

std::vector<Snap> Network::locate(const std::vector<Geo> &stops) {
    auto snap = [&](size_t i, bool pick) -> std::optional<Snap> {
        double before = i ? distance(stops[i], stops[i - 1]) : 0.;
        double after = i + 1 < stops.size() ? distance(stops[i], stops[i + 1]) : 0.;
        return projectStop(stops[i], before, after, pick);
    };
    // La voie choisie doit être connue avant les raccords. Si le curseur
    // s'en éloigne, la permission liée à cette voie disparaît au prochain calcul.
    std::optional<Snap> cursor;
    if (drag) {
        if (!drag->via || drag->via >= stops.size() - 1)
            throw Error("Indice du passage mobile invalide.");
        cursor = snap(drag->via, true);
        if (!cursor)
            throw Error("Aucune voie du profil à moins de 1 km du pointeur.");
        if (cursor->gap > drag->tolerance)
            throw Error(QString("Pointeur à %1 m du réseau · limite %2 m.")
                            .arg(decimal(cursor->gap), decimal(drag->tolerance)));
        if (cursor->gap <= drag->pickRadius) {
            pointed = cursor->way;
        }
    }
    std::vector<Snap> result;
    for (size_t index = 0; index < stops.size(); ++index) {
        auto best = drag && index == drag->via ? cursor : snap(index, false);
        if (drag && (index == 0 || index + 1 == stops.size()) && !best) {
            result.emplace_back();
            continue;
        }
        if (!best && cache && cache->circuit)
            throw RouteFailure(index, false,
                               QString("Étape %1 · aucun raccord à la boucle à moins de 1 km. Rapprochez "
                                       "l’étape d’un carrefour.")
                                   .arg(index + 1));
        if (!best)
            throw RouteFailure(
                index, false,
                QString(
                    "Point %1 · aucune voie utilisable à moins de 1 km. Vérifiez le profil et les cartes.")
                    .arg(index + 1));
        result.push_back(*best);
    }
    if (drag) {
        auto gap = [&](size_t i) {
            return result[i].before < 0 ? std::numeric_limits<double>::infinity()
                                        : distance(stops[i], unproject(result[i].p));
        };
        auto first = gap(0), last = gap(stops.size() - 1);
        if (first > maxJoinGap || last > maxJoinGap)
            throw DistantJoin(first, last);
    }
    return result;
}

void Network::add(Road &&r, const Travel *evaluated) {
    if (profile.avoids(r.id) || !known.insert(r.id).second)
        return;
    auto use = drag ? RoutingUse::Drag : RoutingUse::Normal;
    auto travel = evaluated ? *evaluated : profile.travel(r.tags, use);
    if (!travel.allowed() && r.id == pointed)
        travel = profile.travel(r.tags, RoutingUse::Pointed);
    if (!travel.allowed())
        return;
    auto *core = cache ? cache->circuit.get() : nullptr;
    if (core && std::none_of(r.line.begin(), r.line.end(), [&](XY p) { return core->contains(p); }))
        return;
    // Un même point projeté pour l'arrivée d'un tronçon et le départ du suivant.
    // Les insertions en ordre inverse conservent les indices de la géométrie d'origine.
    std::vector<const Snap *> extra;
    for (auto &s : snaps)
        if (s.before >= 0 && s.way == r.id)
            extra.push_back(&s);
    std::sort(extra.begin(), extra.end(), [](auto a, auto b) {
        return a->before != b->before ? a->before > b->before : a->fraction > b->fraction;
    });
    for (auto *s : extra) {
        int i = s->before;
        if (i + 1 >= int(r.line.size()) || s->p == r.line[i] || s->p == r.line[i + 1])
            continue;
        r.line.insert(r.line.begin() + i + 1, s->p);
        for (auto &n : r.nodes)
            if (n.index > i)
                ++n.index;
    }
    int start = int(vertices.size());
    if (vertices.size() + r.line.size() > 6000000)
        throw Error("Recherche trop étendue. Ajoutez une étape intermédiaire ou réduisez la distance.");
    const auto &way = ways.emplace_back(Way{std::move(r), travel, start});
    auto &line = way.data.line;
    for (int i = 0; i < int(line.size()); ++i) {
        auto it = heads.try_emplace(line[i].key(), -1).first;
        float metres = i ? float(distance(line[i - 1], line[i])) : 0;
        vertices.push_back({&way, it->second, 0, metres});
        it->second = start + i;
    }
    for (auto &n : way.data.nodes)
        vertices[start + n.index].delay = profile.obstacle(n.tags, use);
    if (core)
        for (size_t i = 0; i < line.size(); ++i)
            if (!core->contains(line[i]) &&
                std::none_of(extra.begin(), extra.end(), [&](const Snap *s) { return s->p == line[i]; }))
                vertices[start + i].delay = -1;
}

void Network::loadBlock(const Block &b) {
    if (!loaded.insert(&b).second)
        return;
    check();
    if (cache) {
        auto bucket = cache->blocks.find(&b);
        if (bucket != cache->blocks.end()) {
            // Les sommets projetés de la requête ne doivent jamais se
            // retrouver dans la géométrie mémorisée.
            for (auto &w : bucket->second)
                if (w.travel.allowed() && (!w.onlyPointed || w.road.id == pointed))
                    add(Road(w.road), &w.travel);
            return;
        }
    }
    Obf::ways(b, [this](Road &&r) { add(std::move(r)); });
}
void Network::load(XY p) {
    auto cell = tile(p.x >> shift, p.y >> shift);
    if (!visited.insert(cell).second)
        return;
    auto it = grid.find(cell);
    if (it != grid.end())
        for (auto *b : it->second)
            loadBlock(*b);
}

bool Network::canTurn(const Way *from, const Way *viaFrom, const Way *to, int head) const {
    if (!profile.restrictions)
        return true;
    auto permits = [&](const Way *source, quint64 via) {
        bool only = false;
        for (const auto &r : source->data.restrictions) {
            quint64 target = r.target;
            if (r.via != via) {
                if (via || !r.via || r.type < 5)
                    continue;
                target = r.via;
            }
            if (r.type >= 1 && r.type <= 4 && target == to->data.id && to != from)
                return false;
            if (r.type < 5 || r.type > 7)
                continue;
            if (target == to->data.id)
                return true;
            // Une obligation ne s'applique qu'à l'intersection de la voie indiquée.
            for (int i = head; i >= 0; i = vertices[i].next)
                if (vertices[i].way->data.id == target)
                    only = true;
        }
        return !only;
    };
    return permits(from, 0) && (!viaFrom || permits(viaFrom, from->data.id));
}

double Network::penalty(int state, int out, int step) const {
    int v = state / 2;
    const auto &a = *vertices[v].way, &b = *vertices[out].way;
    if (&a == &b)
        return 0;
    double delta = std::abs(b.travel.penalty - a.travel.penalty) * .5;
    if (profile.roundabout &&
        (b.data.tags.has("junction", "roundabout") != a.data.tags.has("junction", "roundabout")))
        return delta + profile.roundabout * .5;
    auto p = coord(v).point();
    QPointF u = p - coord(v - ((state & 1) ? 1 : -1)).point(), w = coord(out + step).point() - p;
    double angle = std::abs(std::atan2(u.x() * w.y() - u.y() * w.x(), QPointF::dotProduct(u, w)));
    if (angle > pi / 1.5)
        delta += profile.sharp;
    else if (angle > pi / 3)
        delta += profile.slight;
    else if (angle > pi / 6)
        delta += profile.slight * .5;
    return delta;
}

// Avant d'explorer toute la région pour atteindre une impasse isolée,
// remonter les arêtes depuis l'arrivée. On ne conclut qu'en épuisant sa
// composante, même en ignorant les interdictions de tourner.
bool Network::isolatedEnd(XY start, XY end, const CircuitLeg *leg) {
    std::unordered_set<quint64> seen{end.key()};
    std::vector<XY> queue{end};
    for (size_t i = 0; i < queue.size(); ++i) {
        if (i >= 4096)
            return false;
        if (i % 128 == 0)
            check();
        auto here = queue[i];
        if (here == start)
            return false;
        load(here);
        auto it = heads.find(here.key());
        if (it == heads.end())
            continue;
        for (int v = it->second; v >= 0; v = vertices[v].next) {
            auto *way = vertices[v].way;
            if (vertices[v].delay < 0)
                continue;
            for (int step : {-1, 1}) {
                const int next = v + step;
                if (next < way->start || next >= way->start + int(way->data.line.size()) ||
                    way->travel.direction * step > 0 || vertices[next].delay < 0)
                    continue;
                auto p = coord(next);
                if (leg && !leg->diagnose && leg->used.contains(CircuitEdge(here, p)))
                    continue;
                if (seen.insert(p.key()).second)
                    queue.push_back(p);
            }
        }
    }
    return true;
}

// A* sur les arcs orientés. L'état conserve la voie d'arrivée pour les restrictions
// de carrefour. Deux lignes qui se croisent sans sommet commun restent indépendantes.
Path Network::solve(XY start, XY end, const CircuitLeg *leg) {
    if (start == end)
        return {};
    load(start);
    std::vector<Label> labels;
    // Deux arrivées sur une même voie intermédiaire peuvent autoriser des
    // sorties différentes. Les rares états « via » sont conservés à part.
    std::vector<ViaLabel> adjusted;
    std::map<std::pair<int, quint64>, int> adjustedIndex;
    auto edgeOf = [&](int state) { return state >= -1 ? state : adjusted[-state - 2].edge; };
    auto labelOf = [&](int state) -> Label & {
        return state >= 0 ? labels[state] : adjusted[-state - 2].label;
    };
    auto stateOf = [&](int edge, const Way *via) {
        if (!via)
            return edge;
        auto [it, created] = adjustedIndex.try_emplace({edge, via->data.id}, -2 - int(adjusted.size()));
        if (created)
            adjusted.push_back({edge, via, {}});
        return it->second;
    };
    std::priority_queue<QueueItem> queue;
    queue.push({0, 0, -1});
    unsigned iterations = 0;
    while (!queue.empty()) {
        auto [estimate, cost, state] = queue.top();
        queue.pop();
        if (state != -1 && cost > labelOf(state).cost)
            continue;
        int edge = edgeOf(state);
        if (!(++iterations % 1024))
            check();
        if (iterations == 2048 && isolatedEnd(start, end, leg))
            return {};
        XY p = edge < 0 ? start : coord(edge / 2);
        if (p == end) {
            if (leg && !leg->after.empty() && edge >= 0) {
                const auto *via = state < -1 ? adjusted[-state - 2].viaFrom : nullptr;
                if (!canTurn(vertices[edge / 2].way, via, leg->after.front().way, heads.at(p.key())))
                    continue;
            }
            Path path;
            for (int cursor = state; cursor != -1; cursor = labelOf(cursor).previous) {
                int s = edgeOf(cursor);
                int i = s / 2;
                auto *way = vertices[i].way;
                int finish = i - way->start, begin = finish - ((s & 1) ? 1 : -1);
                if (!path.empty() && path.back().way == way && path.back().from == finish)
                    path.back().from = begin;
                else
                    path.push_back({way, begin, finish});
            }
            std::reverse(path.begin(), path.end());
            roundabouts(path);
            return path;
        }
        load(p);
        if (labels.size() < vertices.size() * 2)
            labels.resize(vertices.size() * 2);
        auto it = heads.find(p.key());
        if (it == heads.end())
            continue;
        const Way *via = state < -1 ? adjusted[-state - 2].viaFrom : nullptr;
        if (edge < 0 && leg && !leg->before.empty()) {
            const auto &last = leg->before.back();
            edge = 2 * (last.way->start + last.to) + (last.to > last.from);
            if (leg->before.size() > 1)
                via = leg->before[leg->before.size() - 2].way;
        }
        const Way *from = edge < 0 ? nullptr : vertices[edge / 2].way;
        for (int v = it->second; v >= 0; v = vertices[v].next) {
            const Way *way = vertices[v].way;
            if (vertices[v].delay < 0)
                continue;
            if (from && !canTurn(from, via, way, it->second))
                continue;
            const Way *nextVia = nullptr;
            if (from == way)
                nextVia = via;
            else if (from)
                for (auto &r : from->data.restrictions)
                    if (r.via == way->data.id)
                        nextVia = from;
            for (int step : {-1, 1}) {
                int next = v + step;
                if (next < way->start || next >= way->start + int(way->data.line.size()))
                    continue;
                if (way->travel.direction * step < 0 || vertices[next].delay < 0)
                    continue;
                if (from && v == edge / 2 && ((edge & 1) != (step > 0)))
                    continue;
                double extra = 1.;
                if (leg) {
                    const CircuitEdge link(p, coord(next));
                    if (leg->used.contains(link)) {
                        if (!leg->diagnose)
                            continue;
                        extra += 16.;
                    }
                    if (leg->other)
                        extra += leg->other->penalty(p, coord(next));
                    if (!leg->prices.empty()) {
                        auto it = leg->prices.find(link);
                        if (it != leg->prices.end())
                            extra += it->second;
                    }
                }
                int id = stateOf(2 * next + (step > 0), nextVia);
                // La recherche en mètres conserve exactement le même graphe orienté,
                // les interdictions de virage, les obstacles et les exclusions du projet.
                double length = extra * vertices[std::max(next, v)].length;
                // La préférence de forme pénalise uniquement des arcs déjà
                // admis. Le minimum 1 préserve la borne inférieure de A*.
                if (bias)
                    length *= std::max(1., bias(interpolate(p, coord(next), .5)));
                double candidate =
                    cost + (shortest ? length : length / way->travel.effective + vertices[next].delay);
                if (candidate >= labelOf(id).cost)
                    continue;
                if (from && !shortest)
                    candidate += penalty(edge, v, step);
                if (candidate >= labelOf(id).cost)
                    continue;
                labelOf(id) = {candidate, state};
                double lower = shortest ? distance(coord(next), end) * .999
                                        : distance(coord(next), end) / profile.maxSpeed();
                queue.push({candidate + lower, candidate, id});
            }
        }
    }
    return {};
}

void Network::roundabouts(Path &path) const {
    auto circular = [](const Way *way) {
        return way->data.tags.has("junction", "roundabout") || way->data.tags.has("roundabout", "yes");
    };
    for (size_t i = 0; i < path.size();) {
        if (!circular(path[i].way)) {
            ++i;
            continue;
        }
        size_t first = i;
        int exits = 0;
        while (i < path.size() && circular(path[i].way)) {
            auto &part = path[i++];
            int direction = part.from < part.to ? 1 : -1;
            for (int j = part.from; j != part.to;) {
                j += direction;
                int head = heads.at(part.way->data.line[j].key());
                for (int v = head; v >= 0; v = vertices[v].next) {
                    auto *way = vertices[v].way;
                    if (circular(way) || vertices[v].delay < 0 || !canTurn(part.way, nullptr, way, head))
                        continue;
                    bool forward = way->travel.direction >= 0 &&
                                   v + 1 < way->start + int(way->data.line.size()) &&
                                   vertices[v + 1].delay >= 0;
                    bool reverse = way->travel.direction <= 0 && v > way->start && vertices[v - 1].delay >= 0;
                    if (forward || reverse) {
                        ++exits;
                        break;
                    }
                }
            }
        }
        if (first > 0 && i < path.size())
            path[first].exit = exits;
    }
}

std::vector<Path> Network::connect(const std::vector<Geo> &points, Track &result) {
    snaps = locate(points);
    const bool loop = cache && cache->circuit;
    if (loop && points.front() != points.back())
        throw Error("Circuit ouvert.");
    auto large = grid.find(0xffffffff);
    if (large != grid.end())
        for (auto *b : large->second)
            loadBlock(*b);
    std::vector<Path> paths;
    if (loop)
        paths = circuitPaths(points);
    for (const auto &s : snaps)
        result.offsets.push_back(s.gap);
    if (loop)
        return paths;
    for (size_t i = 1; i < snaps.size(); ++i) {
        auto a = snaps[i - 1].p, b = snaps[i].p;
        if (distance(a, b) < 1)
            throw RouteFailure(
                i, true, QString("Les points %1 et %2 sont confondus sur le réseau.").arg(i).arg(i + 1));
        auto path = solve(a, b);
        if (path.empty())
            throw RouteFailure(
                i, true,
                QString("Aucun trajet entre les points %1 et %2. Vérifiez les cartes et les restrictions.")
                    .arg(i)
                    .arg(i + 1));
        paths.push_back(std::move(path));
    }
    return paths;
}

std::vector<Path> Network::circuitPaths(const std::vector<Geo> &points) {
    // Une étape centrale répétée doit se projeter à l'identique sur
    // tous ses passages. Les candidats sont des sommets déjà présents
    // dans le réseau et ne nécessitent donc aucune insertion de point.
    struct Meeting {
        std::vector<size_t> positions;
        std::vector<XY> choices;
    };
    std::vector<Meeting> meetings;
    const auto count = points.size() - 1;
    for (size_t i = 0; i < count; ++i) {
        if (std::find(points.begin(), points.begin() + i, points[i]) != points.begin() + i)
            continue;
        Meeting m;
        for (size_t j = i; j < count; ++j)
            if (points[j] == points[i])
                m.positions.push_back(j);
        if (m.positions.size() < 2)
            continue;
        m.choices = cache->circuit->junctions(project(points[i]), m.positions.size());
        if (m.choices.empty())
            throw RouteFailure(
                i, false,
                "Choisissez un carrefour offrant assez de voies distinctes pour les différentes boucles.");
        meetings.push_back(std::move(m));
    }
    size_t trials = 1;
    for (auto &m : meetings)
        trials = std::max(trials, m.choices.size());
    for (size_t k = 0; k < trials; ++k) {
        for (auto &m : meetings) {
            auto p = m.choices[std::min(k, m.choices.size() - 1)];
            for (auto i : m.positions)
                snaps[i] = Snap{distance(points[i], unproject(p)), p};
        }
        snaps.back() = snaps.front();
        try {
            return connectLoop();
        } catch (const RouteFailure &) {
            check();
            if (k + 1 == trials)
                throw;
        }
    }
    throw Error("Aucun carrefour commun trouvé.");
}

std::optional<size_t> Network::forbiddenTurn(const std::vector<Path> &paths) const {
    // Une restriction OSM par voie intermédiaire peut franchir plusieurs
    // étapes. La recontrôler dans l'ordre du trajet final, y compris si
    // le calcul avait traité le retour en premier.
    if (!profile.restrictions)
        return {};
    const Way *from = nullptr, *via = nullptr;
    for (size_t i = 0; i < paths.size(); ++i)
        for (const auto &part : paths[i]) {
            if (part.way == from)
                continue;
            if (from && !canTurn(from, via, part.way, heads.at(part.way->data.line[part.from].key())))
                return i;
            via = from;
            from = part.way;
        }
    return {};
}

std::vector<Path> Network::connectLoop() {
    const size_t count = snaps.size() - 1;
    for (size_t i = 0; i < count; ++i)
        if (distance(snaps[i].p, snaps[i + 1].p) < 1.)
            throw RouteFailure(i + 1, true,
                               QString("Étapes %1 et %2 confondues sur le circuit.").arg(i + 1).arg(i + 2));

    // Réserver chaque tronçon physique dans les deux sens. Si le choix
    // glouton d'un trajet empêche d'en placer un autre, donner la priorité
    // au tronçon bloqué. L'ordre des étapes parcourues reste inchangé.
    auto eachEdge = [](const Path &path, auto visit) {
        for (const auto &piece : path) {
            const auto &line = piece.way->data.line;
            for (int j = std::min(piece.from, piece.to); j < std::max(piece.from, piece.to); ++j)
                if (line[j] != line[j + 1])
                    visit(CircuitEdge(line[j], line[j + 1]));
        }
    };
    // Si les étapes sont fixes, chercher quel tronçon du trajet déjà
    // construit bloque la fermeture. Le calcul à pénalité finie sert
    // seulement à localiser le conflit, il n'est jamais proposé.
    std::vector<Penalties> penalties(count);
    size_t first = 0, failed = 0;
    const size_t simple = std::min<size_t>(count, 3);
    // Le premier essai écarte aussi les chaussées parallèles proches.
    // Les essais suivants conservent l'exclusion stricte des tronçons.
    const size_t trials = bias ? simple + 1 : simple + 10;
    for (size_t attempt = 0; attempt < trials; ++attempt) {
        check();
        Reservations used;
        Counterflow counter(snaps.front().p);
        std::vector<Path> paths(count);
        bool complete = true;
        for (size_t k = 0; k < count; ++k) {
            const auto pass = attempt == 0 ? 0 : attempt <= simple ? attempt - 1 : attempt - simple;
            const size_t i = (first + (pass % 2 ? count - k : k)) % count;
            CircuitLeg leg{used, penalties[i], paths[(i + count - 1) % count], paths[(i + 1) % count]};
            if (attempt == 0 && k > 0)
                leg.other = &counter;
            auto &path = paths[i];
            auto a = snaps[i].p, b = snaps[i + 1].p;
            path = solve(a, b, &leg);
            complete = !path.empty();
            eachEdge(path, [&](CircuitEdge edge) {
                if (!used.emplace(edge, i).second)
                    complete = false;
            });
            if (complete && attempt == 0 && k + 1 < count) {
                for (auto &piece : path) {
                    auto &line = piece.way->data.line;
                    int step = piece.to > piece.from ? 1 : -1;
                    for (int j = piece.from; j != piece.to; j += step)
                        counter.store(line[j], line[j + step]);
                }
            }
            if (!complete) {
                failed = i;
                first = i;
                if (!k && path.empty())
                    throw RouteFailure(
                        i + 1, true,
                        QString("Aucune liaison possible du point %1 au point %2 sur les voies de la boucle.")
                            .arg(i + 1)
                            .arg(i + 1 == count ? 1 : i + 2));
                if (attempt == 0)
                    first = 0;
                if (attempt >= simple && k && attempt + 1 < trials) {
                    Path absent;
                    const Penalties neutral;
                    const CircuitLeg diagnostic{used, neutral, absent, absent, true};
                    auto relaxed = solve(a, b, &diagnostic);
                    eachEdge(relaxed, [&](CircuitEdge edge) {
                        // Seul le trajet ayant accaparé le tronçon est
                        // pénalisé. La voie reste libre pour l'autre trajet.
                        if (auto owner = used.find(edge); owner != used.end()) {
                            int &cost = penalties[owner->second][edge];
                            cost = cost ? std::min(cost * 4, 4096) : 24;
                        }
                    });
                }
                break;
            }
        }
        if (complete) {
            auto blocked = forbiddenTurn(paths);
            if (!blocked)
                return paths;
            first = failed = *blocked;
        }
    }
    throw RouteFailure(failed + 1, true,
                       QString("Boucle sans aller-retour introuvable entre les points %1 et %2. Déplacez une "
                               "étape ou vérifiez les chemins autorisés.")
                           .arg(failed + 1)
                           .arg(failed + 1 == count ? 1 : failed + 2));
}

Rules copyTags(const Tags &types) {
    Rules result;
    for (auto *t : types)
        if (!t->key.startsWith("osmand_ele_"))
            result.push_back(*t);
    return result;
}
// Durée indicative, distincte du coût de recherche. Voir RouteResultPreparation
// d'OsmAnd pour la pénalité de montée et le regroupement des feux.
struct Timing {
    const Profile &profile;
    const TrailRules &filters;
    double travelled = 0, lastSignal = -1000;
};
void append(Track &route, const Piece &part, bool initial, Timing &timing) {
    auto &way = *part.way;
    auto &road = way.data;
    const auto h = roadHeights(road);
    int step = part.from < part.to ? 1 : -1;
    Segment section;
    section.id = road.id >> 6;
    section.from = int(route.points.size()) - (initial ? 0 : 1);
    section.name = road.name;
    section.ref = road.ref;
    section.tags = copyTags(road.tags);
    if (way.travel.review) {
        section.review = timing.filters.reviewLabel(road.tags);
        if (!route.reviewClasses.contains(section.review))
            route.reviewClasses << section.review;
    }
    if (initial)
        section.turn = "C";
    else if (part.exit > 0)
        section.turn = "RNDB" + QString::number(part.exit);
    double speed = way.travel.speed;
    if (speed > 15)
        speed -= 2 * (speed / 15 - 1);
    std::map<int, const Tags *> obstacles;
    for (auto &n : road.nodes)
        obstacles[n.index] = &n.tags;
    for (int i = part.from;; i += step) {
        if (initial || i != part.from)
            route.points.push_back({unproject(road.line[i]), h[i]});
        if (i == part.to)
            break;
        double d = distance(road.line[i], road.line[i + step]);
        timing.travelled += d;
        section.seconds += d / speed;
        double climb = h[i + step] - h[i];
        if (climb > 0)
            section.seconds += climb * timing.profile.climbCost();
        if (auto it = obstacles.find(i); it != obstacles.end()) {
            const Tags &tags = *it->second;
            bool light = tags.has("highway", "traffic_signals") || tags.has("crossing", "traffic_signals");
            if (!light || timing.travelled - timing.lastSignal >= 60) {
                section.seconds += timing.profile.delay(tags);
                if (light)
                    timing.lastSignal = timing.travelled;
            }
        }
    }
    section.to = int(route.points.size()) - 1;
    for (auto &n : road.nodes) {
        int relative = (n.index - part.from) * step;
        if (relative < 0 || relative > section.to - section.from)
            continue;
        auto tags = copyTags(n.tags);
        if (!tags.empty())
            section.points[relative] = std::move(tags);
    }
    route.sections.push_back(std::move(section));
}
Track compute(Network &network, const Atlas &atlas, const std::vector<Geo> &stops, const Options &settings) {
    if (stops.size() < 2)
        throw Error("Indiquez le départ et l’arrivée.");
    if (!atlas.routable())
        throw Error("Carte départementale absente. Ouvrez Cartes pour ajouter un fichier OBF.");
    Track track;
    track.mode = settings.mode;
    track.activity = activityFor(settings.mode);
    track.name = "OffRoad · " + modeLabel(track.mode);
    for (const auto &leg : network.connect(stops, track)) {
        track.stops.push_back(int(track.points.size()));
        Timing timing{network.vehicle(), settings.paths};
        for (const auto &piece : leg)
            append(track, piece, &piece == &leg.front(), timing);
    }
    track.stops.push_back(int(track.points.size()) - 1);
    track.summarize(true);
    return track;
}
} // namespace
struct RoutingSession::Data {
    Nearby nearby;
    Network network;
    Data(const Atlas &maps, const Options &profile) : network(maps, profile, {}) {}
};

RoutingSession::RoutingSession(Maps files, Options settings, std::optional<DragRouting> gesture)
    : maps(std::move(files)), options(std::move(settings)), drag(gesture) {}
RoutingSession::~RoutingSession() = default;
void RoutingSession::prepareLoop(Bounds area, Geo start, double span, const Stop &cancel) {
    if (!maps || !maps->routable())
        throw Error("Chargez une carte routable avant de créer une boucle.");
    if (drag || !area.valid() || span < 1.)
        throw Error("Une boucle demande un départ et un passage distincts.");
    auto next = std::make_unique<Data>(*maps, options);
    auto &nearby = next->nearby;
    area = area.expanded(std::clamp(.45 * span, 2750., 8000.) / metresPerUnit(area.center().y));
    std::vector<std::pair<XY, XY>> edges;
    for (auto &file : maps->files) {
        if (!file->coverage.intersects(area))
            continue;
        for (auto &b : file->roads) {
            if (!b.box.intersects(area))
                continue;
            if (cancel && cancel())
                throw Error("Calcul de boucle annulé.");
            nearby.read(b, next->network.vehicle(), RoutingUse::Normal, &edges, area);
            if (edges.size() > 2400000)
                throw Error("Réseau très étendu. Choisissez une boucle plus locale.");
        }
    }
    nearby.circuit = std::make_unique<CircuitCore>(edges, project(start), span, cancel);
    data = std::move(next);
}
Track RoutingSession::calculate(const std::vector<Geo> &stops, const Stop &cancel, RouteBias bias) {
    if (!data)
        data = std::make_unique<Data>(*maps, options);
    if (!data->nearby.circuit && data->nearby.indexed.size() > 60000)
        data->nearby = Nearby{};
    data->network.restart(data->nearby, cancel, drag, std::move(bias));
    return compute(data->network, *maps, stops, options);
}
std::vector<Geo> RoutingSession::projections(Geo at, const Stop &cancel) {
    if (drag)
        throw Error("La recherche de nouveaux raccords nécessite un recalcul complet.");
    if (!data)
        data = std::make_unique<Data>(*maps, options);
    data->network.restart(data->nearby, cancel, {}, {});
    return data->network.projections(at);
}
double RoutingSession::joinGap(Geo candidate, Geo neighbour, bool first, const Stop &cancel) {
    if (!data || !drag)
        throw Error("Recherche de raccord hors glissement.");
    return data->network.joinGap(candidate, neighbour, first, cancel);
}
Track route(const Atlas &atlas, const std::vector<Geo> &stops, const Options &settings, const Stop &cancel) {
    Network network(atlas, settings, cancel);
    return compute(network, atlas, stops, settings);
}
} // namespace offroad
