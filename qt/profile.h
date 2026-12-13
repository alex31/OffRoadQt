// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "trails.h"
#include <QHash>
#include <QSet>
#include <array>

namespace offroad {
struct Options {
    QString mode = "vtt";
    bool avoidFords = false, avoidFerries = false, avoidTolls = false, avoidMotorways = false;
    bool avoidStairs = false, avoidUnpaved = false;
    TrailRules paths{};
    bool operator==(const Options &) const = default;
};
QString mobileProfile(const QString &mode);
QString modeLabel(const QString &mode);
inline const QStringList modes{"car", "bicycle", "pedestrian", "motorcycle", "truck", "vtt", "enduro"};
bool ford(const Tags &tags);
bool prohibited(QByteArrayView value);
// Le contexte du geste n'est jamais enregistré dans les options du profil.
enum class RoutingUse { Normal, Drag, Pointed };
struct Travel {
    int direction = 0;
    float speed = 0, effective = 0, penalty = 0;
    bool review = false;
    bool allowed() const { return effective > 0; }
};
// Compilation des sections de routing.xml employées par le moteur natif.
// À l'évaluation, la première clause applicable dans l'ordre du XML l'emporte.
class Profile {
    enum Field { Access, Direction, Speed, Priority, Transition, Obstacle, Delay, Count };
    struct Choice {
        int order;
        Field field;
        float value;
        QByteArray dynamic;
        bool lowLimit;
    };
    using Matches = std::array<float, Count>;
    QHash<QByteArray, QHash<QByteArray, std::vector<Choice>>> table;
    std::vector<Choice> defaults;
    Matches evaluate(const Tags &tags, RoutingUse use = RoutingUse::Normal) const;
    bool forbidden(const Tags &tags, RoutingUse use) const;
    QSet<QString> flags;
    TrailRules paths;
    bool filterPaths;
    QString profile;
    float speedMin = 0, speedDefault = 0, speedMax = 0;

  public:
    explicit Profile(const Options &options);
    Travel travel(const Tags &tags, RoutingUse use = RoutingUse::Normal) const;
    float obstacle(const Tags &tags, RoutingUse use = RoutingUse::Normal) const;
    float delay(const Tags &tags) const { return std::max(0.f, evaluate(tags)[Delay]); }
    double climbCost() const {
        return (profile == "bicycle" ? 8.2 : profile == "pedestrian" ? 7.92 : 0.) * 3.6 / speedDefault;
    }
    bool restrictions = true;
    float sharp = 0, slight = 0, roundabout = 0;
    double maxSpeed() const { return speedMax / 3.6; }
};
} // namespace offroad
