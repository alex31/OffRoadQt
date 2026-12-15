// SPDX-License-Identifier: GPL-3.0-or-later
#include "profile.h"
#include <QXmlStreamReader>

namespace offroad {
QString mobileProfile(const QString &mode) {
    if (mode == "vtt")
        return "bicycle";
    if (mode == "enduro")
        return "motorcycle";
    if (mode == "rando")
        return "pedestrian";
    return mode;
}
QString offroadKeyword(const QString &mode) {
    if (mode == "enduro")
        return "offroad-moto";
    if (mode == "vtt" || mode == "rando")
        return "offroad-" + mode;
    return {};
}
QString profileForKeyword(const QString &key) {
    if (key == "offroad-moto" || key == "offroad-enduro")
        return "enduro";
    if (key == "offroad-vtt" || key == "offroad-rando")
        return key.mid(8);
    return {};
}
QString modeLabel(const QString &mode) {
    static const QStringList names{"Voiture",     "Vélo", "À pied", "Moto route",
                                   "Poids lourd", "VTT",  "Moto",   "Rando pédestre"};
    int i = modes.indexOf(mode);
    return i < 0 ? "Trace" : names[i];
}
bool ford(const Tags &tags) {
    return (tags.has("ford") && !tags.has("ford", "no")) || tags.has("highway", "ford");
}
bool prohibited(QByteArrayView v) {
    return v == "no" || v == "private" || v == "agricultural" || v == "forestry" || v == "military" ||
           v == "emergency" || v == "agricultural;forestry" || v == "forestry;agricultural" ||
           v == "delivery" || v == "private;delivery" || v == "delivery;private";
}

Profile::Profile(const Options &o)
    : paths(o.paths), filterPaths(paths != TrailRules{}), profile(mobileProfile(o.mode)),
      excluded(o.avoidedWays) {
    if (!modes.contains(o.mode))
        throw Error("Profil inconnu.");
    QString base = (profile == "motorcycle" || profile == "truck") ? "car" : profile;
    flags.insert("profile_" + profile);
    if (o.mode == "rando")
        flags << "prefer_hiking_routes";
    if (o.mode == "vtt")
        flags << "driving_style_prefer_unpaved" << "avoid_stairs";
    if (o.mode == "enduro")
        flags << "prefer_unpaved" << "avoid_motorway" << "avoid_toll";
    if (o.avoidFords)
        flags << "avoid_fords" << "avoid_ice_roads_fords";
    if (o.avoidStairs)
        flags << "avoid_stairs";
    if (o.avoidFerries)
        flags << "avoid_ferries";
    if (o.avoidTolls)
        flags << "avoid_toll";
    if (o.avoidMotorways)
        flags << "avoid_motorway";
    if (o.avoidUnpaved && o.mode != "enduro" && o.mode != "vtt")
        flags << "avoid_unpaved";
    QFile xml(":/routing.xml");
    if (!xml.open(QIODevice::ReadOnly))
        throw Error("Profils de routage absents.");
    QXmlStreamReader in(&xml);
    const QHash<QString, Field> fields{{"access", Access},
                                       {"oneway", Direction},
                                       {"speed", Speed},
                                       {"priority", Priority},
                                       {"penalty_transition", Transition},
                                       {"obstacle", Obstacle},
                                       {"obstacle_time", Delay}};
    int order = 0;
    auto read = [&](auto &self, Field field, bool lowLimit) -> void {
        while (in.readNextStartElement()) {
            auto a = in.attributes();
            if (in.name() == u"if" || in.name() == u"ifnot") {
                if (flags.contains(a.value("param").toString()) == (in.name() == u"if"))
                    self(self, field, lowLimit);
                else
                    in.skipCurrentElement();
            } else if (in.name() == u"ge" && a.value("value2") == u"$maxspeed" &&
                       a.value("value1") == u"50") {
                self(self, field, true);
            } else if (in.name() == u"select") {
                QByteArray key = a.value("t").toUtf8(), match = a.value("v").toUtf8();
                QByteArray value = a.value("value").toUtf8();
                // Sans dimensions ni tonnage saisis, aucune comparaison de gabarit n'est applicable.
                if (in.readNextStartElement()) {
                    do {
                        in.skipCurrentElement();
                    } while (in.readNextStartElement());
                    continue;
                }
                Choice choice{order++, field, value.toFloat(),
                              value.startsWith('$') ? value.mid(1) : QByteArray{}, lowLimit};
                if (key.isEmpty())
                    defaults.push_back(choice);
                else
                    table[key][match].push_back(choice);
            } else
                in.skipCurrentElement();
        }
    };
    if (!in.readNextStartElement())
        throw Error("Profils de routage illisibles.");
    while (in.readNextStartElement()) {
        auto a = in.attributes();
        if (in.name() != u"routingProfile" || a.value("name") != base) {
            in.skipCurrentElement();
            continue;
        }
        speedMin = a.value("minSpeed").toFloat();
        speedMax = a.value("maxSpeed").toFloat();
        speedDefault = a.value("defaultSpeed").toFloat();
        restrictions = a.value("restrictionsAware") == u"true";
        sharp = a.value("sharpTurn").toFloat();
        slight = a.value("slightTurn").toFloat();
        roundabout = a.value("roundaboutTurn").toFloat();
        while (in.readNextStartElement()) {
            QString attr = in.attributes().value("attribute").toString();
            if (fields.contains(attr))
                read(read, fields.value(attr), false);
            else
                in.skipCurrentElement();
        }
    }
    if (in.hasError() || speedMin <= 0 || speedMax < speedMin || defaults.empty())
        throw Error("Profil de routage incompatible · " + base);
}

Profile::Matches Profile::evaluate(const Tags &tags, RoutingUse use) const {
    Matches result{-1, 0, speedDefault, 1, 0, 0, 0};
    std::array<int, Count> rank;
    rank.fill(last);
    auto apply = [&](const std::vector<Choice> &choices) {
        for (auto &choice : choices) {
            Field field = choice.field;
            if (choice.order >= rank[field])
                continue;
            float v = choice.value;
            if (!choice.dynamic.isEmpty()) {
                auto speed = tags.get(choice.dynamic);
                v = speed.split(' ').first().toFloat();
                if (speed.contains("mph"))
                    v *= 1.609344f;
                if (v <= 0 || (choice.lowLimit && v > 50))
                    continue;
            }
            rank[field] = choice.order;
            result[field] = v;
        }
    };
    apply(defaults);
    for (auto *tag : tags) {
        // Ne pas activer allow_private globalement dans le XML, car il couvre
        // aussi les restrictions spécifiques à certains véhicules.
        if (use != RoutingUse::Normal && tag->key == "access" && tag->value == "private")
            continue;
        if (use == RoutingUse::Pointed && (tag->key == "mtb:scale" || tag->key == "sac_scale" ||
                                           tag->key == "tracktype" || tag->key == "smoothness"))
            continue;
        auto key = table.constFind(tag->key);
        if (key == table.cend())
            continue;
        auto it = key->constFind(tag->value);
        if (it != key->cend())
            apply(*it);
        if (!tag->value.isEmpty()) {
            it = key->constFind({});
            if (it != key->cend())
                apply(*it);
        }
    }
    return result;
}

bool Profile::forbidden(const Tags &tags, RoutingUse use) const {
    if (use == RoutingUse::Normal && tags.has("access", "private"))
        return true;
    if (flags.contains("avoid_fords") && ford(tags))
        return true;
    if (flags.contains("avoid_stairs") && tags.has("highway", "steps"))
        return true;
    QByteArray access;
    if (profile == "pedestrian")
        access = tags.get("foot");
    else if (profile == "bicycle")
        access = tags.get("bicycle");
    else {
        access = tags.get(profile == "motorcycle" ? "motorcycle" : profile == "truck" ? "hgv" : "motorcar");
        if (access.isEmpty())
            access = tags.get("motor_vehicle");
    }
    if (access.isEmpty() && profile != "pedestrian")
        access = tags.get("vehicle");
    if (access.isEmpty()) {
        access = tags.get("access");
        if (access == "private" && use != RoutingUse::Normal)
            return false;
    }
    return prohibited(access);
}

Travel Profile::travel(const Tags &tags, RoutingUse use) const {
    // Une classe décochée est exclue du graphe et des projections, y compris
    // sur la voie directement visée et lorsque le glissement autorise le privé.
    if (excludesTrail(tags) || forbidden(tags, use))
        return {};
    if (use == RoutingUse::Pointed && TrailGrades(tags).type < 0)
        return {};
    if (profile == "motorcycle" && (tags.has("highway", "path") || tags.has("highway", "footway") ||
                                    tags.has("highway", "cycleway") || tags.has("highway", "bridleway"))) {
        QByteArray motor = tags.get("motorcycle");
        if (motor.isEmpty())
            motor = tags.get("motor_vehicle");
        if (motor != "yes" && motor != "official" && motor != "designated" && motor != "permissive")
            return {};
    }
    auto result = evaluate(tags, use);
    if (result[Access] < 0 || result[Priority] <= 0)
        return {};
    float speed = std::clamp(result[Speed], speedMin, speedMax) / 3.6f;
    return {int(result[Direction]), speed, std::min(speed * result[Priority], speedMax / 3.6f),
            result[Transition], use == RoutingUse::Pointed};
}
float Profile::obstacle(const Tags &tags, RoutingUse use) const {
    if (forbidden(tags, use))
        return -1;
    return evaluate(tags, use)[Obstacle];
}
} // namespace offroad
