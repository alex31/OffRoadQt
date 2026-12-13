// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"
#include <QImage>
#include <QPainter>

namespace offroad {
struct View {
    XY center = project({43.6015, 1.444});
    double zoom = 14;
    QSize size;
    double dpr = 1;
    bool trails = true;
    bool overview = false;
    TrailScale scale = TrailScale::Tracks;
    QPointF middle() const { return {size.width() * .5, size.height() * .5}; }
    QPointF screen(XY coord) const { return middle() + (coord.point() - center.point()) * pixels(zoom); }
    XY worldPoint(QPointF local) const {
        auto p = center.point() + (local - middle()) / pixels(zoom);
        return {clamp31(p.x()), clamp31(p.y())};
    }
    Bounds bounds() const {
        auto a = worldPoint({0, 0}), b = worldPoint({double(size.width()), double(size.height())});
        return {a.x, b.x, a.y, b.y};
    }
    void fit(Bounds b, int padding = 68);
};
struct DrawnTrail {
    QPolygonF path;
    TrailGrades grades;
    bool mtb;
    bool privateAccess;
};
QBrush privateHatch();
struct MapImage {
    View view;
    QImage image;
    int objects = 0;
    bool detailed = false;
    QString error;
    std::vector<DrawnTrail> trails;
    QString trailInfo(QPointF at, const TrailRules &rules = {}) const;
};
MapImage render(const Atlas &atlas, View view, const Stop &cancel = {});
std::vector<QLineF> traceDirections(std::span<const QPolygonF> parts, QRectF viewport);
void paintDirections(QPainter &p, std::span<const QPolygonF> parts, QRectF viewport, QColor color);
void trace(QPainter &p, const View &view, const Track &track, bool arrows = true,
           QColor color = QColor("#3157da"));
void marker(QPainter &p, QPointF center, QString label, QColor color, double size = 1);
void elevation(QPainter &p, QRectF rect, const Track &track, int active = -1);
QFont typeface(int size, QFont::Weight weight = QFont::Normal);
} // namespace offroad
