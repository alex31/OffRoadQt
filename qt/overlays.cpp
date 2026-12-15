// SPDX-License-Identifier: GPL-3.0-or-later
#include "mapwidget.h"

namespace offroad {
void MapWidget::setTraceStyle(TracePaint paint, QColor color) {
    style = std::move(paint);
    trackColor = color;
    emit referenceChanged();
    fixedTrace = {};
    updateDisplay();
}
void MapWidget::setOverlays(std::vector<VisibleTrack> tracks) {
    if (layers == tracks)
        return;
    layers = std::move(tracks);
    updateDisplay();
}
void MapWidget::setExclusions(std::vector<WayExclusion> excluded) {
    excludedWays = std::move(excluded);
    updateDisplay();
}
void MapWidget::fitOverlays() {
    deferredFit.stop();
    Bounds area;
    auto add = [&](const Journey &t) {
        if (t)
            for (auto &p : t->points)
                area.include(project(p.geo));
    };
    add(trip);
    for (auto &layer : layers)
        add(layer.track);
    if (!area.valid())
        return;
    zoom.reset();
    camera.fit(area, 72);
    redraw(0);
}
void MapWidget::drawOverlays(QPainter &p) const {
    if (layers.empty() && excludedWays.empty())
        return;
    p.save();
    p.setOpacity(.82);
    for (const auto &item : layers) {
        if (!item.track)
            continue;
        QPolygonF path;
        auto draw = [&] {
            if (path.isEmpty())
                return;
            p.setPen(QPen(QColor(255, 255, 255, 215), 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(path);
            p.setPen(QPen(item.color, 4.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (path.size() == 1)
                p.drawPoint(path.front());
            else
                p.drawPolyline(path);
            path.clear();
        };
        for (auto &pt : item.track->points) {
            if (pt.newPart)
                draw();
            path << camera.screen(project(pt.geo));
        }
        draw();
    }
    p.setOpacity(1);
    for (auto &item : excludedWays) {
        QPolygonF path;
        for (auto pos : item.line)
            path << camera.screen(project(pos));
        p.setPen(QPen(QColor(255, 255, 255, 210), 16, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(path);
        p.setPen(QPen(QColor("#b11734"), 13, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(path);
    }
    p.restore();
}
void MapWidget::drawKey(QPainter &p) const {
    if (style.legend.empty() || !trip)
        return;
    p.save();
    p.setFont(typeface(12, QFont::DemiBold));
    std::vector<std::pair<int, int>> positions;
    auto source = style.accessProfile;
    if (style.estimated)
        source += (source.isEmpty() ? "" : " · ") + QString("≈ Voies proches");
    int x = source.isEmpty() ? 13 : 25 + p.fontMetrics().horizontalAdvance(source);
    int y = 0, maxWidth = x;
    for (auto &key : style.legend) {
        int w = p.fontMetrics().horizontalAdvance(key.text) + 34;
        if (x > 13 && x + w > width() - 108) {
            x = 13;
            y += 22;
        }
        positions.emplace_back(x, y);
        x += w;
        maxWidth = std::max(maxWidth, x);
    }
    p.translate(18, 70);
    p.setBrush(QColor(255, 255, 255, 239));
    p.setPen(QColor("#c7d7d4"));
    p.drawRoundedRect(QRect(0, 0, maxWidth, y + 32), 7, 7);
    if (!source.isEmpty()) {
        p.setPen(QColor(style.estimated ? "#634827" : "#192e32"));
        p.drawText(10, 20, source);
    }
    for (size_t i = 0; i < positions.size(); ++i) {
        auto [dx, dy] = positions[i];
        auto &k = style.legend[i];
        p.setPen(QPen(QColor::fromRgb(k.rgb), 5., Qt::SolidLine, Qt::RoundCap));
        p.drawLine(dx, dy + 16, dx + 11, dy + 16);
        p.setPen(QColor("#192e32"));
        p.drawText(dx + 19, dy + 20, k.text);
    }
    p.restore();
}
void MapWidget::drawClosures(QPainter &p) const {
    if (excludedWays.empty())
        return;
    p.save();
    for (auto &item : excludedWays) {
        auto at = camera.screen(project(item.point));
        if (!rect().adjusted(-16, -16, 16, 16).contains(at.toPoint()))
            continue;
        p.setBrush(QColor("#b11734"));
        p.setPen(QPen(Qt::white, 2));
        p.drawEllipse(at, 10, 10);
        p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(at - QPointF(5.5, 0), at + QPointF(5.5, 0));
    }
    p.restore();
}
} // namespace offroad
