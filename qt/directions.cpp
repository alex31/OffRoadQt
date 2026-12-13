// SPDX-License-Identifier: GPL-3.0-or-later
#include "render.h"
#include <QHash>

namespace offroad {
namespace {
// Abscisses en pixels logiques, indépendantes de la densité des points du GPX.
// Une coupure trkseg démarre une nouvelle courbe.
struct Curve {
    const QPolygonF &line;
    std::vector<double> lengths;
    std::vector<std::pair<double, double>> visible;

    Curve(const QPolygonF &path, QRectF viewport) : line(path) {
        lengths.reserve(path.size());
        lengths.push_back(0);
        for (qsizetype i = 1; i < path.size(); ++i) {
            QPointF a = path[i - 1], d = path[i] - a;
            const double start = lengths.back(), len = std::hypot(d.x(), d.y());
            lengths.push_back(start + len);
            // Découper avant de placer les flèches. Un seul segment à fort zoom
            // peut traverser l'écran sur plusieurs centaines de kilomètres.
            double lo = 0, hi = 1;
            auto clip = [&](double origin, double step, double left, double right) {
                if (step == 0)
                    return origin >= left && origin <= right;
                if (step < 0)
                    std::swap(left, right);
                lo = std::max(lo, (left - origin) / step);
                hi = std::min(hi, (right - origin) / step);
                return hi > lo;
            };
            if (!len || !clip(a.x(), d.x(), viewport.left(), viewport.right()) ||
                !clip(a.y(), d.y(), viewport.top(), viewport.bottom()))
                continue;
            if (!visible.empty() && start + lo * len <= visible.back().second)
                visible.back().second = start + hi * len;
            else
                visible.emplace_back(start + lo * len, start + hi * len);
        }
    }

    QPointF point(double at) const {
        if (at <= 0)
            return line.front();
        if (at >= lengths.back())
            return line.back();
        auto i = std::upper_bound(lengths.begin(), lengths.end(), at) - lengths.begin();
        double t = (at - lengths[i - 1]) / (lengths[i] - lengths[i - 1]);
        return line[i - 1] + t * (line[i] - line[i - 1]);
    }
};

struct Sample {
    const Curve *curve;
    double at;
    QPointF point, direction;
};
} // namespace

std::vector<QLineF> traceDirections(std::span<const QPolygonF> parts, QRectF viewport) {
    std::vector<Curve> curves;
    for (const auto &line : parts)
        if (line.size() > 1)
            curves.emplace_back(line, viewport.adjusted(-32, -32, 32, 32));
    std::vector<QLineF> arrows;
    QHash<QPoint, std::vector<QLineF>> occupied;
    auto cell = [](QPointF p, int size) { return QPoint(qFloor(p.x() / size), qFloor(p.y() / size)); };
    auto place = [&](const Curve &curve, double at, double gap, bool *opposite = nullptr) {
        if (at < 8 || at > curve.lengths.back() - 8)
            return false;
        const auto p = curve.point(at);
        if (!viewport.contains(p))
            return false;
        const auto tangent = curve.point(at + 6) - curve.point(at - 6);
        if (std::hypot(tangent.x(), tangent.y()) < 8)
            return false;
        auto bucket = cell(p, 54);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y) {
                auto i = occupied.constFind(bucket + QPoint(x, y));
                if (i != occupied.cend())
                    for (const auto &line : *i) {
                        const auto d = QLineF(p, line.p1()).length();
                        if (d >= gap)
                            continue;
                        if (QPointF::dotProduct(tangent, line.p2() - line.p1()) < 0) {
                            if (d >= 27)
                                continue;
                            if (opposite)
                                *opposite = true;
                        }
                        return false;
                    }
            }
        arrows.emplace_back(p, p + tangent);
        occupied[bucket].push_back(arrows.back());
        return true;
    };

    // Repérer les croisements par voisinage à l'écran. Les quatre branches
    // ont priorité sur les repères réguliers. L'intersection reste dégagée.
    QHash<QPoint, std::vector<Sample>> grid;
    for (auto &curve : curves) {
        for (auto [first, last] : curve.visible) {
            for (double at = first; at <= last; at += 8) {
                const auto p = curve.point(at);
                auto dir = curve.point(at + 5) - curve.point(at - 5);
                const double len = std::hypot(dir.x(), dir.y());
                if (len < 4)
                    continue;
                dir /= len;
                const auto bucket = cell(p, 12);
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y) {
                        auto i = grid.constFind(bucket + QPoint(x, y));
                        if (i == grid.cend())
                            continue;
                        for (const auto &other : *i) {
                            if ((other.curve == &curve && std::abs(other.at - at) < 44) ||
                                QLineF(other.point, p).length() > 8 ||
                                std::abs(QPointF::dotProduct(other.direction, dir)) > .94)
                                continue;
                            for (int side : {-1, 1}) {
                                place(curve, at + side * 26, 19);
                                place(*other.curve, other.at + side * 26, 19);
                            }
                        }
                    }
                auto &samples = grid[bucket];
                if (samples.size() < 8)
                    samples.push_back({&curve, at, p, dir});
            }
        }
    }
    for (auto &curve : curves) {
        auto length = curve.lengths.back();
        if (length < 70) {
            place(curve, length / 2, 20);
            continue;
        }
        // Un aller-retour sur le même chemin doit laisser lire les deux sens.
        place(curve, 44, 30);
        if (!place(curve, length - 44, 30))
            place(curve, length - 76, 25);
        for (auto [first, last] : curve.visible)
            for (double at = 44 + 94 * std::max(0., std::ceil((first - 44) / 94)); at < last; at += 94) {
                bool opposite = false;
                if (!place(curve, at, 51, &opposite) && opposite)
                    place(curve, at + 42, 51);
            }
    }
    return arrows;
}

void paintDirections(QPainter &p, std::span<const QPolygonF> parts, QRectF viewport, QColor color) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QPolygonF chevron{{-3.5, -4.5}, {3, 0}, {-3.5, 4.5}};
    const QPen rim(color.darker(110), 5.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QPen ink(Qt::white, 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    for (const auto &arrow : traceDirections(parts, viewport)) {
        p.save();
        p.translate(arrow.p1());
        p.rotate(-arrow.angle());
        p.setPen(rim);
        p.drawPolyline(chevron);
        p.setPen(ink);
        p.drawPolyline(chevron);
        p.restore();
    }
    p.restore();
}
} // namespace offroad
