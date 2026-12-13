// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "liveroute.h"
#include "render.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <optional>

namespace offroad {
class MapTexture;
class TrailLegend;
class MapWidget : public QWidget {
    Q_OBJECT
  public:
    explicit MapWidget(QWidget *parent = nullptr);
    ~MapWidget() override;
    void setMaps(Maps files);
    void setPlan(std::vector<Geo> points, bool loop, bool arrivalFirst = false);
    void setTrack(Journey result);
    void allowPull(bool enabled);
    void setLiveRoute(LiveRoute *route);
    bool pulling() const { return bool(live); }
    void setPortion(std::optional<Portion> portion, Journey alternative = {});
    std::optional<double> pick(Geo point, double after = -1) const;
    void fitPortion();
    void highlightHistory(std::optional<Portion> part, bool fit = false);
    void showPoint(int index, bool recenter = false);
    void locate(Geo g, double zoom = 15, bool pin = false);
    void setTrails(bool enabled);
    void setTrailScale(TrailScale scale);
    void setTrailRules(const TrailRules &rules) { filters = rules; }
    void toggleLegend();
    bool closeLegend();
    void fit();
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
    void boundaryRequested(double at, bool first);
    void moved(int index, Geo point);
    void removed(int index);
    void pointRequested(Geo point, int type);
    void rendered();
    void firstFramePresented();
    void favourite(Geo point);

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
    QString paintBackground(MapTexture &texture) const;
    void paintLayers(QPainter &p);
    Maps maps;
    Journey trip, alternative;
    std::optional<Portion> selection;
    std::optional<Portion> historyPart;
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
    QTimer animation, repaintLater, clearToast;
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
    void overlays(QPainter &p);
};
} // namespace offroad
