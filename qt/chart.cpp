// SPDX-License-Identifier: GPL-3.0-or-later
#include "chart.h"
#include "style.h"
#include <QMouseEvent>
#include <QPainterPath>
#include <QToolTip>
#include <QtConcurrentRun>

namespace offroad {
namespace {
constexpr int leftPad = 74, rightPad = 32;
QString altitudeLabel(double height, int precision) {
    auto number = decimal(height, precision);
    if (number.contains(',')) {
        while (number.endsWith('0'))
            number.chop(1);
        if (number.endsWith(','))
            number.chop(1);
    }
    return number + " m";
}

void drawElevation(QPainter &p, QRectF rect, const Track &t, const ElevationProfile &profile, int active) {
    if (t.empty() || t.length() <= 0)
        return;
    p.save();
    p.translate(rect.topLeft());
    bool paper = p.device()->devType() != QInternal::Widget;
    const auto &c = paper ? Theme{} : theme();
    QColor ink(c.text), muted(c.muted), line(c.edge), brand(c.brand);
    QColor colors[]{QColor("#abb9b9"), QColor("#4981bc"), QColor("#c78739")};
    const double w = rect.width(), h = rect.height(), width = w - leftPad - rightPad;
    auto x = [&](double d) { return leftPad + width * d / t.length(); };
    const double low = profile.minimum, high = profile.maximum;
    const double top = 46, bottom = h - 42;
    auto y = [&](double z) {
        return high > low ? bottom - (z - low) / (high - low) * (bottom - top) : (bottom + top) / 2.;
    };
    p.fillRect(QRectF(0, 0, w, h), QColor(c.bg));
    p.fillRect(QRectF(0, 0, w, 1), line);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(ink);
    p.setFont(typeface(15, QFont::Bold));
    QString title = "Profil";
    if (profile.covered > 0)
        title += QString("     D+ %1 m    D− %2 m").arg(qRound(profile.up)).arg(qRound(profile.down));
    if (profile.fromTerrain)
        title += QString("    ·    MNT IGN · %1 points").arg(profile.fromTerrain);
    else if (profile.estimated)
        title += "    ·    Estimations en pointillés";
    if (profile.available() && profile.partial())
        title += "    ·    Partiel";
    p.drawText(QRectF(20, 8, w - 30, 24), Qt::AlignVCenter, title);
    const int titleEnd = 34 + p.fontMetrics().horizontalAdvance(title);
    double legend = w - 20;
    auto entry = [&](int i, QString label, double metres) {
        if (metres < .01 || w < 620)
            return;
        p.setFont(typeface(12, QFont::DemiBold));
        QString text =
            label + " " +
            (w >= 760 ? km(metres, 1) : QString::number(qRound(metres * 100. / t.length())) + " %");
        auto textWidth = p.fontMetrics().horizontalAdvance(text);
        if (legend - textWidth - 34 < titleEnd)
            return;
        legend -= textWidth;
        p.setPen(muted);
        p.drawText(QRectF(legend, 8, textWidth + 2, 24), Qt::AlignVCenter, text);
        legend -= 16;
        p.setBrush(colors[i]);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(legend, 15, 10, 10), 2, 2);
        legend -= 16;
    };
    entry(0, "Sol inconnu", t.length() - t.paved - t.dirt);
    entry(1, "Revêtu", t.paved);
    entry(2, "Non revêtu", t.dirt);
    p.setFont(typeface(11, QFont::Medium));
    if (profile.available()) {
        for (int i = 0; i < 3; ++i) {
            if (low == high ? i != 1 : (i == 1 && bottom - top < 47))
                continue;
            const double pos = top + i * (bottom - top) / 2.;
            const double value = i == 0 ? high : i == 2 ? low : (high + low) * .5;
            p.setPen(line);
            p.drawLine(QPointF(leftPad, pos), QPointF(w - rightPad, pos));
            p.setPen(i == 1 ? muted : ink);
            p.setFont(typeface(11, i == 1 ? QFont::Medium : QFont::DemiBold));
            const int precision = high - low < 1 ? 2 : 1;
            QString label = altitudeLabel(value, precision);
            if (i != 1) {
                label.prepend(i == 0 ? "Max " : "Min ");
                if (p.fontMetrics().horizontalAdvance(label) > leftPad - 9)
                    p.setFont(typeface(10, QFont::DemiBold));
            }
            p.drawText(QRectF(1, pos - 9, leftPad - 8, 18), Qt::AlignRight | Qt::AlignVCenter, label);
        }
        QLinearGradient gradient(0, top, 0, bottom);
        QColor a = brand, b = brand;
        a.setAlpha(96);
        b.setAlpha(13);
        if (paper) {
            a = QColor("#b4dfcf");
            b = QColor("#eff9f5");
        }
        gradient.setColorAt(0, a);
        gradient.setColorAt(1, b);
        // La sélection et le survol ne changent ni les valeurs ni les bornes.
        // Séparer le trait des mesures de celui des hauteurs estimées. Une
        // mesure isolée compte aussi dans les extrêmes et reste visible.
        QPainterPath path;
        QPointF first;
        bool started = false, dashed = false;
        auto finish = [&] {
            if (!started)
                return;
            if (path.isEmpty()) {
                p.setPen(Qt::NoPen);
                p.setBrush(brand);
                p.drawEllipse(first, 2., 2.);
            } else {
                auto filled = path;
                filled.lineTo(path.currentPosition().x(), bottom);
                filled.lineTo(first.x(), bottom);
                filled.closeSubpath();
                p.fillPath(filled, gradient);
                p.strokePath(
                    path, QPen(brand, 2, dashed ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            }
            path = QPainterPath();
            started = false;
        };
        for (size_t i = 0; i < t.points.size(); ++i) {
            const auto &pt = t.points[i];
            const double height = profile.heights[i];
            if (pt.newPart || !std::isfinite(height))
                finish();
            if (!std::isfinite(height))
                continue;
            QPointF next{x(pt.metres), y(height)};
            if (!started) {
                first = next;
                path.moveTo(first);
                started = true;
                continue;
            }
            bool estimated = !std::isfinite(pt.height) || !std::isfinite(t.points[i - 1].height) ||
                             profile.resolution(i) || profile.resolution(i - 1);
            if (!path.isEmpty() && estimated != dashed) {
                auto joint = path.currentPosition();
                finish();
                first = joint;
                path.moveTo(first);
                started = true;
            }
            dashed = estimated;
            path.lineTo(next);
        }
        finish();
    } else {
        p.setPen(muted);
        p.setFont(typeface(13));
        p.drawText(QRectF(leftPad, top, width, bottom - top), Qt::AlignCenter,
                   "Altitude indisponible sur cette trace");
    }
    p.fillRect(QRectF(leftPad, bottom + 5, width, 7), colors[0]);
    for (auto &s : t.sections) {
        double a = x(t.points[s.from].metres), b = x(t.points[s.to].metres);
        p.fillRect(QRectF(a, bottom + 5, b - a, 7), colors[int(surface(view(s.tags)))]);
    }
    p.setPen(muted);
    p.setFont(typeface(11, QFont::Medium));
    int n = w > 760 ? 6 : 4;
    for (int i = 0; i <= n; ++i) {
        double metres = t.length() * i / n;
        auto value = i == 0 ? QString("0") : km(metres, t.length() < 5000 ? 2 : 1);
        p.drawText(QRectF(std::min(x(metres) - 43, w - 90), bottom + 15, 86, 20), Qt::AlignCenter, value);
    }
    if (active >= 0 && active < int(t.points.size())) {
        const auto &pt = t.points[active];
        double xx = x(pt.metres);
        p.setPen(QPen(ink, 1.3));
        p.drawLine(QPointF(xx, top - 5), QPointF(xx, bottom + 12));
        if (std::isfinite(profile.heights[active])) {
            p.setPen(QPen(Qt::white, 2));
            p.setBrush(brand);
            p.drawEllipse(QPointF(xx, y(profile.heights[active])), 4.8, 4.8);
        }
    }
    p.restore();
}
} // namespace

void elevation(QPainter &p, QRectF rect, const Track &t, int active) {
    drawElevation(p, rect, t, elevationProfile(t), active);
}

Chart::Chart(QWidget *parent) : QWidget(parent) {
    setObjectName("profile");
    setMouseTracking(true);
    setFixedHeight(172);
    setCursor(Qt::CrossCursor);
    setAccessibleName("Profil d’altitude et revêtements");
    hide();
}
Chart::~Chart() {
    if (pending)
        *pending = true;
}

void Chart::setTrack(Journey result, Maps maps) {
    if (pending)
        *pending = true;
    pending.reset();
    trip = std::move(result);
    brushStart.reset();
    active = -1;
    range();
    values = trip ? elevationProfile(*trip) : ElevationProfile{};
    setVisible(trip && trip->length() > 0);
    emit profileChanged();
    update();
    if (!trip || !values.partial() ||
        (terrainDirectory.isEmpty() && (trip->airLine || !maps || !maps->routable())))
        return;
    // Le même GPX peut être remplacé, annulé ou rétabli avant la fin
    // de la lecture OBF. Seul le calcul demandé en dernier peut s'afficher.
    pending = std::make_shared<std::atomic_bool>(false);
    auto *worker = new QFutureWatcher<ElevationProfile>(this);
    connect(worker, &QFutureWatcher<ElevationProfile>::finished, this, [this, worker, flag = pending] {
        worker->deleteLater();
        if (pending != flag)
            return;
        pending.reset();
        auto completed = worker->result();
        if (completed.estimated) {
            values = std::move(completed);
            emit profileChanged();
            update();
        }
    });
    worker->setFuture(
        QtConcurrent::run([maps = std::move(maps), source = trip, flag = pending, dir = terrainDirectory] {
            try {
                return elevationProfile(*source, maps.get(), [flag] { return flag->load(); }, dir);
            } catch (const std::exception &) {
                // Le profil des mesures GPX reste utilisable même sans carte lisible.
                return ElevationProfile{};
            }
        }));
}
void Chart::highlight(int i) {
    active = i;
    update();
}
void Chart::range(double left, double right) {
    if (start == left && finish == right && areas.empty())
        return;
    areas.clear();
    start = left;
    finish = right;
    update();
}
void Chart::ranges(Ranges selection) {
    if (areas == selection && start < 0)
        return;
    areas = std::move(selection);
    start = finish = -1;
    update();
}
void Chart::paintEvent(QPaintEvent *) {
    if (trip && trip->length() > 0) {
        QPainter painter(this);
        drawElevation(painter, rect(), *trip, values, active);
        auto band = [&](double start, double finish) {
            auto x = [&](double d) { return leftPad + (width() - leftPad - rightPad) * d / trip->length(); };
            if (finish > start)
                painter.fillRect(QRectF(x(start), 38, x(finish) - x(start), height() - 67),
                                 QColor(225, 113, 35, 38));
            painter.setPen(QPen(QColor("#b95318"), 2));
            for (auto d : {start, finish})
                if (d >= 0)
                    painter.drawLine(QPointF(x(d), 38), QPointF(x(d), height() - 29));
        };
        if (start >= 0)
            band(start, finish);
        for (auto r : areas)
            if (r.first >= 0 && r.last < int(trip->points.size()))
                band(trip->points[r.first].metres, trip->points[r.last].metres);
    }
}
int Chart::at(double x) const {
    double d = std::clamp((x - leftPad) / std::max(1, width() - leftPad - rightPad), 0., 1.) * trip->length();
    auto &pts = trip->points;
    auto it =
        std::lower_bound(pts.begin(), pts.end(), d, [](const Point &pt, double m) { return pt.metres < m; });
    if (it == pts.end())
        return int(pts.size()) - 1;
    if (it != pts.begin() && d - (it - 1)->metres < it->metres - d)
        --it;
    return int(it - pts.begin());
}
void Chart::mouseMoveEvent(QMouseEvent *e) {
    if (!trip)
        return;
    int i = at(e->position().x());
    if (brushing && brushStart && e->buttons().testFlag(Qt::LeftButton)) {
        QToolTip::hideText();
        if (brushOp == SelectionOp::Replace)
            emit rangeSelected(*brushStart, i);
        return;
    }
    highlight(i);
    const auto &point = trip->points[i];
    QStringList text{km(point.metres)};
    if (std::isfinite(point.height))
        text << altitudeLabel(point.height, 2) +
                    (point.terrainStep ? QString(" (MNT IGN · pas de %1 m)").arg(point.terrainStep)
                                       : QString());
    else if (std::isfinite(values.heights[i]))
        text << altitudeLabel(values.heights[i], 1) +
                    (values.resolution(i) ? QString(" (MNT IGN · pas de %1 m)").arg(values.resolution(i))
                                          : QString(" (estimation de la carte)"));
    else
        text << "Altitude inconnue";
    for (auto &s : trip->sections)
        if (i >= s.from && i <= s.to) {
            text << surfaceLabel(view(s.tags));
            if (!s.name.isEmpty())
                text << s.name;
            break;
        }
    QToolTip::showText(e->globalPosition().toPoint(), text.join(" · ").toHtmlEscaped(), this);
    emit hoverPoint(i);
}
void Chart::leaveEvent(QEvent *) {
    highlight(-1);
    emit hoverPoint(-1);
}
void Chart::mousePressEvent(QMouseEvent *e) {
    brushOp = SelectionOp::Replace;
    if (trip && brushing && e->button() == Qt::LeftButton && e->modifiers().testFlag(Qt::ControlModifier) &&
        (e->modifiers().testFlag(Qt::ShiftModifier) || e->modifiers().testFlag(Qt::AltModifier))) {
        brushStart = at(e->position().x());
        brushOp = e->modifiers().testFlag(Qt::AltModifier) ? SelectionOp::Subtract : SelectionOp::Add;
        return;
    }
    if (trip && e->button() == Qt::LeftButton && e->modifiers().testFlag(Qt::ShiftModifier))
        emit rangePoint(at(e->position().x()));
    else if (trip && e->button() == Qt::LeftButton) {
        int index = at(e->position().x());
        if (brushing)
            brushStart = index;
        emit selectedPoint(index);
    } else if (trip && e->button() == Qt::RightButton)
        emit pointMenu(at(e->position().x()), e->globalPosition().toPoint());
}
void Chart::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton || !brushStart || !trip)
        return;
    int from = *brushStart, to = at(e->position().x());
    brushStart.reset();
    if (brushing && brushOp != SelectionOp::Replace)
        emit rangeCombined(from, to, brushOp);
    else if (brushing && from != to)
        emit rangeSelected(from, to);
}
} // namespace offroad
