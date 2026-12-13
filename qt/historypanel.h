// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "history.h"
#include <QFrame>

class QTreeWidget;
class QComboBox;
class QPushButton;
class QLabel;

namespace offroad {
class HistoryPanel final : public QFrame {
    Q_OBJECT
    QTreeWidget *tree;
    QComboBox *documents;
    QLabel *summary;
    QPushButton *restore, *erase, *draft, *locate, *undo, *redo;
    const EditHistory *model = nullptr;
    int selectedDocument = -1;
    int selectedId = -1;
    int activeId = -1;
    bool busy = false, editing = false;
    int row() const;
    void select();

  public:
    explicit HistoryPanel(QWidget *parent);
    void display(const EditHistory &history, bool working, bool editing, const QPushButton &back,
                 const QPushButton &forward);

  signals:
    void dismissed();
    void step(bool previous);
    void navigate(int row, bool document);
    void remove(int row);
    void resume();
    void highlight(int row, bool fit);
};
} // namespace offroad
