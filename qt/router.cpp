// SPDX-License-Identifier: GPL-3.0-or-later
#include "elevation.h"
#include <deque>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace offroad {
namespace {
struct NoConnection : Error {
    using Error::Error;
};
struct Snap {
    double gap = 1001;
    XY p;
    quint64 way = 0;
    int before = -1;
    double fraction = 0;
    std::optional<TrailGrades> pointedGrades{};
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

struct Nearby;
class Network {
    const Atlas &maps;
    Stop cancel;
    Nearby *cache = nullptr;
    std::optional<DragRouting> drag;
    std::optional<quint64> pointed;
    std::optional<TrailGrades> selectedClass;
    std::unordered_set<unsigned> visited;
    const Profile profile;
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
    Path solve(XY start, XY end);
    void roundabouts(Path &path) const;
    std::optional<Snap> projectStop(Geo at, double before, double after, bool pick = false) const;
    std::vector<Snap> locate(const std::vector<Geo> &stops);

  public:
    Network(const Atlas &atlas, const Options &options, const Stop &stop);
    const Profile &vehicle() const { return profile; }
    const std::optional<TrailGrades> &pointedClass() const { return selectedClass; }
    void restart(Nearby &nearby, const Stop &stop, const std::optional<DragRouting> &gesture) {
        cancel = stop;
        drag = gesture;
        pointed.reset();
        selectedClass.reset();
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
    std::vector<Path> connect(const std::vector<Geo> &points, Track &result);
};

Network::Network(const Atlas &atlas, const Options &options, const Stop &stop)
    : maps(atlas), cancel(stop), profile(options) {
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
    void read(const Block &b, const Profile &profile, RoutingUse use) {
        if (blocks.contains(&b))
            return;
        Bucket bucket;
        Obf::ways(b, [&](Road &&road) {
            if (!indexed.insert(road.id).second)
                return;
            auto travel = profile.travel(road.tags, use);
            bool onlyPointed = !travel.allowed();
            if (onlyPointed && use == RoutingUse::Drag)
                travel = profile.travel(road.tags, RoutingUse::Pointed);
            if (!travel.allowed())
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
                if (travel.direction >= 0)
                    add(a, dest);
                if (travel.direction <= 0)
                    add(dest, a);
            }
        });
        blocks.emplace(&b, std::move(bucket));
    }

    std::optional<Snap> projectNear(XY p, const std::vector<const Bucket *> &area, double before,
                                    double after, double radius, std::optional<quint64> pointed,
                                    bool pick = false) {
        choices.clear();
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
                    if (a == b)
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
                if (pick && w.onlyPointed)
                    best.pointedGrades.emplace(w.road.tags);
                double rank =
                    pick ? best.gap : std::hypot(best.gap, 5.) * (w.road.tags.has("tunnel", "yes") ? 2 : 1);
                choices.push_back({best, line[best.before], line[best.before + 1], w.travel.direction, rank});
            }
        std::sort(choices.begin(), choices.end(), [](auto &a, auto &b) { return a.rank < b.rank; });
        if (pick && !choices.empty())
            return choices.front().snap;
        for (auto &c : choices) {
            if (radius < 1000 && c.rank > radius)
                break;
            if ((!before || reaches(c, true, std::min(550., before * .35))) &&
                (!after || reaches(c, false, std::min(550., after * .35))))
                return c.snap;
        }
        if (radius == 1000 && !choices.empty())
            return choices.front().snap;
        return {};
    }
};

std::optional<Snap> Network::projectStop(Geo at, double before, double after, bool pick) const {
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
    if (pick)
        if (auto hit = nearby.projectNear(p, area, before, after, drag->pickRadius, {}, true))
            return hit;
    auto best = nearby.projectNear(p, area, before, after, 80., pointed);
    if (!best)
        best = nearby.projectNear(p, area, before, after, 1000., pointed);
    return best;
}

std::vector<Snap> Network::locate(const std::vector<Geo> &stops) {
    auto snap = [&](size_t i, bool pick) {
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
            selectedClass = cursor->pointedGrades;
        }
    }
    std::vector<Snap> result;
    for (size_t index = 0; index < stops.size(); ++index) {
        auto best = drag && index == drag->via ? cursor : snap(index, false);
        if (drag && (index == 0 || index + 1 == stops.size()) && !best) {
            result.emplace_back();
            continue;
        }
        if (!best)
            throw Error(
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
    if (!known.insert(r.id).second)
        return;
    auto use = drag ? RoutingUse::Drag : RoutingUse::Normal;
    auto travel = evaluated ? *evaluated : profile.travel(r.tags, use);
    if (!travel.allowed() && r.id == pointed)
        travel = profile.travel(r.tags, RoutingUse::Pointed);
    if (!travel.allowed())
        return;
    // Un même point projeté pour l'arrivée d'un tronçon et le départ du suivant.
    // Les insertions en ordre inverse conservent les indices de la géométrie d'origine.
    std::vector<const Snap *> extra;
    for (auto &s : snaps)
        if (s.way == r.id)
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
                if (!w.onlyPointed || w.road.id == pointed)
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

// A* sur les arcs orientés. L'état conserve la voie d'arrivée pour les restrictions
// de carrefour. Deux lignes qui se croisent sans sommet commun restent indépendantes.
Path Network::solve(XY start, XY end) {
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
        XY p = edge < 0 ? start : coord(edge / 2);
        if (p == end) {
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
        const Way *from = edge < 0 ? nullptr : vertices[edge / 2].way;
        const Way *via = state < -1 ? adjusted[-state - 2].viaFrom : nullptr;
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
                int id = stateOf(2 * next + (step > 0), nextVia);
                double candidate =
                    cost + vertices[std::max(next, v)].length / way->travel.effective + vertices[next].delay;
                if (candidate >= labelOf(id).cost)
                    continue;
                if (from)
                    candidate += penalty(edge, v, step);
                if (candidate >= labelOf(id).cost)
                    continue;
                labelOf(id) = {candidate, state};
                double lower = distance(coord(next), end) / profile.maxSpeed();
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
    for (auto s : snaps)
        result.offsets.push_back(s.gap);
    auto large = grid.find(0xffffffff);
    if (large != grid.end())
        for (auto *b : large->second)
            loadBlock(*b);
    std::vector<Path> paths;
    for (size_t i = 1; i < snaps.size(); ++i) {
        auto a = snaps[i - 1].p, b = snaps[i].p;
        if (distance(a, b) < 1)
            throw Error(QString("Les points %1 et %2 sont confondus sur le réseau.").arg(i).arg(i + 1));
        auto path = solve(a, b);
        if (path.empty())
            throw NoConnection(
                QString("Aucun trajet entre les points %1 et %2. Vérifiez les cartes et les restrictions.")
                    .arg(i)
                    .arg(i + 1));
        paths.push_back(std::move(path));
    }
    return paths;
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
    TrailRules rules;
    Data(const Atlas &maps, const Options &profile) : network(maps, profile, {}), rules(profile.paths) {}
};

RoutingSession::RoutingSession(Maps files, Options settings, std::optional<DragRouting> gesture)
    : maps(std::move(files)), options(std::move(settings)), drag(gesture) {}
RoutingSession::~RoutingSession() = default;
Track RoutingSession::calculate(const std::vector<Geo> &stops, const Stop &cancel) {
    if (!data)
        data = std::make_unique<Data>(*maps, options);
    usingConnectors = false;
    auto run = [&](Data &state, const Options &settings) {
        if (state.nearby.indexed.size() > 60000)
            state.nearby = Nearby{};
        state.network.restart(state.nearby, cancel, drag);
        return compute(state.network, *maps, stops, settings);
    };
    try {
        return run(*data, options);
    } catch (const DistantJoin &) {
        if (!data->network.pointedClass())
            throw;
    } catch (const NoConnection &) {
        if (!data->network.pointedClass())
            throw;
    }
    // Un même sentier est souvent découpé en plusieurs voies OSM. Si la
    // seule voie visée ne suffit pas, admettre sa classe pour les raccords
    // de cette portion. Le graphe habituel reste intact pour la souris.
    auto relaxed = options;
    relaxed.paths = options.paths.forPointedClass(*data->network.pointedClass());
    if (!connectors || connectors->rules != relaxed.paths)
        connectors = std::make_unique<Data>(*maps, relaxed);
    usingConnectors = true;
    return run(*connectors, relaxed);
}
double RoutingSession::joinGap(Geo candidate, Geo neighbour, bool first, const Stop &cancel) {
    if (!data || !drag)
        throw Error("Recherche de raccord hors glissement.");
    return (usingConnectors ? connectors : data)->network.joinGap(candidate, neighbour, first, cancel);
}
Track route(const Atlas &atlas, const std::vector<Geo> &stops, const Options &settings, const Stop &cancel) {
    Network network(atlas, settings, cancel);
    return compute(network, atlas, stops, settings);
}
} // namespace offroad
