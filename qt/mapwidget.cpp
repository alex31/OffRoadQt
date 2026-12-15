// SPDX-License-Identifier: GPL-3.0-or-later
#include "mapwidget.h"
#include "mapdisplay.h"
#include "maptexture.h"
#include "osmpreview.h"
#include "style.h"
#include "topotiles.h"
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
// Appliquer l'opacité une seule fois après le dessin du liseré, du trait,
// de ses éventuels croisements et des flèches. Sinon les passages superposés
// redeviendraient opaques et masqueraient le chemin.
template <class Draw> void traceLayer(QPainter &out, QSize size, bool dim, Draw draw) {
    auto dpr = out.device()->devicePixelRatioF();
    QImage layer(size * dpr, QImage::Format_ARGB32_Premultiplied);
    if (layer.isNull()) {
        draw(out);
        return;
    }
    layer.setDevicePixelRatio(dpr);
    layer.fill(Qt::transparent);
    {
        QPainter p(&layer);
        p.setRenderHint(QPainter::Antialiasing);
        draw(p);
    }
    out.save();
    out.setOpacity(layerOpacity(dim) * out.opacity());
    out.drawImage(QPointF(), layer);
    out.restore();
}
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
    deferredFit.setSingleShot(true);
    connect(&deferredFit, &QTimer::timeout, this, [this] {
        if (fitLayers)
            fitOverlays();
        else
            fit();
    });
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
    backgrounds =
        control(" Fond OSM ▾", "map", "Choisir un fond de carte · Ctrl+Alt+F · F12 pour le fond précédent");
    backgrounds->setObjectName("mapBackground");
    backgrounds->setFixedWidth(148);
    connect(backgrounds, &QPushButton::clicked, this, &MapWidget::backgroundsRequested);
    trails = control(" Pistes", "layers", "Renforcer les chemins, les pistes et les itinéraires VTT");
    trails->setObjectName("trails");
    trails->setToolTip("Afficher les niveaux des chemins. Utilisez Légende pour choisir l’échelle.\nMaj+A · "
                       "Opacité des pistes et de la trace à 80 % ou 50 %");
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
        legend->setVisible(on && !mapOnly);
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
    editTrace = control(" Passages A–B", "pencil", "Recalculer une portion de la trace · Ctrl+E");
    editTrace->setFixedWidth(168);
    editTrace->setObjectName("editTrace");
    editTrace->setCheckable(true);
    editTrace->hide();
    allPoints = control(" Tous les points", "layers",
                        "Afficher et saisir les relevés GPS · Ctrl+glisser sur un cercle recalcule la ligne");
    allPoints->setObjectName("showAllPoints");
    allPoints->setFixedWidth(162);
    allPoints->setCheckable(true);
    allPoints->hide();
    connect(allPoints, &QPushButton::clicked, this, [this](bool on) { setPointVisibility(on, paintMarks); });
    lockButton = control({}, "lock", "Verrouiller les glissements sur la trace");
    lockButton->setObjectName("lockTrace");
    lockButton->setCheckable(true);
    lockButton->hide();
    connect(lockButton, &QPushButton::clicked, this, &MapWidget::lockChanged);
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
                overview.setSubdued(dimTrace);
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
void MapWidget::previewOSM(bool enabled) {
    if (enabled && !OsmPreview::available())
        return;
    if (enabled && !online)
        online = new OsmPreview(*this);
    if (online)
        online->enable(enabled);
}

void MapWidget::toggleTraceOpacity() {
    dimTrace = !dimTrace;
    // Changer les images déjà prêtes sans invalider le cadrage ni rouvrir le fond.
    for (auto *image : {&frame, &previous, &overview})
        image->setSubdued(dimTrace);
    updateDisplay();
    emit referenceChanged();
}

void MapWidget::setMapOnly(bool on) {
    mapOnly = on;
    hover();
    QToolTip::hideText();
    for (auto *button : {backgrounds, trails, legendButton, home, fitButton, plus, minus})
        button->setVisible(!on);
    legend->setVisible(!on && legendButton->isChecked());
    updateEditButtons();
    updateDisplay();
}

void MapWidget::updateEditButtons() {
    editTrace->setVisible(!mapOnly && trip && trip->length() >= 1. && !trip->airLine);
    const bool show = !mapOnly && unified && width() >= 705 && !proposed.track;
    allPoints->setVisible(show);
    lockButton->setVisible(show);
}

void MapWidget::setBaseMap(LocalMapPtr source, TopoTiles *tiles) {
    loadingBase.clear();
    clearToast.stop();
    toast.clear();
    if (topo && topo != tiles)
        topo->stop();
    topo = tiles;
    background = std::move(source);
    camera.backgroundId = topo ? std::numeric_limits<quint64>::max() : background ? background->serial : 0;
    updateBaseButton();
    if (stopOverview)
        *stopOverview = true;
    fade.invalidate();
    hover();
    redraw(0);
}
void MapWidget::setBaseLoading(QString name) {
    loadingBase = std::move(name);
    updateBaseButton();
    updateDisplay();
}
void MapWidget::updateBaseButton() {
    QString text = !loadingBase.isEmpty()                ? "Lecture…"
                   : topo                                ? "OSM Topo"
                   : !background                         ? "Fond OSM"
                   : background->kind == LocalMap::Carto ? "Fond IGN"
                                                         : "Garmin";
    bool narrow = width() < 850;
    backgrounds->setText(width() < 792 ? "" : " " + text + " ▾");
    backgrounds->setFixedWidth(width() < 792 ? 40 : narrow ? 132 : 148);
    allPoints->setFixedWidth(narrow ? 143 : 162);
    editTrace->setFixedWidth(narrow ? 148 : 168);
    auto label = !loadingBase.isEmpty() ? loadingBase
                 : topo                 ? "OSM Topographique · Tracestrack en ligne"
                 : background           ? background->title
                                        : "OpenStreetMap · OBF";
    backgrounds->setToolTip(label + "\nCtrl+Alt+F · Choisir le fond\nF12 · Comparer avec le fond précédent");
}
void MapWidget::setPlan(std::vector<Geo> points, bool loop, bool arrivalFirst) {
    plan = std::move(points);
    closed = loop;
    onlyEnd = arrivalFirst;
    pin.reset();
    updateDisplay();
}
void MapWidget::setTrack(Journey result) {
    deferredFit.stop();
    cancelPointDrag();
    trip = std::move(result);
    passages = trip ? routePassages(*trip) : std::vector<int>{};
    movingBounds.reset();
    grabbed = {};
    removing.reset();
    chosenRanges.clear();
    chosenPoint = chosenPassage = -1;
    historyPart.reset();
    highlighted.clear();
    proposed = {};
    comparing = false;
    projected.clear();
    style = {};
    fixedTrace = {};
    hover();
    if (trip) {
        projected.reserve(trip->points.size());
        for (auto &point : trip->points)
            projected.push_back(project(point.geo));
    }
    setPortion({});
    updateEditButtons();
    emit referenceChanged();
    active = -1;
    updateDisplay();
}
void MapWidget::setPortion(std::optional<Portion> part, Journey preview) {
    bool toggle = bool(part) != bool(selection) || editTrace->isChecked() != bool(part);
    hover();
    selection = std::move(part);
    alternative = std::move(preview);
    emit referenceChanged();
    if (toggle) {
        editTrace->setChecked(bool(selection));
        editTrace->setText(selection ? " Fermer le brouillon" : " Passages A–B");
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
    deferredFit.stop();
    const auto &part = proposed.track ? proposed.replaced : selection;
    if (proposed.track && !part) {
        Bounds area;
        if (trip && proposed.keptAfterTrim) {
            // Si la coupe tombe entre deux tronçons, la nouvelle borne ne
            // figure dans aucun des traits retirés.
            auto kept = *proposed.keptAfterTrim;
            area.include(projected.at(kept.first > 0 ? kept.first : kept.last));
        }
        if (trip)
            for (auto r : proposed.removed)
                for (int i = r.first; i <= r.last; ++i)
                    area.include(projected.at(i));
        for (auto r : proposed.added)
            for (int i = r.first; i <= r.last; ++i)
                area.include(project(proposed.track->points.at(i).geo));
        if (area.valid()) {
            zoom.reset();
            camera.fit(area, 80);
            redraw(0);
        } else
            fit();
        return;
    }
    if (!trip || !part || !part->complete())
        return;
    Bounds b;
    if (!proposed.track)
        for (auto g : plan)
            b.include(project(g));
    b.include(project(tracePoint(*trip, part->start).geo));
    b.include(project(tracePoint(*trip, part->finish).geo));
    for (int i = int(std::ceil(part->start)); i <= part->finish; ++i)
        b.include(projected.at(i));
    if (const auto &detour = proposed.track ? proposed.track : alternative)
        for (auto &pt : detour->points)
            b.include(project(pt.geo));
    zoom.reset();
    camera.fit(b, 78);
    redraw(0);
}
void MapWidget::highlightHistory(std::optional<Portion> part, bool fit) {
    historyPart = part;
    highlighted.clear();
    if (fit && part && trip) {
        deferredFit.stop();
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
    deferredFit.stop();
    zoom.reset();
    camera.center = project(g);
    camera.zoom = std::clamp(z, 3., 19.);
    pin = mark ? std::optional<Geo>(g) : std::nullopt;
    redraw(0);
}
void MapWidget::fitAfterLayout(bool includeOverlays) {
    // Une seule demande, même en ouvrant plusieurs GPX. La vue ne
    // devient prête qu’après le cadrage. Toute navigation explicite
    // l'annule avant qu'il puisse écraser le choix de l'utilisateur.
    fitLayers = includeOverlays;
    deferredFit.start(0);
}
void MapWidget::fit() {
    deferredFit.stop();
    Bounds b;
    for (auto g : plan)
        b.include(project(g));
    if (trip)
        for (auto &p : trip->points)
            b.include(project(p.geo));
    if (proposed.track)
        for (auto &p : proposed.track->points)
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
    deferredFit.stop();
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
           image.view.scale == v.scale && image.view.backgroundId == v.backgroundId;
}

bool MapWidget::ready() const {
    return loadingBase.isEmpty() && !deferredFit.isActive() && !zoom && !fade.isValid() && !busy &&
           !repaintLater.isActive() && matches(frame);
}

void MapWidget::redraw(int delay) {
    if (topo)
        topo->viewChanged();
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
    worker.setFuture(QtConcurrent::run(
        [atlas = maps, flag = stop, v = destination(), base = background, separated = isTopographic()] {
            const Stop cancel = [flag] { return flag->load(); };
            if (separated)
                return offroad::render(*atlas, v, cancel, {}, true);
            return renderLocalMap(*atlas, v, base, cancel);
        }));
}

int MapWidget::fadePosition() const {
    return int(std::clamp<qint64>(fade.elapsed() + fadeOffset, 0, fadeMs));
}

void MapWidget::installFrame(MapImage image, bool returning) {
    previous = std::move(frame);
    frame = std::move(image);
    frame.setSubdued(dimTrace);
    if (!frame.error.isEmpty())
        flash(frame.error);
    if (!previous.image.isNull() && previous.view.backgroundId == frame.view.backgroundId &&
        previous.view.zoom != frame.view.zoom && coverage(camera, previous.view).intersects(QRectF(rect()))) {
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
    updateBaseButton();
    updateEditButtons();
    int x = 18;
    for (auto button : {backgrounds, trails, legendButton, editTrace, allPoints, lockButton}) {
        button->move(x, 18);
        x += button->width() + 8;
    }
    legend->setGeometry(18, 67, 335, std::max(0, std::min(533, height() - 119)));
    home->move(width() - 58, 18);
    fitButton->move(width() - 58, 68);
    plus->move(width() - 58, height() / 2 - 43);
    minus->move(width() - 58, height() / 2 + 3);
    redraw(30);
}
int MapWidget::hit(QPointF p) const {
    for (int i = int(plan.size()) - 1; i >= 0; --i) {
        if (unified && !selection && i > 0 && (closed || i + 1 < int(plan.size())))
            continue;
        auto screen = camera.screen(project(plan[i]));
        if (markerOutline().contains(p - screen) || QLineF(screen, p).length() < 9)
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
    if (live)
        connect(live, &LiveRoute::updated, this, &MapWidget::referenceChanged, Qt::UniqueConnection);
    emit referenceChanged();
    hover();
    toast.clear();
    if (!live) {
        candidate.reset();
        grabbed = {};
        movingBounds.reset();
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
        if (!selection && marker > 0 && marker <= int(passages.size())) {
            int stop = passages[marker - 1];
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
    // Au croisement de deux branches, privilégier la portion choisie
    // seulement si elle est réellement sous le pointeur.
    if (unified && !chosenRanges.empty()) {
        double best = distance(tracePoint(*trip, *hit).geo, point) + radius * .16;
        std::optional<double> localHit;
        for (auto r : chosenRanges) {
            if (r.first >= r.last)
                continue;
            if (auto n = nearestPoint(*trip, point, radius, -1, &projected, r.first, r.last)) {
                double d = distance(tracePoint(*trip, *n).geo, point);
                if (d < best) {
                    best = d;
                    localHit = *n;
                }
            }
        }
        if (localHit)
            hit = localHit;
    }
    if (selection && selection->complete() && (*hit < selection->start || *hit > selection->finish))
        return {};
    return TraceHit{*hit};
}

void MapWidget::updatePull(QPointF local, bool release) {
    if (!candidate)
        return;
    if (!live) {
        emit pullStarted(*candidate);
        if (!live) {
            candidate.reset();
            pressed = drag = false;
            draggedIndex = -1;
            setCursor(Qt::OpenHandCursor);
            return;
        }
    }
    if (grabbed.kind == Grip::Passage)
        cursorPoint = camera.screen(projected.at(grabbed.index)) + (local - origin);
    else
        cursorPoint =
            draggedIndex < 0 ? local : camera.screen(project(plan[draggedIndex])) + (local - origin);
    auto target = unproject(camera.worldPoint(cursorPoint));
    if (release) {
        candidate.reset();
        grabbed = {};
        movingBounds.reset();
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
    if (proposed.track && (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease)) {
        auto *key = static_cast<QKeyEvent *>(e);
        if (key->key() == Qt::Key_Space && (comparing || key->modifiers() == Qt::NoModifier)) {
            if (!key->isAutoRepeat())
                compareOriginal(e->type() == QEvent::KeyPress);
            return true;
        }
    }
    if (comparing &&
        (e->type() == QEvent::FocusOut || e->type() == QEvent::WindowDeactivate || e->type() == QEvent::Hide))
        compareOriginal(false);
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
        if (trip && !style.edges.empty() && !selection && !proposed.track) {
            if (auto spot = pick(unproject(camera.worldPoint(help->pos())))) {
                auto i = std::min(int(*spot), int(style.edges.size()) - 1);
                for (auto &key : style.legend)
                    if (key.rgb == style.edges[i]) {
                        if (!text.isEmpty())
                            text += "\n";
                        text +=
                            (style.estimated ? QString("Voie proche · estimation · ") : QString("Trace · ")) +
                            key.text;
                        break;
                    }
            }
        }
        auto tip = pointerActive() ? targetTip(help->pos(), QGuiApplication::keyboardModifiers()) : QString();
        if (!tip.isEmpty()) {
            if (!text.isEmpty())
                text += "\n";
            text += tip;
        } else if (handle) {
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
        pressed = drag = rectangle = false;
        candidate.reset();
        draggedIndex = -1;
        updateDisplay();
        if (live)
            emit pullCanceled();
        grabbed = {};
        movingBounds.reset();
        setCursor(selection ? Qt::CrossCursor : Qt::OpenHandCursor);
    }
    return QWidget::event(e);
}
void MapWidget::mousePressEvent(QMouseEvent *e) {
    deferredFit.stop();
    interruptZoom();
    if (e->button() != Qt::LeftButton || live)
        return;
    hover();
    if (QToolTip::isVisible())
        QToolTip::hideText();
    origin = position = e->position();
    grabbed = {};
    movingBounds.reset();
    initial = camera.center;
    rectangle = false;
    const auto mods = e->modifiers();
    const bool boxContext = pointerActive() || inspection == Inspect::Points ||
                            inspection == Inspect::Parts || inspection == Inspect::None;
    if (trip && !selection && boxContext && (mods.testFlag(Qt::ControlModifier) || rectangleActive)) {
        const bool combine = mods.testFlag(Qt::ShiftModifier) || mods.testFlag(Qt::AltModifier);
        // Le fond est réservé au rectangle. Le trait garde sa traction en
        // temps réel et le Ctrl+clic sans mouvement garde l'insertion.
        if (combine || (rectangleActive && !mods.testFlag(Qt::ControlModifier)) ||
            (!traceHit(origin, -1) && (inspection != Inspect::None || hit(origin) < 0))) {
            gestureMode = mods.testFlag(Qt::AltModifier)       ? SelectionOp::Subtract
                          : mods.testFlag(Qt::ShiftModifier)   ? SelectionOp::Add
                          : mods.testFlag(Qt::ControlModifier) ? SelectionOp::Replace
                                                               : rectangleMode;
            rectangle = true;
            pressed = true;
            drag = false;
            draggedIndex = -1;
            candidate.reset();
            setCursor(Qt::CrossCursor);
            return;
        }
    }
    bool pan = e->modifiers().testFlag(Qt::ShiftModifier);
    panOnly = pan;
    if (pointerActive() && !pan) {
        grabbed = targetAt(origin, mods);
        if (!pullAllowed && grabbed.kind != Grip::None && grabbed.kind != Grip::Start &&
            grabbed.kind != Grip::End)
            grabbed = {Grip::Line, grabbed.index};
        if (grabbed.kind != Grip::None) {
            draggedIndex = -1;
            candidate.reset();
            if (grabbed.kind == Grip::Line)
                candidate = traceHit(origin, -1);
            else if (grabbed.kind == Grip::Passage)
                candidate = TraceHit{double(grabbed.index), false, grabbed.index};
            else if (grabbed.kind == Grip::Start || grabbed.kind == Grip::End)
                movingBounds = gripRange();
            drag = false;
            pressed = true;
            setCursor(Qt::ClosedHandCursor);
            return;
        }
    }
    draggedIndex = pan ? -1 : inspection == Inspect::None ? hit(origin) : vertexHit(origin, false);
    if (pointerActive() && !pullAllowed)
        draggedIndex = -1;
    if (inspection == Inspect::Points && e->modifiers().testFlag(Qt::ControlModifier))
        draggedIndex = -1;
    candidate = pan || inspection != Inspect::None ? std::nullopt : traceHit(origin, draggedIndex);
    if (!pan && inspection == Inspect::Points && draggedIndex < 0)
        candidate = traceHit(origin, -1);
    drag = false;
    pressed = true;
    setCursor(Qt::ClosedHandCursor);
}
void MapWidget::mouseMoveEvent(QMouseEvent *e) {
    position = e->position();
    if (pressed && !e->buttons().testFlag(Qt::LeftButton)) {
        pressed = drag = rectangle = false;
        candidate.reset();
        draggedIndex = -1;
        updateDisplay();
        if (live)
            emit pullCanceled();
    }
    if (!pressed) {
        if (live || zoom)
            return;
        if (pointerActive()) {
            handleHover(e->modifiers());
            return;
        }
        if (inspection != Inspect::None) {
            bool pan = e->modifiers().testFlag(Qt::ShiftModifier);
            int hit = pan ? -1 : vertexHit(position, false);
            auto target = !pan && inspection == Inspect::Points &&
                                  (hit < 0 || e->modifiers().testFlag(Qt::ControlModifier))
                              ? traceHit(position, -1)
                              : std::nullopt;
            if (target)
                hover(camera.screen(project(tracePoint(*trip, target->at).geo)));
            else
                hover();
            setCursor(rectangleActive                ? Qt::CrossCursor
                      : pan                          ? Qt::OpenHandCursor
                      : target                       ? Qt::CrossCursor
                      : hit >= 0                     ? Qt::SizeAllCursor
                      : inspection == Inspect::Place ? Qt::CrossCursor
                                                     : Qt::OpenHandCursor);
            if (!sketch.empty() || inspection == Inspect::Place)
                updateDisplay();
            return;
        }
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
    if (rectangle) {
        drag |= delta.manhattanLength() >= 5;
        updateDisplay();
        return;
    }
    if (!drag && delta.manhattanLength() < 5)
        return;
    drag = true;
    if (candidate) {
        updatePull(position, false);
    } else if (grabbed.kind != Grip::None && (pullAllowed || movingBounds)) {
        if (movingBounds) {
            int index = slideTo(position);
            if (grabbed.kind == Grip::Start)
                movingBounds->first = index;
            else
                movingBounds->last = index;
        }
        updateDisplay();
    } else if (draggedIndex < 0) {
        auto c = initial.point() - delta / pixels(camera.zoom);
        camera.center = {clamp31(c.x()), clamp31(c.y())};
        redraw(65);
    } else
        updateDisplay();
}
void MapWidget::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() == Qt::RightButton) {
        if (selectingRectangle()) {
            cancelPointDrag();
            return;
        }
        if (live)
            emit pullCanceled();
        else
            menu(e->pos());
        return;
    }
    if (!pressed || e->button() != Qt::LeftButton)
        return;
    auto pos = e->position();
    if (rectangle) {
        const bool moved = drag || (pos - origin).manhattanLength() >= 5;
        pressed = drag = rectangle = false;
        setCursor(rectangleActive ? Qt::CrossCursor : Qt::OpenHandCursor);
        if (moved) {
            Bounds area;
            area.include(camera.worldPoint(origin));
            area.include(camera.worldPoint(pos));
            emit rectangleSelected(area, gestureMode);
        } else if (inspection == Inspect::Points || inspection == Inspect::Parts) {
            auto index = vertexHit(pos, true);
            if (gestureMode != SelectionOp::Replace && index >= 0) {
                Bounds area;
                area.include(projected.at(index));
                emit rectangleSelected(area, gestureMode);
            } else if ((!rectangleActive || e->modifiers().testFlag(Qt::ControlModifier)) &&
                       !e->modifiers().testFlag(Qt::ShiftModifier) &&
                       !e->modifiers().testFlag(Qt::AltModifier))
                emit vertexSelected(index, unproject(camera.worldPoint(pos)), e->modifiers());
        } else if (inspection == Inspect::None)
            emit clicked(unproject(camera.worldPoint(pos)));
        updateDisplay();
        return;
    }
    if (candidate && (drag || (pos - origin).manhattanLength() >= 5)) {
        // Le dernier événement peut être un relâchement sans mouseMove associé.
        updatePull(pos, true);
        return;
    }
    candidate.reset();
    if (pointerActive() && releaseGrip(e))
        return;
    if (inspection != Inspect::None) {
        int index = draggedIndex;
        bool moved = drag || (pos - origin).manhattanLength() >= 5;
        pressed = drag = false;
        draggedIndex = -1;
        setCursor(inspection == Inspect::Place ? Qt::CrossCursor : Qt::OpenHandCursor);
        if (moved && index >= 0 && trip) {
            auto pt = inspection == Inspect::Marks ? trip->marks.at(index).point : trip->points.at(index).geo;
            emit vertexMoved(index, unproject(camera.worldPoint(camera.screen(project(pt)) + pos - origin)));
        } else if (!moved && inspection != Inspect::Preview) {
            emit vertexSelected(vertexHit(pos, true), unproject(camera.worldPoint(pos)), e->modifiers());
        } else if (moved)
            redraw(0);
        updateDisplay();
        return;
    }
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
    int index = inspection == Inspect::None ? hit(pos) : -1;
    Geo point = index < 0 ? unproject(camera.worldPoint(pos)) : plan[index];
    if (pin && QLineF(camera.screen(project(*pin)) - QPointF(0, 16), pos).length() < 22)
        point = *pin;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName("mapMenu");
    if (inspection != Inspect::Preview)
        emit exclusionMenu(menu, point);
    if (!selection && inspection != Inspect::Preview) {
        int at = -1;
        if (trip) {
            if (inspection == Inspect::Points || inspection == Inspect::Parts)
                at = vertexHit(pos, true);
            else if (auto picked = pick(point))
                at = qRound(*picked);
        }
        if (pointerActive())
            addOccurrenceMenu(menu, pos);
        emit traceMenu(menu, at, point, markHit(pos));
        if (!menu->isEmpty())
            menu->addSeparator();
    }
    auto item = [&](QString name, int type) {
        menu->addAction(name, this, [this, type, point] { emit pointRequested(point, type); });
    };
    if (index >= 0) {
        QString text =
            selection ? (index < 2 ? "Retirer cette borne" : "Retirer ce passage") : "Retirer ce point";
        menu->addAction(icon("trash"), text, this, [this, index] { emit removed(index); });
    } else if (!selection && (inspection == Inspect::None || pointerActive())) {
        item("Définir le départ", 0);
        item("Ajouter une étape", 1);
        item("Définir l’arrivée", 2);
    }
    if (!unified)
        if (auto at = pick(point, selection ? selection->start : -1)) {
            menu->addAction(icon("pencil"), "Début de portion ici", this,
                            [this, at] { emit boundaryRequested(*at, true); });
            if (selection && selection->start >= 0)
                menu->addAction("Fin de portion ici", this,
                                [this, at] { emit boundaryRequested(*at, false); });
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
    deferredFit.stop();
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
        if (!previous.image.isNull() && previous.view.backgroundId == frame.view.backgroundId &&
            previous.view.scale == frame.view.scale && previous.view.trails == frame.view.trails &&
            coverage(camera, previous.view).contains(screenRect))
            return texture.draw(camera, previous, frame, 1.f);
        if (!overview.image.isNull() && overview.view.scale == frame.view.scale &&
            overview.view.trails == frame.view.trails)
            return texture.draw(camera, overview, frame, 1.f);
    }
    return texture.draw(camera, frame, {}, 0.f);
}

void MapWidget::drawReference(QPainter &out, const View &view) const {
    if (!trip && !live && !alternative && !proposed.track)
        return;
    traceLayer(out, view.size, dimTrace, [&](QPainter &p) {
        if (trip)
            trace(p, view, *trip,
                  proposed.wholePreview && !comparing ? TraceDisplay::Original : TraceDisplay::Route,
                  trackColor, style.edges);
        const auto &preview = live ? live->preview() : proposed.track ? proposed.track : alternative;
        if (preview && !comparing)
            trace(p, view, *preview, TraceDisplay::Route, QColor("#00765f"));
    });
}
void MapWidget::paintTracks(QPainter &p) {
    drawOverlays(p);
    if (trip) {
        if (!highlighted.empty() && !selection && !live) {
            p.save();
            p.setPen(QPen(QColor(246, 164, 18, 195), 17., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (auto r : highlighted) {
                if (r.first < 0 || r.last >= int(projected.size()))
                    continue;
                QPolygonF path;
                path.reserve(r.count());
                for (int i = r.first; i <= r.last; ++i)
                    path << camera.screen(projected[i]);
                if (path.size() == 1)
                    p.drawPoint(path.front());
                else
                    p.drawPolyline(path);
            }
            p.restore();
        }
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
                trace(layer, camera, *trip, TraceDisplay::Route, trackColor, style.edges);
            }
            p.drawImage(QPointF(), fixedTrace);
        } else if (!proposed.keptAfterTrim || comparing)
            trace(p, camera, *trip,
                  proposed.wholePreview && !comparing ? TraceDisplay::Original : TraceDisplay::Route,
                  trackColor, style.edges);
        if (live)
            drawPortion(p, live->portion(), live->preview());
        else if (selection)
            drawPortion(p, *selection, alternative);
        else if (removing && !comparing)
            drawPortion(p, removingPart, removing);
        if (inspection == Inspect::None && !live && !selection &&
            trip->offsets.size() == trip->stops.size() && passages.size() + 2 == trip->stops.size()) {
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
    for (int i = 0; inspection == Inspect::None && i < int(plan.size()); ++i) {
        if (unified && !selection && i > 0 && (closed || i + 1 < int(plan.size())))
            continue;
        if (joined && i + 1 == int(plan.size()))
            continue;
        if (live && i == draggedIndex)
            continue;
        auto point = camera.screen(project(plan[i]));
        if (drag && draggedIndex == i)
            point += position - origin;
        if (selection) {
            marker(p, point, i < 2 ? QString(i == 0 ? "A" : "B") : "P" + QString::number(i - 1),
                   i < 2 ? QColor("#b95318") : QColor("#00765f"));
            continue;
        }
        bool first = i == 0 && !onlyEnd, end = i + 1 == int(plan.size()) && !closed;
        marker(p, point,
               unified && first && (closed || joined) ? "D/F"
               : unified && first                     ? "D"
               : unified && end                       ? "F"
               : first && (closed || joined)          ? "A/B"
               : first                                ? "A"
               : end                                  ? "B"
                                                      : QString::number(i),
               first ? QColor("#006e59")
               : end ? QColor("#cc4b32")
                     : QColor("#2942a1"));
    }
    if (!live)
        drawPoints(p);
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
    drawHandles(p);
}
void MapWidget::paintLayers(QPainter &p) {
    bool topoVisible = false;
    if (topo) {
        if (frame.view.backgroundId == camera.backgroundId)
            topoVisible = topo->paint(p, frame);
    } else if (online)
        online->paint(p);
    p.setRenderHint(QPainter::Antialiasing);
    if (trip || !layers.empty() || proposed.track)
        traceLayer(p, size(), dimTrace, [this](QPainter &layer) { paintTracks(layer); });
    else
        paintTracks(p);
    drawClosures(p);
    overlays(p, topoVisible);
    if (!mapOnly && !live && !proposed.track && !selection && !legend->isVisible())
        drawKey(p);
    if (pressed && rectangle && drag)
        drawRectangle(p);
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
        trace(p, camera, *detour, TraceDisplay::Route, QColor("#00765f"));
        p.setPen(QPen(QColor("#643408"), 2, Qt::DotLine));
        for (auto &section : detour->sections) {
            if (!offroad::view(section.tags).has("highway", "unmatched"))
                continue;
            QPolygonF unknown;
            for (int i = section.from; i <= section.to; ++i)
                unknown << camera.screen(project(detour->points[i].geo));
            p.drawPolyline(unknown);
        }
        p.setPen(QPen(QColor("#804516"), 2, Qt::DotLine));
        for (size_t i = 0; i < s.via.size() && i + 1 < detour->stops.size(); ++i)
            if (!live || i != live->viaIndex())
                p.drawLine(camera.screen(project(s.via[i])),
                           camera.screen(project(detour->points[detour->stops[i + 1]].geo)));
    }
    if ((live || proposed.replaced) && !selection) {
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
        if (live->needsReview())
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
    p.setBrush(patch && patch->hasPrivateAccess() ? QColor("#99182c")
               : (failed || live->needsReview())  ? QColor("#893d16")
                                                  : QColor("#153f39"));
    p.drawRoundedRect(badge, 10, 10);
    p.setPen(Qt::white);
    p.drawText(badge, Qt::AlignCenter, text);
    p.restore();
}
void MapWidget::overlays(QPainter &p, bool topoVisible) {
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
    const auto osm = QString("© Les contributeurs d’OpenStreetMap");
    const auto source = frame.credit;
    const QString copyright =
        source.isEmpty() ? osm
                         : p.fontMetrics().elidedText(source, Qt::ElideRight, std::max(76, width() - 427)) +
                               "   ·   " + osm;
    int creditTop = height() - 36;
    if (topoVisible) {
        const QString credits = "Cartes © Tracestrack · Données © contributeurs d’OpenStreetMap, SRTM, "
                                "GEBCO, SONNY's LiDAR DTM, NASADEM, ESA WorldCover";
        const int room = std::max(156, width() - 214);
        auto box =
            p.fontMetrics().boundingRect(QRect(0, 0, room, 240), Qt::TextWordWrap | Qt::AlignRight, credits);
        box.moveBottomRight(QPoint(width() - 23, height() - 18));
        auto plate = box.adjusted(-9, -5, 9, 5);
        creditTop = plate.top();
        plaque(plate, {});
        p.drawText(box, Qt::TextWordWrap | Qt::AlignRight, credits);
    } else {
        int w = p.fontMetrics().horizontalAdvance(copyright) + 18;
        plaque({width() - w - 14., height() - 36., double(w), 23.}, copyright);
    }
    QString text = toast;
    if (text.isEmpty() && topo)
        text = topo->message();
    if (text.isEmpty() && !loadingBase.isEmpty())
        text = "Ouverture du fond · " + loadingBase;
    if (text.isEmpty() && background && camera.backgroundId != frame.view.backgroundId)
        text = "Lecture · " + background->title;
    if (text.isEmpty() && camera.backgroundId == frame.view.backgroundId)
        text = frame.backgroundNote;
    if (text.isEmpty() && online && online->showing())
        text = "Aperçu OSM en ligne · calcul hors ligne après installation";
    if (text.isEmpty() && maps && !maps->routable())
        text = source.isEmpty() && !topoVisible
                   ? "Aucune carte régionale · ouvrir Cartes avec Ctrl+G"
                   : "Affichage seul · chargez les cartes OSM pour le calcul (Ctrl+G)";
    if (text.isEmpty() && frame.image.isNull())
        text = "Lecture des cartes…";
    if (text.isEmpty() && ready() && !frame.detailed && camera.zoom >= 12)
        text = source.isEmpty() && !topoVisible ? "Pas de carte détaillée dans cette zone"
                                                : "Carte OSM absente de cette zone · routage indisponible";
    if (!mapOnly && text.isEmpty() && proposed.wholePreview)
        text = comparing
                   ? "Original · relâcher pour comparer"
                   : "Tirets bleus · original       Vert · proposition       Ctrl+Entrée pour appliquer";
    if (!text.isEmpty()) {
        p.setFont(typeface(13, QFont::DemiBold));
        int left = legend->isVisible() && legend->geometry().bottom() >= height() - 87
                       ? legend->geometry().right() + 8
                       : 0;
        int max = left ? width() - left - 8 : std::max(200, width() - 165);
        text = p.fontMetrics().elidedText(text, Qt::ElideRight, max - 28);
        int length = p.fontMetrics().horizontalAdvance(text) + 28;
        plaque(
            {.5 * (width() + left - length), std::min(height() - 87., creditTop - 43.), double(length), 34.},
            text);
    }
}
} // namespace offroad
