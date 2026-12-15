// SPDX-License-Identifier: GPL-3.0-or-later
#include "track.h"
#include <QSet>

namespace offroad {
double recordedKmh(const Track &t, int index) {
    const auto &pt = t.points.at(index);
    if (std::isfinite(pt.speed))
        return pt.speed * 3.6;
    if (!index || pt.newPart || t.points[index - 1].timeMs < 0 || pt.timeMs <= t.points[index - 1].timeMs)
        return missing;
    return (pt.metres - t.points[index - 1].metres) * 3600. / double(pt.timeMs - t.points[index - 1].timeMs);
}
QString activityFor(const QString &mode) {
    static const QHash<QString, QString> activities{
        {"vtt", "mountain_biking"},  {"enduro", "motorcycling"},    {"rando", "hiking"},
        {"bicycle", "road_cycling"}, {"pedestrian", "walking"},     {"car", "car"},
        {"truck", "truck_hgv"},      {"motorcycle", "motorcycling"}};
    return activities.value(mode);
}
Tags view(const Rules &tags) {
    Tags result;
    result.reserve(tags.size());
    for (auto &t : tags)
        result.push_back(&t);
    return result;
}

Surface surface(const Tags &tags) {
    static const QSet<QByteArray> paved{
        "asphalt",  "paved", "concrete",    "concrete:plates",    "concrete:lanes", "paving_stones",
        "chipseal", "sett",  "cobblestone", "unhewn_cobblestone", "metal",          "bricks"};
    static const QSet<QByteArray> dirt{"unpaved",     "dirt",        "earth", "ground",      "compacted",
                                       "gravel",      "fine_gravel", "grass", "mud",         "sand",
                                       "pebblestone", "rock",        "stone", "grass_paver", "woodchips",
                                       "clay",        "laterite"};
    auto v = tags.get("surface");
    return paved.contains(v) ? Surface::Paved : dirt.contains(v) ? Surface::Dirt : Surface::Unknown;
}

QString surfaceLabel(const Tags &tags) {
    static const QHash<QByteArray, QString> names{{"asphalt", "asphalte"},
                                                  {"gravel", "gravier"},
                                                  {"fine_gravel", "gravier fin"},
                                                  {"ground", "sol naturel"},
                                                  {"earth", "terre"},
                                                  {"dirt", "terre"},
                                                  {"compacted", "stabilisé"},
                                                  {"sand", "sable"},
                                                  {"mud", "boue"},
                                                  {"grass", "herbe"},
                                                  {"rock", "roche"},
                                                  {"stone", "pierres"},
                                                  {"pebblestone", "galets"},
                                                  {"paving_stones", "pavés"},
                                                  {"concrete", "béton"},
                                                  {"wood", "bois"}};
    auto it = names.constFind(tags.get("surface"));
    if (it != names.cend())
        return *it;
    switch (surface(tags)) {
    case Surface::Paved:
        return "revêtu";
    case Surface::Dirt:
        return "non revêtu";
    default:
        return "sol inconnu";
    }
}

namespace {
struct Direction {
    QString glyph, instruction;
};
Direction turnInfo(const QString &code) {
    static const QHash<QString, Direction> codes{{"start", {"●", "Départ"}},
                                                 {"finish", {"■", "Arrivée"}},
                                                 {"C", {"↑", "Continuer tout droit"}},
                                                 {"TL", {"←", "Tourner à gauche"}},
                                                 {"TR", {"→", "Tourner à droite"}},
                                                 {"TSLL", {"↖", "Tourner légèrement à gauche"}},
                                                 {"TSLR", {"↗", "Tourner légèrement à droite"}},
                                                 {"TSHL", {"↙", "Virage serré à gauche"}},
                                                 {"TSHR", {"↘", "Virage serré à droite"}},
                                                 {"KL", {"↖", "Serrer à gauche"}},
                                                 {"KR", {"↗", "Serrer à droite"}},
                                                 {"TU", {"↶", "Faire demi-tour"}},
                                                 {"TRU", {"↷", "Faire demi-tour à droite"}},
                                                 {"alert", {"!", "Point de vigilance"}},
                                                 {"stop", {"◆", "Étape"}},
                                                 {"info", {"•", "Changement de terrain"}}};
    if (code.startsWith("RNDB") || code.startsWith("RNLB") || code.startsWith("EXIT")) {
        int n = code.mid(4).toInt();
        return {code.startsWith("RNLB") ? "↻" : "↺",
                n > 0 ? QString("Rond-point, sortie %1").arg(n) : QString("Rond-point")};
    }
    return codes.value(code, {"◇", "Continuer"});
}
QString turnCode(double angle) {
    auto absolute = std::abs(angle);
    if (absolute < 30)
        return {};
    if (absolute > 161)
        return "TU";
    if (absolute > 123)
        return angle < 0 ? "TSHL" : "TSHR";
    if (absolute < 57)
        return angle < 0 ? "TSLL" : "TSLR";
    return angle < 0 ? "TL" : "TR";
}
QPointF vectorAt(const Track &track, int start, int end) {
    auto p = project(track.points[start].geo);
    int i = start, step = end > start ? 1 : -1;
    while (i != end && std::abs(track.points[i].metres - track.points[start].metres) < 12)
        i += step;
    return project(track.points[i].geo).point() - p.point();
}
void addTurn(Track &t, Segment &s, const Segment *prev) {
    if (!prev || prev->to != s.from) {
        s.turn = "C";
        return;
    }
    auto u = -vectorAt(t, prev->to, prev->from), v = vectorAt(t, s.from, s.to);
    s.angle = std::atan2(u.x() * v.y() - u.y() * v.x(), QPointF::dotProduct(u, v)) * 180. / pi;
    auto round = [](const Segment &sec) {
        auto tags = view(sec.tags);
        return tags.has("junction", "roundabout") || tags.has("roundabout", "yes");
    };
    if (round(s)) {
        if (s.turn.isEmpty() && !round(*prev))
            s.turn = "RNDB0";
        return;
    }
    if (round(*prev)) {
        s.turn = "C";
        return;
    }
    s.turn = turnCode(s.angle);
    if (!s.name.isEmpty() && s.name == prev->name && std::abs(s.angle) < 54)
        s.turn.clear();
    if (s.turn.isEmpty() && !s.name.isEmpty() && prev->name != s.name && std::abs(s.angle) > 14)
        s.turn = "C";
}
QString obstacleName(const Tags &tags) {
    if (ford(tags))
        return "Gué signalé";
    static const QHash<QByteArray, QString> names{{"gate", "Portail"},
                                                  {"lift_gate", "Barrière levante"},
                                                  {"chain", "Chaîne"},
                                                  {"cycle_barrier", "Chicane"},
                                                  {"cattle_grid", "Passage canadien"},
                                                  {"bollard", "Borne"},
                                                  {"swing_gate", "Barrière pivotante"},
                                                  {"kissing_gate", "Portillon"},
                                                  {"stile", "Échalier"},
                                                  {"block", "Bloc"}};
    return names.value(tags.get("barrier"));
}
bool checkMotor(const Tags &tags) {
    auto v = tags.get("motorcycle");
    if (v.isEmpty())
        v = tags.get("motor_vehicle");
    bool explicitMotor = !v.isEmpty();
    if (v.isEmpty())
        v = tags.get("vehicle");
    if (v.isEmpty())
        v = tags.get("access");
    bool limited = !v.isEmpty() && v != "yes" && v != "permissive" && v != "designated" && v != "official";
    return limited || tags.has("access:conditional") || tags.has("motor_vehicle:conditional") ||
           tags.has("motorcycle:conditional") ||
           (!explicitMotor &&
            (tags.has("highway", "track") || tags.has("highway", "path") || surface(tags) == Surface::Dirt));
}
QString details(const Tags &tags, bool mtb) {
    QStringList text;
    auto highway = tags.get("highway");
    if (highway == "track")
        text << "Piste";
    if (highway == "path")
        text << "Sentier";
    if (highway == "steps")
        text << "Escaliers";
    text << surfaceLabel(tags);
    auto grade = tags.get("tracktype");
    if (grade.startsWith("grade"))
        text << "grade OSM " + QString::fromUtf8(grade.mid(5));
    if (mtb && tags.has("mtb:scale"))
        text << "VTT " + QString::fromUtf8(tags.get("mtb:scale"));
    if (mtb && tags.has("bicycle", "dismount"))
        text << "vélo à la main";
    return text.join(" · ");
}
} // namespace

QString sign(const QString &turn) {
    return turnInfo(turn).glyph;
}

void Track::updateTurn(size_t index) {
    auto &s = sections.at(index);
    s.turn.clear();
    s.angle = 0;
    addTurn(*this, s, index ? &sections[index - 1] : nullptr);
}
void Track::summarize(bool createTurns) {
    if (points.empty())
        throw Error("Le trajet doit contenir au moins un point.");
    up = down = withAltitude = seconds = paved = dirt = tracks = trails = uncertain = 0;
    fords = 0;
    privateMetres = 0;
    privatePoint = false;
    mixedProfiles = partialRouting = false;
    points[0].metres = 0;
    cues.clear();
    QMap<int, Cue> rows;
    auto setRow = [&](int i, QString type, QString label = {}) -> Cue & {
        auto &c = rows[i];
        c.point = i;
        c.turn = type;
        c.text = label.isEmpty() ? turnInfo(type).instruction : label;
        return c;
    };
    setRow(0, "start");
    for (int i = 1; i < int(points.size()); ++i) {
        auto &pt = points[i], &prev = points[i - 1];
        double d = pt.newPart ? 0 : distance(prev.geo, pt.geo);
        pt.metres = prev.metres + d;
        if (pt.newPart) {
            setRow(i - 1, "finish", "Fin du tronçon");
            setRow(i, "start", "Reprise");
        }
        if (d > 0 && std::isfinite(pt.height) && std::isfinite(prev.height)) {
            double dh = pt.height - prev.height;
            up += std::max(0., dh);
            down -= std::min(0., dh);
            withAltitude += d;
        }
    }
    // Une extraction GPX peut se limiter aux deux relevés d'un même
    // changement de profil. Garder les deux mesures et leur ordre.
    if (length() < .1 && (length() > 0 || original.isEmpty()) &&
        std::any_of(points.begin() + 1, points.end(), [](auto &p) { return !p.newPart; }))
        throw Error("Le trajet est trop court.");
    if (points.size() > 1)
        setRow(int(points.size() - 1), "finish");
    for (auto it = importedTurns.cbegin(); it != importedTurns.cend(); ++it)
        if (it.key() > 0 && it.key() + 1 < int(points.size()))
            setRow(it.key(), it.value());
    for (size_t i = 1; i + 1 < stops.size(); ++i)
        setRow(stops[i], "stop", QString("Étape %1").arg(i));
    for (auto it = annotations.cbegin(); it != annotations.cend(); ++it) {
        if (it.key() < 0 || size_t(it.key()) >= points.size())
            throw Error("Repère GPX hors trace.");
        if (!rows.contains(it.key()))
            setRow(it.key(), "stop", it.value());
        else
            rows[it.key()].text += " · " + it.value();
    }
    QString lastDetail;
    QSet<int> crossing;
    auto warn = [&](int i, const QString &label) {
        if (label.isEmpty())
            return;
        if (!rows.contains(i))
            setRow(i, "alert", label);
        auto &c = rows[i];
        if (c.text != label && !c.detail.contains(label))
            c.detail += (c.detail.isEmpty() ? "" : " · ") + label;
        c.warning = true;
        if (label == "Gué signalé" && !crossing.contains(i)) {
            crossing.insert(i);
            ++fords;
        }
    };
    Segment *prev = nullptr;
    for (auto &s : sections) {
        if (s.from < 0 || s.to <= s.from || s.to >= int(points.size()) || (prev && s.from < prev->to))
            throw Error("Segment OsmAnd incohérent dans la trace.");
        if (createTurns)
            addTurn(*this, s, prev);
        const auto tags = view(s.tags);
        double metres = points[s.to].metres - points[s.from].metres;
        bool restricted = tags.has("access", "private");
        if (restricted)
            privateMetres += metres;
        seconds += s.seconds;
        if (tags.has("highway", "track"))
            tracks += metres;
        if (tags.has("highway", "path"))
            trails += metres;
        if (surface(tags) == Surface::Paved)
            paved += metres;
        if (surface(tags) == Surface::Dirt)
            dirt += metres;
        auto vehicle = mobileProfile(s.mode.isEmpty() ? mode : s.mode);
        mixedProfiles |= vehicle != mobileProfile(mode);
        bool unmatched = tags.has("highway", "unmatched");
        partialRouting |= unmatched;
        bool check = vehicle == "motorcycle" && (unmatched || checkMotor(tags));
        if (check)
            uncertain += metres;
        auto detail = unmatched ? QString("Hors réseau calculé") : details(tags, vehicle == "bicycle");
        if (check)
            detail += " · accès moto à vérifier";
        bool important =
            rows.contains(s.from) && (rows[s.from].turn == "start" || rows[s.from].turn == "stop");
        if (!important && !s.turn.isEmpty())
            setRow(s.from, s.turn);
        QString road = s.ref;
        if (!s.name.isEmpty() && s.name != road)
            road += (road.isEmpty() ? "" : " / ") + s.name;
        if (!rows.contains(s.from) && detail != lastDetail &&
            (check || tags.has("highway", "path") || tags.has("highway", "track") ||
             surface(tags) != Surface::Unknown))
            setRow(s.from, "info", road);
        if (rows.contains(s.from)) {
            Cue &c = rows[s.from];
            if (!road.isEmpty() && !c.text.contains(road))
                c.text += " · " + road;
            if (c.detail.isEmpty())
                c.detail = detail;
            else if (!c.detail.contains(detail))
                c.detail += " · " + detail;
            c.warning |= check;
        }
        if (restricted && (!prev || prev->to != s.from || !view(prev->tags).has("access", "private")))
            warn(s.from, "Accès privé");
        warn(s.from, obstacleName(tags));
        for (auto it = s.points.cbegin(); it != s.points.cend(); ++it) {
            if (it.key() >= 0 && it.key() <= s.to - s.from) {
                auto pointTags = view(*it);
                if (pointTags.has("access", "private")) {
                    privatePoint = true;
                    warn(s.from + it.key(), "Accès privé");
                }
                warn(s.from + it.key(), obstacleName(pointTags));
            }
        }
        lastDetail = detail;
        prev = &s;
    }
    if (partialRouting || mixedProfiles)
        seconds = 0;
    for (auto &cue : rows)
        cues.push_back(std::move(cue));
}
QString Track::privateWarning() const {
    if (!hasPrivateAccess())
        return {};
    QString extent;
    if (privateMetres > 0)
        extent =
            " sur " + (privateMetres >= 1000 ? km(privateMetres) : QString("%1 m").arg(qCeil(privateMetres)));
    return "Accès privé" + extent + " · Autorisation à vérifier.";
}

QString Track::warning() const {
    QStringList list;
    if (hasPrivateAccess())
        list << privateWarning();
    if (!reviewClasses.isEmpty())
        list << "Catégorie à vérifier · " + reviewClasses.join(", ") + ".";
    if (airLine)
        list << "Itinéraire à vol d’oiseau.";
    if (mode == "truck")
        list << "Profil poids lourd par défaut, sans dimensions ni tonnage du véhicule.";
    if (!offsets.empty() && *std::max_element(offsets.begin(), offsets.end()) > 30) {
        QStringList far;
        for (size_t i = 0; i < offsets.size(); ++i)
            if (offsets[i] > 30)
                far << QString("n° %1 à %2 m").arg(i + 1).arg(qRound(offsets[i]));
        list << "Distance des points au réseau · " + far.join(", ") + ".";
    }
    if (partialRouting)
        list << "Certaines portions sont hors du réseau calculé.";
    if (mixedProfiles)
        list << "Profils différents sur la trace. Vérifier les portions conservées.";
    if (mobileProfile(mode) == "motorcycle" || std::any_of(sections.begin(), sections.end(), [](auto &s) {
            return mobileProfile(s.mode) == "motorcycle";
        })) {
        if (uncertain > .1)
            list << "Accès moto incertain sur " + km(uncertain) + ".";
        list << "Vérifier l’ouverture des voies, les arrêtés et les panneaux sur tout le parcours.";
    }
    return list.join(" ");
}
} // namespace offroad
