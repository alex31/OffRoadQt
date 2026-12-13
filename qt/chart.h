// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "elevation.h"
#include "mapwidget.h"
namespace offroad {
class Chart : public QWidget {
    Q_OBJECT
    Journey trip;
    ElevationProfile values;
    std::shared_ptr<std::atomic_bool> pending;
    int active = -1;
    double start = -1, finish = -1;
    int at(double x) const;

  public:
    explicit Chart(QWidget *parent = nullptr);
    ~Chart() override;
    void setTrack(Journey result, Maps maps = {});
    bool ready() const { return !pending; }
    const ElevationProfile &profile() const { return values; }
    void highlight(int index);
    void range(double left = -1, double right = -1);
  signals:
    void profileChanged();
    void hoverPoint(int index);
    void selectedPoint(int index);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
};
} // namespace offroad
