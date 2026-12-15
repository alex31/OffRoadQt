// SPDX-License-Identifier: GPL-3.0-or-later
#include "tracepanel.h"
#include "editdesk.h"
#include "historypanel.h"
#include "planner.h"
#include "style.h"
#include <QComboBox>
#include <QKeyEvent>
#include <QListView>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollBar>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QTabBar>

namespace offroad {
namespace {
enum Column { Number = Qt::UserRole + 1, Subtitle, Strength };
class TraceDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {260, 46}; }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &index) const override {
        const auto &c = theme();
        bool selected = o.state & QStyle::State_Selected;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setClipRect(o.rect);
        p->translate(o.rect.topLeft());
        int width = o.rect.width();
        p->setPen(Qt::NoPen);
        if (selected || (o.state & QStyle::State_MouseOver)) {
            p->setBrush(QColor(selected ? c.tint : c.low));
            p->drawRoundedRect(QRect(1, 1, width - 2, 44), 7, 7);
        }
        auto number = index.data(Number).toString();
        p->setFont(typeface(12, QFont::DemiBold));
        int size = std::max(40, p->fontMetrics().horizontalAdvance(number) + 10);
        p->setBrush(QColor(selected ? "#00745e" : c.low));
        p->drawRoundedRect(QRect(6, 10, size, 26), 7, 7);
        p->setPen(selected ? Qt::white : QColor(c.muted));
        p->drawText(QRect(6, 10, size, 26), Qt::AlignCenter, number);
        const int x = 16 + size;
        auto right = index.data(Strength).toString();
        p->setFont(typeface(12, QFont::Medium));
        p->setPen(QColor(c.muted));
        int length = p->fontMetrics().horizontalAdvance(right);
        p->drawText(QRect(x, 3, width - x - 8, 20), Qt::AlignVCenter | Qt::AlignRight, right);
        p->drawText(
            QRect(x, 22, width - x - 8, 20), Qt::AlignVCenter,
            p->fontMetrics().elidedText(index.data(Subtitle).toString(), Qt::ElideRight, width - x - 8));
        p->setFont(typeface(14, QFont::DemiBold));
        p->setPen(QColor(c.text));
        p->drawText(
            QRect(x, 3, width - x - 12 - length, 20), Qt::AlignVCenter,
            p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, width - x - 12 - length));
        p->restore();
    }
};
} // namespace
class TraceRows final : public QAbstractListModel {
  public:
    Journey track;
    std::vector<TracePart> parts;
    int tab = 0;
    std::vector<int> anchors;
    std::vector<TraceSection> sections;
    Chart *chart;
    std::function<void(int, int)> reorder;
    explicit TraceRows(Chart *view, QObject *parent) : QAbstractListModel(parent), chart(view) {}
    void reset(Journey value, int which, const std::vector<TracePart> &ranges,
               const std::vector<int> &controls, const std::vector<TraceSection> &profiles) {
        anchors = controls;
        sections = profiles;
        beginResetModel();
        track = std::move(value);
        tab = which;
        parts = ranges;
        endResetModel();
    }
    int rowCount(const QModelIndex &parent = {}) const override {
        if (!track || parent.isValid())
            return 0;
        return int(tab == 0   ? (anchors.empty() ? track->points.size() : anchors.size())
                   : tab == 1 ? parts.size()
                   : tab == 2 ? track->marks.size()
                              : sections.size());
    }
    QVariant data(const QModelIndex &idx, int role) const override {
        int i = idx.row();
        if (!idx.isValid() || i < 0 || i >= rowCount())
            return {};
        if (!tab && !anchors.empty())
            i = anchors[i];
        if (role == Number)
            return QString::number(i + 1);
        if (role != Qt::DisplayRole && role != Subtitle && role != Strength && role != Qt::ToolTipRole &&
            role != Qt::AccessibleTextRole)
            return {};
        QString title, sub, right;
        if (!tab) {
            const auto &p = track->points[i];
            title = track->annotations.value(i);
            if (title.isEmpty())
                title = i == 0                               ? "Départ"
                        : i + 1 == int(track->points.size()) ? "Arrivée"
                        : p.newPart                          ? "Reprise"
                                                             : km(p.metres);
            auto &profile = chart->profile();
            if (i < int(profile.heights.size()) && std::isfinite(profile.heights[i]))
                right = QString(std::isfinite(p.height) ? "" : "≈ ") +
                        QString::number(qRound(profile.heights[i])) + " m";
            if (title != km(p.metres))
                sub = km(p.metres) + "  ·  ";
            sub += p.geo.text(5);
        } else if (tab == 1) {
            auto part = parts[i];
            title = QString("Tronçon %1").arg(i + 1);
            sub = QString("%1 points  ·  %2 – %3")
                      .arg(part.count())
                      .arg(km(track->points[part.first].metres), km(track->points[part.last].metres));
            right = km(part.length(*track));
        } else if (tab == 3) {
            const auto &s = sections[i];
            title = s.mode.isEmpty() ? "Ligne droite" : modeLabel(s.mode);
            sub = QString("Tronçon %1 · nº %2 à %3").arg(s.part + 1).arg(s.first + 1).arg(s.last + 1);
            right = km(track->points[s.last].metres - track->points[s.first].metres);
        } else {
            auto &m = track->marks[i];
            title = m.name.isEmpty() ? "Repère sans nom" : m.name;
            sub = m.category.isEmpty() ? m.point.text(6) : m.category + " · " + m.point.text(5);
        }
        if (role == Qt::DisplayRole)
            return title;
        if (role == Subtitle)
            return sub;
        if (role == Strength)
            return right;
        return QString("%1 · %2   %3   %4").arg(i + 1).arg(title, sub, right);
    }
    Qt::ItemFlags flags(const QModelIndex &idx) const override {
        auto f = QAbstractListModel::flags(idx);
        if (tab < 2)
            f |= idx.isValid() ? Qt::ItemIsDragEnabled : Qt::ItemIsDropEnabled;
        return f;
    }
    Qt::DropActions supportedDropActions() const override { return Qt::MoveAction; }
    QStringList mimeTypes() const override { return {"application/x-offroad-row"}; }
    QMimeData *mimeData(const QModelIndexList &indexes) const override {
        auto *d = new QMimeData;
        if (!indexes.empty())
            d->setData(mimeTypes().first(), QByteArray::number(indexes.first().row()));
        return d;
    }
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int,
                      const QModelIndex &parent) override {
        if (action != Qt::MoveAction || !data->hasFormat(mimeTypes().first()) || tab >= 2)
            return false;
        int from = data->data(mimeTypes().first()).toInt();
        if (row < 0)
            row = parent.isValid() ? parent.row() : rowCount();
        int dest = from < row ? row - 1 : row;
        if (from == dest || dest < 0 || dest >= rowCount())
            return false;
        QTimer::singleShot(0, this, [this, from, dest, base = track, which = tab] {
            if (base == track && tab == which)
                reorder(from, dest);
        });
        return true;
    }
};

TracePanel::TracePanel(Planner &planner, QWidget *parent) : QFrame(parent), w(planner) {
    setObjectName("tracePanel");
    setFixedWidth(358);
    hide();
    const auto &c = theme();
    setStyleSheet(
        QString("QFrame#tracePanel{background:%1;} QListView{color:%2;background:%1;border:0;outline:0;}"
                "QTabBar::tab{color:%3;background:%4;margin:2px;border-radius:7px;padding:8px 4px;}"
                "QTabBar::tab:selected{background:%5;color:%6;}"
                "QComboBox{background:%4;color:%2;border:0;border-radius:7px;padding:6px;}"
                "QComboBox QAbstractItemView{background:%1;color:%2;selection-background-color:%5;}")
            .arg(c.bg, c.text, c.muted, c.low, c.tint, c.brand));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(15, 10, 15, 12);
    layout->setSpacing(6);
    auto make = [&](QString id, QString text, QString shape, QString role, QString tip = {}) {
        auto *b = button(text, shape, role, tip);
        b->setObjectName(id);
        b->setFixedHeight(34);
        return b;
    };
    auto *head = new QHBoxLayout;
    head->addWidget(label("Détails de la trace", 19, true), 1);
    undo = make("traceUndo", {}, "undo", "tool", "Annuler · Ctrl+Z");
    redo = make("traceRedo", {}, "redo", "tool", "Rétablir · Ctrl+Y");
    auto *close = make("traceClose", {}, "close", "tool", "Replier les détails · Ctrl+T");
    head->addWidget(undo);
    head->addWidget(redo);
    head->addWidget(close);
    layout->addLayout(head);
    summary = label({}, 13, false, c.muted);
    summary->setObjectName("traceSummary");
    layout->addWidget(summary);
    tabs = new QTabBar;
    tabs->setObjectName("traceTabs");
    tabs->setExpanding(true);
    tabs->setDocumentMode(true);
    tabs->setDrawBase(false);
    tabs->setFont(typeface(14, QFont::DemiBold));
    for (auto text : {"Points", "Tronçons", "Repères", "Profils"})
        tabs->addTab(text);
    layout->addWidget(tabs);
    empty = label({}, 14, false, c.muted);
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    layout->addWidget(empty, 1);
    list = new QListView;
    list->setObjectName("traceRows");
    list->setAccessibleName("Liste des points de la trace");
    model = new TraceRows(w.chart, list);
    list->setModel(model);
    list->setItemDelegate(new TraceDelegate(list));
    list->installEventFilter(this);
    list->viewport()->installEventFilter(this);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setUniformItemSizes(true);
    list->setMouseTracking(true);
    list->setMinimumHeight(56);
    list->setMinimumWidth(80);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);
    list->setDropIndicatorShown(true);
    layout->addWidget(list, 1);
    controls = new QWidget;
    auto *row = new QHBoxLayout(controls);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(3);
    up = make("traceUp", {}, "arrowUp", "tool", "Remonter dans la liste");
    down = make("traceDown", {}, "arrowDown", "tool", "Descendre dans la liste");
    focus = make("traceFocus", {}, "fit", "tool", "Cadrer sur la carte");
    remove = make("traceDelete", {}, "trash", "tool", "Supprimer · Suppr");
    context = make("traceContext", " Actions ▾", "", "action", "Actions sur la sélection");
    for (auto b : {up, down, focus, remove})
        row->addWidget(b);
    anchorMode =
        make("traceAnchors", "Étapes", "", "mode", "Voir uniquement les étapes et les changements de profil");
    anchorMode->setCheckable(true);
    row->addWidget(anchorMode);
    row->addStretch();
    row->addWidget(context);
    layout->addWidget(controls);
    info = label({}, 12, true, c.brand);
    info->setObjectName("traceInfo");
    layout->addWidget(info);
    hint = label({}, 13, false, c.muted);
    hint->setObjectName("traceHint");
    hint->setWordWrap(true);
    hint->setMinimumHeight(34);
    layout->addWidget(hint);
    setupAdaptation(layout);
    buttons = new QWidget;
    row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    first = make("traceFirst", " Avant", "plus", "outline");
    second = make("traceSecond", " Après", "plus", "outline");
    third = make("traceThird", " Déplacer", "pencil", "outline");
    for (auto b : {first, second, third})
        row->addWidget(b, 1);
    layout->addWidget(buttons);
    profile = new QComboBox;
    profile->setObjectName("traceMode");
    profile->setAccessibleName("Liaison des points");
    profile->addItem("Ligne droite", QString());
    // Les indices font partie des anciens projets .orqt. Ajouter les nouveaux profils à la fin.
    for (QString m : {"vtt", "enduro", "bicycle", "pedestrian", "motorcycle", "car", "truck", "rando"})
        profile->addItem(modeLabel(m), m);
    layout->addWidget(profile);
    compare = make("traceCompare", " Voir l’original · maintenir Espace", "layers", "outline");
    layout->addWidget(compare);
    variant = make("traceVariant", " Conserver en variante", "plus", "outline",
                   "Créer une nouvelle variante, sans modifier la trace source · Ctrl+Maj+D");
    connect(variant, &QPushButton::clicked, &w, &Planner::addVariant);
    layout->addWidget(variant);
    connect(compare, &QPushButton::pressed, this, [this] { w.map->compareOriginal(true); });
    connect(compare, &QPushButton::released, this, [this] {
        w.map->compareOriginal(false);
        w.map->setFocus();
    });
    previewBar = new QWidget;
    row = new QHBoxLayout(previewBar);
    row->setContentsMargins(0, 0, 0, 0);
    cancel = make("traceCancel", " Annuler", "close", "outline");
    accept = make("traceAccept", " Appliquer", "check", "primary");
    row->addWidget(cancel, 1);
    row->addWidget(accept, 1);
    layout->addWidget(previewBar);
    row = new QHBoxLayout;
    tools = make("traceToolsMenu", " Outils ▾", "settings", "action");
    route = make("traceRoute", " Routage ▾", "route", "action");
    analysis =
        make("traceAnalysis", "Analyse", "", "action", "Altitude, pente, vitesse et répartition des voies");
    row->addWidget(tools, 1);
    row->addWidget(analysis, 1);
    row->addWidget(route, 1);
    layout->addLayout(row);

    connect(close, &QPushButton::clicked, this, [this] { open(false); });
    connect(undo, &QPushButton::clicked, w.back, &QPushButton::click);
    connect(redo, &QPushButton::clicked, w.forward, &QPushButton::click);
    connect(tabs, &QTabBar::currentChanged, this, [this] {
        if (tabs->currentIndex() == Sections && sectionIndex() >= 0)
            planMode(sections[sectionIndex()].mode);
        sync();
    });
    connect(list->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &idx) {
                if (idx.isValid())
                    changeRow(idx.row(), true);
            });
    connect(list, &QListView::doubleClicked, this, [this] { focus->click(); });
    connect(list, &QListView::customContextMenuRequested, this, [this](QPoint pos) {
        auto index = list->indexAt(pos);
        if (!index.isValid())
            return;
        bool inRange =
            tabs->currentIndex() == Points && anchor >= 0 && list->selectionModel()->isSelected(index);
        if (!inRange)
            list->setCurrentIndex(index);
        showMenu(list->viewport()->mapToGlobal(pos), inRange ? index.row() : -1);
    });
    model->reorder = [this](int from, int dest) {
        changeRow(from, false);
        step(dest - from);
    };
    connect(anchorMode, &QPushButton::clicked, this, [this] {
        if (anchorsOnly() && !anchors.empty()) {
            auto it = std::min_element(anchors.begin(), anchors.end(), [this](int a, int b) {
                return std::abs(a - point) < std::abs(b - point);
            });
            point = *it;
        }
        sync();
    });
    connect(up, &QPushButton::clicked, this, [this] { step(-1); });
    connect(down, &QPushButton::clicked, this, [this] { step(1); });
    connect(remove, &QPushButton::clicked, this, &TracePanel::deleteSelected);
    connect(context, &QPushButton::clicked, this,
            [this] { showMenu(context->mapToGlobal(QPoint{0, context->height()})); });
    auto *del = new QShortcut(QKeySequence::Delete, list);
    del->setContext(Qt::WidgetShortcut);
    del->setObjectName("listDeleteKey");
    connect(del, &QShortcut::activated, remove, &QPushButton::click);
    connect(focus, &QPushButton::clicked, this, [this] {
        if (!trip)
            return;
        if (tabs->currentIndex() == Sections) {
            auto s = sections[sectionIndex()];
            w.map->highlightHistory(Portion{double(s.first), double(s.last), {}}, true);
            w.map->highlightHistory({});
        } else if (tabs->currentIndex() == Parts)
            w.map->focusVertex(point, true);
        else if (tabs->currentIndex() == Marks) {
            if (mark < int(trip->marks.size()))
                w.map->locate(trip->marks[mark].point, 16);
        } else
            w.map->locate(trip->points[point].geo, 17);
    });
    connect(first, &QPushButton::clicked, this, [this] {
        if (!trip || tabs->currentIndex() == Parts)
            begin(Draw);
        else if (tabs->currentIndex() == Sections) {
            auto s = sections[sectionIndex()];
            routeSection(s.first, s.last, profile->currentData().toString(), false);
        } else if (tabs->currentIndex() == Marks)
            begin(NewMark);
        else
            begin(Before);
    });
    connect(second, &QPushButton::clicked, this, [this] {
        if (tabs->currentIndex() == Parts) {
            perform(TraceCommand(TraceCommand::Join, point), true);
        } else if (tabs->currentIndex() == Sections) {
            auto s = sections[sectionIndex()];
            exportRange(s.first, s.last);
        } else if (tabs->currentIndex() == Marks)
            editMark(mark);
        else
            begin(After);
    });
    connect(third, &QPushButton::clicked, this, [this] {
        if (tabs->currentIndex() == Parts)
            perform(TraceCommand(TraceCommand::ReversePart, point));
        else if (tabs->currentIndex() == Sections) {
            auto s = sections[sectionIndex()];
            optimize(s.first, s.last);
        } else
            begin(tabs->currentIndex() == Marks ? MoveMark : Move);
    });
    connect(analysis, &QPushButton::clicked, this, &TracePanel::analyzeTrack);
    connect(tools, &QPushButton::clicked, this, &TracePanel::actionMenu);
    connect(route, &QPushButton::clicked, this, [this] {
        auto *menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        routingMenu(menu, point);
        menu->popup(route->mapToGlobal(QPoint{0, route->height()}));
    });
    connect(accept, &QPushButton::clicked, this, &TracePanel::confirmAction);
    connect(cancel, &QPushButton::clicked, this, [this] { escape(); });
    connect(w.map, &MapWidget::rectangleSelected, this, [this](Bounds area, SelectionOp op) {
        if (!w.result || w.live || w.working || w.selection)
            return;
        if (!active())
            open(true);
        if (active() && trip && mode == Select)
            combineRanges(pointsInBox(*trip, area), op);
    });
    connect(w.chart, &Chart::rangeCombined, this, [this](int a, int b, SelectionOp op) {
        if ((active() || unifiedPointer()) && trip && mode == Select)
            combineRanges({{std::min(a, b), std::max(a, b)}}, op);
    });
    connect(w.map, &MapWidget::vertexSelected, this, &TracePanel::directClick);
    connect(w.map, &MapWidget::vertexMoved, this, &TracePanel::drag);
    connect(w.map, &MapWidget::traceMenu, this, &TracePanel::contextMenu);
    connect(w.chart, &Chart::pointMenu, this, [this](int index, QPoint position) {
        if (!w.result || w.live || w.working || w.selection || pendingEdit())
            return;
        auto *menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menuForPoint(menu, index);
        menu->popup(position);
    });
    connect(w.chart, &Chart::profileChanged, list->viewport(), qOverload<>(&QWidget::update));
    connect(profile, &QComboBox::currentIndexChanged, this, [this] {
        if (active()) {
            w.updateTrailPanel();
            if (w.map->traceStyle().mode == TraceColor::Access)
                w.colorTrace();
            redraw();
        }
    });
    desk = new EditDesk(*this, w, parent);
    setupPointer();
    connect(w.chart, &Chart::profileChanged, this, [this] {
        if (desktop && trip == w.result)
            desk->refresh();
    });
}

int TracePanel::partIndex() const {
    if (parts.empty())
        return -1;
    auto it =
        std::lower_bound(parts.begin(), parts.end(), point, [](TracePart p, int i) { return p.last < i; });
    return std::min(int(it - parts.begin()), int(parts.size()) - 1);
}
int TracePanel::sectionIndex() const {
    if (sections.empty())
        return -1;
    auto it = std::upper_bound(sections.begin(), sections.end(), point,
                               [](int i, const TraceSection &s) { return i < s.first; });
    return std::max(0, int(it - sections.begin()) - 1);
}
bool TracePanel::anchorsOnly() const {
    return tabs->currentIndex() == Points && anchorMode->isChecked() && !anchors.empty();
}
int TracePanel::row() const {
    if (anchorsOnly())
        return int(std::lower_bound(anchors.begin(), anchors.end(), point) - anchors.begin());
    return tabs->currentIndex() == Marks      ? mark
           : tabs->currentIndex() == Parts    ? partIndex()
           : tabs->currentIndex() == Sections ? sectionIndex()
                                              : point;
}
bool TracePanel::active() const {
    return w.traceButton->isChecked();
}

void TracePanel::remember() {
    if (trip != w.changes.current().state.track)
        return;
    // Garder les clics d'un dessin inachevé avec le bon état du GPX.
    // Un aperçu de routage devra être recalculé avec les réglages courants.
    int tool = mode == Preview ? previousMode : mode;
    w.changes.current().cursor = std::make_shared<const TraceCursor>(
        TraceCursor{tabs->currentIndex(), point, anchor, mark, tool, profile->currentIndex(),
                    anchorMode->isChecked(), pending, undone, names, ranges, vacant});
}
bool TracePanel::resume() {
    const auto &state = w.changes.current().cursor;
    if (!state || trip != w.changes.current().state.track)
        return false;
    QSignalBlocker tabsBlocked(tabs), profileBlocked(profile);
    tabs->setCurrentIndex(state->tab);
    profile->setCurrentIndex(state->profile);
    anchorMode->setChecked(state->anchors);
    point = trip ? std::clamp(state->point, 0, int(trip->points.size()) - 1) : 0;
    mark = trip ? std::clamp(state->mark, 0, std::max(0, int(trip->marks.size()) - 1)) : 0;
    anchor = trip && state->anchor < int(trip->points.size()) ? state->anchor : -1;
    ranges = trip ? state->ranges : Ranges{};
    vacant = state->vacant;
    picked = !vacant && state->tab == Points && (anchor >= 0 || !ranges.empty() || picked);
    pending = state->pending;
    undone = state->undone;
    names = state->names;
    mode = Mode(state->mode);
    if (w.map->traceStyle().mode == TraceColor::Access)
        w.colorTrace();
    w.updateButtons();
    return true;
}

void TracePanel::setDesktop(bool enabled) {
    if (!desk)
        return;
    if (enabled != desktop) {
        if (!enabled)
            desk->stopRectangle();
        desktop = enabled;
        // Pendant l'adaptation le curseur remplace les contrôles de sélection.
        // Il reste dans la colonne gauche en affichage compact.
        if (desktop)
            static_cast<QVBoxLayout *>(desk->inspector()->layout())->insertWidget(2, shapeControls);
        else
            static_cast<QVBoxLayout *>(layout())->insertWidget(layout()->indexOf(hint) + 1, shapeControls);
        shapeControls->setVisible(adaptation && proposal);
        w.chart->enableSelection(enabled || unifiedPointer());
        if (enabled && trip)
            planMode(w.plan.options.mode);
        if (enabled && w.historyPanel->isHidden()) {
            automaticHistory = true;
            w.historyButton->setChecked(true);
            w.historyPanel->show();
        } else if (!enabled && automaticHistory) {
            automaticHistory = false;
            w.historyButton->setChecked(false);
            w.historyPanel->hide();
        }
        findChild<QShortcut *>("listDeleteKey")->setEnabled(!enabled);
    }
    setFixedWidth(desktop ? std::clamp(w.width() / 6, 362, 496) : 358);
    desk->refresh();
}

void TracePanel::open(bool enabled) {
    if (w.working || w.live) {
        w.traceButton->setChecked(!isHidden());
        return;
    }
    if (enabled && w.detached) {
        w.traceButton->setChecked(false);
        w.map->flash("Étapes en attente · Ctrl+Z ou Recalculer les étapes avant l’édition");
        return;
    }
    auto prior = w.selection;
    if (enabled && w.selection) {
        w.updateDraft(true);
        w.finishEditing();
    }
    if (enabled && w.width() < 1260 && w.historyPanel->isVisible())
        w.openHistory();
    bool preserve = unifiedPointer() && mode == Select;
    if (!enabled && preserve && !isHidden() && !profile->currentData().toString().isEmpty())
        w.plan.options = routingOptions();
    if (enabled && preserve && hasGrip()) {
        QSignalBlocker guard(profile);
        planMode(w.plan.options.mode);
    }
    if (!enabled || (preserve && hasGrip()))
        remember();
    w.traceButton->setChecked(enabled);
    mode = Select;
    if (!preserve) {
        ranges.clear();
        vacant = false;
        anchor = -1;
        passage = -1;
        picked = false;
    }
    proposal.reset();
    pending.clear();
    undone.clear();
    w.map->inspect(Inspect::None);
    w.map->rectangleTool(false, SelectionOp::Replace);
    w.map->showPoint(-1);
    w.map->highlightHistory({});
    w.chart->highlight(-1);
    w.chart->range();
    w.edit = -1;
    w.suggestions->hide();
    w.layoutHistory();
    w.refresh();
    if (enabled) {
        if (prior && prior->complete()) {
            selectRange(qRound(prior->start), qRound(prior->finish), false);
            list->setFocus();
        } else if (resume()) {
            if (mode == Select)
                list->setFocus();
            else
                w.map->setFocus();
        } else if (w.result)
            list->setFocus();
        else if (w.plan.points.size() >= 2) {
            TraceCommand cmd(TraceCommand::NewPart);
            cmd.positions = w.plan.coordinates(true);
            perform(std::move(cmd), true);
        } else
            begin(Draw);
    } else
        w.map->setFocus();
}

void TracePanel::sync() {
    if (trip != w.result) {
        cancelRemoval();
        passage = -1;
        picked = false;
        trip = w.result;
        ranges.clear();
        vacant = false;
        anchor = -1;
        parts = trip ? traceParts(*trip) : std::vector<TracePart>{};
        sections = trip ? traceSections(*trip) : std::vector<TraceSection>{};
        anchors = trip ? traceControls(*trip) : std::vector<int>{};
        mode = Select;
        pending.clear();
        undone.clear();
        proposal.reset();
        if (trip) {
            if (unifiedPointer() && !active()) {
                QSignalBlocker guard(profile);
                planMode(w.plan.options.mode);
            }
            point = std::clamp(point, 0, int(trip->points.size()) - 1);
            mark = std::clamp(mark, 0, std::max(0, int(trip->marks.size()) - 1));
        }
    }
    if (!proposal)
        adaptation.reset();
    shapeControls->setVisible(adaptation && proposal);
    if (!active() || isHidden()) {
        w.map->inspect(Inspect::None);
        syncPointer();
        return;
    }
    int tab = tabs->currentIndex();
    {
        QSignalBlocker guard(list->selectionModel());
        if (tab != Points || anchorsOnly()) {
            ranges.clear();
            vacant = false;
            anchor = -1;
        }
        if (anchorsOnly() && !std::binary_search(anchors.begin(), anchors.end(), point))
            point = anchors[std::min(row(), int(anchors.size()) - 1)];
        if (model->track != trip || model->tab != tab || anchorsOnly() != !model->anchors.empty())
            model->reset(trip, tab, parts, anchorsOnly() ? anchors : std::vector<int>{}, sections);
        int index = row();
        if (list->currentIndex().row() != index && index >= 0 && index < model->rowCount()) {
            auto idx = model->index(index);
            list->setCurrentIndex(idx);
            list->scrollTo(idx);
        }
        if (tab == Points && !anchorsOnly() && model->rowCount() > 0) {
            QItemSelection selection;
            for (auto r : selectedRanges())
                selection.select(model->index(r.first), model->index(r.last));
            list->selectionModel()->select(selection,
                                           QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        }
    }
    undo->setEnabled(w.back->isEnabled());
    redo->setEnabled(w.forward->isEnabled());
    redraw();
}
void TracePanel::redraw() {
    if (!active() || isHidden())
        return;
    int tab = tabs->currentIndex();
    bool normal = mode == Select;
    bool has = model->rowCount() > 0;
    bool drawing = mode == Draw;
    int k = partIndex();
    bool placing = mode == Before || mode == After;
    summary->setText(trip ? QString("%1   ·   %2 points   ·   %3 tronçon%4")
                                .arg(km(trip->length()))
                                .arg(trip->points.size())
                                .arg(parts.size())
                                .arg(parts.size() == 1 ? "" : "s")
                          : "Nouveau parcours");
    empty->setVisible(!has);
    empty->setText(!trip ? "Dessinez un parcours sur la carte ou ouvrez un fichier GPX."
                         : "Ajoutez un repère sur la carte. Il restera indépendant de la ligne du parcours.");
    list->setVisible(has);
    list->setEnabled(normal);
    tabs->setEnabled(normal && bool(trip));
    controls->setVisible(normal && has);
    compare->setVisible(mode == Preview && bool(trip));
    variant->setVisible(mode == Preview && bool(trip) && desktop);
    anchorMode->setVisible(tab == Points && has && anchors.size() < trip->points.size());
    buttons->setVisible(normal);
    previewBar->setVisible(!normal);
    profile->setVisible((normal && tab != Marks) || placing || drawing);
    route->setVisible(normal && trip && tab != Marks);
    tools->setVisible(normal);
    analysis->setVisible((normal && bool(trip)) || mode == Preview);
    info->hide();
    up->setVisible(tab == Points || tab == Parts);
    down->setVisible(tab == Points || tab == Parts);
    up->setEnabled(has && (tab == Parts ? k > 0 : tab == Points && point > parts[k].first));
    down->setEnabled(has &&
                     (tab == Parts ? k + 1 < int(parts.size()) : tab == Points && point < parts[k].last));
    remove->setEnabled(has && (tab == Marks || (tab == Parts ? parts.size() > 1 : parts[k].count() > 1)));
    if (tab == Sections)
        remove->setEnabled(sections.size() > 1);
    if (multiple() || vacant) {
        remove->setEnabled(!vacant);
        up->setEnabled(false);
        down->setEnabled(false);
    }
    first->setText(!trip             ? " Dessiner"
                   : tab == Marks    ? " Ajouter"
                   : tab == Parts    ? " Nouveau"
                   : tab == Sections ? " Changer"
                                     : " Avant");
    first->setIcon(icon(tab == Sections ? "route" : "plus"));
    second->setText(tab == Marks      ? " Modifier"
                    : tab == Parts    ? " Joindre"
                    : tab == Sections ? " Exporter"
                                      : " Après");
    second->setIcon(icon(tab == Marks      ? "pencil"
                         : tab == Parts    ? "route"
                         : tab == Sections ? "export"
                                           : "plus"));
    second->setVisible(has);
    second->setEnabled(tab != Parts || k + 1 < int(parts.size()));
    third->setVisible(has);
    third->setText(tab == Parts ? " Inverser" : tab == Sections ? " Trier" : " Déplacer");
    third->setIcon(icon(tab == Parts || tab == Sections ? "swap" : "pencil"));
    accept->setVisible(drawing || placing || mode == Preview);
    accept->setEnabled(mode == Preview ||
                       pending.size() >= (drawing && !profile->currentData().toString().isEmpty() ? 2u : 1u));
    QString text;
    Inspect inspect = Inspect::Place;
    if (!normal || tab != Points)
        w.map->highlightHistory({});
    auto line = pending;
    bool fixedEnd = false;
    int from = point, last = -1;
    if (normal) {
        inspect = tab == Marks                        ? Inspect::Marks
                  : (tab == Parts || tab == Sections) ? Inspect::Parts
                                                      : Inspect::Points;
        text =
            tab == Marks   ? "Glissez une étoile pour déplacer le repère."
            : tab == Parts ? "Sélectionnez un tronçon. Les flèches changent l’ordre des tronçons."
            : tab == Sections
                ? (desktop ? "Choisissez une liaison puis cliquez sur Recalculer."
                           : "Pour modifier cette section, choisissez une liaison puis cliquez sur Changer.")
            : anchorsOnly()    ? "Déplacez ou réordonnez les étapes de cette section."
            : unifiedPointer() ? "Tirez la ligne pour la recalculer. Clic puis Maj+clic fixe A et B."
                               : "Glissez un point pour le déplacer. Ctrl + glisser recalcule la trace.";
        if (has && tab != Marks) {
            auto part = parts[k];
            info->setText(tab == Parts
                              ? QString("Du point %1 au point %2").arg(part.first + 1).arg(part.last + 1)
                              : QString("Nº %1   ·   %2   ·   reste %3")
                                    .arg(point + 1)
                                    .arg(km(trip->points[point].metres),
                                         km(trip->length() - trip->points[point].metres)));
            if (tab == Sections) {
                auto s = sections[sectionIndex()];
                from = s.first;
                last = s.last;
                info->setText(QString("Section %1 · %2 à %3")
                                  .arg(sectionIndex() + 1)
                                  .arg(km(trip->points[from].metres), km(trip->points[last].metres)));
            }
            info->show();
        }
    } else if (mode == Preview && proposal) {
        inspect = Inspect::Preview;
        info->setText(proposal->title);
        info->show();
        text = proposal->detail + "\n" + (trip ? km(trip->length()) + " → " : "") +
               km(proposal->track->length()) + "   ·   " + QString::number(proposal->track->points.size()) +
               " points";
    } else if (drawing || placing) {
        if (placing && trip && !multiple()) {
            int a = point - (mode == Before);
            if (a >= parts[k].first)
                line.insert(line.begin(), trip->points[a].geo);
            if (a + 1 <= parts[k].last) {
                line.push_back(trip->points[a + 1].geo);
                fixedEnd = true;
            }
        }
        double length = 0;
        for (size_t i = 1; i < line.size(); ++i)
            length += distance(line[i - 1], line[i]);
        info->setText(QString("%1 point%2   ·   %3 en ligne droite")
                          .arg(pending.size())
                          .arg(pending.size() == 1 ? "" : "s")
                          .arg(km(length)));
        info->show();
        text = drawing ? "Cliquez sur la carte pour dessiner un nouveau tronçon indépendant."
                       : QString("Cliquez dans l’ordre du trajet pour insérer des points %1 le nº %2.")
                             .arg(mode == Before ? "avant" : "après")
                             .arg(point + 1);
    } else
        text = mode == NewMark ? "Cliquez à l’emplacement du nouveau repère."
                               : "Cliquez sur la nouvelle position. Échap pour annuler.";
    if (placing && multiple())
        text = QString("Les points seront ajoutés à chacune des %1 plages. Vérifiez l’aperçu.")
                   .arg(ranges.size());
    if (normal && multiple())
        text = "Ctrl+Maj pour ajouter · Ctrl+Alt pour soustraire. Les plages sont traitées séparément.";
    else if (normal && vacant)
        text = "Aucun point sélectionné. Tracez un rectangle ou cliquez sur un point.";
    hint->setText(text);
    const auto kept = keptAfterTrim();
    TraceOverlay overlay;
    if (proposal) {
        if (proposal->patch)
            overlay = {proposal->patch->detour, proposal->patch->part};
        else {
            overlay.track = proposal->track;
            overlay.wholePreview = bool(adaptation);
            if (kept) {
                overlay.keptAfterTrim = kept;
                // Inclure le bord de coupe pour le dernier trait supprimé.
                // Ne jamais relier deux tronçons GPX de l’original.
                for (auto part : parts) {
                    if (kept->first > 0 && part.first < kept->first)
                        overlay.removed.push_back({part.first, std::min(part.last, kept->first)});
                    if (kept->last + 1 < int(trip->points.size()) && part.last > kept->last)
                        overlay.removed.push_back({std::max(part.first, kept->last), part.last});
                }
            } else if (trip && !adaptation &&
                       (multiple() ||
                        (proposal->command && (proposal->command->type == TraceCommand::CollapseDetour ||
                                               proposal->command->type == TraceCommand::PasteParts ||
                                               proposal->command->type == TraceCommand::LeaveGaps ||
                                               proposal->command->type == TraceCommand::ReplaceRanges))))
                overlay.difference(*trip, proposal->mapping);
        }
    }
    w.map->inspect(inspect,
                   tab == Marks ? mark
                   : vacant     ? -1
                                : from,
                   std::move(line), std::move(overlay), anchorsOnly() ? anchors : std::vector<int>{}, last,
                   fixedEnd);
    syncPointer();
    if (w.live) {
        if (desk)
            desk->refresh();
        return;
    }
    if (adaptation && proposal) {
        w.chart->range();
        w.chart->highlight(-1);
    } else if (kept) {
        const bool start = kept->first > 0;
        const int boundary = start ? kept->first : kept->last;
        double at = trip->points[boundary].metres;
        w.chart->range(start ? 0. : at, start ? at : trip->length());
        w.chart->highlight(boundary);
    } else if (trip && proposal && multiple()) {
        w.chart->ranges(ranges);
        w.chart->highlight(-1);
    } else if (trip && proposal && proposal->patch) {
        const auto &s = proposal->patch->part;
        w.chart->range(tracePoint(*trip, s.start).metres, tracePoint(*trip, s.finish).metres);
        w.chart->highlight(-1);
    } else if (!normal || !trip || tab == Marks) {
        w.chart->range();
        w.chart->highlight(-1);
    } else if (multiple() || vacant) {
        w.chart->ranges(ranges);
        w.chart->highlight(vacant ? -1 : point);
        w.map->highlightRanges(ranges);
    } else if (tab == Sections) {
        w.chart->range(trip->points[from].metres, trip->points[last].metres);
        w.chart->highlight(-1);
    } else if (tab == Parts) {
        w.chart->range(trip->points[parts[k].first].metres, trip->points[parts[k].last].metres);
        w.chart->highlight(-1);
    } else {
        if (anchor >= 0 && anchor != point) {
            auto interval = selectedRange();
            w.chart->range(trip->points[interval.first].metres, trip->points[interval.last].metres);
            w.map->highlightHistory(Portion{double(interval.first), double(interval.last), {}});
        } else {
            w.chart->range();
            w.map->highlightHistory({});
        }
        w.chart->highlight(point);
    }
    if (desk)
        desk->refresh();
}
void TracePanel::select(int tab, int index, bool follow) {
    if (!active())
        open(true);
    if (!active() || !trip || mode != Select)
        return;
    ranges.clear();
    vacant = false;
    anchor = -1;
    picked = tab == Points;
    passage = -1;
    cancelRemoval();
    if (tab == Marks)
        mark = std::clamp(index, 0, std::max(0, int(trip->marks.size()) - 1));
    else
        point = std::clamp(index, 0, int(trip->points.size()) - 1);
    QSignalBlocker guard(tabs);
    tabs->setCurrentIndex(tab);
    sync();
    if (follow) {
        if (tab == Marks && mark < int(trip->marks.size()))
            w.map->locate(trip->marks[mark].point, w.map->view().zoom);
        else if (tab != Marks)
            w.map->focusVertex(point, tab == Parts);
    }
}
void TracePanel::changeRow(int n, bool follow) {
    if (n < 0 || n >= model->rowCount())
        return;
    int tab = tabs->currentIndex();
    select(tab,
           tab == Parts      ? parts[n].first
           : tab == Sections ? sections[n].first
           : anchorsOnly()   ? anchors[n]
                             : n,
           follow);
    if (tab == Sections)
        planMode(sections[n].mode);
}
void TracePanel::step(int direction) {
    if (!trip)
        return;
    bool whole = tabs->currentIndex() == Parts;
    int target = row() + direction;
    if (anchorsOnly()) {
        reorderAnchors(row(), target);
        return;
    }
    if (target >= 0 && target < model->rowCount())
        perform(TraceCommand(whole ? TraceCommand::ReorderPart : TraceCommand::Reorder, point, target));
}
int TracePanel::pointAtRow(int index) const {
    return anchorsOnly() ? anchors.at(index) : index;
}
std::optional<TracePart> TracePanel::keptAfterTrim() const {
    if (!trip || !proposal || !proposal->command)
        return {};
    const auto &cmd = *proposal->command;
    const int last = int(trip->points.size()) - 1;
    if (cmd.type == TraceCommand::TrimBefore && cmd.point > 0 && cmd.point <= last)
        return TracePart{cmd.point, last};
    if (cmd.type == TraceCommand::TrimAfter && cmd.point >= 0 && cmd.point < last)
        return TracePart{0, cmd.point};
    return {};
}

TracePart TracePanel::selectedRange() const {
    if (!trip)
        return {-1, -1};
    if (tabs->currentIndex() == Parts)
        return parts.at(partIndex());
    if (tabs->currentIndex() == Sections) {
        auto &s = sections.at(sectionIndex());
        return {s.first, s.last};
    }
    return anchor < 0 ? TracePart{point, point} : TracePart{std::min(anchor, point), std::max(anchor, point)};
}
void TracePanel::selectRange(int left, int right, bool follow) {
    if (!trip || mode != Select || left < 0 || right < 0 || left >= int(trip->points.size()) ||
        right >= int(trip->points.size()))
        return;
    if (right < partAt(*trip, left).first || right > partAt(*trip, left).last) {
        message("La sélection doit rester sur un même tronçon.");
        return;
    }
    QSignalBlocker guard(tabs);
    tabs->setCurrentIndex(Points);
    anchorMode->setChecked(false);
    ranges.clear();
    vacant = false;
    picked = true;
    passage = -1;
    cancelRemoval();
    anchor = left == right ? -1 : left;
    point = right;
    sync();
    if (follow)
        w.map->focusVertex(point);
}

void TracePanel::directClick(int index, Geo at, Qt::KeyboardModifiers modifiers) {
    if (mode == Select && unifiedPointer()) {
        if (index < 0 && !modifiers.testFlag(Qt::ControlModifier)) {
            resetGrips();
            return;
        }
        QSignalBlocker guard(tabs);
        tabs->setCurrentIndex(Points);
        anchorMode->setChecked(false);
        if (index >= 0 &&
            (!modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::ShiftModifier))) {
            int from =
                modifiers.testFlag(Qt::ShiftModifier) && hasGrip() ? (anchor < 0 ? point : anchor) : index;
            selectRange(from, index, false);
            w.map->setFocus();
            return;
        }
    }
    if (mode == Select && trip && tabs->currentIndex() == Points) {
        if (modifiers.testFlag(Qt::ShiftModifier) && index >= 0) {
            selectRange(anchor < 0 ? point : anchor, index, false);
            return;
        }
        if (modifiers.testFlag(Qt::ControlModifier)) {
            int after = point;
            if (auto picked = w.map->pick(at)) {
                auto p = partAt(*trip, int(*picked));
                after = std::max(p.first, std::min(int(*picked), p.last - 1));
                if (distance(trip->points[after].geo, at) < .2 ||
                    (after < p.last && distance(trip->points[after + 1].geo, at) < .2)) {
                    message("Un point existe déjà ici.");
                    return;
                }
            }
            anchorMode->setChecked(false);
            TraceCommand cmd(TraceCommand::InsertAfter, after);
            cmd.positions = {at};
            perform(std::move(cmd));
            return;
        }
    }
    mapPosition(index, at);
}

bool TracePanel::eventFilter(QObject *watched, QEvent *event) {
    if (watched == w.map) {
        if (event->type() == QEvent::Resize)
            positionPointerBar();
        return false;
    }
    if (watched == removePassage) {
        if (event->type() == QEvent::Enter)
            previewRemoval();
        if (event->type() == QEvent::Leave) {
            w.map->showRemoval({});
            if (passage >= 0 && mode == Select)
                syncPointer();
        }
        return false;
    }
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::MouseButtonPress)
        return QFrame::eventFilter(watched, event);
    if (active() && mode == Select && trip && tabs->currentIndex() == Points) {
        if (watched == list->viewport() && event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            auto i = list->indexAt(mouse->position().toPoint());
            if (i.isValid() && mouse->button() == Qt::LeftButton) {
                if (mouse->modifiers().testFlag(Qt::ShiftModifier)) {
                    selectRange(anchor < 0 ? point : anchor, pointAtRow(i.row()));
                    return true;
                }
                // Qt ne signale pas currentChanged quand on reclique sur
                // la borne active. La sélection métier doit aussi se réduire.
                if ((anchor >= 0 || !ranges.empty() || vacant) && i == list->currentIndex())
                    select(Points, point);
            }
            if (i.isValid() && mouse->button() == Qt::RightButton && anchor >= 0 &&
                list->selectionModel()->isSelected(i))
                return true;
        }
        if (watched == list && event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->modifiers() == Qt::ShiftModifier &&
                (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)) {
                int next = row() + (key->key() == Qt::Key_Up ? -1 : 1);
                if (next >= 0 && next < model->rowCount())
                    selectRange(anchor < 0 ? point : anchor, pointAtRow(next));
                return true;
            }
            if (key->matches(QKeySequence::SelectAll)) {
                auto part = parts[partIndex()];
                selectRange(part.first, part.last, false);
                return true;
            }
        }
    }
    return QFrame::eventFilter(watched, event);
}
void TracePanel::resizeEvent(QResizeEvent *event) {
    QFrame::resizeEvent(event);
    QTimer::singleShot(0, this, [this] {
        if (isVisible() && list->currentIndex().isValid())
            list->scrollTo(list->currentIndex());
    });
}
void TracePanel::selectOnChart(int index, bool extend) {
    if (mode != Select)
        return;
    if (unifiedPointer() && (!active() || extend)) {
        selectRange(extend && hasGrip() ? (anchor < 0 ? point : anchor) : index, index);
        return;
    }
    if (extend) {
        selectRange(anchor < 0 ? point : anchor, index);
        return;
    }
    anchorMode->setChecked(false);
    select(Points, index, true);
}
void TracePanel::begin(Mode tool) {
    if (!active() || mode == Preview)
        return;
    if ((tool == Before || tool == After) && trip && !multiple()) {
        auto range = selectedRange();
        select(Points, tool == Before ? range.first : range.last);
    }
    mode = tool;
    pending.clear();
    names.clear();
    undone.clear();
    if (mode == Draw && !trip && w.plan.points.size() == 1) {
        pending.push_back(w.plan.points.front().point);
        names << w.plan.points.front().name;
    }
    w.updateButtons();
    w.map->setFocus();
}
bool TracePanel::escape() {
    if (w.map->cancelPointDrag())
        return true;
    if (mode == Select && desk && desk->stopRectangle())
        return true;
    if (mode == Select && unifiedPointer() && (hasGrip() || vacant)) {
        resetGrips();
        return true;
    }
    if (!active())
        return false;
    if (mode != Select) {
        if (w.useProject)
            w.changes.markChanged();
        if (mode == Preview && previousMode != Select) {
            mode = previousMode;
            proposal.reset();
        } else {
            proposal.reset();
            mode = Select;
            pending.clear();
            undone.clear();
        }
        w.map->flash({});
        w.updateButtons();
    } else if (anchor >= 0 || vacant || !ranges.empty()) {
        ranges.clear();
        vacant = false;
        anchor = -1;
        sync();
    } else
        open(false);
    return true;
}
bool TracePanel::canStep(bool back) const {
    return back ? pendingEdit() : !undone.empty();
}
bool TracePanel::history(bool back) {
    if (mode == Select)
        return false;
    if (mode == Preview) {
        if (back)
            escape();
        return true;
    }
    auto &source = back ? pending : undone;
    auto &dest = back ? undone : pending;
    if (!source.empty()) {
        if (w.useProject)
            w.changes.markChanged();
        dest.push_back(source.back());
        source.pop_back();
        w.updateButtons();
    } else if (back)
        escape();
    return true;
}
bool TracePanel::place(Geo at, const QString &name) {
    if (!active() || mode == Select || mode == Preview)
        return false;
    mapPosition(-1, at, name);
    return true;
}
void TracePanel::mapPosition(int index, Geo at, QString name) {
    if (mode == Select) {
        if (index >= 0)
            select(tabs->currentIndex(), index);
        else if (anchor >= 0 || vacant || !ranges.empty()) {
            ranges.clear();
            vacant = false;
            anchor = -1;
            sync();
        } else if (tabs->currentIndex() == Marks)
            editMark(-1, at);
    } else if (mode == Move || mode == MoveMark)
        drag(mode == Move ? point : mark, at);
    else if (mode == NewMark)
        editMark(-1, at, name);
    else if (mode != Preview) {
        names.resize(pending.size());
        names << std::move(name);
        pending.push_back(at);
        if (w.useProject)
            w.changes.markChanged();
        undone.clear();
        w.updateButtons();
    }
}
void TracePanel::drag(int index, Geo at) {
    if (!trip || index < 0)
        return;
    if (unifiedPointer() && mode == Select) {
        QSignalBlocker guard(tabs);
        tabs->setCurrentIndex(Points);
        anchorMode->setChecked(false);
        TraceCommand cmd(TraceCommand::Move, index);
        cmd.positions = {at};
        perform(std::move(cmd));
        return;
    }
    if (anchorsOnly()) {
        point = index;
        int i = row();
        if (i > 0 && i + 1 < int(anchors.size()) && anchors[i - 1] >= parts[partIndex()].first &&
            anchors[i + 1] <= parts[partIndex()].last) {
            routeSection(anchors[i - 1], anchors[i + 1], sections[sectionIndex()].mode, false, 30., false,
                         std::vector<Geo>{at});
            return;
        }
    }
    bool tag = tabs->currentIndex() == Marks;
    TraceCommand cmd(tag ? TraceCommand::MoveMark : TraceCommand::Move, index);
    if (tag) {
        if (index >= int(trip->marks.size()))
            return;
        cmd.mark = trip->marks[index];
        cmd.mark.point = at;
        mark = index;
    } else
        cmd.positions = {at};
    perform(std::move(cmd));
}
void TracePanel::planMode(const QString &name) {
    int index = profile->findData(name);
    if (index >= 0)
        profile->setCurrentIndex(index);
}
void TracePanel::confirmAction() {
    if (mode == Preview)
        apply();
    else if ((mode == Before || mode == After || mode == Draw) && accept->isEnabled())
        drawPoints();
    else if (mode == Select && trip)
        routeOptions(point, false);
}
} // namespace offroad
