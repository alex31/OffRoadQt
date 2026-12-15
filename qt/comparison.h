// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tracepaint.h"
#include <QFrame>
#include <atomic>
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QPushButton;
namespace offroad {
class Planner;
QColor documentColor(int id, quint32 custom);
class ComparisonPanel final : public QFrame {
    struct Row {
        int document;
        QString name;
        Journey track;
        QColor color;
        bool active, visible;
        bool operator==(const Row &) const = default;
    };
    Planner &w;
    QTreeWidget *table;
    QPushButton *branch, *activate, *remove, *fit, *rename, *only, *all;
    QLabel *summary;
    std::vector<Row> rows;
    Maps measuredMaps;
    QString measuredTerrain;
    std::shared_ptr<std::atomic_bool> canceled;
    bool scheduled = false;
    int selected() const;
    void updateCommands();
    void showAll(bool on);
    void activateDoc(int id);
    void detailsMenu(QPoint position);
    void renameLayer();
    void deleteLayer();
    void drawMetrics(QTreeWidgetItem *item, const TraceFacts &s, double baseline);

  public:
    ComparisonPanel(Planner &w, QWidget *parent);
    ~ComparisonPanel() override;
    void refresh();
    void schedule();
    void stale();
};
} // namespace offroad
