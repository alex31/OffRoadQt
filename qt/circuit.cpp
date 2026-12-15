// SPDX-License-Identifier: GPL-3.0-or-later
#include "circuit.h"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/biconnected_components.hpp>
#include <boost/graph/compressed_sparse_row_graph.hpp>
#include <boost/graph/connected_components.hpp>
#include <boost/graph/filtered_graph.hpp>
#include <boost/graph/strong_components.hpp>
#include <unordered_map>

namespace offroad {
namespace {
void check(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Calcul de boucle annulé.");
}
} // namespace

CircuitCore::CircuitCore(const std::vector<std::pair<XY, XY>> &links, XY start, double span,
                         const Stop &cancel) {
    // Réunir les deux sens et les doublons OBF. Un aller-retour sur une
    // seule voie ne doit jamais constituer un cycle à deux arêtes.
    struct Link {
        size_t component = 0;
        unsigned directions = 0;
    };
    using Graph =
        boost::adjacency_list<boost::setS, boost::vecS, boost::undirectedS, boost::no_property, Link>;
    std::unordered_map<quint64, size_t> ids;
    std::vector<XY> coords;
    auto vertex = [&](XY p) {
        auto [it, added] = ids.try_emplace(p.key(), coords.size());
        if (added)
            coords.push_back(p);
        return it->second;
    };
    // Une voie à sens unique sans chemin de retour peut appartenir à un
    // cycle non orienté. Écarter d'abord les arcs entre composantes
    // fortement connexes du réseau dirigé.
    using Arcs = boost::compressed_sparse_row_graph<boost::directedS>;
    std::vector<std::pair<size_t, size_t>> arcs;
    arcs.reserve(links.size());
    for (auto [a, b] : links) {
        if (arcs.size() % 4096 == 0)
            check(cancel);
        if (a != b)
            arcs.emplace_back(vertex(a), vertex(b));
    }
    ids.clear();
    std::vector<size_t> component(coords.size());
    {
        Arcs directed(boost::edges_are_unsorted_multi_pass, arcs.begin(), arcs.end(), coords.size());
        boost::strong_components(directed, boost::make_iterator_property_map(
                                               component.begin(), get(boost::vertex_index, directed)));
    }
    Graph graph(coords.size());
    for (size_t i = 0; i < arcs.size(); ++i) {
        if (i % 4096 == 0)
            check(cancel);
        auto [a, b] = arcs[i];
        if (component[a] != component[b])
            continue;
        auto edge = boost::add_edge(a, b, Link{}, graph).first;
        graph[edge].directions |= coords[a].key() < coords[b].key() ? 1u : 2u;
    }
    check(cancel);
    const auto count = boost::biconnected_components(graph, get(&Link::component, graph));
    check(cancel);
    std::vector<int> sizes(count);
    for (auto [i, end] = boost::edges(graph); i != end; ++i)
        ++sizes[graph[*i].component];
    // Un bloc d'une seule arête est un pont. Fusionner les blocs
    // restants à leurs articulations autorise les boucles en trèfle.
    struct Cyclic {
        const Graph *g;
        const std::vector<int> *sizes;
        bool operator()(Graph::edge_descriptor e) const { return sizes->at((*g)[e].component) > 1; }
    };
    auto cycles = boost::make_filtered_graph(graph, Cyclic{&graph, &sizes});
    boost::connected_components(
        cycles, boost::make_iterator_property_map(component.begin(), get(boost::vertex_index, graph)));
    std::vector<Bounds> boxes(coords.size());
    for (size_t i = 0; i < coords.size(); ++i)
        boxes[component[i]].include(coords[i]);
    // Un petit rond-point ou un lotissement isolé ne doit pas capter
    // le départ d'une grande sortie.
    auto reach = Bounds::around(start, 1005.);
    double gap = 1000.05;
    size_t chosen = coords.size();
    for (auto [i, end] = boost::edges(graph); i != end; ++i) {
        if (sizes[graph[*i].component] <= 1)
            continue;
        auto src = boost::source(*i, graph), dest = boost::target(*i, graph);
        auto a = coords[src], b = coords[dest];
        if (!reach.intersects(
                {std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)}))
            continue;
        auto id = component[src];
        const auto &box = boxes[id];
        if (distance(XY{box.left, box.top}, XY{box.right, box.bottom}) < span * .5)
            continue;
        double d = distance(start, interpolate(a, b, fraction(start, a, b)));
        if (d < gap) {
            gap = d;
            chosen = id;
        }
    }
    if (chosen == coords.size())
        throw Error("Aucun circuit assez étendu à proximité du départ. Déplacez le départ ou vérifiez les "
                    "chemins autorisés.");
    check(cancel);
    for (size_t i = 0; i < coords.size(); ++i) {
        if (component[i] != chosen)
            continue;
        nodes.insert(coords[i].key());
        if (boost::degree(i, graph) < 4)
            continue;
        size_t incoming = 0, outgoing = 0, roads = 0;
        for (auto [j, end] = boost::out_edges(i, graph); j != end; ++j) {
            auto link = graph[*j];
            if (sizes[link.component] <= 1)
                continue;
            bool ascending = coords[i].key() < coords[boost::target(*j, graph)].key();
            outgoing += bool(link.directions & (ascending ? 1u : 2u));
            incoming += bool(link.directions & (ascending ? 2u : 1u));
            ++roads;
        }
        auto visits = std::min({incoming, outgoing, roads / 2});
        if (visits >= 2)
            hubs.push_back({coords[i], visits});
    }
}
std::vector<XY> CircuitCore::junctions(XY point, size_t visits) const {
    // Une étape qui revient plusieurs fois doit laisser au moins
    // deux voies distinctes par passage, dont une entrée et une sortie.
    std::vector<XY> result;
    for (auto &hub : hubs)
        if (hub.visits >= visits && distance(point, hub.p) <= 1000.)
            result.push_back(hub.p);
    auto closest = [&](XY a, XY b) {
        double x = distance(a, point), y = distance(b, point);
        return x == y ? a.key() < b.key() : x < y;
    };
    auto count = std::min<size_t>(result.size(), 5);
    std::partial_sort(result.begin(), result.begin() + count, result.end(), closest);
    result.resize(count);
    return result;
}

Counterflow::Counterflow(XY at) : radius(23. / metresPerUnit(at.y)), cell(int(std::ceil(radius))) {}
QPointF Counterflow::normalized(XY a, XY b) {
    auto vec = b.point() - a.point();
    return vec / std::max(1., std::hypot(vec.x(), vec.y()));
}
void Counterflow::store(XY a, XY b) {
    if (a == b)
        return;
    auto unit = normalized(a, b);
    int n = std::max(1, int(std::ceil(2. * std::hypot(b.x - a.x, b.y - a.y) / radius)));
    for (int i = 0; i < n; ++i) {
        XY p = interpolate(a, b, (i + .5) / n);
        XY key{p.x / cell, p.y / cell};
        grid[key.key()].push_back({p, unit});
        zone.include(p);
    }
}
double Counterflow::penalty(XY a, XY b) const {
    // Le seuil angulaire (~23 degrés de la direction opposée) épargne
    // les intersections. Comparer uniquement à des étapes déjà reliées.
    if (grid.empty())
        return 0.;
    auto p = interpolate(a, b, .5);
    if (!zone.expanded(cell).contains(p))
        return 0.;
    auto unit = normalized(a, b);
    double best = 1.;
    for (int x = std::max(0, p.x / cell - 1); x <= p.x / cell + 1; ++x)
        for (int y = std::max(0, p.y / cell - 1); y <= p.y / cell + 1; ++y) {
            auto it = grid.find(XY{x, y}.key());
            if (it == grid.end())
                continue;
            for (auto &s : it->second) {
                if (QPointF::dotProduct(unit, s.unit) > -.92)
                    continue;
                auto diff = s.point.point() - p.point();
                best = std::min(best, QPointF::dotProduct(diff, diff) / (radius * radius));
            }
        }
    return 9. * (1. - best);
}

bool isCircuit(const Track &track) {
    if (track.points.size() < 4 || track.points.front().geo != track.points.back().geo)
        return false;
    CircuitEdges edges;
    for (size_t i = 1; i < track.points.size(); ++i) {
        if (track.points[i].newPart)
            return false;
        auto a = project(track.points[i - 1].geo), b = project(track.points[i].geo);
        if (a != b && !edges.emplace(a, b).second)
            return false;
    }
    return edges.size() >= 3;
}

Track routeLoop(Maps maps, std::vector<Geo> points, const Options &options, const Stop &cancel) {
    if (points.size() < 2)
        throw Error("Indiquez le départ et au moins un passage pour la boucle.");
    if (points.front() != points.back())
        points.push_back(points.front());
    Bounds area;
    double span = 0.;
    for (auto p : points) {
        area.include(project(p));
        span = std::max(span, distance(points.front(), p));
    }
    RoutingSession session(std::move(maps), options);
    session.prepareLoop(area, points.front(), span, cancel);
    Track result;
    try {
        result = session.calculate(points, cancel);
    } catch (const RouteFailure &failure) {
        check(cancel);
        // Une étape cliquée entre deux voies proches peut avoir deux
        // raccords possibles. Ne pas déplacer une étape déjà sur sa voie,
        // le départ, ni un carrefour de passage imposé plusieurs fois.
        if (!failure.incoming || failure.index == 0)
            throw;
        for (auto index : {failure.index, failure.index - 1}) {
            if (index == 0 || index >= points.size() - 1 ||
                std::count(points.begin(), points.end(), points[index]) != 1)
                continue;
            const auto requested = points[index];
            auto snaps = session.projections(requested, cancel);
            if (snaps.empty() || distance(requested, snaps.front()) < 1.)
                continue;
            for (size_t j = 1; j < std::min<size_t>(snaps.size(), 3); ++j) {
                if (distance(requested, snaps[j]) > maxJoinGap)
                    continue;
                check(cancel);
                auto alternative = points;
                alternative[index] = snaps[j];
                try {
                    auto candidate = session.calculate(alternative, cancel);
                    double gap = distance(requested, candidate.points.at(candidate.stops.at(index)).geo);
                    if (gap > maxJoinGap)
                        continue;
                    candidate.offsets.at(index) = gap;
                    result = std::move(candidate);
                    break;
                } catch (const RouteFailure &) {
                    check(cancel);
                }
            }
            if (!result.empty())
                break;
        }
        if (result.empty())
            throw;
    }
    if (!isCircuit(result) || result.hasPrivateAccess() || result.partialRouting)
        throw Error("Aucune boucle sans aller-retour trouvée avec ces étapes et ces chemins.");
    return result;
}
} // namespace offroad
