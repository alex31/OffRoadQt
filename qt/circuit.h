// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"
#include <unordered_map>
#include <unordered_set>

namespace offroad {
// Un carrefour peut être commun à plusieurs pétales. Un tronçon
// physique ne peut être emprunté qu'une fois, quel que soit le sens.
struct CircuitEdge {
    quint64 first, second;
    CircuitEdge(XY a, XY b) : first(std::min(a.key(), b.key())), second(std::max(a.key(), b.key())) {}
    bool operator==(const CircuitEdge &) const = default;
    struct Hash {
        size_t operator()(const CircuitEdge &e) const {
            return e.first ^ (e.second + 0x9e3779b97f4a7c15ULL + (e.first << 6) + (e.first >> 2));
        }
    };
};
using CircuitEdges = std::unordered_set<CircuitEdge, CircuitEdge::Hash>;

// Composante du départ après retrait des ponts du graphe non orienté.
// Le routeur garde son graphe orienté et toutes les règles du profil.
class CircuitCore {
    struct Hub {
        XY p;
        size_t visits;
    };
    std::unordered_set<quint64> nodes;
    std::vector<Hub> hubs;

  public:
    CircuitCore(const std::vector<std::pair<XY, XY>> &links, XY start, double span, const Stop &cancel);
    bool contains(XY p) const { return nodes.contains(p.key()); }
    std::vector<XY> junctions(XY point, size_t visits) const;
};
// Deux chaussées séparées ont parfois des identifiants OSM distincts.
// Il reste préférable de rentrer par un autre itinéraire.
class Counterflow {
    struct Sample {
        XY point;
        QPointF unit;
    };
    double radius;
    int cell;
    Bounds zone;
    std::unordered_map<quint64, std::vector<Sample>> grid;
    static QPointF normalized(XY a, XY b);

  public:
    explicit Counterflow(XY at);
    void store(XY a, XY b);
    double penalty(XY a, XY b) const;
};
bool isCircuit(const Track &track);
Track routeLoop(Maps maps, std::vector<Geo> points, const Options &options, const Stop &cancel = {});
} // namespace offroad
