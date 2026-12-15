// SPDX-License-Identifier: GPL-3.0-or-later
#include "mapwidget.h"
#include "style.h"
#include <QMouseEvent>
#include <QPainterPath>

namespace offroad {
namespace {
constexpr int badgeWidth = 72;
bool near(QPointF a, QPointF b, double radius) {
    auto v = a - b;
    return QPointF::dotProduct(v, v) <= radius * radius;
}
int passageNumber(const std::vector<int> &ids, int index) {
    return int(std::lower_bound(ids.begin(), ids.end(), index) - ids.begin()) + 1;
}
// Regrouper les arêtes contiguës, mais séparer les passages successifs au
// même carrefour. Cette recherche n'est faite que sur demande (menu/infobulle).
std::vector<int> occurrences(const Track &track, const std::vector<XY> &points, const View &view,
                             QPointF pos) {
    std::vector<int> ids;
    auto world = view.worldPoint(pos);
    bool in = false;
    double best = 0;
    for (int i = 1; i < int(points.size()); ++i) {
        if (track.points[i].newPart) {
            in = false;
            continue;
        }
        double f = fraction(world, points[i - 1], points[i]);
        auto delta = pos - view.screen(interpolate(points[i - 1], points[i], f));
        double square = QPointF::dotProduct(delta, delta);
        if (square > 64) {
            in = false;
            continue;
        }
        int here = f >= .5 ? i : i - 1;
        if (!in) {
            ids.push_back(here);
            best = square;
            in = true;
        } else if (square < best) {
            ids.back() = here;
            best = square;
        }
    }
    return ids;
}
QString describe(const Track &t, int i) {
    int a = i, b = i;
    if (i > 0 && !t.points[i].newPart)
        --a;
    if (i + 1 < int(t.points.size()) && !t.points[i + 1].newPart)
        ++b;
    auto v = project(t.points[b].geo).point() - project(t.points[a].geo).point();
    int heading = (qRound(std::atan2(v.y(), v.x()) * 4 / pi) + 8) % 8;
    return QString("%1  %2 · nº %3")
        .arg(QString("→↘↓↙←↖↑↗").at(heading))
        .arg(km(t.points[i].metres))
        .arg(i + 1);
}
} // namespace

void MapWidget::editHandles(bool enabled, int selected, Ranges chosen, int activePassage,
                            std::optional<TracePart> joins) {
    unified = enabled && trip && !selection;
    if (unified && !visibilityChosen)
        setPointVisibility(false, paintMarks);
    chosenPoint = selected;
    chosenPassage = activePassage;
    chosenRanges = std::move(chosen);
    passageJoins = joins;
    if (!unified || proposed.track || live || chosenPassage < 0)
        removing.reset();
    updateEditButtons();
    lockButton->setChecked(!pullAllowed && !live);
    lockButton->setIcon(
        icon(lockButton->isChecked() ? "lock" : "unlock", lockButton->isChecked() ? "#ffffff" : "#243e40"));
    lockButton->setToolTip(lockButton->isChecked() ? "Réactiver le déplacement des points et du tracé"
                                                   : "Verrouiller les glissements sur la trace");
    lockButton->setEnabled(!live);
    updateDisplay();
}
void MapWidget::showRemoval(Journey detour, const Portion &part) {
    if (!detour && !removing)
        return;
    removing = std::move(detour);
    removingPart = part;
    updateDisplay();
}
bool MapWidget::pointerActive() const {
    return unified && trip && !selection && !live && !proposed.track && inspection != Inspect::Place &&
           inspection != Inspect::Preview;
}
std::optional<TracePart> MapWidget::gripRange() const {
    if (movingBounds)
        return movingBounds;
    for (auto r : chosenRanges)
        if (r.first < r.last && r.first >= 0 && r.last < int(projected.size()) &&
            (chosenRanges.size() == 1 || (chosenPoint >= r.first && chosenPoint <= r.last)))
            return r;
    return {};
}
QPointF MapWidget::boundaryCenter(bool first) const {
    auto r = gripRange();
    if (!r)
        return {-200, -200};
    auto p = camera.screen(projected.at(first ? r->first : r->last));
    // Une poignée déportée reste saisissable lorsque A et B désignent
    // deux passages au même carrefour ou une étape déjà représentée.
    auto center = p + QPointF(first ? -45. : 45., p.y() < 115 ? 40. : -40.);
    const double limit = badgeWidth * .5 + 3;
    if (p.x() >= 0 && p.x() <= width())
        center.setX(std::clamp(center.x(), limit, std::max(limit, width() - limit)));
    if (first && near(camera.screen(projected[r->first]), camera.screen(projected[r->last]), 16) &&
        (p.x() < 84 || p.x() > width() - 84))
        center.ry() += p.y() < 115 ? 32 : -32;
    return center;
}

int MapWidget::slideTo(QPointF at) const {
    int old = grabbed.index;
    const bool first = grabbed.kind == Grip::Start;
    const auto &r = *movingBounds;
    const int current = first ? r.first : r.last;
    auto part = partAt(*trip, old);
    int left = first ? part.first : r.first + 1;
    int right = first ? r.last - 1 : part.last;
    for (auto s : chosenRanges) {
        if (s.last < old)
            left = std::max(left, s.last + 2);
        if (s.first > old)
            right = std::min(right, s.first - 2);
    }
    if (left > right)
        return current;
    // Accepter la poignée glissée parallèlement au trait, mais aussi le
    // geste qui vient viser directement le nouveau raccord avec le pointeur.
    auto offset = camera.screen(projected[old]) + (at - origin);
    double best = std::numeric_limits<double>::infinity();
    int target = current;
    for (int i = left; i <= right; ++i) {
        auto p = camera.screen(projected[i]);
        auto d = p - at, a = p - offset;
        auto cost = std::min(QPointF::dotProduct(d, d), QPointF::dotProduct(a, a) + 25.);
        if (cost < best - .25 ||
            (std::abs(cost - best) <= .25 && std::abs(i - current) < std::abs(target - current))) {
            target = i;
            best = cost;
        }
    }
    return target;
}

MapWidget::Target MapWidget::targetAt(QPointF at, Qt::KeyboardModifiers mods) const {
    if (!pointerActive() || mods.testFlag(Qt::ShiftModifier) || rectangleActive)
        return {};
    bool force = mods.testFlag(Qt::ControlModifier);
    if (!force) {
        if (auto r = gripRange()) {
            for (bool start : {true, false}) {
                auto p = boundaryCenter(start) - at;
                if (std::abs(p.x()) <= badgeWidth / 2. && std::abs(p.y()) <= 14)
                    return {start ? Grip::Start : Grip::End, start ? r->first : r->last};
            }
        }
        if (!mapOnly && chosenPassage >= 0 && chosenPassage < int(projected.size()) &&
            near(camera.screen(projected[chosenPassage]) + QPointF(19, -18), at, 11))
            return {Grip::Minus, chosenPassage};
        if (int mark = markHit(at); mark >= 0)
            return {Grip::Mark, mark};
        int found = -1;
        double best = 13.;
        for (int i : passages) {
            auto delta = camera.screen(projected[i]) - at;
            auto d = delta.manhattanLength();
            if (d <= best) {
                best = d;
                found = i;
            }
        }
        if (found >= 0)
            return {Grip::Passage, found};
        if (!passages.empty()) {
            QFontMetrics font(typeface(12, QFont::Bold));
            QPointF previous(-200, -200);
            int n = 0;
            for (int i : passages) {
                ++n;
                auto p = camera.screen(projected[i]);
                if (!rect().adjusted(-16, -16, 16, 16).contains(p.toPoint()) ||
                    (i != chosenPassage && near(p, previous, 58)))
                    continue;
                previous = p;
                if (at.y() < p.y() + 5 || at.y() > p.y() + 26)
                    continue;
                int width = font.horizontalAdvance(QString("P%1").arg(n)) + 12;
                QRectF box(p.x() + 11, p.y() + 5, width, 21);
                if (box.right() > this->width())
                    box.moveRight(p.x() - 11);
                if (box.contains(at))
                    return {Grip::Passage, i};
            }
        }
        if (chosenPoint >= 0 && chosenPoint < int(projected.size()) && !gripRange() &&
            near(camera.screen(projected[chosenPoint]), at, 7))
            return {Grip::Point, chosenPoint};
        if (paintVertices) {
            QPointF previous(-200, -200);
            for (int i = 0; i < int(projected.size()); ++i) {
                auto pos = camera.screen(projected[i]);
                if (!rect().adjusted(-16, -16, 16, 16).contains(pos.toPoint()) ||
                    (pos - previous).manhattanLength() < 14.)
                    continue;
                previous = pos;
                if (near(at, pos, 6))
                    return {Grip::Point, i};
            }
        }
        if (inspection == Inspect::None && hit(at) >= 0)
            return {};
    }
    if (auto h = traceHit(at, -1))
        return {Grip::Line, qRound(h->at)};
    if (!pullAllowed)
        if (auto h = pick(unproject(camera.worldPoint(at))))
            return {Grip::Line, qRound(*h)};
    return {};
}
void MapWidget::handleHover(Qt::KeyboardModifiers mods) {
    auto pick = targetAt(position, mods);
    if (pick.kind == Grip::Line && pullAllowed) {
        auto h = traceHit(position, -1);
        hover(h ? std::optional(camera.screen(project(tracePoint(*trip, h->at).geo))) : std::nullopt);
    } else
        hover();
    setCursor(rectangleActive                              ? Qt::CrossCursor
              : pick.kind == Grip::None                    ? Qt::OpenHandCursor
              : (pick.kind == Grip::Minus || !pullAllowed) ? Qt::PointingHandCursor
              : pick.kind == Grip::Line                    ? Qt::CrossCursor
                                                           : Qt::SizeAllCursor);
}

QString MapWidget::targetTip(QPointF at, Qt::KeyboardModifiers mods) const {
    auto v = targetAt(at, mods);
    if (v.kind == Grip::None)
        return {};
    if (!pullAllowed)
        return "Glissement verrouillé · cliquez sur le cadenas pour le réactiver";
    QString text;
    switch (v.kind) {
    case Grip::Start:
    case Grip::End:
        return QString("Faire glisser la borne %1 le long du tracé · nº %2")
            .arg(v.kind == Grip::Start ? "A" : "B")
            .arg(v.index + 1);
    case Grip::Passage:
        text = QString("Déplacer le passage P%1 · clic pour le retirer ou le libérer")
                   .arg(passageNumber(passages, v.index));
        break;
    case Grip::Minus:
        return "Retirer le passage et recalculer la liaison";
    case Grip::Point:
        text = QString("Déplacer le point GPS nº %1 · Ctrl+glisser pour recalculer").arg(v.index + 1);
        break;
    case Grip::Mark:
        return "Déplacer le repère GPX · clic pour modifier sa fiche";
    case Grip::Line:
        text = "Tirer le trajet pour imposer un passage · clic, puis Maj+clic pour fixer A et B";
        break;
    default:
        break;
    }
    auto ids = occurrences(*trip, projected, camera, at);
    if (ids.size() > 1) {
        for (auto id : ids)
            text += "\n" + describe(*trip, id);
        text += "\nClic droit pour choisir le passage.";
    }
    return text;
}

void MapWidget::addOccurrenceMenu(QMenu *menu, QPoint pos) {
    auto ids = occurrences(*trip, projected, camera, pos);
    if (ids.size() < 2)
        return;
    auto sub = menu->addMenu("Choisir à ce croisement");
    sub->setObjectName("occurrences");
    for (int i : ids) {
        auto description = describe(*trip, i);
        auto p = trip->points[i].geo;
        sub->addAction(description, this, [this, p, i] { emit vertexSelected(i, p, {}); });
        if (chosenPoint >= 0)
            sub->addAction("   Étendre jusqu’ici · " + km(trip->points[i].metres), this,
                           [this, p, i] { emit vertexSelected(i, p, Qt::ShiftModifier); });
    }
}
bool MapWidget::releaseGrip(QMouseEvent *e) {
    const auto target = grabbed;
    const auto pos = e->position();
    bool moved = drag || (pos - origin).manhattanLength() >= 5;
    if (target.kind == Grip::None) {
        if (draggedIndex >= 0 || moved || rectangleActive)
            return false;
        // Un clic dans le fond désélectionne. L'ajout d'une étape
        // reste accessible au clic droit ou depuis l'itinéraire.
    }
    std::optional<TracePart> next;
    if (moved && movingBounds) {
        int at = slideTo(pos);
        next = *movingBounds;
        if (target.kind == Grip::Start)
            next->first = at;
        else
            next->last = at;
    }
    pressed = drag = false;
    movingBounds.reset();
    grabbed = {};
    draggedIndex = -1;
    setCursor(Qt::OpenHandCursor);
    auto point = unproject(camera.worldPoint(pos));
    if (next)
        emit boundsChanged(next->first, next->last);
    else if (moved && (target.kind == Grip::Point || target.kind == Grip::Mark)) {
        auto p = target.kind == Grip::Point ? projected.at(target.index)
                                            : project(trip->marks.at(target.index).point);
        auto geo = unproject(camera.worldPoint(camera.screen(p) + pos - origin));
        if (target.kind == Grip::Point)
            emit vertexMoved(target.index, geo);
        else
            emit markMoved(target.index, geo);
    } else if (!moved) {
        auto mods = e->modifiers();
        if (target.kind == Grip::Passage || target.kind == Grip::Minus)
            emit passageSelected(target.index, target.kind == Grip::Minus);
        else if (target.kind == Grip::Mark)
            emit markSelected(target.index);
        else if (target.kind == Grip::Start || target.kind == Grip::End)
            flash(QString("Borne %1 · nº %2 · %3")
                      .arg(target.kind == Grip::Start ? "A" : "B")
                      .arg(target.index + 1)
                      .arg(km(trip->points[target.index].metres)));
        else {
            int id = target.index;
            if (id < 0) {
                if (auto n = pick(point))
                    id = qRound(*n);
            }
            emit vertexSelected(id, point, mods);
        }
    }
    updateDisplay();
    return true;
}

void MapWidget::drawBounds(QPainter &p, TracePart r, bool automatic) {
    if (r.first < 0 || r.last >= int(projected.size()) || r.first >= r.last)
        return;
    if (movingBounds) {
        QPolygonF path;
        for (int i = r.first; i <= r.last; ++i)
            path << camera.screen(projected[i]);
        p.setPen(QPen(QColor(246, 164, 18, 140), 15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(path);
    }
    const QColor tint = automatic ? QColor("#46576d") : QColor("#a94713");
    for (bool first : {true, false}) {
        int n = first ? r.first : r.last;
        auto at = camera.screen(projected[n]);
        if (!rect().adjusted(-20, -20, 20, 20).contains(at.toPoint()))
            continue;
        auto pos = automatic ? at + QPointF(first ? -36 : 36, 30) : boundaryCenter(first);
        p.setPen(QPen(Qt::white, 4));
        p.drawLine(at, pos);
        p.setPen(QPen(tint, 2));
        p.drawLine(at, pos);
        p.setBrush(Qt::white);
        p.drawEllipse(at, 5, 5);
        p.setBrush(tint);
        p.setPen(QPen(Qt::white, 1.8));
        auto box = QRectF(pos.x() - badgeWidth / 2., pos.y() - 13, badgeWidth, 26);
        p.drawRoundedRect(box, 7, 7);
        p.setFont(typeface(12, QFont::Bold));
        p.drawText(box, Qt::AlignCenter,
                   QString("%1 %2").arg(automatic ? (first ? "‹" : "›") : (first ? "A" : "B")).arg(n + 1));
    }
}
void MapWidget::drawHandles(QPainter &p) {
    if (!unified || !trip || selection || proposed.keptAfterTrim || inspection == Inspect::Place)
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const auto visible = rect().adjusted(-16, -16, 16, 16);
    const QColor blue("#214ed4"), green("#006b58"), orange("#b45309");
    bool edit = !live && !proposed.track && !removing;
    if (edit && paintVertices) {
        p.setPen(QPen(blue, 1.75));
        p.setBrush(Qt::white);
        QPointF prev(-200, -200);
        for (auto point : projected) {
            auto pos = camera.screen(point);
            if (!visible.contains(pos.toPoint()) || (pos - prev).manhattanLength() < 14.)
                continue;
            p.drawEllipse(pos, 3.8, 3.8);
            prev = pos;
        }
    }
    auto r = gripRange();
    if (edit && !r && chosenPoint >= 0 && chosenPoint < int(projected.size()) && chosenPassage < 0) {
        int i = chosenPoint;
        bool moving = drag && grabbed.kind == Grip::Point;
        if (moving)
            i = grabbed.index;
        auto at = camera.screen(projected[i]);
        if (moving) {
            at += position - origin;
            p.setPen(QPen(orange, 2.5, Qt::DashLine, Qt::RoundCap));
            if (i && !trip->points[i].newPart)
                p.drawLine(camera.screen(projected[i - 1]), at);
            if (i + 1 < int(projected.size()) && !trip->points[i + 1].newPart)
                p.drawLine(at, camera.screen(projected[i + 1]));
        }
        p.setPen(QPen(Qt::white, 3));
        p.setBrush(Qt::white);
        p.drawEllipse(at, 8, 8);
        p.setPen(QPen(orange, 2.5));
        p.drawEllipse(at, 7, 7);
        if (visible.contains(at.toPoint())) {
            p.setFont(typeface(12, QFont::DemiBold));
            auto label = QString("Nº %1 · %2").arg(i + 1).arg(km(trip->points[i].metres));
            auto width = p.fontMetrics().horizontalAdvance(label) + 16;
            QRectF box(at.x() + 12, at.y() - 29, width, 23);
            if (box.right() > this->width() - 4)
                box.moveRight(at.x() - 12);
            p.setPen(QPen(Qt::white, 1.3));
            p.setBrush(orange);
            p.drawRoundedRect(box, 6, 6);
            p.drawText(box, Qt::AlignCenter, label);
        }
    } else if (edit && drag && grabbed.kind == Grip::Point) {
        int i = grabbed.index;
        auto at = camera.screen(projected[i]) + position - origin;
        p.setPen(QPen(orange, 2., Qt::DashLine));
        if (i && !trip->points[i].newPart)
            p.drawLine(camera.screen(projected[i - 1]), at);
        if (i + 1 < int(projected.size()) && !trip->points[i + 1].newPart)
            p.drawLine(at, camera.screen(projected[i + 1]));
        p.setPen(QPen(orange, 2));
        p.setBrush(Qt::white);
        p.drawEllipse(at, 7, 7);
    }
    if (r)
        drawBounds(p, *r);
    if (live) {
        auto part = live->portion();
        auto current = TracePart{qRound(part.start), qRound(part.finish)};
        if (!r || *r != current)
            drawBounds(p, current, true);
    }
    if (passageJoins && (!r || *passageJoins != *r) && !live && !proposed.track)
        drawBounds(p, *passageJoins, true);
    if (edit) {
        p.setFont(typeface(12, QFont::Bold));
        QPointF prev(-200, -200);
        int n = 0;
        for (int i : passages) {
            ++n;
            auto at = camera.screen(projected[i]);
            if (!visible.contains(at.toPoint()))
                continue;
            bool selected = i == chosenPassage;
            bool dense = !selected && near(at, prev, 58);
            if (!dense)
                prev = at;
            double size = selected ? 13. : dense ? 6. : 10.;
            p.setPen(QPen(Qt::white, 2., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(selected ? orange : green);
            p.drawPolygon(QPolygonF{at + QPointF(0, -size), at + QPointF(size, 0), at + QPointF(0, size),
                                    at - QPointF(size, 0)});
            if (!dense) {
                auto tag = QString("P%1").arg(n);
                int width = p.fontMetrics().horizontalAdvance(tag) + 12;
                QRectF box(at.x() + 11, at.y() + 5, width, 21);
                if (box.right() > this->width())
                    box.moveRight(at.x() - 11);
                p.drawRoundedRect(box, 6, 6);
                p.drawText(box, Qt::AlignCenter, tag);
            }
            if (selected && !mapOnly) {
                auto del = at + QPointF(19, -18);
                p.setBrush(QColor("#ab2f21"));
                p.drawEllipse(del, 10, 10);
                p.drawLine(del - QPointF(4, 0), del + QPointF(4, 0));
            }
        }
    }
    p.restore();
}
} // namespace offroad
