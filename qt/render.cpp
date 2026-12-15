// SPDX-License-Identifier: GPL-3.0-or-later
#include "render.h"
#include <QFontMetricsF>
#include <QPainterPath>
#include <QSet>
#include <QThread>
#include <future>
#include <unordered_set>

namespace offroad {
QBrush privateHatch() {
    // Motif translucide partagé par le fond OBF, les tracés et la légende.
    static const QImage tile = [] {
        QImage pattern(10, 10, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x)
                pattern.setPixel(x, y, qPremultiply(qRgba(202, 23, 41, (x + y) % 10 < 3 ? 210 : 42)));
        return pattern;
    }();
    return QBrush(tile);
}

void View::fit(Bounds b, int padding) {
    if (!b.valid())
        return;
    center = b.center();
    double scale =
        std::min(double(std::max(80, size.width() - padding * 2)) / std::max(1, b.right - b.left),
                 double(std::max(80, size.height() - padding * 2)) / std::max(1, b.bottom - b.top));
    zoom = std::clamp(std::floor((23. + std::log2(scale)) * 4.) / 4., 3., 17.);
}

QFont typeface(int size, QFont::Weight weight) {
    QFont f;
    f.setFamilies({"Lato", "Noto Sans", "DejaVu Sans"});
    f.setPixelSize(size);
    f.setWeight(weight);
    return f;
}

namespace {
constexpr QRgb paper = 0xfff6f4ea, water = 0xff99cee4;
using Poly = QPolygonF;
enum Kind {
    Ground,
    Field,
    Grass,
    Wood,
    Park,
    Stone,
    Town,
    Industrial,
    Pitch,
    Building,
    Lake,
    Waterway,
    Border,
    Rail,
    Foot,
    Trail,
    Trackway,
    Cycle,
    Service,
    Street,
    Tertiary,
    Secondary,
    Primary,
    Motorway,
    Mtb,
    Count
};
struct Shape {
    Poly path;
    std::vector<Poly> holes;
    bool bridge = false, tunnel = false;
    int level = -1;
};
enum TextStyle {
    City,
    TownName,
    Village,
    Suburb,
    Hamlet,
    Locality,
    Peak,
    River,
    Shield,
    RoadName,
    Site,
    Mark
};
struct Label {
    QString text;
    QPointF point;
    TextStyle style;
    double priority;
    double angle = 0, length = 0;
    QString icon;
};

struct CityStyle {
    TextStyle style;
    int z;
};
const QHash<QByteArray, CityStyle> placeTypes{{"country", {City, 2}},
                                              {"city", {City, 3}},
                                              {"town", {TownName, 6}},
                                              {"village", {Village, 9}},
                                              {"hamlet", {Hamlet, 12}},
                                              {"suburb", {Suburb, 12}},
                                              {"neighbourhood", {Locality, 14}},
                                              {"locality", {Locality, 14}},
                                              {"isolated_dwelling", {Locality, 15}},
                                              {"borough", {Suburb, 12}}};

int land(const Tags &tags, int zoom) {
    if (tags.has("building") || tags.has("building:part"))
        return zoom >= 15 ? Building : -1;
    auto natural = tags.get("natural"), use = tags.get("landuse"), fun = tags.get("leisure");
    if (natural == "water" || use == "reservoir" || use == "basin" || tags.has("waterway", "riverbank") ||
        fun == "swimming_pool" || tags.has("water"))
        return Lake;
    if (natural == "wood" || use == "forest")
        return Wood;
    if (natural == "scrub" || natural == "heath" || natural == "grassland" || natural == "wetland" ||
        use == "orchard" || use == "meadow" || use == "vineyard")
        return Grass;
    if (natural == "bare_rock" || natural == "scree" || natural == "rock" || natural == "sand" ||
        natural == "beach")
        return Stone;
    if (fun == "park" || fun == "garden" || fun == "playground" || fun == "golf_course" || use == "grass" ||
        use == "recreation_ground" || use == "cemetery" || use == "allotments")
        return Park;
    if (use == "residential")
        return Town;
    if (use == "industrial" || use == "retail" || use == "commercial" || tags.has("amenity", "parking"))
        return Industrial;
    if (use == "farmland" || use == "farmyard" || use == "greenhouse_horticulture")
        return Field;
    if (fun == "pitch" || fun == "sports_centre")
        return Pitch;
    if (tags.has("highway", "pedestrian") || tags.has("area:highway"))
        return Town;
    return -1;
}
int roadKind(QByteArrayView h, int z, bool trails) {
    if (h == "motorway" || h == "trunk" || h == "motorway_link" || h == "trunk_link")
        return Motorway;
    if (h == "primary" || h == "primary_link")
        return Primary;
    if (h == "secondary" || h == "secondary_link")
        return Secondary;
    if (h == "tertiary" || h == "tertiary_link")
        return z >= 9 ? Tertiary : -1;
    if (h == "unclassified" || h == "residential" || h == "road" || h == "living_street")
        return z >= 11 ? Street : -1;
    if (h == "service")
        return z >= 14 ? Service : -1;
    if (h == "track")
        return z >= (trails ? 12 : 14) ? Trackway : -1;
    if (h == "path" || h == "bridleway")
        return z >= (trails ? 12 : 15) ? Trail : -1;
    if (h == "cycleway")
        return z >= 13 ? Cycle : -1;
    if (h == "footway" || h == "pedestrian" || h == "steps")
        return z >= 15 ? Foot : -1;
    return -1;
}
int lineKind(const Tags &tags, int z, bool trails) {
    auto h = tags.get("highway");
    if (!h.isEmpty())
        return roadKind(h, z, trails);
    auto w = tags.get("waterway");
    if (w == "river" || w == "canal" || (w == "stream" && z >= 12) || (w == "ditch" && z >= 15))
        return Waterway;
    if (tags.has("railway", "rail") || (z >= 14 && tags.has("railway", "tram")))
        return Rail;
    if (tags.has("boundary", "administrative") && tags.get("admin_level").toInt() <= 6)
        return Border;
    return -1;
}
struct Palette {
    QColor fill, edge;
    double w = 0;
    QList<qreal> dash;
};

class Drawing {
    View v;
    int z;
    QPointF center;
    double scale;
    QPainter &p;
    const Stop &cancel;
    std::vector<Shape> layers[Count];
    std::vector<Label> labels;
    std::vector<DrawnTrail> trails;
    std::vector<QPainterPath> privateAreas;
    std::vector<Poly> privateWays;
    std::vector<QPointF> privatePoints;
    std::vector<Poly> sea;
    std::unordered_set<quint64> seen;
    bool openWater = false;
    bool overlay = false;
    bool canceled() const { return cancel && cancel(); }
    QPointF point(XY a) const { return v.middle() + (a.point() - center) * scale; }
    Poly poly(const std::vector<XY> &line) const {
        Poly q;
        q.reserve(qsizetype(line.size()));
        for (auto pt : line) {
            QPointF next = point(pt);
            if (q.isEmpty() || (q.last() - next).manhattanLength() > .45)
                q << next;
        }
        return q;
    }
    void add(const Feature &f);
    void paintTrailOverlay(QImage &base, QImage &alternate);
    void pointLabel(const Feature &f, QPointF pos);
    void lineLabel(const Feature &f, const Poly &path, int kind);
    void areas();
    void ocean();
    void paintRoads(QImage &image);
    void paintPrivateAccess(QPainter &p);
    void roads(QPainter &p, int first = Border, int end = Count, int from = 0, int to = 0) const;
    void text(QPainter &p);

  public:
    Drawing(View view, QPainter &painter, const Stop &token, bool onlyTrails = false)
        : v(view), z(int(std::floor(view.zoom + .15))), center(v.center.point()), scale(pixels(view.zoom)),
          p(painter), cancel(token), overlay(onlyTrails) {}
    void paint(const Atlas &atlas, MapImage &map, Drawing *extra = nullptr, const QImage *partial = nullptr);
};

void Drawing::pointLabel(const Feature &f, QPointF pos) {
    auto it = placeTypes.constFind(f.tags.get("place"));
    if (it != placeTypes.cend() && z >= it->z && !f.name.isEmpty()) {
        int pop = f.tags.get("population_rounded").toInt();
        labels.push_back({f.name, pos, it->style, 1000. - it->style * 70 + std::log(1. + pop), 0, 0, {}});
    } else if (z >= 11 && f.tags.has("natural", "peak") && !f.name.isEmpty()) {
        QString ele = f.elevation.isEmpty() ? QString() : " · " + f.elevation + " m";
        labels.push_back({f.name + ele, pos, Peak, 470, 0, 0, "▲"});
    } else if (v.trails && z >= 15 && ford(f.tags)) {
        labels.push_back({"Gué", pos, Mark, 950, 0, 0, "!"});
    } else if (v.trails && z >= 17 && (f.tags.has("barrier", "gate") || f.tags.has("barrier", "lift_gate"))) {
        labels.push_back({"", pos, Mark, 490, 0, 0, "×"});
    } else if (z >= 15 && f.tags.has("amenity", "drinking_water")) {
        labels.push_back({"", pos, Mark, 560, 0, 0, "E"});
    } else if (z >= 14 && !f.name.isEmpty() &&
               (f.tags.has("historic", "castle") || f.tags.has("tourism", "viewpoint") ||
                f.tags.has("tourism", "alpine_hut") || f.tags.has("tourism", "camp_site") ||
                f.tags.has("historic", "monument") ||
                (z >= 16 &&
                 (f.tags.has("amenity", "place_of_worship") || f.tags.has("tourism", "museum"))))) {
        labels.push_back({f.name, pos, Site, 370, 0, 0, "◆"});
    }
}
void Drawing::lineLabel(const Feature &f, const Poly &path, int kind) {
    if (path.size() < 2)
        return;
    bool shield = kind >= (z < 10 ? Primary : Tertiary) && kind <= Motorway && !f.ref.isEmpty() && z < 16;
    bool river = kind == Waterway;
    if (!shield && (f.name.isEmpty() || (river ? z < 12 : z < (kind >= Tertiary ? 13 : 15))))
        return;
    if (!river && (kind < Trail || kind > Motorway))
        return;
    QString value = (shield ? f.ref.section(';', 0, 0) : f.name).simplified();
    if (value.isEmpty() || value.size() > 54)
        return;
    // Choisir une portion assez droite et visible, sans poser le texte à l'envers.
    const double need = shield ? 38. : value.size() * (z >= 16 ? 6.2 : 5.8) + 16.;
    double best = 1.e30, angle = 0;
    QPointF chosen;
    auto bounds = QRectF(QPointF(), v.size).adjusted(20, 14, -20, -14);
    for (int i = 0; i < path.size() - 1;) {
        int j = i;
        double len = 0;
        while (j + 1 < path.size() && len < need) {
            len += QLineF(path[j], path[j + 1]).length();
            ++j;
        }
        QLineF segment(path[i], path[j]);
        if (len >= need && (shield || segment.length() > .945 * len)) {
            auto mid = segment.center();
            if (!bounds.contains(mid) && segment.length() > need * 2)
                mid =
                    segment.pointAt(std::clamp(QPointF::dotProduct(v.middle() - path[i], path[j] - path[i]) /
                                                   (segment.length() * segment.length()),
                                               .1, .9));
            double d = (mid - v.middle()).manhattanLength();
            if (bounds.contains(mid) && d < best) {
                best = d;
                chosen = mid;
                angle = std::remainder(-segment.angle(), 180.);
            }
        }
        i += std::max(1, (j - i) / 3);
    }
    if (best >= 1.e30)
        return;
    labels.push_back({value,
                      chosen,
                      shield  ? Shield
                      : river ? River
                              : RoadName,
                      (shield  ? 570.
                       : river ? 350.
                               : 220.) +
                          kind - best * .015,
                      shield ? 0. : angle,
                      need,
                      {}});
}
void Drawing::add(const Feature &f) {
    if (overlay && !f.tags.has("access", "private")) {
        if (!v.trails)
            return;
        auto h = f.tags.get("highway");
        if (h != "track" && h != "path" && h != "bridleway" && !f.tags.has("route_mtb"))
            return;
    }
    if (f.line.size() > 1 && f.tags.has("natural", "coastline")) {
        Poly polyline;
        for (auto xy : f.line)
            polyline << point(xy);
        sea.push_back(std::move(polyline));
        return;
    }
    if (f.id && !seen.insert(f.id).second)
        return;
    bool restricted = !v.overview && z >= 12 && f.tags.has("access", "private");
    if (f.line.size() == 1) {
        if (restricted && z >= 15)
            privatePoints.push_back(point(f.line.front()));
        if (!v.overview && !overlay)
            pointLabel(f, point(f.line.front()));
        return;
    }
    bool closed = f.line.size() >= 4 && f.line.front() == f.line.back();
    // Un chemin fermé peut être une boucle. Remplir uniquement les surfaces
    // déclarées comme telles par l'OBF, en préservant les contours intérieurs.
    const bool site =
        restricted && closed && !f.tags.has("highway") && !f.tags.has("area", "no") &&
        (f.tags.has("landuse") || f.tags.has("leisure") || f.tags.has("amenity") || f.tags.has("building"));
    if (restricted && (f.area || (closed && f.tags.has("area", "yes")) || site)) {
        QPainterPath area;
        area.setFillRule(Qt::OddEvenFill);
        area.addPolygon(poly(f.line));
        area.closeSubpath();
        for (const auto &hole : f.holes) {
            area.addPolygon(poly(hole));
            area.closeSubpath();
        }
        if (area.boundingRect().width() > 4 && area.boundingRect().height() > 4)
            privateAreas.push_back(std::move(area));
    } else if (restricted && f.tags.has("highway"))
        privateWays.push_back(poly(f.line));
    if (overlay && (!v.trails || !f.tags.has("highway")))
        return;
    int k = (f.area || closed) ? land(f.tags, z) : -1;
    const bool isArea = k >= 0;
    if (!isArea)
        k = lineKind(f.tags, z, v.trails);
    if (k < 0)
        return;
    Poly path = poly(f.line);
    if (path.size() < 2)
        return;
    if (isArea) {
        auto rect = path.boundingRect();
        if (rect.width() < .6 || rect.height() < .6 || path.size() < 3)
            return;
        if (!overlay && !v.overview && z >= 13 && !f.name.isEmpty())
            pointLabel(f, rect.center());
        if (!v.overview && k == Lake && !f.name.isEmpty() && rect.width() > 130 && rect.height() > 50)
            labels.push_back({f.name, rect.center(), River, 320, 0, 0, {}});
    } else {
        if (!v.overview && !overlay)
            lineLabel(f, path, k);
        if (v.trails && v.scale == TrailScale::Tracks && z >= 12 && f.tags.has("route_mtb"))
            layers[Mtb].push_back({path, {}});
        if (restricted && z >= 15 && f.tags.has("highway")) {
            labels.push_back({"Accès privé", path[path.size() / 2], Mark, 610, 0, 0, "!"});
        } else if (!v.overview && v.trails && z >= 15 && (k == Trail || k == Trackway)) {
            if (prohibited(f.tags.get("access")))
                labels.push_back({"Accès limité", path[path.size() / 2], Mark, 540, 0, 0, "!"});
            else if (prohibited(f.tags.get("motor_vehicle")) || prohibited(f.tags.get("motorcycle")))
                labels.push_back({"Accès moteur limité", path[path.size() / 2], Mark, 540, 0, 0, "!"});
            else if (z >= 16 && f.tags.has("surface")) {
                auto name = surfaceLabel(f.tags);
                if (name != "sol inconnu")
                    labels.push_back({name, path[path.size() / 2], Locality, 105, 0, 0, {}});
            }
        }
    }
    Shape shape{std::move(path), {}, f.tags.has("bridge", "yes"), f.tags.has("tunnel", "yes")};
    if (v.trails && (k == Trail || k == Trackway)) {
        if (v.overview)
            shape.level = trailLevel(f.tags, v.scale);
        else {
            DrawnTrail item{shape.path, TrailGrades(f.tags), f.tags.has("route_mtb"), restricted};
            shape.level = item.grades.levels[int(v.scale)];
            trails.push_back(std::move(item));
        }
    }
    for (auto &hole : f.holes)
        shape.holes.push_back(poly(hole));
    layers[k].push_back(std::move(shape));
}

void Drawing::paintPrivateAccess(QPainter &p) {
    p.save();
    const auto pattern = privateHatch();
    p.setPen(QPen(QColor(186, 19, 37, 190), 1.25));
    p.setBrush(pattern);
    for (const auto &area : privateAreas)
        p.drawPath(area);
    for (auto pt : privatePoints)
        p.drawEllipse(pt, 8, 8);
    // Une ligne seule indique un accès privé sans décrire de parcelle.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pattern, std::clamp(7. + (v.zoom - 12) * 2.5, 7., 21.), Qt::SolidLine, Qt::RoundCap,
                  Qt::RoundJoin));
    for (const auto &way : privateWays)
        p.drawPolyline(way);
    p.restore();
}

void Drawing::ocean() {
    // Les lignes OSM sont orientées mer à droite. Balayer les bords réels à chaque rangée.
    if (sea.empty()) {
        if (openWater)
            p.fillRect(QRectF(QPointF(), v.size), QColor(water));
        return;
    }
    using Crossing = std::pair<double, bool>;
    std::vector<std::vector<Crossing>> rows(size_t(v.size.height()));
    for (auto &path : sea)
        for (int i = 1; i < path.size(); ++i) {
            QPointF a = path[i - 1], b = path[i];
            if (a.y() == b.y())
                continue;
            int low = std::max(0, int(std::ceil(std::min(a.y(), b.y()) - .5)));
            int high = std::min(v.size.height(), int(std::ceil(std::max(a.y(), b.y()) - .5)));
            for (int y = low; y < high; ++y)
                rows[y].emplace_back(a.x() + (b.x() - a.x()) * (y + .5 - a.y()) / (b.y() - a.y()),
                                     b.y() > a.y());
        }
    p.setRenderHint(QPainter::Antialiasing, false);
    bool previous = openWater;
    auto centerWater = [&](auto &row) {
        bool ocean = row.front().second;
        for (auto [x, left] : row) {
            if (x > v.size.width() * .5)
                break;
            ocean = !left;
        }
        return ocean;
    };
    for (auto &row : rows)
        if (!row.empty()) {
            std::sort(row.begin(), row.end());
            previous = centerWater(row);
            break;
        }
    for (int y = 0; y < int(rows.size()); ++y) {
        auto &row = rows[y];
        std::sort(row.begin(), row.end());
        double start = 0;
        bool ocean = row.empty() ? previous : row.front().second;
        for (auto [x, left] : row) {
            x = std::clamp(x, 0., double(v.size.width()));
            if (ocean)
                p.fillRect(QRectF(start, y, x - start, 1), QColor(water));
            start = x;
            ocean = !left;
        }
        if (ocean)
            p.fillRect(QRectF(start, y, v.size.width() - start, 1), QColor(water));
        if (!row.empty())
            previous = centerWater(row);
    }
    p.setRenderHint(QPainter::Antialiasing);
}
void Drawing::areas() {
    const QColor fill[] = {QColor(paper),     QColor("#f0edd6"), QColor("#dce8c2"), QColor("#bcdab6"),
                           QColor("#c4e3ba"), QColor("#e7e1d6"), QColor("#eceae5"), QColor("#e7e5e6"),
                           QColor("#b3dcb2"), QColor("#dbd6cd"), QColor(water)};
    for (int k = Ground; k <= Lake; ++k) {
        if (k == Lake) {
            // Les lignes hydrologiques se prolongent parfois au milieu des lacs.
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor("#82c3df"), std::max(.85, .30 * (v.zoom - 10.)), Qt::SolidLine, Qt::RoundCap,
                          Qt::RoundJoin));
            for (auto &shape : layers[Waterway])
                p.drawPolyline(shape.path);
        }
        if (canceled())
            return;
        p.setBrush(fill[k]);
        p.setPen(Qt::NoPen);
        if (k == Building && z >= 16)
            p.setPen(QPen(QColor("#c9c4ba"), .65));
        if (k == Lake)
            p.setPen(QPen(QColor(water), 1.2));
        for (auto &shape : layers[k]) {
            if (shape.holes.empty())
                p.drawPolygon(shape.path);
            else {
                QPainterPath area;
                area.addPolygon(shape.path);
                for (auto &h : shape.holes)
                    area.addPolygon(h);
                p.drawPath(area);
            }
        }
    }
}

// Réserver des cœurs pour les calculs d'itinéraire et la fenêtre.
// Chaque peintre intervient sur des lignes physiques disjointes.
template <class Job> void paintBands(int height, bool parallel, const Job &paint) {
    const int count =
        parallel ? std::max(1, std::min({6, QThread::idealThreadCount() / 2, height / 160})) : 1;
    auto stripe = [&](int i) { paint(i * height / count, (i + 1) * height / count); };
    std::vector<std::future<void>> tasks;
    for (int i = 1; i < count; ++i)
        tasks.emplace_back(std::async(std::launch::async, stripe, i));
    stripe(0);
    for (auto &task : tasks)
        task.get();
}

void Drawing::paintRoads(QImage &image) {
    // Une fois la couche Pistes masquée, la carte OSM garde ses chemins ordinaires.
    // Les traits fins restent sur le peintre principal pour préserver les arrondis.
    roads(p, Border, Trail);
    const int first = v.trails ? Cycle : Trail;
    if (v.zoom < 13 || v.dpr < 1 || v.overview) {
        roads(p, first, Mtb);
        return;
    }
    if (canceled())
        return;

    // Le clip est posé en pixels physiques avant la mise à l'échelle.
    // L'origine commune conserve les arrondis et les tirets aux raccords.
    p.end();
    auto *bits = image.bits();
    const auto stride = image.bytesPerLine();
    const int width = image.width(), height = image.height();
    paintBands(height, true, [=, this](int from, int to) {
        QImage canvas(bits, width, height, stride, QImage::Format_ARGB32_Premultiplied);
        QPainter pen(&canvas);
        pen.setClipRect(QRect(0, from, width, to - from));
        pen.scale(v.dpr, v.dpr);
        pen.setRenderHint(QPainter::Antialiasing);
        roads(pen, first, Mtb, from, to);
    });
    p.begin(&image);
    p.setRenderHint(QPainter::Antialiasing);
}
void Drawing::roads(QPainter &p, int first, int end, int from, int to) const {
    // Demi-largeur maximale d’une autoroute, contour et anticrénelage inclus.
    const double top = from / v.dpr - 8, bottom = to / v.dpr + 8;
    double major = std::clamp(.65 * (v.zoom - 8.), .9, 7.);
    double minor = std::clamp(.56 * (v.zoom - 10.), .65, 5.);
    double track = std::clamp(.45 * (v.zoom - 10.), 1.2, 3.8);
    auto style = [&](int k) -> Palette {
        const QColor white("#fffffd"), outline("#cec8bc");
        switch (k) {
        case Border:
            return {QColor(111, 86, 163, 130), {}, 1.35, {6, 6}};
        case Rail:
            return {QColor("#fffdf8"), QColor("#a69fa2"), 1.15, {4, 5}};
        case Foot:
            return {QColor("#ad9685"), {}, .9, {1, 2.4}};
        case Trail:
            return {QColor("#a79784"), v.trails ? QColor("#fffbef") : QColor(), track * .8, {2.4, 2.4}};
        case Trackway:
            return {QColor("#a79784"), QColor("#fffbef"), track, {4, 2}};
        case Cycle:
            return {QColor("#529e99"), {}, track * .76, {3, 2}};
        case Service:
            return {white, outline, std::max(1., minor * .67), {}};
        case Street:
            return {white, outline, minor * 1.25, {}};
        case Tertiary:
            return {QColor("#fffdf4"), QColor("#c9beab"), major * 1.06, {}};
        case Secondary:
            return {QColor("#ffedb4"), QColor("#d6be8f"), major * 1.18, {}};
        case Primary:
            return {QColor("#ffd38b"), QColor("#dcad70"), major * 1.28, {}};
        case Motorway:
            return {QColor("#f5a078"), QColor("#d48967"), major * 1.45, {}};
        default:
            return {QColor("#008c75"), {}, track * 1.35, {1.8, 4.3}};
        }
    };
    std::vector<QPen> pens;
    if (v.trails && first <= Trackway && end > Trail) {
        for (int i = 0; i < int(trailGroup(v.scale).levels.size()); ++i)
            pens.push_back(trailPen(v.scale, i, track));
    }
    p.setBrush(Qt::NoBrush);
    for (int k = first; k < end; ++k) {
        // Le rappel d’annulation reste sur le fil appelant (bande zéro).
        if (from == 0 && canceled())
            return;
        auto pal = style(k);
        for (bool outer : {true, false}) {
            if (outer && !pal.edge.isValid())
                continue;
            QPen pen(outer ? pal.edge : pal.fill, outer ? pal.w + (z >= 14 ? 1.65 : 1.05) : pal.w,
                     Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            if (!outer && !pal.dash.empty()) {
                pen.setDashPattern(pal.dash);
                pen.setCapStyle(Qt::FlatCap);
            }
            p.setPen(pen);
            for (const auto &shape : layers[k]) {
                if (to) {
                    const auto bounds = shape.path.boundingRect();
                    if (bounds.bottom() < top || bounds.top() > bottom)
                        continue;
                }
                if (!outer && shape.level >= 0)
                    p.setPen(pens[shape.level]);
                if (shape.tunnel)
                    p.setOpacity(.52);
                p.drawPolyline(shape.path);
                if (shape.tunnel)
                    p.setOpacity(1.);
            }
        }
    }
}

void Drawing::text(QPainter &p) {
    std::stable_sort(labels.begin(), labels.end(), [](auto &a, auto &b) { return a.priority > b.priority; });
    std::vector<QRectF> busy;
    QHash<QString, QPointF> drawn;
    p.setRenderHint(QPainter::TextAntialiasing);
    int total = 0;
    for (auto &label : labels) {
        if (!(total++ % 512) && canceled())
            return;
        auto pos = label.point;
        if (pos.x() < -5 || pos.y() < -5 || pos.x() > v.size.width() + 5 || pos.y() > v.size.height() + 5)
            continue;
        auto style = label.style;
        if (label.text.size() > 55)
            continue;
        if (drawn.contains(label.text) &&
            (pos - drawn[label.text]).manhattanLength() < (label.text.isEmpty() ? 86. : 460.))
            continue;
        int px = 12;
        QColor ink("#334337");
        QFont::Weight weight = QFont::DemiBold;
        switch (style) {
        case City:
            px = z < 9 ? 17 : 21;
            weight = QFont::Bold;
            break;
        case TownName:
            px = z < 11 ? 14 : 17;
            weight = QFont::Bold;
            break;
        case Village:
            px = z < 11 ? 12 : 15;
            break;
        case Suburb:
            px = 13;
            ink = QColor("#6c6d62");
            break;
        case Hamlet:
            px = 13;
            break;
        case Locality:
            px = 11;
            ink = QColor("#676a54");
            break;
        case Peak:
        case Site:
            px = 12;
            ink = QColor("#765842");
            break;
        case River:
            px = 12;
            ink = QColor("#247791");
            break;
        case RoadName:
            px = z >= 16 ? 12 : 11;
            ink = QColor("#5c5b51");
            weight = QFont::Medium;
            break;
        case Shield:
            px = 11;
            ink = QColor("#70512c");
            weight = QFont::Bold;
            break;
        case Mark:
            px = 11;
            ink = QColor("#904722");
            break;
        }
        QFont face = typeface(px, weight);
        if (style == River || style == Peak || style == Locality)
            face.setItalic(true);
        if (style == Suburb)
            face.setLetterSpacing(QFont::AbsoluteSpacing, 1.3);
        QFontMetricsF metrics(face);
        auto width = metrics.horizontalAdvance(label.text);
        if (style == RoadName && width > label.length)
            continue;
        double iconSpace = !label.icon.isEmpty() ? (width > 0 ? 20. : 16.) : 0.;
        QRectF box(-(width + iconSpace) / 2 - 4, -px * .65 - 2, width + iconSpace + 8, px * 1.3 + 4);
        QTransform transform;
        transform.translate(pos.x(), pos.y());
        transform.rotate(label.angle);
        auto area = transform.mapRect(box).adjusted(-3, -2, 3, 2);
        if (std::any_of(busy.cbegin(), busy.cend(), [&](auto &r) { return r.intersects(area); }))
            continue;
        busy.push_back(area);
        drawn[label.text] = pos;
        p.save();
        p.translate(pos);
        p.rotate(label.angle);
        if (style == Shield) {
            p.setBrush(QColor("#fff4d2"));
            p.setPen(QPen(QColor("#cba866"), .85));
            p.drawRoundedRect(box, 4, 4);
        }
        if (!label.icon.isEmpty()) {
            QPointF pt(box.x() + 12, 0);
            p.setBrush(label.icon == "E" ? QColor("#298bb1") : ink);
            p.setPen(QPen(Qt::white, 1.4));
            p.drawEllipse(pt, 7.6, 7.6);
            p.setFont(typeface(10, QFont::Bold));
            p.setPen(Qt::white);
            p.drawText(QRectF(pt.x() - 7, pt.y() - 7, 14, 14), Qt::AlignCenter, label.icon);
        }
        if (!label.text.isEmpty()) {
            QPainterPath outline;
            outline.addText({box.x() + 4 + iconSpace, (metrics.ascent() - metrics.descent()) * .5}, face,
                            label.text);
            if (style != Shield)
                p.strokePath(outline, QPen(QColor(255, 255, 252, 226), style == RoadName ? 2.45 : 3.3,
                                           Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.fillPath(outline, ink);
        }
        p.restore();
    }
}

void Drawing::paintTrailOverlay(QImage &base, QImage &alternate) {
    p.setRenderHint(QPainter::Antialiasing);
    auto annotations = [&](QPainter &target) {
        target.setRenderHint(QPainter::Antialiasing);
        paintPrivateAccess(target);
        text(target);
    };
    if (!v.trails || (layers[Trail].empty() && layers[Trackway].empty() && layers[Mtb].empty())) {
        if (!v.overview)
            annotations(p);
        return;
    }
    // Les liserés, les tirets et les itinéraires VTT forment une seule couche.
    // Les accès privés et les textes au premier plan conservent leur opacité.
    QImage fixed;
    if (!v.overview &&
        (!labels.empty() || !privateAreas.empty() || !privateWays.empty() || !privatePoints.empty())) {
        fixed = QImage(base.size(), QImage::Format_ARGB32_Premultiplied);
        if (fixed.isNull())
            throw Error("Taille de la couche des pistes invalide.");
        fixed.setDevicePixelRatio(v.dpr);
        fixed.fill(Qt::transparent);
        QPainter symbols(&fixed);
        annotations(symbols);
    }
    if (canceled())
        return;
    alternate = QImage(base.size(), base.format());
    if (alternate.isNull())
        throw Error("Mémoire insuffisante pour les pistes.");
    alternate.setDevicePixelRatio(v.dpr);
    p.end();
    QImage strokes(base.size(), QImage::Format_ARGB32_Premultiplied);
    if (strokes.isNull())
        throw Error("Taille de la couche des pistes invalide.");
    auto *bits = base.bits(), *other = alternate.bits(), *inkBits = strokes.bits();
    const auto stride = base.bytesPerLine(), strideOther = alternate.bytesPerLine();
    const auto inkStride = strokes.bytesPerLine();
    const int width = base.width(), height = base.height();
    const auto *labelsBits = fixed.constBits();
    const auto labelsStride = fixed.bytesPerLine();
    const auto format = base.format();
    // Une même origine pour tous les peintres préserve la phase des pointillés.
    // Les deux niveaux sont composés à partir des mêmes pixels de piste.
    paintBands(height, !v.overview && v.zoom >= 13 && v.dpr >= 1, [=, this](int from, int to) {
        QImage canvas(bits + from * stride, width, to - from, stride, format);
        QImage dim(other + from * strideOther, width, to - from, strideOther, format);
        QImage ink(inkBits + from * inkStride, width, to - from, inkStride,
                   QImage::Format_ARGB32_Premultiplied);
        ink.fill(Qt::transparent);
        {
            QImage full(inkBits, width, height, inkStride, QImage::Format_ARGB32_Premultiplied);
            QPainter lines(&full);
            lines.setClipRect(QRect(0, from, width, to - from));
            lines.scale(v.dpr, v.dpr);
            lines.setRenderHint(QPainter::Antialiasing);
            roads(lines, Trail, Trackway + 1, from, to);
            roads(lines, Mtb, Count, from, to);
        }
        auto stamp = [&](QImage &image, bool subdued) {
            QPainter out(&image);
            if (subdued) {
                // Copier aussi les pixels transparents de la surcouche Tracestrack.
                out.setCompositionMode(QPainter::CompositionMode_Source);
                out.drawImage(0, 0, canvas);
                out.setCompositionMode(QPainter::CompositionMode_SourceOver);
            }
            out.setOpacity(layerOpacity(subdued));
            out.drawImage(0, 0, ink);
            if (labelsBits) {
                out.setOpacity(1.);
                QImage symbols(labelsBits + from * labelsStride, width, to - from, labelsStride,
                               QImage::Format_ARGB32_Premultiplied);
                out.drawImage(0, 0, symbols);
            }
        };
        stamp(dim, true);
        stamp(canvas, false);
    });
    p.begin(&base);
    p.setRenderHint(QPainter::Antialiasing);
}

void Drawing::paint(const Atlas &atlas, MapImage &map, Drawing *extra, const QImage *partial) {
    auto region = v.bounds().expanded(24. / scale);
    for (bool base : {false, true}) {
        if (canceled())
            return;
        if (base && map.detailed && z >= 11)
            continue;
        for (auto &m : atlas.files) {
            if (m->basemap != base || (!base && z < 9))
                continue;
            for (auto &level : m->levels) {
                if (level.minZoom > z || level.maxZoom < z || !level.box.intersects(region))
                    continue;
                for (auto &b : level.blocks) {
                    if (!b.box.intersects(region))
                        continue;
                    if (canceled())
                        return;
                    Obf::features(b, region, [&](Feature &&f) {
                        ++map.objects;
                        if (!base)
                            map.detailed = true;
                        add(f);
                        if (extra)
                            extra->add(f);
                    });
                }
            }
        }
        if (map.detailed && z >= 9)
            break;
    }
    if (extra && !partial)
        extra->paintTrailOverlay(map.trailOverlay, map.alternateOverlay);
    if (overlay) {
        paintTrailOverlay(map.image, map.alternateImage);
        map.trails = std::move(trails);
        return;
    }
    // Deux départements peuvent contenir des versions simplifiées différentes
    // du même littoral. Aux échelles régionales, utiliser le contour mondial
    // continu quand il est disponible.
    for (auto &m : atlas.files)
        if (m->basemap)
            for (auto &level : m->levels) {
                if (level.minZoom > z || level.maxZoom < z)
                    continue;
                openWater = std::any_of(level.oceans.begin(), level.oceans.end(),
                                        [&](Bounds b) { return b.contains(v.center); });
                if (z <= 11 && map.detailed && !sea.empty()) {
                    std::vector<Poly> coast;
                    for (auto &b : level.blocks)
                        if (b.box.intersects(region)) {
                            if (canceled())
                                return;
                            Obf::features(b, region, [&](Feature &&f) {
                                if (!f.tags.has("natural", "coastline"))
                                    return;
                                auto &line = coast.emplace_back();
                                for (auto xy : f.line)
                                    line << point(xy);
                            });
                        }
                    if (!coast.empty())
                        sea = std::move(coast);
                }
            }
    p.setRenderHint(QPainter::Antialiasing);
    ocean();
    areas();
    paintRoads(map.image);
    if (partial) {
        // La même couche de pistes couvre la feuille et les bords OSM sans
        // être dessinée deux fois hors de l’emprise de la feuille.
        if (!v.overview)
            text(p);
        p.drawImage(QPointF(), *partial);
        extra->paintTrailOverlay(map.image, map.alternateImage);
    } else {
        paintTrailOverlay(map.image, map.alternateImage);
    }
    map.trails = std::move(trails);
}
} // namespace

void MapImage::setSubdued(bool on) {
    if (subdued == on)
        return;
    if (!alternateImage.isNull())
        image.swap(alternateImage);
    if (!alternateOverlay.isNull())
        trailOverlay.swap(alternateOverlay);
    subdued = on;
}

QString MapImage::trailInfo(QPointF at, const TrailRules &rules) const {
    // On interroge la géométrie effectivement dessinée sans rouvrir les OBF.
    const DrawnTrail *closest = nullptr;
    double best = 7.;
    for (const auto &trail : trails) {
        if (!trail.path.boundingRect().adjusted(-best, -best, best, best).contains(at))
            continue;
        for (qsizetype i = 1; i < trail.path.size(); ++i) {
            auto a = trail.path[i - 1], delta = trail.path[i] - a;
            auto n = QPointF::dotProduct(delta, delta);
            if (n == 0)
                continue;
            auto f = std::clamp(QPointF::dotProduct(at - a, delta) / n, 0., 1.);
            auto d = QLineF(at, a + delta * f).length();
            if (d < best) {
                best = d;
                closest = &trail;
            }
        }
    }
    if (!closest)
        return {};
    QStringList text;
    const auto &grades = closest->grades;
    if (grades.type > 0 && grades.type != grades.levels[0])
        text << trailGroup(TrailScale::Tracks).levels[grades.type].title;
    for (int i = 0; i < trailScaleCount; ++i) {
        auto level = grades.levels[i];
        if (level == 0 && i != 0 && i != int(view.scale))
            continue;
        const auto &group = trailGroup(TrailScale(i));
        const auto &mark = group.levels[level];
        QString prefix = i == 0 ? QString() : QString::fromUtf8(group.title) + " · ";
        if (*mark.code)
            prefix += QString::fromUtf8(mark.code) + "  ";
        text << prefix + mark.title;
    }
    if (closest->mtb)
        text << "Itinéraire VTT";
    if (closest->privateAccess)
        text << "Accès privé · Autorisation à vérifier";
    if (rules.use(grades) == TrailUse::Excluded)
        text << "Chemin décoché pour ce profil · Exclu de tous les calculs";
    return text.join('\n');
}

MapImage render(const Atlas &atlas, View view, const Stop &cancel, Backdrop backdrop, bool separateTrails) {
    MapImage result;
    result.view = view;
    try {
        const bool external = !backdrop.image.isNull();
        const bool partial = external && backdrop.partial;
        if (external && !partial) {
            result.image = std::move(backdrop.image);
        } else {
            result.image = QImage(view.size * view.dpr, QImage::Format_ARGB32_Premultiplied);
            result.image.setDevicePixelRatio(view.dpr);
            result.image.fill(paper);
        }
        result.credit = std::move(backdrop.credit);
        result.backgroundNote = std::move(backdrop.note);
        result.backgroundObjects = backdrop.objects;
        if (result.image.isNull())
            throw Error("Taille de la carte invalide.");
        QPainter painter(&result.image);
        Drawing drawing(view, painter, cancel, external && !partial);
        if (partial) {
            Drawing extra(view, painter, cancel, true);
            drawing.paint(atlas, result, &extra, &backdrop.image);
        } else if (separateTrails && !atlas.files.empty() && view.zoom >= 11.85) {
            // Le réseau n'est lu qu'une fois par cadrage. La carte OBF reste sous les
            // tuiles manquantes et ses chemins passent au-dessus des tuiles reçues.
            result.trailOverlay = QImage(result.image.size(), QImage::Format_ARGB32_Premultiplied);
            if (result.trailOverlay.isNull())
                throw Error("Taille de la couche des pistes invalide.");
            result.trailOverlay.setDevicePixelRatio(view.dpr);
            result.trailOverlay.fill(Qt::transparent);
            QPainter p(&result.trailOverlay);
            Drawing extra(view, p, cancel, true);
            drawing.paint(atlas, result, &extra);
        } else
            drawing.paint(atlas, result);
    } catch (const std::exception &e) {
        result.error = QString::fromUtf8(e.what());
    }
    return result;
}

void trace(QPainter &p, const View &view, const Track &track, TraceDisplay display, QColor color,
           const std::vector<QRgb> &colors) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    std::vector<Poly> strokes;
    for (const auto &pt : track.points) {
        if (strokes.empty() || pt.newPart)
            strokes.emplace_back();
        strokes.back() << view.screen(project(pt.geo));
    }
    // Les segments routés portent leurs propres balises, même à faible zoom
    // ou lorsque la couche OBF visible omet certains chemins.
    if (track.hasPrivateAccess()) {
        const auto pattern = privateHatch();
        const QPen corridor(pattern, 25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        for (const auto &s : track.sections) {
            if (offroad::view(s.tags).has("access", "private")) {
                Poly path;
                for (int i = s.from; i <= s.to; ++i)
                    path << view.screen(project(track.points[i].geo));
                p.setPen(corridor);
                p.drawPolyline(path);
            }
            for (auto it = s.points.cbegin(); it != s.points.cend(); ++it) {
                if (it.key() < 0 || it.key() > s.to - s.from || !offroad::view(*it).has("access", "private"))
                    continue;
                p.setPen(QPen(QColor("#b51229"), 1.7));
                p.setBrush(pattern);
                p.drawEllipse(view.screen(project(track.points[s.from + it.key()].geo)), 13, 13);
            }
        }
        p.setBrush(Qt::NoBrush);
    }
    if (display == TraceDisplay::Original) {
        // Le fond de comparaison n'est pas un deuxième parcours à suivre.
        // Réserver les flèches à la proposition et garder les accès privés.
        for (auto pen :
             {QPen(QColor(255, 255, 255, 225), 5.), QPen(QColor(49, 87, 218, 206), 3.25, Qt::DashLine)}) {
            pen.setJoinStyle(Qt::RoundJoin);
            pen.setCapStyle(Qt::RoundCap);
            p.setPen(pen);
            for (const auto &s : strokes)
                p.drawPolyline(s);
        }
        p.restore();
        return;
    }
    for (auto pen :
         {QPen(QColor(12, 44, 86, 80), 10.), QPen(QColor(255, 255, 255, 245), 8.5), QPen(color, 5.25)}) {
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        if (track.airLine)
            pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        for (auto &s : strokes)
            p.drawPolyline(s);
    }
    const bool colored = !colors.empty() && colors.size() == track.points.size();
    if (colored) {
        size_t start = 0;
        for (const auto &stroke : strokes) {
            for (int i = 0; i + 1 < stroke.size();) {
                int first = i;
                auto rgb = colors[start + i];
                do {
                    ++i;
                } while (i + 1 < stroke.size() && colors[start + i] == rgb);
                p.setPen(QPen(QColor::fromRgb(rgb), 5.65, track.airLine ? Qt::DashLine : Qt::SolidLine,
                              Qt::RoundCap, Qt::RoundJoin));
                p.drawPolyline(stroke.constData() + first, i - first + 1);
            }
            start += stroke.size();
        }
    }
    paintDirections(p, strokes, QRectF(QPointF(), view.size), colored ? QColor("#253b48") : color);
    p.restore();
}

const QPainterPath &markerOutline() {
    static const auto shape = [] {
        QPainterPath pin;
        pin.moveTo(0, 0);
        pin.cubicTo(-4, -6, -15, -15, -15, -24);
        pin.arcTo(-15, -39, 30, 30, 180, -180);
        pin.cubicTo(15, -15, 4, -6, 0, 0);
        pin.closeSubpath();
        return pin;
    }();
    return shape;
}
void marker(QPainter &p, QPointF center, QString label, QColor color, double factor) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(center);
    p.scale(factor, factor);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(16, 31, 37, 48));
    p.drawEllipse(QPointF(0, 1.8), 8, 3);
    p.setBrush(color);
    p.setPen(QPen(Qt::white, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(markerOutline());
    p.setFont(typeface(label.size() > 1 ? 12 : 15, QFont::Bold));
    p.setPen(Qt::white);
    p.drawText(QRectF(-14, -38, 28, 28), Qt::AlignCenter, label);
    p.restore();
}
} // namespace offroad
