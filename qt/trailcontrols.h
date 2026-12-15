// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "trails.h"
#include <QFrame>

class QComboBox;
class QLabel;
class QCheckBox;
class QPushButton;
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

class TrailPanel final : public QFrame {
    Q_OBJECT
    QComboBox *profile;
    QPushButton *heading, *reset, *whole;
    QWidget *body;
    std::array<QWidget *, trailScaleCount> sections;
    std::array<QLabel *, trailScaleCount> labels;
    int selected = 0;
    bool overview = false;
    QLabel *summary;
    std::array<QPushButton *, trailScaleCount> tabs;
    std::array<std::vector<QCheckBox *>, trailScaleCount> choices;
    TrailRules rules;
    bool dialog, compact = false;
    void updateCounts();

  public:
    explicit TrailPanel(QWidget *parent, bool inDialog = false);
    void display(const QString &mode, const TrailRules &active, bool editable, bool canRecalculate);
    void reveal(TrailScale scale);
    void setExpanded(bool expanded);
    void fitAvailableSpace(int height);
    bool expanded() const;
    const TrailRules &value() const { return rules; }
    QString mode() const;
  signals:
    void profileSelected(QString mode);
    void rulesChanged();
    void recalculate();
};
bool editTrailRules(QWidget *parent, const QString &mode, TrailScale scale, TrailRules &rules);
} // namespace offroad
