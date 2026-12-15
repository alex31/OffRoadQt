// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "elevation.h"
#include "mapwidget.h"
namespace offroad {
class Chart : public QWidget {
    Q_OBJECT
    Journey trip;
    ElevationProfile values;
    QString terrainDirectory;
    std::shared_ptr<std::atomic_bool> pending;
    int active = -1;
    std::optional<int> brushStart;
    bool brushing = false;
    double start = -1, finish = -1;
    Ranges areas;
    SelectionOp brushOp = SelectionOp::Replace;
    int at(double x) const;

  public:
    explicit Chart(QWidget *parent = nullptr);
    ~Chart() override;
    void setTrack(Journey result, Maps maps = {});
    void useTerrain(const QString &dir) { terrainDirectory = dir; }
    const QString &terrainPath() const { return terrainDirectory; }
    bool ready() const { return !pending; }
    const ElevationProfile &profile() const { return values; }
    void highlight(int index);
    void range(double left = -1, double right = -1);
    void ranges(Ranges selection);
    void enableSelection(bool on) {
        if (brushing != on)
            brushStart.reset();
        brushing = on;
    }
  signals:
    void profileChanged();
    void hoverPoint(int index);
    void selectedPoint(int index);
    void pointMenu(int index, QPoint global);
    void rangePoint(int index);
    void rangeSelected(int first, int last);
    void rangeCombined(int first, int last, SelectionOp op);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
};
} // namespace offroad
