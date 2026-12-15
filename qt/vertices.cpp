// SPDX-License-Identifier: GPL-3.0-or-later
#include "mapwidget.h"
#include "style.h"
#include "trackedit.h"
#include <QPainterPath>

namespace offroad {
void TraceOverlay::difference(const Track &original, const std::vector<int> &mapping) {
    if (!track || mapping.size() != original.points.size())
        return;
    std::vector<bool> same(track->points.size(), false);
    auto append = [](Ranges &segments, int i) {
        if (!segments.empty() && segments.back().last == i - 1)
            segments.back().last = i;
        else
            segments.push_back({i - 1, i});
    };
    for (int i = 1; i < int(mapping.size()); ++i) {
        if (original.points[i].newPart)
            continue;
        int n = mapping[i];
        if (n > 0 && n < int(track->points.size()) && mapping[i - 1] == n - 1 && !track->points[n].newPart &&
            original.points[i].geo == track->points[n].geo &&
            original.points[i - 1].geo == track->points[n - 1].geo)
            same[n] = true;
        else
            append(removed, i);
    }
    for (int i = 1; i < int(same.size()); ++i)
        if (!same[i] && !track->points[i].newPart)
            append(added, i);
}
void MapWidget::rectangleTool(bool enabled, SelectionOp operation) {
    if (rectangleActive != enabled && selectingRectangle())
        cancelPointDrag();
    rectangleActive = enabled;
    rectangleMode = operation;
    if (!pressed && !live && (inspection == Inspect::Points || inspection == Inspect::Parts))
        setCursor(enabled ? Qt::CrossCursor : Qt::OpenHandCursor);
}
void MapWidget::highlightRanges(Ranges ranges, bool fit) {
    historyPart.reset();
    highlighted = std::move(ranges);
    if (fit && trip && !highlighted.empty()) {
        Bounds box;
        for (auto r : highlighted)
            for (int i = r.first; i <= r.last; ++i)
                box.include(projected.at(i));
        deferredFit.stop();
        zoom.reset();
        camera.fit(box, 80);
        redraw(0);
    }
    updateDisplay();
}
void MapWidget::drawRectangle(QPainter &p) {
    auto rect = QRectF(origin, position).normalized();
    QColor ink(gestureMode == SelectionOp::Replace ? "#2359b6"
               : gestureMode == SelectionOp::Add   ? "#007359"
                                                   : "#bc381d");
    p.save();
    p.setPen(QPen(Qt::white, 3));
    p.setBrush(QColor(ink.red(), ink.green(), ink.blue(), 36));
    p.drawRect(rect);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink, 1.8, Qt::DashLine));
    p.drawRect(rect);
    auto a = camera.worldPoint(rect.topLeft()), b = camera.worldPoint(rect.bottomRight());
    Bounds area;
    area.include(a);
    area.include(b);
    int count = 0;
    for (auto g : projected)
        count += area.contains(g);
    auto name = gestureMode == SelectionOp::Replace ? "Remplacer"
                : gestureMode == SelectionOp::Add   ? "+ Ajouter"
                                                    : "− Soustraire";
    QString label = QString("%1  ·  %2 point%3").arg(name).arg(count).arg(count == 1 ? "" : "s");
    p.setFont(typeface(13, QFont::DemiBold));
    int dx = p.fontMetrics().horizontalAdvance(label) + 20;
    QRect badge(std::clamp(int(position.x()) + 13, 4, std::max(4, width() - dx - 4)),
                std::clamp(int(position.y()) + 10, 5, std::max(5, height() - 34)), dx, 26);
    p.setBrush(ink);
    p.setPen(QPen(Qt::white, 1.2));
    p.drawRoundedRect(badge, 6, 6);
    p.drawText(badge, Qt::AlignCenter, label);
    p.restore();
}
void MapWidget::setPointVisibility(bool vertices, bool marks) {
    visibilityChosen = true;
    paintVertices = vertices;
    allPoints->setChecked(vertices);
    allPoints->setIcon(icon("layers", vertices ? "#ffffff" : "#243e40"));
    paintMarks = marks;
    updateDisplay();
}
void MapWidget::previewMark(std::optional<TrackMark> mark, int replacing) {
    markPreview = std::move(mark);
    replacedMark = replacing;
    updateDisplay();
}
void MapWidget::inspect(Inspect mode, int index, std::vector<Geo> points, TraceOverlay preview,
                        std::vector<int> controls, int last, bool fixedEnd) {
    if (mode != inspection) {
        cancelPointDrag();
        hover();
        setCursor(mode == Inspect::Place ? Qt::CrossCursor : Qt::OpenHandCursor);
    }
    inspection = mode;
    focused = index;
    focusedEnd = last;
    controlPoints = std::move(controls);
    sketch = std::move(points);
    sketchFixedEnd = fixedEnd;
    if (proposed.track != preview.track)
        comparing = false;
    proposed = std::move(preview);
    emit referenceChanged();
    updateDisplay();
}

void MapWidget::compareOriginal(bool enabled) {
    if (proposed.track && comparing != enabled) {
        comparing = enabled;
        emit referenceChanged();
        updateDisplay();
    }
}

bool MapWidget::cancelPointDrag() {
    if (!pressed || (inspection == Inspect::None && !rectangle && !unified))
        return false;
    pressed = drag = rectangle = false;
    grabbed = {};
    movingBounds.reset();
    setCursor(rectangleActive ? Qt::CrossCursor : Qt::OpenHandCursor);
    candidate.reset();
    draggedIndex = -1;
    updateDisplay();
    return true;
}

void MapWidget::focusVertex(int index, bool fitSection) {
    if (!trip || index < 0 || index >= int(projected.size()))
        return;
    if (fitSection) {
        auto part = partAt(*trip, index);
        Bounds box;
        for (int i = part.first; i <= part.last; ++i)
            box.include(projected[i]);
        deferredFit.stop();
        zoom.reset();
        camera.fit(box, 80);
        redraw(0);
    } else if (!rect().adjusted(40, 84, -58, -50).contains(camera.screen(projected[index]).toPoint()))
        locate(trip->points[index].geo, camera.zoom);
}

int MapWidget::markHit(QPointF at) const {
    if (!trip || !paintMarks)
        return -1;
    for (int i = int(trip->marks.size()) - 1; i >= 0; --i) {
        if (trip->marks[i].hidden)
            continue;
        auto p = camera.screen(project(trip->marks[i].point));
        if (QLineF(p, at).length() <= 12)
            return i;
    }
    return -1;
}

int MapWidget::vertexHit(QPointF at, bool line) const {
    if (!trip)
        return -1;
    if (inspection == Inspect::Marks)
        return markHit(at);
    if (inspection != Inspect::Points && inspection != Inspect::Parts)
        return -1;
    if (!paintVertices && !line)
        return -1;
    if (inspection == Inspect::Parts && !line)
        return -1;
    int index = -1;
    double best = line ? 10. : (controlPoints.empty() ? 6. : 8.);
    QPointF last(-200, -200);
    for (int k = 0; k < int(controlPoints.empty() ? projected.size() : controlPoints.size()); ++k) {
        int i = controlPoints.empty() ? k : controlPoints[k];
        if (i < 0 || i >= int(projected.size()))
            continue;
        auto pos = camera.screen(projected[i]);
        if (!line && controlPoints.empty()) {
            if (!rect().adjusted(-16, -16, 16, 16).contains(pos.toPoint()))
                continue;
            if ((pos - last).manhattanLength() < 14.) {
                if (i != focused)
                    continue;
            } else
                last = pos;
        }
        auto offset = pos - at;
        if (std::abs(offset.x()) > best || std::abs(offset.y()) > best)
            continue;
        double distance = std::hypot(offset.x(), offset.y());
        if (distance < best || (i == focused && distance == best)) {
            index = i;
            best = distance;
        }
    }
    if (index < 0 && line && controlPoints.empty()) {
        auto p = nearestPoint(*trip, unproject(camera.worldPoint(at)),
                              14 * metresPerUnit(camera.center.y) / pixels(camera.zoom), -1, &projected);
        if (p)
            index = qRound(*p);
    }
    return index;
}

void MapWidget::drawPoints(QPainter &p) {
    if (inspection == Inspect::None && (!trip || trip->marks.empty()))
        return;
    p.save();
    QRectF visible = rect().adjusted(-16, -16, 16, 16);
    const QColor accent("#c35613"), blue("#214ed4"), green("#00765f");
    auto dot = [&](QPointF at, QColor color, double size) {
        p.setPen(QPen(Qt::white, 2.2));
        p.setBrush(color);
        p.drawEllipse(at, size, size);
    };
    auto badge = [&](QPointF at, const QString &label, QColor color) {
        p.setFont(typeface(12, QFont::DemiBold));
        auto text = p.fontMetrics().elidedText(label, Qt::ElideRight, 178);
        auto width = double(p.fontMetrics().horizontalAdvance(text) + 16);
        auto box = QRectF(at.x() + 12, at.y() - 29, width, 23);
        if (box.right() > this->width() - 4)
            box.moveRight(at.x() - 12);
        p.setPen(QPen(Qt::white, 1.3));
        p.setBrush(color);
        p.drawRoundedRect(box, 6, 6);
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, text);
    };
    if (proposed.track && !comparing) {
        if (trip && proposed.replaced)
            drawPortion(p, *proposed.replaced, proposed.track);
        else if (trip && (!proposed.removed.empty() || !proposed.added.empty())) {
            auto draw = [&](const Track &t, const Ranges &ranges, bool before) {
                std::vector<QPolygonF> paths;
                for (auto r : ranges) {
                    auto &line = paths.emplace_back();
                    line.reserve(r.count());
                    for (int i = r.first; i <= r.last; ++i)
                        line << camera.screen(project(t.points.at(i).geo));
                    p.setPen(QPen(Qt::white, 8.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.drawPolyline(line);
                    p.setPen(QPen(before ? accent : green, 5.25, before ? Qt::DashLine : Qt::SolidLine,
                                  Qt::RoundCap, Qt::RoundJoin));
                    if (line.size() == 1)
                        p.drawPoint(line.front());
                    else
                        p.drawPolyline(line);
                }
                if (!before)
                    paintDirections(p, paths, rect(), green);
            };
            draw(*trip, proposed.removed, true);
            if (proposed.keptAfterTrim)
                trace(p, camera, *proposed.track, TraceDisplay::Route, green);
            else
                draw(*proposed.track, proposed.added, false);
        } else
            trace(p, camera, *proposed.track, TraceDisplay::Route, green);
    }
    if (trip && inspection == Inspect::Parts && focused >= 0 && focused < int(projected.size())) {
        auto part = focusedEnd > focused && focusedEnd < int(projected.size())
                        ? TracePart{focused, focusedEnd}
                        : partAt(*trip, focused);
        QPolygonF path;
        for (int i = part.first; i <= part.last; ++i)
            path << camera.screen(projected[i]);
        p.setPen(QPen(green, 6., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(path);
        paintDirections(p, std::span(&path, 1), rect(), green);
        dot(path.first(), green, 7);
        dot(path.last(), accent, 7);
    }
    const auto &kept = proposed.keptAfterTrim;
    const bool trimming = kept && !comparing;
    if (trip && ((!unified && inspection == Inspect::Points) || kept) && paintVertices) {
        // À petite échelle, espacer les poignées visibles sans réduire
        // la précision de la sélection.
        QPointF prev(-200, -200);
        p.setPen(QPen(trimming ? green : blue, 1.6));
        p.setBrush(Qt::white);
        for (int k = 0; k < int(controlPoints.empty() ? projected.size() : controlPoints.size()); ++k) {
            int i = controlPoints.empty() ? k : controlPoints[k];
            if (i < 0 || i >= int(projected.size()) || (trimming && (i < kept->first || i > kept->last)))
                continue;
            auto pos = camera.screen(projected[i]);
            if (!visible.contains(pos) || (controlPoints.empty() && (pos - prev).manhattanLength() < 14.))
                continue;
            double radius = controlPoints.empty() ? 3.8 : 6.;
            p.drawEllipse(pos, radius, radius);
            prev = pos;
        }
        bool moving = drag && draggedIndex >= 0;
        int n = moving ? draggedIndex : focused;
        if (!trimming && n >= 0 && n < int(projected.size())) {
            auto at = camera.screen(projected[n]);
            if (moving) {
                at += position - origin;
                p.setPen(QPen(accent, 2.5, Qt::DashLine, Qt::RoundCap));
                if (n && !trip->points[n].newPart)
                    p.drawLine(camera.screen(projected[n - 1]), at);
                if (n + 1 < int(projected.size()) && !trip->points[n + 1].newPart)
                    p.drawLine(at, camera.screen(projected[n + 1]));
            }
            if (visible.contains(at)) {
                dot(at, accent, 8.);
                badge(at, QString("Nº %1 · %2").arg(n + 1).arg(km(trip->points[n].metres)), accent);
            }
        }
    }
    if (trip && trimming) {
        const bool start = kept->first > 0;
        const int boundary = start ? kept->first : kept->last;
        auto at = camera.screen(projected.at(boundary));
        if (visible.contains(at)) {
            dot(at, green, 8.);
            badge(at, (start ? QString("Départ · nº %1") : QString("Arrivée · nº %1")).arg(boundary + 1),
                  green);
        }
    }
    if (trip)
        for (int i = 0; i < int(trip->marks.size()) + int(bool(markPreview)); ++i) {
            bool preview = i == int(trip->marks.size());
            auto &m = preview ? *markPreview : trip->marks[i];
            if (!preview && (i == replacedMark || !paintMarks || m.hidden))
                continue;
            auto pos = camera.screen(project(m.point));
            bool selected = preview || (inspection == Inspect::Marks && i == focused);
            if ((inspection == Inspect::Marks && drag && i == draggedIndex) ||
                (unified && drag && grabbed.kind == Grip::Mark && grabbed.index == i))
                pos += position - origin;
            if (!visible.contains(pos))
                continue;
            QColor color(m.color);
            if (!color.isValid())
                color = QColor("#8639a7");
            double radius = selected ? 11. : 8.;
            if (m.shape == "square") {
                p.setPen(QPen(Qt::white, 2));
                p.setBrush(color);
                p.drawRoundedRect(QRectF(pos.x() - radius, pos.y() - radius, 2 * radius, 2 * radius), 3, 3);
            } else if (m.shape == "octagon") {
                QPolygonF shape;
                for (int j = 0; j < 8; ++j) {
                    double a = (j + .5) * pi / 4;
                    shape << pos + QPointF(radius * std::cos(a), radius * std::sin(a));
                }
                p.setPen(QPen(Qt::white, 2));
                p.setBrush(color);
                p.drawPolygon(shape);
            } else
                dot(pos, color, radius);
            p.setPen(Qt::white);
            p.setFont(typeface(selected ? 14 : 10, QFont::Bold));
            static const QHash<QString, QString> icons{
                {"parking", "P"}, {"drinking_water", "◆"}, {"viewpoint", "▲"},  {"information", "i"},
                {"shelter", "⌂"}, {"danger", "!"},         {"restaurant", "♨"}, {"camp_site", "△"}};
            p.drawText(QRectF(pos.x() - 8, pos.y() - 8, 16, 16), Qt::AlignCenter, icons.value(m.icon, "★"));
            if (selected || camera.zoom >= 16)
                badge(pos, m.name.isEmpty() ? QString("Repère %1").arg(i + 1) : m.name, color);
        }
    if (!sketch.empty()) {
        QPolygonF path;
        for (auto g : sketch)
            path << camera.screen(project(g));
        if (inspection == Inspect::Place && underMouse() && !pressed)
            path.insert(path.size() - (sketchFixedEnd ? 1 : 0), position);
        p.setPen(QPen(green, 2.6, Qt::DashLine, Qt::RoundCap));
        p.drawPolyline(path);
        for (auto g : sketch)
            dot(camera.screen(project(g)), green, 5.);
    }
    p.restore();
}
} // namespace offroad
