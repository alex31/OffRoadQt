// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "trails.h"
#include <QFrame>

class QComboBox;
namespace offroad {
class TrailLegend final : public QFrame {
    Q_OBJECT
    QComboBox *selector;

  public:
    explicit TrailLegend(QWidget *parent);
    void setScale(TrailScale scale);

  signals:
    void scaleChanged(TrailScale scale);
    void settingsRequested();
    void dismissed();

  protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
};

bool editTrailRules(QWidget *parent, const QString &mode, TrailScale scale, TrailRules &rules);
} // namespace offroad
