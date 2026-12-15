// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QFrame>
#include <QHash>
#include <QKeySequence>
#include <functional>

class QAction;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QComboBox;
namespace offroad {
class TracePanel;
class Planner;
class EditDesk final : public QObject {
    friend class TracePanel;
    TracePanel &panel;
    Planner &w;
    QHash<QString, QAction *> commands;
    QList<QAction *> catalog;
    QFrame *bar, *side;
    QWidget *selectionTools, *trimReview;
    QLabel *keptSummary, *removedSummary;
    QSpinBox *from, *to;
    QLineEdit *jump, *coordinates;
    QLabel *headline, *metrics, *positionHint, *profileHint;
    QComboBox *profile, *rectMode, *span;
    QPushButton *rectangle, *unselect, *clipboard, *setCoordinates;
    void chooseSpan(int i);
    void rectState();
    void add(QString name, QString title, QString key, QString icon, std::function<void()> invoke);
    QPushButton *buttonFor(QString name, QString shortTitle = {}, QString role = "plain", bool keys = false);
    void commandsList();
    void findPosition();
    void changeRange(bool start);
    void cut(bool start);
    void split(bool start);
    void join(bool previous);
    void recalculate(bool attach);
    void center();

  public:
    EditDesk(TracePanel &panel, Planner &planner, QWidget *parent);
    QWidget *toolbar() const { return bar; }
    QWidget *inspector() const { return side; }
    void refresh();
    bool stopRectangle();
};
} // namespace offroad
