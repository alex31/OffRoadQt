// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "basemap.h"
#include "liveroute.h"
#include "render.h"
#include "tracepaint.h"
#include "trackedit.h"
#include "trackrouting.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <optional>

namespace offroad {
class MapTexture;
class OsmPreview;
class TopoTiles;
class TrailLegend;
enum class Inspect { None, Points, Parts, Marks, Place, Preview };
// Pour un recalcul local, seule la nouvelle portion se superpose au GPX.
// Une opération sur toute la géométrie fournit la trace proposée complète.
struct TraceOverlay {
    Journey track;
    std::optional<Portion> replaced;
    Ranges removed{}, added{};
    // Bornes conservées dans la numérotation d’origine, pendant une coupe.
    std::optional<TracePart> keptAfterTrim{};
    bool wholePreview = false;
    void difference(const Track &original, const std::vector<int> &mapping);
};
class MapWidget : public QWidget {
    Q_OBJECT
  public:
    explicit MapWidget(QWidget *parent = nullptr);
    ~MapWidget() override;
    void setMaps(Maps files);
    const Maps &atlas() const { return maps; }
    void setBaseMap(LocalMapPtr background, TopoTiles *tiles = nullptr);
    bool isTopographic() const { return topo != nullptr; }
    void drawReference(QPainter &p, const View &view) const;
    const LocalMapPtr &baseMap() const { return background; }
    void setBaseLoading(QString name);
    QPushButton *baseButton() const { return backgrounds; }
    void setMapOnly(bool on);
    void toggleTraceOpacity();
    void previewOSM(bool enabled);
    bool traceDimmed() const { return dimTrace; }
    bool isMapOnly() const { return mapOnly; }
    bool gestureInProgress() const { return pressed; }
    void setPlan(std::vector<Geo> points, bool loop, bool arrivalFirst = false);
    void setTrack(Journey result);
    void allowPull(bool enabled);
    void setLiveRoute(LiveRoute *route);
    bool pulling() const { return bool(live); }
    void setPortion(std::optional<Portion> portion, Journey alternative = {});
    std::optional<double> pick(Geo point, double after = -1) const;
    void fitPortion();
    void highlightHistory(std::optional<Portion> part, bool fit = false);
    void highlightRanges(Ranges ranges, bool fit = false);
    void rectangleTool(bool enabled, SelectionOp operation);
    bool selectingRectangle() const { return pressed && rectangle; }
    void inspect(Inspect mode, int index = -1, std::vector<Geo> sketch = {}, TraceOverlay proposed = {},
                 std::vector<int> controls = {}, int last = -1, bool fixedEnd = false);
    void compareOriginal(bool enabled);
    void focusVertex(int index, bool fitSection = false);
    bool cancelPointDrag();
    void setPointVisibility(bool vertices, bool marks);
    void setTraceStyle(TracePaint paint, QColor color);
    const TracePaint &traceStyle() const { return style; }
    void setOverlays(std::vector<VisibleTrack> tracks);
    const std::vector<VisibleTrack> &overlaysVisible() const { return layers; }
    void setExclusions(std::vector<WayExclusion> excluded);
    void fitOverlays();
    // La carte possède un seul pointeur, y compris lorsque la liste de points est repliée.
    void editHandles(bool enabled, int selected, Ranges chosen, int activePassage = -1,
                     std::optional<TracePart> joins = {});
    QPointF boundaryCenter(bool first) const;
    void showRemoval(Journey detour, const Portion &part = {});
    bool verticesVisible() const { return paintVertices; }
    bool marksVisible() const { return paintMarks; }
    void previewMark(std::optional<TrackMark> mark = {}, int replacing = -1);
    void showPoint(int index, bool recenter = false);
    void locate(Geo g, double zoom = 15, bool pin = false);
    void setTrails(bool enabled);
    void setTrailScale(TrailScale scale);
    void setTrailRules(const TrailRules &rules) { filters = rules; }
    void toggleLegend();
    bool closeLegend();
    void fit();
    void fitAfterLayout(bool includeOverlays = false);
    void zoomBy(double levels, QPointF anchor);
    void updateDisplay() { display->update(); }
    void flash(QString message);
    const View &view() const { return camera; }
    bool ready() const;
    bool awaitingFirstFrame() const { return firstFramePending; }
    const MapImage &lastImage() const { return frame; }
  signals:
    void clicked(Geo point);
    void pullStarted(TraceHit hit);
    void pullTarget(Geo target, bool released);
    void pullCanceled();
    void editRequested();
    void trailRulesRequested();
    void backgroundsRequested();
    void referenceChanged();
    void boundaryRequested(double at, bool first);
    void moved(int index, Geo point);
    void removed(int index);
    void pointRequested(Geo point, int type);
    void rendered();
    void firstFramePresented();
    void favourite(Geo point);
    void vertexSelected(int index, Geo point, Qt::KeyboardModifiers modifiers);
    void vertexMoved(int index, Geo point);
    void boundsChanged(int first, int last);
    void passageSelected(int index, bool remove);
    void markSelected(int index);
    void markMoved(int index, Geo point);
    void lockChanged(bool locked);
    void traceMenu(QMenu *menu, int point, Geo position, int mark);
    void rectangleSelected(Bounds area, SelectionOp op);
    void exclusionMenu(QMenu *menu, Geo at);

  protected:
    bool event(QEvent *e) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

  private:
    friend class MapSurface;
    friend class CaptureSurface;
    QWidget *display;
    bool firstFramePending = false;
    bool mapOnly = false;
    void updateEditButtons();
    QString paintBackground(MapTexture &texture) const;
    void paintLayers(QPainter &p);
    void paintTracks(QPainter &p);
    bool dimTrace = false;
    OsmPreview *online = nullptr;
    TopoTiles *topo = nullptr;
    Maps maps;
    LocalMapPtr background;
    QString loadingBase;
    QPushButton *backgrounds;
    void updateBaseButton();
    Journey trip, alternative;
    std::optional<Portion> selection;
    std::optional<Portion> historyPart;
    Ranges highlighted;
    bool rectangle = false, rectangleActive = false;
    SelectionOp rectangleMode = SelectionOp::Replace, gestureMode = SelectionOp::Replace;
    void drawRectangle(QPainter &p);
    TracePaint style;
    QColor trackColor = QColor("#3157da");
    std::vector<VisibleTrack> layers;
    std::vector<WayExclusion> excludedWays;
    void drawOverlays(QPainter &p) const;
    void drawClosures(QPainter &p) const;
    void drawKey(QPainter &p) const;
    Inspect inspection = Inspect::None;
    int focused = -1;
    int focusedEnd = -1;
    std::vector<int> controlPoints;
    bool paintVertices = true, paintMarks = true, visibilityChosen = false;
    bool unified = false;
    int chosenPoint = -1, chosenPassage = -1;
    std::vector<int> passages;
    Ranges chosenRanges;
    std::optional<TracePart> passageJoins;
    QPushButton *allPoints, *lockButton;
    enum class Grip { None, Start, End, Passage, Minus, Point, Mark, Line };
    struct Target {
        Grip kind = Grip::None;
        int index = -1;
    };
    Target grabbed;
    std::optional<TracePart> movingBounds;
    std::optional<TracePart> gripRange() const;
    int slideTo(QPointF at) const;
    bool pointerActive() const;
    Target targetAt(QPointF at, Qt::KeyboardModifiers mods) const;
    void handleHover(Qt::KeyboardModifiers mods);
    QString targetTip(QPointF at, Qt::KeyboardModifiers mods) const;
    void drawHandles(QPainter &p);
    void drawBounds(QPainter &p, TracePart bounds, bool automatic = false);
    bool releaseGrip(QMouseEvent *e);
    void addOccurrenceMenu(QMenu *menu, QPoint pos);
    Journey removing;
    Portion removingPart;
    std::optional<TrackMark> markPreview;
    int replacedMark = -1;
    bool panOnly = false;
    std::vector<Geo> sketch;
    bool sketchFixedEnd = false;
    TraceOverlay proposed;
    bool comparing = false;
    void drawPoints(QPainter &p);
    int vertexHit(QPointF p, bool allowLine) const;
    int markHit(QPointF p) const;
    void drawPortion(QPainter &p, const Portion &range, const Journey &detour);
    void drawPull(QPainter &p);
    std::optional<TraceHit> traceHit(QPointF local, int marker) const;
    void updatePull(QPointF local, bool release);
    QPointer<LiveRoute> live;
    std::optional<TraceHit> candidate;
    std::optional<QPointF> handle;
    void hover(std::optional<QPointF> point = {});
    std::vector<XY> projected;
    QImage fixedTrace;
    bool pullAllowed = false;
    QPointF cursorPoint;
    View camera;
    struct Zoom {
        double start, end;
        QPointF anchor, focus;
        QElapsedTimer clock;
        int duration;
        View at(View v, double z) const;
    };
    std::optional<Zoom> zoom;
    QElapsedTimer fade;
    int fadeOffset = 0;
    QTimer animation, repaintLater, clearToast, deferredFit;
    bool fitLayers = false;
    MapImage frame, previous, overview;
    QFutureWatcher<MapImage> worker, overviewWorker;
    std::shared_ptr<std::atomic_bool> stop, stopOverview;
    bool overviewPending = false;
    void animate();
    void interruptZoom();
    void startAnimation();
    int fadePosition() const;
    View destination() const;
    bool matches(const MapImage &image) const;
    void installFrame(MapImage image, bool returning = false);
    void prepareOverview();
    std::vector<Geo> plan;
    std::optional<Geo> pin;
    bool closed = false, onlyEnd = false, drag = false, pressed = false, busy = false;
    int active = -1, draggedIndex = -1;
    QPointF origin, position;
    XY initial;
    QPushButton *trails, *legendButton, *fitButton, *plus, *minus, *home, *editTrace;
    TrailLegend *legend;
    TrailRules filters;
    QString toast;
    void redraw(int delay = 45);
    void refresh();
    int hit(QPointF p) const;
    void menu(QPoint position);
    void overlays(QPainter &p, bool topoVisible);
};
} // namespace offroad
