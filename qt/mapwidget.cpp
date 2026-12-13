// SPDX-License-Identifier: GPL-3.0-or-later
#include "mapwidget.h"
#include "mapdisplay.h"
#include "maptexture.h"
#include "style.h"
#include "trailcontrols.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainterPath>
#include <QScreen>
#include <QToolTip>
#include <QWheelEvent>
#include <QtConcurrentRun>

namespace offroad {
namespace {
constexpr int fadeMs = 100;
QRectF coverage(const View &camera, const View &image) {
    auto half = image.middle() * std::exp2(camera.zoom - image.zoom);
    auto center = camera.screen(image.center);
    return {center - half, center + half};
}
} // namespace

MapWidget::MapWidget(QWidget *parent) : QWidget(parent) {
    setObjectName("map");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::OpenHandCursor);
    display = createMapDisplay(this);
    setAccessibleName("Carte interactive");
    auto control = [&](QString text, QString shape, QString help) {
        auto *b = button(text, shape, "tool", help);
        b->setParent(this);
        b->setFixedSize(text.isEmpty() ? 40 : 103, 40);
        b->setIconSize(QSize(21, 21));
        b->setIcon(icon(shape, "#243e40"));
        b->setStyleSheet(
            "QPushButton {color:#243e40; background:#ffffff; border:1px solid #dfe5e0; border-radius:10px;}"
            "QPushButton:hover{background:#edf5f1;} QPushButton:checked{background:#006b58; color:white; "
            "border:0;}");
        floating(b);
        return b;
    };
    trails = control(" Pistes", "layers", "Renforcer les chemins, les pistes et les itinéraires VTT");
    trails->setObjectName("trails");
    trails->setToolTip("Afficher les niveaux des chemins. Utilisez Légende pour choisir l’échelle.");
    legendButton = control(" Légende", "info", "Voir les niveaux des pistes et sentiers · Ctrl+Maj+L");
    legendButton->setObjectName("legend");
    legendButton->setFixedWidth(111);
    legendButton->setCheckable(true);
    legend = new TrailLegend(this);
    legend->hide();
    connect(legendButton, &QPushButton::toggled, this, [this](bool on) {
        if (on)
            trails->setChecked(true);
        legendButton->setIcon(icon("info", on ? "#ffffff" : "#243e40"));
        legend->setVisible(on);
        if (on)
            legend->raise();
    });
    connect(legend, &TrailLegend::dismissed, this, &MapWidget::closeLegend);
    connect(legend, &TrailLegend::settingsRequested, this, &MapWidget::trailRulesRequested);
    connect(legend, &TrailLegend::scaleChanged, this, &MapWidget::setTrailScale);
    trails->setCheckable(true);
    connect(trails, &QPushButton::toggled, this, [this](bool on) {
        camera.trails = on;
        if (!on)
            closeLegend();
        trails->setIcon(icon("layers", on ? "#ffffff" : "#243e40"));
        redraw(0);
    });
    trails->setChecked(true);
    editTrace = control(" Modifier une portion", "pencil", "Recalculer une portion de la trace · Ctrl+E");
    editTrace->setFixedWidth(184);
    editTrace->setObjectName("editTrace");
    editTrace->setCheckable(true);
    editTrace->hide();
    connect(editTrace, &QPushButton::clicked, this, &MapWidget::editRequested);
    plus = control({}, "plus", "Zoom avant (+)");
    minus = control({}, "minus", "Zoom arrière (−)");
    plus->setObjectName("zoomIn");
    minus->setObjectName("zoomOut");
    fitButton = control({}, "fit", "Cadrer le parcours (F)");
    home = control({}, "locate", "Vue de l’Occitanie");
    connect(plus, &QPushButton::clicked, this, [this] { zoomBy(1, camera.middle()); });
    connect(minus, &QPushButton::clicked, this, [this] { zoomBy(-1, camera.middle()); });
    connect(fitButton, &QPushButton::clicked, this, &MapWidget::fit);
    connect(home, &QPushButton::clicked, this, [this] { locate({43.63, 2.1}, 8); });
    animation.setTimerType(Qt::PreciseTimer);
    connect(&animation, &QTimer::timeout, this, &MapWidget::animate);
    repaintLater.setSingleShot(true);
    clearToast.setSingleShot(true);
    connect(&repaintLater, &QTimer::timeout, this, &MapWidget::refresh);
    connect(&clearToast, &QTimer::timeout, this, [this] {
        toast.clear();
        updateDisplay();
    });
    connect(&worker, &QFutureWatcher<MapImage>::finished, this, [this] {
        busy = false;
        if (stop && !*stop)
            installFrame(worker.result());
        else if (!repaintLater.isActive() && !matches(frame))
            refresh();
    });
    connect(&overviewWorker, &QFutureWatcher<MapImage>::finished, this, [this] {
        if (!*stopOverview) {
            auto result = overviewWorker.result();
            if (result.error.isEmpty()) {
                overview = std::move(result);
                if (zoom || drag)
                    updateDisplay();
            }
        }
        stopOverview.reset();
        if (overviewPending)
            prepareOverview();
    });
}
MapWidget::~MapWidget() {
    if (stop)
        *stop = true;
    if (stopOverview)
        *stopOverview = true;
    worker.waitForFinished();
    overviewWorker.waitForFinished();
}
void MapWidget::setMaps(Maps files) {
    maps = std::move(files);
    if (stopOverview)
        *stopOverview = true;
    frame = previous = overview = {};
    fade.invalidate();
    redraw(0);
}
void MapWidget::setPlan(std::vector<Geo> points, bool loop, bool arrivalFirst) {
    plan = std::move(points);
    closed = loop;
    onlyEnd = arrivalFirst;
    pin.reset();
    updateDisplay();
}
void MapWidget::setTrack(Journey result) {
    trip = std::move(result);
    historyPart.reset();
    projected.clear();
    fixedTrace = {};
    hover();
    if (trip) {
        projected.reserve(trip->points.size());
        for (auto &point : trip->points)
            projected.push_back(project(point.geo));
    }
    setPortion({});
    editTrace->setVisible(trip && !trip->airLine);
    active = -1;
    updateDisplay();
}
void MapWidget::setPortion(std::optional<Portion> part, Journey preview) {
    bool toggle = bool(part) != bool(selection) || editTrace->isChecked() != bool(part);
    hover();
    selection = std::move(part);
    alternative = std::move(preview);
    if (toggle) {
        editTrace->setChecked(bool(selection));
        editTrace->setText(selection ? " Quitter l’édition" : " Modifier une portion");
        editTrace->setToolTip(selection ? "Quitter en gardant le brouillon · Ctrl+E"
                                        : "Recalculer une portion de la trace · Ctrl+E");
        editTrace->setIcon(icon(selection ? "close" : "pencil", selection ? "#ffffff" : "#243e40"));
        setCursor(selection ? Qt::CrossCursor : Qt::OpenHandCursor);
    }
    updateDisplay();
}
std::optional<double> MapWidget::pick(Geo point, double after) const {
    if (!trip || trip->airLine)
        return {};
    return nearestPoint(*trip, point, 15 * metresPerUnit(camera.center.y) / pixels(camera.zoom), after,
                        &projected);
}
void MapWidget::fitPortion() {
    if (!trip || !selection || !selection->complete())
        return;
    Bounds b;
    for (auto g : plan)
        b.include(project(g));
    for (int i = int(std::ceil(selection->start)); i <= selection->finish; ++i)
        b.include(project(trip->points[i].geo));
    if (alternative)
        for (auto &pt : alternative->points)
            b.include(project(pt.geo));
    zoom.reset();
    camera.fit(b, 78);
    redraw(0);
}
void MapWidget::highlightHistory(std::optional<Portion> part, bool fit) {
    historyPart = part;
    if (fit && part && trip) {
        Bounds box;
        for (int i = int(part->start); i <= int(part->finish); ++i)
            box.include(projected.at(i));
        zoom.reset();
        camera.fit(box, 80);
        redraw(0);
    }
    updateDisplay();
}
void MapWidget::showPoint(int index, bool recenter) {
    active = index;
    if (!live && trip && active >= 0 && active < int(trip->points.size()) && recenter)
        locate(trip->points[active].geo, std::max(15., camera.zoom));
    updateDisplay();
}
void MapWidget::setTrails(bool on) {
    trails->setChecked(on);
}
void MapWidget::toggleLegend() {
    legendButton->click();
}
bool MapWidget::closeLegend() {
    bool visible = legendButton->isChecked();
    legendButton->setChecked(false);
    return visible;
}
void MapWidget::setTrailScale(TrailScale scale) {
    if (camera.scale == scale)
        return;
    camera.scale = scale;
    static const std::array<const char *, trailScaleCount> titles{" Pistes", " Niv. VTT", " Sol",
                                                                  " Niv. SAC"};
    trails->setText(titles.at(int(scale)));
    legend->setScale(scale);
    redraw(0);
}
void MapWidget::locate(Geo g, double z, bool mark) {
    zoom.reset();
    camera.center = project(g);
    camera.zoom = std::clamp(z, 3., 19.);
    pin = mark ? std::optional<Geo>(g) : std::nullopt;
    redraw(0);
}
void MapWidget::fit() {
    Bounds b;
    for (auto g : plan)
        b.include(project(g));
    if (trip)
        for (auto &p : trip->points)
            b.include(project(p.geo));
    if (alternative)
        for (auto &p : alternative->points)
            b.include(project(p.geo));
    if (!b.valid()) {
        locate({43.6015, 1.444}, 14);
        return;
    }
    zoom.reset();
    camera.fit(b);
    redraw(0);
}
View MapWidget::Zoom::at(View v, double z) const {
    // Conserver le même point OBF sous le pointeur, y compris entre deux crans.
    auto c = focus - (anchor - v.middle()) / pixels(z);
    v.center = {clamp31(std::round(c.x())), clamp31(std::round(c.y()))};
    v.zoom = z;
    return v;
}

void MapWidget::zoomBy(double levels, QPointF anchor) {
    if (live || pressed || !std::isfinite(levels) || levels == 0)
        return;
    if (zoom && zoom->anchor == anchor)
        animate();
    const double goal = zoom ? zoom->end : camera.zoom;
    const double z = std::clamp(goal + levels, 3., 19.);
    if (z == goal)
        return;
    // Les événements rapprochés s'ajoutent à la destination. On repart de
    // l'image affichée sans enfiler une animation entière par cran.
    QPointF focus = camera.center.point() + (anchor - camera.middle()) / pixels(camera.zoom);
    if (zoom && zoom->anchor == anchor)
        focus = zoom->focus;
    const int duration = std::clamp(qRound(128 + 78 * std::abs(z - camera.zoom)), 130, 300);
    zoom = Zoom{camera.zoom, z, anchor, focus, {}, duration};
    zoom->clock.start();
    if (z == camera.zoom)
        zoom.reset();
    else
        startAnimation();
    redraw(18);
}

void MapWidget::startAnimation() {
    if (!animation.isActive()) {
        auto hz = screen() ? screen()->refreshRate() : 60.;
        animation.start(std::clamp(qRound(1000. / std::max(60., hz)), 6, 16));
    }
}

void MapWidget::animate() {
    if (zoom) {
        const double left = std::max(0., 1. - double(zoom->clock.elapsed()) / zoom->duration);
        const double z = zoom->end + (zoom->start - zoom->end) * left * left * left;
        camera = zoom->at(camera, z);
        fixedTrace = {};
        if (left == 0)
            zoom.reset();
    }
    if (fade.isValid() && fadePosition() == fadeMs)
        fade.invalidate();
    if (!zoom && !fade.isValid())
        animation.stop();
    updateDisplay();
}

void MapWidget::interruptZoom() {
    if (zoom) {
        // La sélection et le déplacement doivent partir de la vue visible.
        zoom.reset();
        redraw(0);
    }
}

View MapWidget::destination() const {
    View v = zoom ? zoom->at(camera, zoom->end) : camera;
    v.size += QSize(160, 160);
    v.dpr = devicePixelRatioF();
    return v;
}

bool MapWidget::matches(const MapImage &image) const {
    const auto v = destination();
    return !image.image.isNull() && image.view.zoom == v.zoom && image.view.center == v.center &&
           image.view.size == v.size && image.view.dpr == v.dpr && image.view.trails == v.trails &&
           image.view.scale == v.scale;
}

bool MapWidget::ready() const {
    return !zoom && !fade.isValid() && !busy && !repaintLater.isActive() && matches(frame);
}

void MapWidget::redraw(int delay) {
    hover();
    fixedTrace = {};
    if (!zoom)
        fade.invalidate();
    if (stop)
        *stop = true;
    repaintLater.stop();
    if (!matches(frame)) {
        if (matches(previous))
            installFrame(std::move(previous), true);
        else
            repaintLater.start(delay);
    }
    updateDisplay();
}

void MapWidget::refresh() {
    if (camera.size.isEmpty() || !maps || busy || matches(frame))
        return;
    busy = true;
    stop = std::make_shared<std::atomic_bool>(false);
    worker.setFuture(QtConcurrent::run([atlas = maps, flag = stop, v = destination()] {
        return offroad::render(*atlas, v, [flag] { return flag->load(); });
    }));
}

int MapWidget::fadePosition() const {
    return int(std::clamp<qint64>(fade.elapsed() + fadeOffset, 0, fadeMs));
}

void MapWidget::installFrame(MapImage image, bool returning) {
    previous = std::move(frame);
    frame = std::move(image);
    if (!frame.error.isEmpty())
        flash(frame.error);
    if (!previous.image.isNull() && previous.view.zoom != frame.view.zoom &&
        coverage(camera, previous.view).intersects(QRectF(rect()))) {
        // Le fondu se termine avec le mouvement si les détails sont déjà prêts.
        // En cas d'inversion à mi-chemin, conserver le mélange visible.
        if (returning && fade.isValid())
            fadeOffset = fadeMs - fadePosition();
        else
            fadeOffset = zoom ? int(std::min<qint64>(0, zoom->clock.elapsed() - zoom->duration + fadeMs)) : 0;
        fade.start();
        startAnimation();
    } else
        fade.invalidate();
    prepareOverview();
    updateDisplay();
    emit rendered();
}

void MapWidget::prepareOverview() {
    // Un fond plus large couvre les bords découverts lors du dézoom. Le travail
    // est indépendant du rendu détaillé et ne retarde jamais son affichage.
    overviewPending = false;
    if (!maps || frame.view.zoom <= 4 || frame.image.isNull())
        return;
    auto v = frame.view;
    if (!overview.image.isNull() && overview.view.trails == v.trails && overview.view.scale == v.scale &&
        v.zoom - overview.view.zoom <= 3.5 &&
        coverage(v, overview.view).contains(QRectF(-v.middle(), QSizeF(v.size) * 2)))
        return;
    if (stopOverview) {
        overviewPending = true;
        return;
    }
    v.size = v.size * .65;
    v.zoom = std::max(3., v.zoom - 2.5);
    v.dpr = 1.;
    v.overview = true;
    stopOverview = std::make_shared<std::atomic_bool>(false);
    overviewWorker.setFuture(QtConcurrent::run([atlas = maps, flag = stopOverview, v] {
        return offroad::render(*atlas, v, [flag] { return flag->load(); });
    }));
}
void MapWidget::flash(QString message) {
    toast = message;
    clearToast.start(6000);
    updateDisplay();
}
void MapWidget::resizeEvent(QResizeEvent *) {
    zoom.reset();
    camera.size = size();
    display->setGeometry(rect());
    trails->move(18, 18);
    legendButton->move(130, 18);
    legend->setGeometry(18, 67, 335, std::max(0, std::min(533, height() - 119)));
    editTrace->move(250, 18);
    home->move(width() - 58, 18);
    fitButton->move(width() - 58, 68);
    plus->move(width() - 58, height() / 2 - 43);
    minus->move(width() - 58, height() / 2 + 3);
    redraw(30);
}
int MapWidget::hit(QPointF p) const {
    for (int i = int(plan.size()) - 1; i >= 0; --i) {
        auto screen = camera.screen(project(plan[i]));
        if (QLineF(screen - QPointF(0, 22), p).length() < 19 || QLineF(screen, p).length() < 10)
            return i;
    }
    return -1;
}
void MapWidget::allowPull(bool enabled) {
    pullAllowed = enabled;
    if (!enabled)
        hover();
}
void MapWidget::setLiveRoute(LiveRoute *route) {
    live = route;
    hover();
    toast.clear();
    if (!live) {
        candidate.reset();
        pressed = drag = false;
        draggedIndex = -1;
        setCursor(selection ? Qt::CrossCursor : Qt::OpenHandCursor);
    } else
        setCursor(Qt::ClosedHandCursor);
    updateDisplay();
}

std::optional<TraceHit> MapWidget::traceHit(QPointF local, int marker) const {
    if (!pullAllowed || !trip || trip->airLine)
        return {};
    if (marker >= 0) {
        // Les bornes de l'éditeur et les extrémités gardent leurs propres gestes.
        if (!selection && marker > 0 && marker + 1 < int(trip->stops.size())) {
            int stop = trip->stops[marker];
            return TraceHit{double(stop), false, stop};
        }
        return {};
    }
    const auto point = unproject(camera.worldPoint(local));
    const auto radius = 10 * metresPerUnit(camera.center.y) / pixels(camera.zoom);
    if (alternative) {
        if (auto pos = nearestPoint(*alternative, point, radius))
            return TraceHit{*pos, true};
    }
    auto hit = nearestPoint(*trip, point, radius, -1, &projected);
    if (!hit)
        return {};
    if (selection && selection->complete() && (*hit < selection->start || *hit > selection->finish))
        return {};
    return TraceHit{*hit};
}

void MapWidget::updatePull(QPointF local, bool release) {
    if (!candidate)
        return;
    if (!live) {
        emit pullStarted(*candidate);
        if (!live)
            return;
    }
    cursorPoint = draggedIndex < 0 ? local : camera.screen(project(plan[draggedIndex])) + (local - origin);
    auto target = unproject(camera.worldPoint(cursorPoint));
    if (release) {
        candidate.reset();
        pressed = drag = false;
        setCursor(Qt::BusyCursor);
    }
    emit pullTarget(target, release);
    updateDisplay();
}

void MapWidget::hover(std::optional<QPointF> pos) {
    if (pos == handle)
        return;
    handle = pos;
    updateDisplay();
}
bool MapWidget::event(QEvent *e) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    if (e->type() == QEvent::DevicePixelRatioChange)
        redraw(0);
#endif
    if (e->type() == QEvent::Leave)
        hover();
    if (e->type() == QEvent::ToolTip && !pressed && !live) {
        auto *help = static_cast<QHelpEvent *>(e);
        QString text;
        if (camera.trails && ready())
            text = frame.trailInfo(help->pos() + frame.view.middle() - camera.middle(), filters);
        if (handle) {
            if (!text.isEmpty())
                text += "\n";
            text += "Glisser pour recalculer la trace · Maj pour déplacer la carte";
        }
        if (!text.isEmpty()) {
            QToolTip::showText(help->globalPos(), text, this);
            return true;
        }
    }
    if ((e->type() == QEvent::WindowDeactivate || e->type() == QEvent::UngrabMouse ||
         e->type() == QEvent::Hide) &&
        pressed) {
        pressed = drag = false;
        candidate.reset();
        draggedIndex = -1;
        if (live)
            emit pullCanceled();
        setCursor(selection ? Qt::CrossCursor : Qt::OpenHandCursor);
    }
    return QWidget::event(e);
}
void MapWidget::mousePressEvent(QMouseEvent *e) {
    interruptZoom();
    if (e->button() != Qt::LeftButton || live)
        return;
    hover();
    if (QToolTip::isVisible())
        QToolTip::hideText();
    origin = position = e->position();
    initial = camera.center;
    bool pan = e->modifiers().testFlag(Qt::ShiftModifier);
    draggedIndex = pan ? -1 : hit(origin);
    candidate = pan ? std::nullopt : traceHit(origin, draggedIndex);
    drag = false;
    pressed = true;
    setCursor(Qt::ClosedHandCursor);
}
void MapWidget::mouseMoveEvent(QMouseEvent *e) {
    position = e->position();
    if (pressed && !e->buttons().testFlag(Qt::LeftButton)) {
        pressed = drag = false;
        candidate.reset();
        draggedIndex = -1;
        if (live)
            emit pullCanceled();
    }
    if (!pressed) {
        if (live || zoom)
            return;
        auto index = hit(position);
        bool pan = e->modifiers().testFlag(Qt::ShiftModifier);
        auto target = pan || index >= 0 ? std::nullopt : traceHit(position, -1);
        if (target) {
            auto &t = target->onProposal ? *alternative : *trip;
            hover(camera.screen(project(tracePoint(t, target->at).geo)));
        } else
            hover();
        setCursor(pan          ? Qt::OpenHandCursor
                  : index >= 0 ? Qt::PointingHandCursor
                  : target     ? Qt::SizeAllCursor
                  : selection  ? Qt::CrossCursor
                               : Qt::OpenHandCursor);
        return;
    }
    auto delta = position - origin;
    if (!drag && delta.manhattanLength() < 5)
        return;
    drag = true;
    if (candidate) {
        updatePull(position, false);
    } else if (draggedIndex < 0) {
        auto c = initial.point() - delta / pixels(camera.zoom);
        camera.center = {clamp31(c.x()), clamp31(c.y())};
        redraw(65);
    } else
        updateDisplay();
}
void MapWidget::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() == Qt::RightButton) {
        if (live)
            emit pullCanceled();
        else
            menu(e->pos());
        return;
    }
    if (!pressed || e->button() != Qt::LeftButton)
        return;
    auto pos = e->position();
    if (candidate && (drag || (pos - origin).manhattanLength() >= 5)) {
        // Le dernier événement peut être un relâchement sans mouseMove associé.
        updatePull(pos, true);
        return;
    }
    candidate.reset();
    pressed = false;
    setCursor(selection ? Qt::CrossCursor : Qt::OpenHandCursor);
    if (drag && draggedIndex >= 0 && draggedIndex < int(plan.size())) {
        auto newPoint = camera.screen(project(plan[draggedIndex])) + (pos - origin);
        emit moved(draggedIndex, unproject(camera.worldPoint(newPoint)));
    } else if (!drag && draggedIndex < 0 && !e->modifiers().testFlag(Qt::ShiftModifier)) {
        auto point = unproject(camera.worldPoint(pos));
        if (pin && QLineF(camera.screen(project(*pin)) - QPointF(0, 16), pos).length() < 22)
            point = *pin;
        emit clicked(point);
    } else if (drag)
        redraw(0);
    else if (draggedIndex >= 0)
        menu(e->pos());
    drag = false;
    draggedIndex = -1;
    updateDisplay();
}
void MapWidget::menu(QPoint pos) {
    int index = hit(pos);
    Geo point = index < 0 ? unproject(camera.worldPoint(pos)) : plan[index];
    if (pin && QLineF(camera.screen(project(*pin)) - QPointF(0, 16), pos).length() < 22)
        point = *pin;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto item = [&](QString name, int type) {
        menu->addAction(name, this, [this, type, point] { emit pointRequested(point, type); });
    };
    if (index >= 0) {
        QString text =
            selection ? (index < 2 ? "Retirer cette borne" : "Retirer ce passage") : "Retirer ce point";
        menu->addAction(icon("trash"), text, this, [this, index] { emit removed(index); });
    } else if (!selection) {
        item("Définir le départ", 0);
        item("Ajouter une étape", 1);
        item("Définir l’arrivée", 2);
    }
    if (auto at = pick(point, selection ? selection->start : -1)) {
        menu->addAction(icon("pencil"), "Début de portion ici", this,
                        [this, at] { emit boundaryRequested(*at, true); });
        if (selection && selection->start >= 0)
            menu->addAction("Fin de portion ici", this, [this, at] { emit boundaryRequested(*at, false); });
    }
    if (selection && selection->complete() && index < 0)
        menu->addAction(icon("plus"), "Passer par ici", this, [this, point] { emit clicked(point); });
    menu->addSeparator();
    menu->addAction(icon("star"), "Ajouter aux favoris…", this, [this, point] { emit favourite(point); });
    menu->addAction("Copier  " + point.text(), this,
                    [point] { QGuiApplication::clipboard()->setText(point.text(7)); });
    menu->popup(mapToGlobal(pos));
}
void MapWidget::wheelEvent(QWheelEvent *e) {
    if (live || pressed) {
        e->accept();
        return;
    }
    double n = e->angleDelta().y() / 120.;
    if (n == 0)
        n = e->pixelDelta().y() / 90.;
    if (n != 0)
        zoomBy(std::clamp(n, -3., 3.), e->position());
    e->accept();
}
void MapWidget::keyPressEvent(QKeyEvent *e) {
    if (live || pressed) {
        e->ignore();
        return;
    }
    QPoint d;
    switch (e->key()) {
    case Qt::Key_Left:
        d.setX(-130);
        break;
    case Qt::Key_Right:
        d.setX(130);
        break;
    case Qt::Key_Up:
        d.setY(-130);
        break;
    case Qt::Key_Down:
        d.setY(130);
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomBy(1, camera.middle());
        return;
    case Qt::Key_Minus:
        zoomBy(-1, camera.middle());
        return;
    default:
        QWidget::keyPressEvent(e);
        return;
    }
    zoom.reset();
    camera.center = camera.worldPoint(camera.middle() + d);
    redraw();
}
QString MapWidget::paintBackground(MapTexture &texture) const {
    if (fade.isValid()) {
        float t = float(fadePosition()) / fadeMs;
        // Le fond couvrant la plus grande zone est toujours en dessous.
        if (frame.view.zoom < previous.view.zoom)
            return texture.draw(camera, frame, previous, 1.f - t);
        return texture.draw(camera, previous, frame, t);
    }
    const QRectF screenRect(rect());
    if (!frame.image.isNull() && !coverage(camera, frame.view).contains(screenRect)) {
        if (!previous.image.isNull() && previous.view.scale == frame.view.scale &&
            previous.view.trails == frame.view.trails && coverage(camera, previous.view).contains(screenRect))
            return texture.draw(camera, previous, frame, 1.f);
        if (!overview.image.isNull() && overview.view.scale == frame.view.scale &&
            overview.view.trails == frame.view.trails)
            return texture.draw(camera, overview, frame, 1.f);
    }
    return texture.draw(camera, frame, {}, 0.f);
}

void MapWidget::paintLayers(QPainter &p) {
    p.setRenderHint(QPainter::Antialiasing);
    if (trip) {
        if (historyPart && !selection && !live) {
            QPolygonF path;
            for (int i = int(historyPart->start); i <= int(historyPart->finish); ++i)
                path << camera.screen(projected[i]);
            p.save();
            p.setPen(QPen(QColor(246, 164, 18, 195), 17., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(path);
            p.restore();
        }
        // La caméra et la trace d'origine restent fixes pendant le geste.
        // Une grande trace GPS ne doit pas être redessinée en entier à chaque mouvement.
        if (live || handle) {
            if (fixedTrace.isNull() || fixedTrace.devicePixelRatio() != devicePixelRatioF()) {
                fixedTrace = QImage(size() * devicePixelRatioF(), QImage::Format_ARGB32_Premultiplied);
                fixedTrace.setDevicePixelRatio(devicePixelRatioF());
                fixedTrace.fill(Qt::transparent);
                QPainter layer(&fixedTrace);
                trace(layer, camera, *trip);
            }
            p.drawImage(QPointF(), fixedTrace);
        } else
            trace(p, camera, *trip);
        if (live)
            drawPortion(p, live->portion(), live->preview());
        else if (selection)
            drawPortion(p, *selection, alternative);
        if (!live && !selection && trip->offsets.size() == trip->stops.size()) {
            p.setPen(QPen(QColor("#795427"), 1.8, Qt::DotLine));
            for (size_t i = 0; i < plan.size() && i < trip->stops.size(); ++i)
                if (trip->offsets[i] > 10)
                    p.drawLine(camera.screen(project(plan[i])),
                               camera.screen(project(trip->points[trip->stops[i]].geo)));
        }
    }
    if (pin)
        marker(p, camera.screen(project(*pin)), "+", QColor("#304960"), .9);
    const bool joined =
        !selection && !drag && !live && plan.size() >= 2 && distance(plan.front(), plan.back()) < 2;
    for (int i = 0; i < int(plan.size()); ++i) {
        if (joined && i + 1 == int(plan.size()))
            continue;
        if (live && i == draggedIndex)
            continue;
        auto point = camera.screen(project(plan[i]));
        if (drag && draggedIndex == i)
            point += position - origin;
        if (selection) {
            marker(p, point, i < 2 ? QString::number(i + 1) : "P" + QString::number(i - 1),
                   i < 2 ? QColor("#b95318") : QColor("#00765f"));
            continue;
        }
        bool first = i == 0 && !onlyEnd, end = i + 1 == int(plan.size()) && !closed;
        marker(p, point,
               first && (closed || joined) ? "A/B"
               : first                     ? "A"
               : end                       ? "B"
                                           : QString::number(i),
               first ? QColor("#006e59")
               : end ? QColor("#cc4b32")
                     : QColor("#2942a1"));
    }
    if (!live && trip && active >= 0 && active < int(trip->points.size())) {
        auto point = camera.screen(project(trip->points[active].geo));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(48, 85, 220, 53));
        p.drawEllipse(point, 16, 16);
        p.setPen(QPen(Qt::white, 3));
        p.setBrush(QColor("#243aac"));
        p.drawEllipse(point, 7, 7);
    }
    if (handle) {
        p.setPen(QPen(QColor("#00765f"), 2.5));
        p.setBrush(Qt::white);
        p.drawEllipse(*handle, 6.5, 6.5);
    }
    overlays(p);
    if (live)
        drawPull(p);
}
void MapWidget::drawPortion(QPainter &p, const Portion &s, const Journey &detour) {
    p.save();
    // Les extrémités de la trace restent identifiables pendant la sélection.
    auto endpoint = [&](const Point &pt, QString letter, QColor color) {
        auto at = camera.screen(project(pt.geo));
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(color);
        p.drawEllipse(at, 10, 10);
        p.setFont(typeface(11, QFont::Bold));
        p.setPen(Qt::white);
        p.drawText(QRectF(at.x() - 10, at.y() - 10, 20, 20), Qt::AlignCenter, letter);
    };
    const bool loop = distance(trip->points.front().geo, trip->points.back().geo) < 2;
    if (selection)
        endpoint(trip->points.front(), loop ? "A/B" : "A", QColor("#006e59"));
    if (selection && !loop)
        endpoint(trip->points.back(), "B", QColor("#cc4b32"));
    if (!s.complete()) {
        p.restore();
        return;
    }
    QPolygonF path;
    path << camera.screen(project(tracePoint(*trip, s.start).geo));
    for (int i = int(s.start) + 1; i < s.finish; ++i)
        path << camera.screen(project(trip->points[i].geo));
    path << camera.screen(project(tracePoint(*trip, s.finish).geo));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor("#fff6e8"), 8.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(path);
    QPen pen(QColor("#d76518"), 5.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (detour)
        pen.setDashPattern({2.1, 1.9});
    p.setPen(pen);
    p.drawPolyline(path);
    if (!detour)
        paintDirections(p, std::span(&path, 1), rect(), QColor("#d76518"));
    if (detour) {
        trace(p, camera, *detour, true, QColor("#00765f"));
        p.setPen(QPen(QColor("#643408"), 2, Qt::DotLine));
        for (auto &section : detour->sections)
            if (offroad::view(section.tags).has("highway", "unmatched"))
                p.drawLine(camera.screen(project(detour->points[section.from].geo)),
                           camera.screen(project(detour->points[section.to].geo)));
        p.setPen(QPen(QColor("#804516"), 2, Qt::DotLine));
        for (size_t i = 0; i < s.via.size() && i + 1 < detour->stops.size(); ++i)
            if (!live || i != live->viaIndex())
                p.drawLine(camera.screen(project(s.via[i])),
                           camera.screen(project(detour->points[detour->stops[i + 1]].geo)));
    }
    if (live && !selection) {
        p.setPen(QPen(detour ? QColor("#00765f") : QColor("#b95318"), 2));
        p.setBrush(Qt::white);
        for (auto at : {s.start, s.finish})
            p.drawEllipse(camera.screen(project(tracePoint(*trip, at).geo)), 4.5, 4.5);
    }
    p.restore();
}
void MapWidget::drawPull(QPainter &p) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const auto &patch = live->preview();
    const auto &s = live->portion();
    bool failed = !live->error().isEmpty();
    QColor accent = failed ? QColor("#b24f16") : QColor("#00765f");
    QString text;
    if (patch) {
        auto point = patch->points[patch->stops.at(live->viaIndex() + 1)].geo;
        auto snap = camera.screen(project(point));
        if (QLineF(snap, cursorPoint).length() > 4) {
            p.setPen(QPen(QColor("#17504e"), 1.8, Qt::DotLine));
            p.drawLine(snap, cursorPoint);
        }
        p.setPen(QPen(Qt::white, 2.4));
        p.setBrush(QColor("#00765f"));
        p.drawEllipse(snap, 6, 6);
        double change =
            patch->length() - (tracePoint(*trip, s.finish).metres - tracePoint(*trip, s.start).metres);
        text = modeLabel(patch->mode) + "   " + km(trip->length() + change) + "   (" +
               (change >= 0 ? "+" : "−") + km(std::abs(change)) + ")";
        if (live->adjusted())
            text = "Raccord ajusté   ·   " + text;
        if (live->usesException())
            text = "Catégorie à vérifier · " + patch->reviewClasses.join(", ") + "   ·   " + text;
        if (patch->hasPrivateAccess())
            text = "Accès privé à vérifier   ·   " + text;
        if (!failed)
            text += live->released() ? "   ·   Validation…" : "   ·   Relâcher pour appliquer";
    } else
        text = modeLabel(live->options().mode) + "   ·   Recherche d’un passage…";
    if (failed)
        text = patch ? "Dernier tracé valide   ·   " + live->error() + "   ·   " + text : live->error();
    if (!live->released())
        text += "   ·   Échap pour annuler";
    p.setPen(QPen(accent, 2));
    p.setBrush(QColor(255, 255, 255, 170));
    p.drawEllipse(cursorPoint, 10, 10);
    p.setPen(Qt::NoPen);
    p.setBrush(accent);
    p.drawEllipse(cursorPoint, 3.8, 3.8);
    p.setFont(typeface(13, QFont::Bold));
    text = p.fontMetrics().elidedText(text, Qt::ElideRight, width() - 78);
    auto w = p.fontMetrics().horizontalAdvance(text) + 32;
    QRectF badge((width() - w) * .5, height() - 86, w, 35);
    if (badge.adjusted(-16, -16, 16, 16).contains(cursorPoint))
        badge.moveTop(72);
    p.setBrush(patch && patch->hasPrivateAccess()  ? QColor("#99182c")
               : (failed || live->usesException()) ? QColor("#893d16")
                                                   : QColor("#153f39"));
    p.drawRoundedRect(badge, 10, 10);
    p.setPen(Qt::white);
    p.drawText(badge, Qt::AlignCenter, text);
    p.restore();
}
void MapWidget::overlays(QPainter &p) {
    p.setFont(typeface(11, QFont::DemiBold));
    auto plaque = [&](QRectF r, QString content, QColor color = QColor("#354844")) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 224));
        p.drawRoundedRect(r, 5, 5);
        p.setPen(color);
        p.drawText(r, Qt::AlignCenter, content);
    };
    auto scale = metresPerUnit(camera.center.y) / pixels(camera.zoom);
    auto unit = std::pow(10., std::floor(std::log10(121. * scale)));
    auto metres = unit * (5 * unit < 121 * scale ? 5 : 2 * unit < 121 * scale ? 2 : 1);
    auto span = metres / scale;
    auto note = metres >= 1000 ? km(metres, 0) : QString::number(qRound(metres)) + " m";
    plaque({16., height() - 43., span + 20., 30.}, {});
    p.setPen(QPen(QColor("#334441"), 1.5));
    p.drawPolyline(QPolygonF{{26., height() - 25.},
                             {26., height() - 20.},
                             {26. + span, height() - 20.},
                             {26. + span, height() - 25.}});
    p.drawText(QRectF(26, height() - 41, span, 15), Qt::AlignCenter, note);
    const QString copyright = "© Les contributeurs d’OpenStreetMap";
    int w = p.fontMetrics().horizontalAdvance(copyright) + 18;
    plaque({width() - w - 14., height() - 36., double(w), 23.}, copyright);
    QString text = toast;
    if (text.isEmpty() && maps && !maps->routable())
        text = "Aucune carte régionale · ouvrir Cartes avec Ctrl+G";
    if (text.isEmpty() && frame.image.isNull())
        text = "Lecture des cartes…";
    if (text.isEmpty() && ready() && !frame.detailed && camera.zoom >= 12)
        text = "Pas de carte détaillée dans cette zone";
    if (!text.isEmpty()) {
        p.setFont(typeface(13, QFont::DemiBold));
        int left = legend->isVisible() && legend->geometry().bottom() >= height() - 87
                       ? legend->geometry().right() + 8
                       : 0;
        int max = left ? width() - left - 8 : std::max(200, width() - 165);
        text = p.fontMetrics().elidedText(text, Qt::ElideRight, max - 28);
        int length = p.fontMetrics().horizontalAdvance(text) + 28;
        plaque({.5 * (width() + left - length), height() - 87., double(length), 34.}, text);
    }
}
} // namespace offroad
