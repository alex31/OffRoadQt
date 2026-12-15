// SPDX-License-Identifier: GPL-3.0-or-later
#include "historypanel.h"
#include "comparison.h"
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include "trailcontrols.h"
#include <QComboBox>
#include <QHeaderView>
#include <QMessageBox>
#include <QProgressDialog>
#include <QScrollBar>
#include <QSemaphore>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QtConcurrent/QtConcurrentRun>

namespace offroad {
namespace {
enum Role { Index = Qt::UserRole, Number, Detail, Active, Future, Affected };
class EntryDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {260, 51}; }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &index) const override {
        const auto &c = theme();
        bool selected = o.state & QStyle::State_Selected;
        bool current = index.data(Active).toBool();
        bool future = index.data(Future).toBool();
        bool affected = index.data(Affected).toBool();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setClipRect(o.rect);
        p->translate(o.rect.topLeft());
        int width = o.rect.width();
        p->setPen(Qt::NoPen);
        if (selected || affected || o.state & QStyle::State_MouseOver) {
            p->setBrush(QColor(affected ? c.cautionBg : selected ? c.tint : c.low));
            p->drawRoundedRect(QRect(1, 1, width - 2, 49), 7, 7);
        }
        if (future)
            p->setOpacity(.63);
        p->setFont(typeface(12, QFont::Bold));
        QString number = index.data(Number).toString();
        int badge = std::max(38, p->fontMetrics().horizontalAdvance(number) + 12);
        p->setBrush(QColor(current ? "#00745e" : c.low));
        p->drawRoundedRect(QRect(7, 12, badge, 26), 7, 7);
        p->setPen(current ? Qt::white : QColor(c.muted));
        p->drawText(QRect(7, 12, badge, 26), Qt::AlignCenter, number);
        const int x = badge + 16;
        const int space = std::max(0, width - x - (current ? 23 : 9));
        p->setPen(QColor(affected ? c.caution : c.text));
        p->setFont(typeface(14, QFont::DemiBold));
        p->drawText(QRect(x, 5, space, 21), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, space));
        p->setPen(QColor(c.muted));
        p->setFont(typeface(12));
        int detailWidth = std::max(0, width - x - 7);
        p->drawText(QRect(x, 25, detailWidth, 20), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data(Detail).toString(), Qt::ElideRight, detailWidth));
        if (current) {
            p->setBrush(QColor(c.brand));
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPoint(width - 12, 16), 4, 4);
        }
        p->restore();
    }
};
} // namespace

HistoryPanel::HistoryPanel(QWidget *owner) : QFrame(owner) {
    hide();
    setObjectName("historyPanel");
    setAttribute(Qt::WA_NoMousePropagation);
    setCursor(Qt::ArrowCursor);
    const auto &c = theme();
    setStyleSheet(QString("QFrame#historyPanel{background:%1;border-left:1px solid %2;}"
                          "QComboBox{background:%3;color:%4;padding:5px;border-radius:6px;}"
                          "QComboBox QAbstractItemView{background:%1;color:%4;selection-background-color:%3;}"
                          "QTreeWidget{background:%1;color:%4;border:0;outline:0;}"
                          "QTreeWidget::item:selected{background:%1;}")
                      .arg(c.bg, c.edge, c.low, c.text));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(13, 10, 13, 12);
    layout->setSpacing(6);
    auto *head = new QHBoxLayout;
    auto *glyph = label({});
    glyph->setPixmap(icon("history", c.brand).pixmap(21, 21));
    head->addWidget(glyph);
    head->addWidget(label("Historique", 18, true), 1);
    undo = button({}, "undo", "tool");
    redo = button({}, "redo", "tool");
    undo->setObjectName("historyUndo");
    redo->setObjectName("historyRedo");
    undo->setAccessibleName("Annuler");
    redo->setAccessibleName("Rétablir");
    head->addWidget(undo);
    head->addWidget(redo);
    auto *close = button({}, "close", "tool", "Fermer l’historique · Ctrl+H");
    close->setObjectName("historyClose");
    head->addWidget(close);
    layout->addLayout(head);
    documents = new QComboBox;
    documents->setObjectName("historyDocument");
    documents->setAccessibleName("Parcours de la session");
    documents->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    documents->setMinimumContentsLength(8);
    layout->addWidget(documents);
    tree = new QTreeWidget;
    tree->setObjectName("historyTree");
    tree->setAccessibleName("Modifications et dépendances");
    tree->setHeaderHidden(true);
    tree->setIndentation(18);
    tree->setExpandsOnDoubleClick(false);
    tree->setUniformRowHeights(true);
    tree->header()->setSectionResizeMode(QHeaderView::Fixed);
    tree->header()->setStretchLastSection(true);
    tree->setMouseTracking(true);
    tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setItemDelegate(new EntryDelegate(tree));
    tree->setMinimumHeight(106);
    layout->addWidget(tree, 1);
    locate = button(" Voir sur la carte", "fit", "action", "Cadrer la portion sélectionnée");
    locate->setObjectName("historyLocate");
    locate->setFixedHeight(34);
    layout->addWidget(locate);
    draft = button(" Reprendre le brouillon", "pencil", "action");
    draft->setObjectName("historyResume");
    draft->setFixedHeight(29);
    layout->addWidget(draft);
    summary = label({}, 12, false, c.muted);
    summary->setObjectName("historySummary");
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto *actions = new QHBoxLayout;
    restore = button(" Revenir ici", "history", "primary", "Restaurer cet état · Entrée");
    restore->setObjectName("historyRestore");
    erase =
        button(" Supprimer", "trash", "outline", "Supprimer cette modification et ses dépendances · Suppr");
    erase->setObjectName("historyDelete");
    actions->addWidget(restore, 1);
    actions->addWidget(erase, 1);
    layout->addLayout(actions);
    connect(close, &QPushButton::clicked, this, &HistoryPanel::dismissed);
    connect(undo, &QPushButton::clicked, this, [this] { emit step(true); });
    connect(redo, &QPushButton::clicked, this, [this] { emit step(false); });
    connect(draft, &QPushButton::clicked, this, &HistoryPanel::resume);
    connect(locate, &QPushButton::clicked, this, [this] { emit highlight(row(), true); });
    connect(documents, &QComboBox::activated, this, [this](int i) { emit navigate(i, true); });
    connect(tree, &QTreeWidget::currentItemChanged, this, [this] { select(); });
    // Même si le bureau active les fichiers d'un simple clic, sélectionner
    // une retouche ne doit jamais changer le tracé.
    connect(tree, &QTreeWidget::itemDoubleClicked, this, [this] { restore->click(); });
    for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto *enter = new QShortcut(QKeySequence(key), tree);
        enter->setContext(Qt::WidgetShortcut);
        connect(enter, &QShortcut::activated, restore, &QPushButton::click);
    }
    connect(restore, &QPushButton::clicked, this, [this] { emit navigate(row(), false); });
    connect(erase, &QPushButton::clicked, this, [this] { emit remove(row()); });
    auto *del = new QShortcut(QKeySequence::Delete, tree);
    del->setContext(Qt::WidgetShortcut);
    connect(del, &QShortcut::activated, erase, &QPushButton::click);
}
int HistoryPanel::row() const {
    return tree->currentItem() ? tree->currentItem()->data(0, Index).toInt() : -1;
}
void HistoryPanel::select() {
    const int n = row();
    if (!model || n < 0 || n >= int(model->entries().size()))
        return;
    const auto &e = model->entries()[n];
    selectedId = e.id;
    auto labelLeft = tree->visualItemRect(tree->currentItem()).left();
    int rightLimit = std::max(0, tree->viewport()->width() - 225);
    if (labelLeft < 0 || labelLeft > rightLimit) {
        auto *bar = tree->horizontalScrollBar();
        bar->setValue(bar->value() + labelLeft - 2 * tree->indentation());
    }
    auto cascade = model->affected(n);
    const auto count = cascade.size();
    restore->setEnabled(!busy && n != model->cursor());
    erase->setEnabled(!busy && !cascade.empty());
    locate->setVisible(!busy && !editing && model->visiblePart(n).has_value());
    emit highlight(n, false);
    erase->setText(count > 1 ? QString(" Supprimer (%1)").arg(count) : " Supprimer");
    for (QTreeWidgetItemIterator it(tree); *it; ++it) {
        auto id = model->entries()[(*it)->data(0, Index).toInt()].id;
        (*it)->setData(0, Affected, id != e.id && cascade.contains(id));
    }
    QString hint;
    if (busy)
        hint = "Terminez le calcul ou le glissement en cours.";
    else if (count > 1 && count <= 5) {
        QStringList linked;
        for (const auto &entry : model->entries())
            if (entry.id != e.id && cascade.contains(entry.id))
                linked << QString("M%1").arg(entry.id);
        hint = QString("Supprimer M%1 retirera aussi %2.").arg(e.id).arg(linked.join(", "));
    } else if (count > 5)
        hint = QString("Supprimer M%1 retirera aussi %2 modifications liées.").arg(e.id).arg(count - 1);
    else if (n > model->cursor())
        hint = "Cette modification est annulée. Revenez ici pour la rétablir.";
    else if (!n)
        hint = "État de départ du parcours. Les lignes en retrait dépendent de leur parent.";
    else if (e.parents.size() > 1) {
        QStringList names;
        for (auto id : e.parents)
            names << "M" + QString::number(id);
        hint = "Dépend de " + names.join(", ") + ".";
    } else
        hint = "Ctrl+Z annule aussi une suppression.";
    summary->setText(hint);
}

void HistoryPanel::display(const EditHistory &history, bool working, bool editMode, const QPushButton &back,
                           const QPushButton &forward) {
    busy = working;
    editing = editMode;
    model = &history;
    undo->setEnabled(back.isEnabled());
    undo->setToolTip(back.toolTip());
    redo->setEnabled(forward.isEnabled());
    redo->setToolTip(forward.toolTip());
    const bool same = selectedDocument == history.document();
    if (!same || history.current().id != activeId)
        selectedId = -1;
    activeId = history.current().id;
    selectedDocument = history.document();
    QStringList names = history.names();
    documents->clear();
    for (int i = 0; i < names.size(); ++i)
        documents->addItem(QString("%1  ·  %2").arg(i + 1).arg(names[i]));
    documents->setCurrentIndex(selectedDocument);
    documents->setEnabled(!busy);
    documents->setToolTip(names.value(selectedDocument));
    draft->setVisible(!editing && history.current().draft);
    draft->setEnabled(!busy);
    const QSignalBlocker guard(tree);
    QSet<int> folded;
    if (same)
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->childCount() && !(*it)->isExpanded())
                folded.insert((*it)->data(0, Number).toString().mid(1).toInt());
    int scroll = tree->verticalScrollBar()->value();
    int left = tree->horizontalScrollBar()->value();
    tree->clear();
    QHash<int, QTreeWidgetItem *> nodes;
    QHash<int, int> depths;
    int maxDepth = 0;
    QTreeWidgetItem *selected = nullptr, *active = nullptr;
    auto &list = history.entries();
    for (int i = 0; i < int(list.size()); ++i) {
        const auto &e = list[i];
        auto *parent = e.parents.empty() ? nullptr : nodes.value(e.parents.front());
        int depth = parent ? depths.value(e.parents.front()) + 1 : 1;
        depths.insert(e.id, depth);
        maxDepth = std::max(maxDepth, depth);
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree);
        auto number = e.id ? QString("M%1").arg(e.id) : QString("Début");
        nodes[e.id] = item;
        auto detail = e.detail;
        if (!e.parents.empty()) {
            QStringList parents;
            for (int id : e.parents)
                parents << "M" + QString::number(id);
            if (!detail.isEmpty())
                detail += "  ·  ";
            detail += "Liée à " + parents.join(", ");
        }
        if (i > history.cursor())
            detail = "Annulée  ·  " + detail;
        if (detail.isEmpty())
            detail = "Modification du plan";
        item->setData(0, Index, i);
        item->setData(0, Number, number);
        item->setData(0, Detail, detail);
        item->setData(0, Active, i == history.cursor());
        item->setData(0, Future, i > history.cursor());
        item->setText(0, e.title);
        item->setToolTip(0, (number + " · " + e.title + "\n" + detail).toHtmlEscaped().replace("\n", "<br>"));
        item->setData(0, Qt::AccessibleTextRole, number + " " + e.title + " " + detail);
        if (i == history.cursor())
            active = item;
        if (e.id == selectedId)
            selected = item;
    }
    for (auto it = nodes.cbegin(); it != nodes.cend(); ++it)
        it.value()->setExpanded(!folded.contains(it.key()));
    // Garder le texte accessible même après de nombreuses retouches imbriquées.
    tree->header()->setMinimumSectionSize(maxDepth * tree->indentation() + 242);
    tree->setColumnWidth(0, tree->header()->minimumSectionSize());
    const bool follow = !selected;
    if (follow)
        selected = active;
    tree->setCurrentItem(selected);
    if (same && !follow) {
        tree->verticalScrollBar()->setValue(scroll);
        tree->horizontalScrollBar()->setValue(left);
    } else {
        tree->scrollToItem(active);
        tree->horizontalScrollBar()->setValue(std::max(0, depths.value(activeId) * tree->indentation() - 55));
    }
    select();
}

void Planner::refreshHistory() {
    if (historyPanel && historyPanel->isVisible())
        historyPanel->display(changes, working || live, bool(selection), *back, *forward);
}
void Planner::layoutHistory() {
    bool narrow = width() < 1260;
    bool desktop = traceButton->isChecked() && width() >= 1500 && height() >= 980;
    tracePanel->setDesktop(desktop);
    bool open = !historyPanel->isHidden();
    if (narrow != (body->indexOf(rightDock) == 0)) {
        body->removeWidget(rightDock);
        body->insertWidget(narrow ? 0 : -1, rightDock);
    }
    int rightWidth = width() >= 1500 ? std::clamp(width() / 6, 358, 480) : 358;
    rightDock->setFixedWidth(rightWidth);
    rightSpace->setVisible(!open);
    const int available = height() - 69 - (desktop ? 562 : 0) - (open ? 350 : 0) -
                          (comparisonPanel && !comparisonPanel->isHidden() ? comparisonPanel->height() : 0);
    trailPanel->fitAvailableSpace(available);
    const bool showTrails = width() >= 1500 && height() >= 980;
    trailPanel->setVisible(showTrails);
    rightDock->setVisible(open || desktop || showTrails);
    bool visible = !open || !narrow;
    panel->setVisible(visible && !traceButton->isChecked());
    tracePanel->setVisible(visible && traceButton->isChecked());
    tracePanel->sync();
    refreshHistory();
}
void Planner::showHistoryPart(int row, bool fit) {
    if (selection || live || !result || result != changes.current().state.track) {
        map->highlightHistory({});
        return;
    }
    auto range = changes.visiblePart(row);
    map->highlightHistory(range, fit);
    if (range)
        chart->range(tracePoint(*result, range->start).metres, tracePoint(*result, range->finish).metres);
    else
        chart->range();
}
void Planner::openHistory() {
    tracePanel->automaticHistory = false;
    bool open = historyPanel->isHidden();
    historyButton->setChecked(open);
    if (open) {
        if (tracePanel->active() && width() < 1260)
            tracePanel->open(false);
        suggestions->hide();
        historyPanel->show();
        layoutHistory();
        refreshHistory();
        historyPanel->findChild<QTreeWidget *>()->setFocus();
    } else {
        historyPanel->hide();
        layoutHistory();
        showHistoryPart(-1, false);
        map->setFocus();
    }
}
bool Planner::runHistory(bool rebuild, const std::function<void(EditHistory &, const Stop &)> &operation) {
    if (!rebuild) {
        operation(changes, {});
        return true;
    }
    // Plusieurs fusions GPX peuvent être nécessaires. Travailler sur une
    // copie isolée pour que l'annulation conserve même les états rétablissables.
    auto next = changes;
    std::atomic_bool canceled = false;
    QSemaphore ready;
    QFutureWatcher<QString> watcher;
    QProgressDialog dialog("Reconstitution de la trace…", "Annuler", 0, 0, this);
    dialog.setWindowTitle("Historique");
    dialog.setObjectName("historyProgress");
    dialog.setMinimumDuration(0);
    connect(&watcher, &QFutureWatcher<QString>::finished, &dialog, &QDialog::accept);
    watcher.setFuture(QtConcurrent::run([&] {
        QString error;
        try {
            operation(next, [&] { return canceled.load(); });
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        }
        ready.release();
        return error;
    }));
    // Éviter un clignotement pour les suppressions courantes.
    if (!ready.tryAcquire(1, 100) && dialog.exec() != QDialog::Accepted)
        canceled = true;
    auto error = watcher.result();
    if (canceled) {
        refreshHistory();
        map->flash("Opération annulée · Tracé conservé");
        return false;
    }
    if (!error.isEmpty())
        throw Error(error);
    changes = std::move(next);
    return true;
}
void Planner::navigateHistory(int row, bool document) {
    if (working || live)
        return;
    if (document && row == changes.document())
        return;
    syncHistory();
    try {
        if (!runHistory(changes.needsReplayForJump(row, document),
                        [row, document](EditHistory &history, const Stop &cancel) {
                            if (document)
                                history.selectDocument(row, cancel);
                            else
                                history.jump(row, cancel);
                        }))
            return;
        restoreState(changes.current().state, document);
    } catch (const std::exception &error) {
        map->flash(QString::fromUtf8(error.what()));
        refreshHistory();
    }
}
void Planner::removeHistory(int row) {
    if (working || live)
        return;
    const auto cascade = changes.affected(row);
    if (cascade.empty())
        return;
    if (cascade.size() > 1) {
        QStringList ids;
        for (const auto &step : changes.entries())
            if (cascade.contains(step.id))
                ids << QString("M%1").arg(step.id);
        QMessageBox confirm(QMessageBox::Question, "Supprimer les modifications liées",
                            QString("Supprimer %1 et ses modifications liées ?").arg(ids.front()),
                            QMessageBox::Cancel, this);
        if (ids.size() > 10) {
            confirm.setInformativeText(
                QString("%1 modifications seront retirées. La liste est disponible dans les détails.")
                    .arg(ids.size()));
            confirm.setDetailedText(ids.join(", "));
        } else
            confirm.setInformativeText(ids.join(", ") + "\n\nLes autres modifications seront conservées.");
        confirm.setObjectName("confirmHistoryDelete");
        confirm.button(QMessageBox::Cancel)->setText("Annuler");
        auto *remove =
            confirm.addButton(QString("Supprimer les %1").arg(cascade.size()), QMessageBox::DestructiveRole);
        remove->setObjectName("confirmRemove");
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.exec();
        if (confirm.clickedButton() != remove)
            return;
    }
    syncHistory();
    try {
        if (!runHistory(row + 1 < int(changes.entries().size()) || changes.needsReplayForJump(row - 1, false),
                        [row](EditHistory &history, const Stop &cancel) { history.erase(row, cancel); }))
            return;
        restoreState(changes.current().state);
        map->flash(QString("%1 modification%2 supprimée%2 · Ctrl+Z pour annuler")
                       .arg(cascade.size())
                       .arg(cascade.size() == 1 ? "" : "s"));
    } catch (const std::exception &error) {
        QMessageBox::warning(this, "Suppression impossible", QString::fromUtf8(error.what()));
    }
}
} // namespace offroad
