// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemap.h"
#include "map/IMG/imgdata.h"
#include "map/IMG/style_img.h"
#include <QDateTime>
#include <QFileInfo>
#include <QPainterPath>
#include <QSet>
#include <mutex>
#include <vector>

namespace offroad {
namespace {
using Data = IMG::MapData;
using Style = IMG::Style;
void poll(const Stop &stop) {
    if (stop && stop())
        throw Error("Lecture de la carte Garmin annulée.");
}
struct Caption {
    QPointF pos;
    QString text;
    QColor ink;
    int size, rank;
    double angle = 0;
    const QImage *symbol = nullptr;
};
struct RoadLine {
    QPolygonF points;
    const Style::Line *style;
    bool invert = false;
};
class GarminMap final : public LocalMap {
    qint64 fileSize, modified;
    mutable std::mutex paintLock;
    Data::PolyCache polygons;
    Data::PointCache points;
    Data::ElevationCache relief;
    QMutex gate, heights;
    std::unique_ptr<IMG::IMGData> data;
    std::unique_ptr<Style> style;

  public:
    explicit GarminMap(const QString &source, const Stop &stop) : LocalMap(Garmin, source) {
        QFileInfo info(source);
        fileSize = info.size();
        modified = info.lastModified().toMSecsSinceEpoch();
        QFile probe(source);
        if (!probe.open(QIODevice::ReadOnly))
            throw Error(probe.errorString());
        auto h = probe.read(512);
        if (h.size() != 512 || h[0] != '\0' || h.mid(16, 7) != QByteArray("DSKIMG\0", 7) ||
            h.mid(65, 7) != QByteArray("GARMIN\0", 7))
            throw Error("Fichier IMG Garmin non reconnu. Utilisez une carte directement lisible.");
        poll(stop);
        data = std::make_unique<IMG::IMGData>(source, polygons, points, relief, gate, heights, stop);
        poll(stop);
        if (!data->isValid() || !data->bounds().isValid())
            throw Error("Aucune dalle Garmin lisible. Vérifiez le format et la disponibilité du fichier.");
        style = std::make_unique<Style>(1., data->typ());
        title = data->name().section(QChar(0), 0, 0).simplified();
        if (title.isEmpty())
            title = info.completeBaseName();
        description = QString("Garmin IMG · %1 Mio").arg(fileSize / (1024 * 1024));
        if (data->typ())
            description += " · style TYP intégré";
    }
    bool covers(Geo point, const Stop &stop) const override {
        // L'emprise globale de l'IMG peut renfermer des zones sans dalles.
        // Vérifier qu'un dessin détaillé existe au voisinage du lieu.
        View v;
        v.center = project(point);
        v.size = {128, 128};
        v.zoom = 15;
        return paint(v, stop).objects > 0;
    }
    Backdrop paint(const View &v, const Stop &stop) const override;
};

QPolygonF projectLine(const Data::Poly &path, const View &view) {
    QPolygonF out;
    out.reserve(path.points.size());
    for (auto v : path.points) {
        Geo location{v.y(), v.x()};
        if (!location.valid())
            continue;
        auto at = view.screen(project(location));
        if (out.isEmpty() || (out.last() - at).manhattanLength() > .52)
            out << at;
    }
    return out;
}

// Un motif de piste est une bande, orientée et répétée le long des arêtes.
// Garder la phase sur les sommets pour qu'un virage ne crée pas de rupture.
void paintPattern(QPainter &p, const RoadLine &way, QRectF visible) {
    const auto &image = way.style->img();
    auto width = image.width() / image.devicePixelRatio();
    const auto height = image.height() / image.devicePixelRatio();
    if (width <= 0 || height <= 0)
        return;
    const QBrush brush(image);
    double phase = 0;
    auto &pts = way.points;
    for (int k = 1; k < pts.size(); ++k) {
        int i = way.invert ? int(pts.size()) - k : k - 1;
        QLineF segment(pts[i], pts[i + (way.invert ? -1 : 1)]);
        auto length = segment.length();
        if (length < .2)
            continue;
        if (visible.intersects(QRectF(segment.p1(), segment.p2()).normalized().adjusted(-1, -1, 1, 1))) {
            p.save();
            p.translate(segment.p1());
            p.rotate(-segment.angle());
            p.setBrushOrigin(QPointF(-phase, -height / 2.));
            p.fillRect(QRectF(-.3, -height / 2., length + .6, height), brush);
            p.restore();
        }
        phase = std::fmod(phase + length, width);
    }
}
void addLineName(const Data::Poly &road, const QPolygonF &line, const View &view,
                 std::vector<Caption> &labels) {
    const bool elevation = Style::isContourLine(road.type), water = Style::isWaterLine(road.type);
    if (road.label.text().isEmpty() || (elevation && view.zoom < 14.) ||
        (view.zoom < 13. && !Style::isMajorRoad(road.type)))
        return;
    QString title = road.label.text().simplified();
    if (title.size() > 64 || title.isEmpty())
        return;
    if (elevation && title.back().isDigit())
        title += " m";
    int size = elevation ? 10 : 12;
    const auto needed = title.size() * size * .52 + 9.;
    // Trouver une portion visible assez rectiligne. Écarter les épingles.
    double best = 0;
    QLineF span;
    const auto screen = QRectF(QPointF{}, view.size);
    for (qsizetype i = 0; i < line.size() - 1; ++i) {
        if (!screen.adjusted(-90, -90, 90, 90).contains(line[i]))
            continue;
        double distance = 0;
        for (qsizetype j = i + 1; j < line.size() && j < i + 18; ++j) {
            distance += QLineF(line[j - 1], line[j]).length();
            QLineF candidate(line[i], line[j]);
            auto d = candidate.length();
            if (d < distance * .92)
                break;
            if (d >= needed && d > best && screen.contains(candidate.center())) {
                best = d;
                span = candidate;
            }
            if (d >= 2 * needed)
                break;
        }
    }
    if (!best)
        return;
    double angle = std::remainder(-span.angle(), 180.);
    auto ink = elevation ? QColor("#874d2c") : water ? QColor("#156da0") : QColor("#41413c");
    labels.push_back({span.center(), title, ink, size, elevation ? 1 : water ? 3 : 4, angle});
}
void writeNames(QPainter &p, const View &view, std::vector<Caption> &items, const Stop &stop) {
    std::stable_sort(items.begin(), items.end(), [](auto &a, auto &b) { return a.rank > b.rank; });
    const auto frame = QRectF(QPointF{}, view.size).adjusted(3, 3, -3, -3);
    QRegion busy;
    QHash<QString, QPointF> recent;
    int count = 0;
    for (const auto &item : items) {
        if ((++count & 255) == 0)
            poll(stop);
        if (!frame.contains(item.pos))
            continue;
        if (!item.text.isEmpty() && recent.contains(item.text) &&
            (recent.value(item.text) - item.pos).manhattanLength() < (item.rank == 1 ? 150 : 330))
            continue;
        const auto font = typeface(item.size, item.rank > 6 ? QFont::DemiBold : QFont::Medium);
        QFontMetricsF metrics(font);
        const auto *img = item.symbol;
        bool withIcon = img && !img->isNull();
        double diameter = withIcon ? std::min(22., double(std::max(img->width(), img->height()))) : 0.;
        auto w = item.text.isEmpty() ? 0. : metrics.horizontalAdvance(item.text);
        QRectF box(-w * .5, -metrics.height() * .5, w, metrics.height());
        QRectF icon(-diameter * .5, -diameter * .5, diameter, diameter);
        if (withIcon && w > 0)
            box.moveLeft(diameter * .5 + 3.);
        if (w == 0 && !withIcon)
            continue;
        QTransform placement;
        placement.translate(item.pos.x(), item.pos.y()).rotate(item.angle);
        auto zone = placement.mapRect(withIcon ? (w > 0 ? icon.united(box) : icon) : box)
                        .adjusted(-4, -2, 4, 2)
                        .toAlignedRect();
        if (!frame.contains(zone) || busy.intersects(zone))
            continue;
        busy += zone;
        p.save();
        p.setTransform(placement);
        if (withIcon) {
            auto size = QSizeF(img->size()).scaled(icon.size(), Qt::KeepAspectRatio);
            p.drawImage(QRectF(-size.width() / 2., -size.height() / 2., size.width(), size.height()), *img);
        }
        if (w > 0) {
            recent[item.text] = item.pos;
            QPainterPath text;
            text.addText(QPointF(box.left(), box.top() + metrics.ascent()), font, item.text);
            p.strokePath(text,
                         QPen(QColor(255, 255, 255, 225), 2.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.fillPath(text, item.ink);
        }
        p.restore();
    }
}

Backdrop GarminMap::paint(const View &v, const Stop &stop) const {
    Backdrop out;
    if (v.zoom < 10.) {
        out.note = "Vue d’ensemble OSM · rapprochez-vous pour voir Garmin";
        return out;
    }
    const auto topLeft = unproject(v.worldPoint({-6, -6}));
    const auto bottomRight = unproject(v.worldPoint({v.size.width() + 6., v.size.height() + 6.}));
    RectC window(Coordinates(topLeft.lon, topLeft.lat), Coordinates(bottomRight.lon, bottomRight.lat));
    auto &coverage = data->bounds();
    if (!coverage.intersects(window)) {
        out.note = "Hors carte Garmin · fond OSM";
        return out;
    }
    QFileInfo info(path);
    if (info.size() != fileSize || info.lastModified().toMSecsSinceEpoch() != modified)
        throw Error("La carte Garmin a changé ou n’est plus disponible. Rechargez-la.");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw Error(file.errorString());
    QList<Data::Poly> areas, lines;
    QList<Data::Point> places;
    const auto bits = std::clamp(int(std::floor(v.zoom + 8.65)), data->zooms().min(), 24);
    {
        std::lock_guard lock(paintLock);
        poll(stop);
        data->polys(&file, window, bits, &areas, &lines);
        poll(stop);
        data->points(&file, window, bits, &places);
    }
    poll(stop);
    if (lines.isEmpty() && places.isEmpty() && areas.size() < 3) {
        out.note = "Pas de détail Garmin dans cette vue · fond OSM";
        return out;
    }
    out.image = QImage(v.size * v.dpr, QImage::Format_ARGB32_Premultiplied);
    if (out.image.isNull())
        throw Error("Image de la carte Garmin trop grande.");
    out.image.setDevicePixelRatio(v.dpr);
    out.image.fill(Qt::transparent);
    auto screen = QRectF(QPointF{}, v.size);
    const auto tl = project({std::min(coverage.top(), 85.), coverage.left()});
    const auto br = project({std::max(coverage.bottom(), -85.), coverage.right()});
    auto clip = QRectF(v.screen(tl), v.screen(br)).normalized();
    out.partial = !clip.contains(screen);
    QPainter p(&out.image);
    if (out.partial)
        p.setClipRect(clip);
    p.fillRect(screen, QColor("#f5f2e7"));
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    std::vector<Caption> labels;
    // Regrouper les surfaces par type au lieu de parcourir toutes les
    // géométries pour chacun des nombreux types d'un style topographique.
    QHash<quint32, int> order;
    int n = 0;
    for (auto id : style->drawOrder())
        order.insert(id, n++);
    std::stable_sort(areas.begin(), areas.end(), [&](const auto &a, const auto &b) {
        return order.value(a.type, n) < order.value(b.type, n);
    });
    for (const auto &area : std::as_const(areas)) {
        poll(stop);
        const auto &color = style->polygon(area.type);
        if (color.brush().style() == Qt::NoBrush && color.pen().style() == Qt::NoPen)
            continue;
        if (!order.contains(area.type) || area.raster.isValid())
            continue;
        auto polygon = projectLine(area, v);
        auto box = polygon.boundingRect();
        if (polygon.size() < 3 || !box.intersects(screen) || std::max(box.width(), box.height()) < .65)
            continue;
        p.setBrush(color.brush());
        p.setPen(color.pen());
        p.drawPolygon(polygon);
        ++out.objects;
        if (v.zoom >= 13 && Style::isWaterArea(area.type) && !area.label.text().isEmpty() &&
            box.width() > 120 && polygon.containsPoint(box.center(), Qt::OddEvenFill))
            labels.push_back({box.center(), area.label.text(), QColor("#156da0"), 13, 4});
    }
    std::stable_sort(lines.begin(), lines.end());
    std::vector<RoadLine> ways;
    auto visible = screen.adjusted(-24, -24, 24, 24);
    p.setBrush(Qt::NoBrush);
    for (const auto &line : std::as_const(lines)) {
        poll(stop);
        const auto &format = style->line(line.type);
        auto path = projectLine(line, v);
        if (path.size() < 2 || !visible.intersects(path.boundingRect().adjusted(-1, -1, 1, 1)))
            continue;
        if (format.background().style() != Qt::NoPen) {
            p.setPen(format.background());
            p.drawPolyline(path);
        }
        if (format.foreground().style() == Qt::NoPen && format.img().isNull())
            continue;
        addLineName(line, path, v, labels);
        ways.push_back({std::move(path), &format, bool(line.flags & Data::Poly::Invert)});
    }
    for (const auto &way : ways) {
        poll(stop);
        if (!way.style->img().isNull())
            paintPattern(p, way, visible);
        else {
            auto pen = way.style->foreground();
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
            p.drawPolyline(way.points);
        }
        ++out.objects;
    }
    for (const auto &pt : std::as_const(places)) {
        Geo g{pt.coordinates.lat(), pt.coordinates.lon()};
        if (!g.valid())
            continue;
        auto pos = v.screen(project(g));
        const auto &s = style->point(pt.type);
        const auto &icon = s.img();
        bool major = !Style::isPOI(pt.type);
        bool hill = Style::isSpot(pt.type) || Style::isLandFeature(pt.type);
        if (!major && !hill && v.zoom < 14.2)
            continue;
        auto name = pt.label.text().simplified().left(64);
        if (!major && !hill && (v.zoom < 16. || s.text().size() == Style::None))
            name.clear();
        int weight = major ? (pt.type <= TYPE(0x05) ? 9 : 8) : hill ? 6 : 2;
        int size = major ? (pt.type <= TYPE(0x05) ? 17 : 14) : 11;
        QColor ink = s.text().color();
        if (!ink.isValid() || ink.lightness() > 195)
            ink = major ? QColor("#23312e") : QColor("#485348");
        if (name.isEmpty() && icon.isNull())
            continue;
        labels.push_back({pos, name, ink, size, weight, 0, &icon});
    }
    writeNames(p, v, labels, stop);
    out.credit = "IMG · " + title;
    if (out.partial)
        out.note = "Couverture Garmin partielle · complément OSM";
    return out;
}
} // namespace
LocalMapPtr openGarmin(const QString &path, const Stop &cancel) {
    return std::make_shared<const GarminMap>(path, cancel);
}
} // namespace offroad
