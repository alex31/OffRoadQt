// SPDX-License-Identifier: GPL-3.0-or-later
#include "trails.h"

namespace offroad {
namespace {
// Première ligne de chaque échelle : donnée absente ou non reconnue.
constexpr TrailClass tracks[] = {
    {"unknown", "G?", "Piste non cotée", "Fermeté du sol inconnue", 0x817059, 3.2, 1.5},
    {"grade1", "G1", "Sol dur", "Souvent revêtu ou très compact", 0x74431f, 0, 0},
    {"grade2", "G2", "Sol ferme", "Gravier ou pierre compactée", 0x92541d, 7, 1.5},
    {"grade3", "G3", "Sol mixte", "Matériaux durs et terre meuble", 0xb3631b, 4, 2.4},
    {"grade4", "G4", "Sol plutôt meuble", "Terre peu renforcée", 0xba481d, 2.3, 2.4},
    {"grade5", "G5", "Sol meuble", "Terrain naturel sans renfort", 0x973b29, 1.2, 2.3},
    {"path", "", "Sentier", "Chemin étroit, praticabilité variable", 0x70442d, 1.5, 2},
    {"bridleway", "", "Chemin équestre", "Voie destinée aux cavaliers", 0x845278, 4, 1.7},
};
constexpr TrailClass mtb[] = {
    {"unknown", "S?", "Non coté", "Difficulté VTT inconnue", 0x927752, 3, 2},
    {"0", "S0", "Très facile", "Sol régulier, peu d’obstacles", 0x167550, 0, 0},
    {"1", "S1", "Facile", "Petites racines et pierres", 0x007e89, 7, 1.2},
    {"2", "S2", "Technique", "Marches, pierres et virages serrés", 0x245eaf, 5, 1.6},
    {"3", "S3", "Difficile", "Blocs, dévers et épingles", 0xc06311, 3.5, 1.8},
    {"4", "S4", "Très difficile", "Pentes raides et gros obstacles", 0xb72d36, 2, 1.5},
    {"5", "S5", "Extrême", "Terrain instable, passages de trial", 0x812d78, 4, 2.5},
    {"6", "S6", "Hors échelle", "Généralement non roulable à VTT", 0x262532, 1.3, 1.7},
};
constexpr TrailClass smoothness[] = {
    {"unknown", "?", "Non renseigné", "État de la surface inconnu", 0x927752, 3, 2},
    {"excellent", "1", "Très lisse", "Surface presque sans défaut", 0x196946, 0, 0},
    {"good", "2", "Lisse", "Petites irrégularités", 0x35803a, 7, 1.2},
    {"intermediate", "3", "Irrégulier", "Petites bosses ou graviers", 0x007e89, 5, 1.5},
    {"bad", "4", "Dégradé", "Trous, pierres ou ornières", 0x245eaf, 4, 1.6},
    {"very_bad", "5", "Très dégradé", "Ornières profondes et bosses", 0xc06311, 3, 1.7},
    {"horrible", "6", "Très accidenté", "Fortes déformations du terrain", 0xb72d36, 2, 1.5},
    {"very_horrible", "7", "Extrêmement accidenté", "Passages très difficiles à franchir", 0x812d78, 4, 2.5},
    {"impassable", "8", "Impraticable", "Signalé infranchissable sur roues", 0x262532, 1.3, 1.7},
};
constexpr TrailClass hiking[] = {
    {"unknown", "T?", "Non coté", "Difficulté à pied inconnue", 0x927752, 3, 2},
    {"strolling", "", "Promenade", "Voie large et régulière", 0x196946, 0, 0},
    {"hiking", "T1", "Randonnée", "Sentier dégagé, obstacles mineurs", 0x35803a, 7, 1.2},
    {"mountain_hiking", "T2", "Montagne", "Sentier parfois raide ou étroit", 0x007e89, 5, 1.5},
    {"demanding_mountain_hiking", "T3", "Montagne exigeante", "Blocs, passages exposés", 0xc06311, 3, 1.7},
    {"alpine_hiking", "T4", "Alpin", "Mains nécessaires par endroits", 0xb72d36, 2, 1.5},
    {"demanding_alpine_hiking", "T5", "Alpin exigeant", "Courtes sections d’escalade", 0x812d78, 4, 2.5},
    {"difficult_alpine_hiking", "T6", "Alpin difficile", "Escalade et forte exposition", 0x262532, 1.3, 1.7},
};
constexpr std::array<TrailGroup, trailScaleCount> groups{{
    {"tracktype", "Pistes et sentiers", "G1 à G5 indiquent la fermeté des pistes, du sol dur au sol meuble.",
     tracks},
    {"mtb:scale", "Difficulté VTT", "Technicité à VTT sur le plat ou en descente, sans cotation moto.", mtb},
    {"smoothness", "État du sol", "Régularité de la surface pour les véhicules à roues.", smoothness},
    {"sac_scale", "Randonnée", "Difficulté à pied selon la cotation alpine suisse (SAC).", hiking},
}};

int classify(const Tags &tags, int type, TrailScale scale) {
    const auto &group = trailGroup(scale);
    const QByteArray value = tags.get(group.key);
    int fallback = scale == TrailScale::Tracks ? type : 0;
    if (value.isEmpty())
        return fallback;
    // Sur certains OBF, plusieurs niveaux sont indiqués. Garder le plus exigeant.
    int result = 0;
    QByteArrayView rest(value);
    while (!rest.isEmpty()) {
        auto split = rest.indexOf(';');
        auto key = (split < 0 ? rest : rest.first(split)).trimmed();
        rest = split < 0 ? QByteArrayView{} : rest.sliced(split + 1);
        if (scale == TrailScale::Mtb && key.size() == 2 && (key.endsWith('+') || key.endsWith('-')))
            key = key.first(1);
        const int end = scale == TrailScale::Tracks ? 6 : int(group.levels.size());
        for (int i = 1; i < end; ++i)
            if (key == group.levels[i].value) {
                result = std::max(result, i);
                break;
            }
    }
    return result ? result : fallback;
}
} // namespace

const TrailGroup &trailGroup(TrailScale scale) {
    return groups.at(int(scale));
}
TrailScale trailScale(QStringView key) {
    for (int i = 0; i < trailScaleCount; ++i)
        if (key == QLatin1StringView(groups[i].key))
            return TrailScale(i);
    return TrailScale::Tracks;
}
static int trailType(QByteArrayView highway) {
    if (highway == "path")
        return 6;
    if (highway == "bridleway")
        return 7;
    return highway == "track" ? 0 : -1;
}
int trailLevel(const Tags &tags, TrailScale scale) {
    auto type = trailType(tags.get("highway"));
    return type < 0 ? -1 : classify(tags, type, scale);
}
TrailGrades::TrailGrades(const Tags &tags) : type(trailType(tags.get("highway"))) {
    if (type >= 0)
        for (int i = 0; i < trailScaleCount; ++i)
            levels[i] = classify(tags, type, TrailScale(i));
}

QPen trailPen(TrailScale scale, int level, double width) {
    const auto &c = trailGroup(scale).levels[level];
    if (scale == TrailScale::Tracks && (level == 6 || level == 7))
        width *= .8;
    QPen pen(QColor::fromRgb(c.color), std::max(1.05, width), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (c.dash > 0) {
        pen.setDashPattern({c.dash, c.gap});
        pen.setCapStyle(Qt::FlatCap);
    }
    return pen;
}

TrailUse TrailRules::use(const TrailGrades &grades) const {
    const int type = grades.type;
    if (type < 0)
        return TrailUse::General;
    // Un sentier peut également porter une balise tracktype. Cumuler la
    // règle de la famille et celle du grade, même s'il n'est pas affiché.
    auto result = type > 0 ? get(TrailScale::Tracks, type) : TrailUse::General;
    for (int i = 0; i < trailScaleCount; ++i) {
        if (result == TrailUse::Excluded)
            break;
        auto choice = get(TrailScale(i), grades.levels[i]);
        if (choice != TrailUse::General)
            result = choice;
    }
    return result;
}

QString TrailRules::reviewLabel(const Tags &tags) const {
    const TrailGrades grades(tags);
    QStringList result;
    auto describe = [&](TrailScale scale, int row) {
        const auto &level = trailGroup(scale).levels[row];
        if (row == 0 && scale != TrailScale::Tracks)
            return QString(trailGroup(scale).title) + " · ?";
        if (scale == TrailScale::Smoothness || !*level.code || row == 0)
            return QString(level.title);
        return QString(level.code);
    };
    if (grades.type > 0 && grades.type != grades.levels[0] &&
        get(TrailScale::Tracks, grades.type) != TrailUse::General)
        result << describe(TrailScale::Tracks, grades.type);
    for (int i = 0; i < trailScaleCount; ++i) {
        auto scale = TrailScale(i);
        int row = grades.levels[i];
        if (get(scale, row) != TrailUse::General || (scale == TrailScale::Mtb && row >= 6) ||
            (scale == TrailScale::Hiking && row >= 4))
            result << describe(scale, row);
    }
    if (result.isEmpty())
        result << describe(TrailScale::Tracks, grades.levels[0]);
    return result.join(" / ");
}

TrailRules TrailRules::forPointedClass(const TrailGrades &grades) const {
    auto copy = *this;
    auto permit = [&](TrailScale scale, int row) {
        if (get(scale, row) == TrailUse::Excluded)
            copy.set(scale, row, TrailUse::Exception);
    };
    if (grades.type > 0)
        permit(TrailScale::Tracks, grades.type);
    for (int i = 0; i < trailScaleCount; ++i)
        permit(TrailScale(i), grades.levels[i]);
    return copy;
}

TrailRules TrailRules::forDrag() const {
    auto copy = *this;
    for (auto &row : copy.rules)
        for (auto &entry : row)
            if (entry == TrailUse::Exception)
                entry = TrailUse::General;
    return copy;
}

QStringList TrailRules::save() const {
    QStringList result;
    for (int i = 0; i < trailScaleCount; ++i) {
        auto &g = groups[i];
        for (int j = 0; j < int(g.levels.size()); ++j) {
            auto state = get(TrailScale(i), j);
            if (state != TrailUse::General)
                result << QString("%1/%2/%3")
                              .arg(g.key, g.levels[j].value, state == TrailUse::Exception ? "drag" : "off");
        }
    }
    return result;
}

TrailRules TrailRules::load(const QStringList &entries) {
    TrailRules result;
    for (const auto &entry : entries) {
        const auto parts = entry.split('/');
        if (parts.size() != 3 || (parts[2] != "off" && parts[2] != "drag"))
            continue;
        auto scale = trailScale(parts[0]);
        const auto &g = trailGroup(scale);
        if (g.key != parts[0])
            continue;
        for (int i = 0; i < int(g.levels.size()); ++i)
            if (g.levels[i].value == parts[1])
                result.set(scale, i, parts[2] == "drag" ? TrailUse::Exception : TrailUse::Excluded);
    }
    return result;
}
} // namespace offroad
