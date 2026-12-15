// SPDX-License-Identifier: GPL-3.0-or-later
#include "editdesk.h"
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include "trackrouting.h"
#include <QComboBox>
#include <QLabel>
#include <QListView>
#include <QSignalBlocker>
#include <QTabBar>
#include <QtConcurrentRun>

namespace offroad {
namespace {
using C = TraceCommand;
RouteChange withoutPassage(Maps maps, const Journey &source, TracePart r, Options o, const Stop &stop) {
    SectionOptions config;
    config.profile = std::move(o);
    config.keepStops = false;
    // Un retour au même carrefour ne justifie pas une autre boucle
    // artificielle en passant par le milieu du détour supprimé.
    if (distance(source->points[r.first].geo, source->points[r.last].geo) < 1)
        return routeRanges(maps, *source, {r}, config, true, stop);
    auto next = routeBetween(maps, *source, r.first, r.last, config, stop);
    if (!next.detour || next.detour->hasPrivateAccess())
        throw Error("Aucun raccord autorisé entre les deux limites. Passage conservé.");
    return next;
}
} // namespace

bool TracePanel::unifiedPointer() const {
    return w.width() >= 1500 && w.height() >= 980 && trip && trip == w.result && !trip->airLine &&
           !w.selection && !w.detached && w.edit < 0;
}
bool TracePanel::hasGrip() const {
    return picked || passage >= 0 || anchor >= 0 || !ranges.empty();
}
Ranges TracePanel::pinned() const {
    if (!trip || vacant || tabs->currentIndex() != Points || anchorsOnly())
        return {};
    if (!ranges.empty())
        return ranges;
    if (anchor < 0 || anchor == point)
        return {};
    return {selectedRange()};
}
std::optional<TracePart> TracePanel::boundsFor(int i) const {
    for (auto r : pinned())
        if (r.first < r.last && i >= r.first && i <= r.last)
            return r;
    return {};
}
void TracePanel::restoreRanges(const Ranges &prior, const std::function<int(int)> &mapped, int reference) {
    if (!trip || prior.empty())
        return;
    Ranges kept;
    for (auto r : prior) {
        auto a = mapped(r.first), b = mapped(r.last);
        if (a < 0 || b < a || b >= int(trip->points.size()) || partAt(*trip, a).last < b)
            continue;
        if (!kept.empty() && a <= kept.back().last)
            return;
        kept.push_back({a, b});
    }
    if (!kept.empty())
        setRanges(std::move(kept), mapped(reference));
}

void TracePanel::setupPointer() {
    pointerBar = new QFrame(w.map);
    pointerBar->setObjectName("pointerBar");
    pointerBar->setStyleSheet(
        QString("QFrame#pointerBar{background:%1;border:1px solid %2;border-radius:12px;}")
            .arg(theme().bg, theme().edge));
    auto *box = new QHBoxLayout(pointerBar);
    box->setContentsMargins(12, 6, 6, 6);
    box->setSpacing(6);
    pointerInfo = label({}, 13, true);
    pointerInfo->setObjectName("pointerInfo");
    pointerInfo->setMinimumWidth(166);
    box->addWidget(pointerInfo);
    auto add = [&](QString id, QString title, QString help, auto action, QString style = "outline") {
        auto *b = button(title, {}, style, help);
        b->setObjectName(id);
        b->setFixedHeight(34);
        b->setFont(typeface(13, QFont::DemiBold));
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, action);
        box->addWidget(b);
        return b;
    };
    rerouteSelection =
        add("pointerRoute", "Recalculer", "Recalculer entre A et B en gardant les passages · R", [this] {
            if (!active())
                open(true);
            if (active())
                desk->recalculate(false);
        });
    shortenSelection = add(
        "pointerShorten", "Raccourcir", "Chercher plus court entre A et B · S",
        [this] {
            if (!active())
                open(true);
            if (active())
                shorten();
        },
        "primary");
    fixPoint = add("pointerFix", "Imposer ce passage", "Changer la contrainte sans modifier la géométrie",
                   [this] { releasePoint(passage >= 0 ? passage : point, passage < 0); });
    removePassage = add(
        "pointerRemove", "Retirer le passage", "Survoler pour comparer la liaison sans ce passage · Suppr",
        [this] { removeSelectedPassage(); }, "primary");
    pointActions = add("pointerActions", "Actions ▾", "Toutes les actions de la sélection", [this] {
        if (!active())
            open(true);
        if (active())
            showMenu(pointActions->mapToGlobal(QPoint(0, 0)));
    });
    clearBounds = add(
        "pointerClear", "", "Effacer la sélection · Échap",
        [this] {
            resetGrips();
            w.map->setFocus();
        },
        "tool");
    clearBounds->setIcon(icon("close"));
    clearBounds->setFixedWidth(34);
    pointerBar->hide();
    removePassage->installEventFilter(this);
    w.map->installEventFilter(this);
    connect(w.map, &MapWidget::lockChanged, this, [this](bool locked) {
        w.directDrag = !locked;
        w.updateButtons();
        w.map->flash(locked ? "Glissements verrouillés · sélection toujours disponible"
                            : "Glissements réactivés · Maj pour déplacer la carte");
    });
    connect(w.map, &MapWidget::boundsChanged, this, [this](int a, int b) {
        if (!unifiedPointer() || mode != Select)
            return;
        if (multiple()) {
            auto next = ranges;
            auto at = std::find_if(next.begin(), next.end(),
                                   [&](TracePart r) { return r.first <= point && point <= r.last; });
            if (at == next.end())
                return;
            *at = {a, b};
            setRanges(std::move(next), a);
        } else
            selectRange(a, b, false);
        w.map->setFocus();
    });
    connect(w.map, &MapWidget::passageSelected, this, &TracePanel::selectPassage);
    connect(w.map, &MapWidget::markSelected, this, [this](int id) {
        if (!trip || id < 0 || id >= int(trip->marks.size()))
            return;
        if (!active())
            open(true);
        if (!active())
            return;
        select(Marks, id);
        editMark(id);
    });
    connect(w.map, &MapWidget::markMoved, this, [this](int id, Geo target) {
        if (!trip || id < 0 || id >= int(trip->marks.size()))
            return;
        C cmd(C::MoveMark, id);
        cmd.mark = trip->marks[id];
        cmd.mark.point = target;
        mark = id;
        perform(std::move(cmd));
    });
}
void TracePanel::positionPointerBar() {
    if (!pointerBar || pointerBar->isHidden())
        return;
    pointerBar->adjustSize();
    int y = w.map->height() - pointerBar->height() - 39;
    // Garder les deux poignées visibles près du bas de la carte.
    for (bool a : {true, false}) {
        auto pos = w.map->boundaryCenter(a);
        if (pos.y() > y - 19 && pos.y() < w.map->height() + 20)
            y = 75;
    }
    pointerBar->move(std::max(3, (w.map->width() - pointerBar->width()) / 2), std::max(65, y));
    pointerBar->raise();
}
void TracePanel::syncPointer() {
    if (!pointerBar)
        return;
    bool enabled = unifiedPointer();
    w.chart->enableSelection(enabled || desktop);
    auto selected = pinned();
    bool show = enabled && mode == Select && hasGrip() && !w.live && !w.working && !vacant &&
                tabs->currentIndex() == Points;
    if (passage >= 0 && (!show || passage >= int(trip->points.size())))
        passage = -1;
    std::optional<TracePart> joins;
    if (passage >= 0) {
        try {
            joins = passageBounds(*trip, passage, boundsFor(passage));
        } catch (const Error &) {
        }
    }
    if (!joins || (removalOptions && *removalOptions != (active() ? routingOptions() : w.plan.options)))
        cancelRemoval();
    w.map->editHandles(enabled, show ? point : -1, enabled && !adaptation ? selected : Ranges{}, passage,
                       joins);
    if (enabled && !active() && !w.live && (hasGrip() || vacant)) {
        if (!selected.empty()) {
            w.chart->ranges(selected);
            w.map->highlightRanges(selected);
        } else {
            w.chart->range();
            w.map->highlightRanges({});
        }
        w.chart->highlight(show ? point : -1);
    }
    if (!active())
        desk->refresh();
    pointerBar->setVisible(show && !w.map->isMapOnly());
    if (!show)
        return;
    bool isPassage = passage >= 0;
    bool span =
        !isPassage && !selected.empty() && (multiple() || selected.front().first < selected.front().last);
    auto part = partAt(*trip, point);
    fixPoint->setVisible(isPassage || (!span && point > part.first && point < part.last));
    fixPoint->setText(isPassage ? "Libérer sans recalcul" : "Imposer ce passage");
    removePassage->setVisible(isPassage);
    removePassage->setEnabled(bool(joins));
    rerouteSelection->setVisible(span);
    shortenSelection->setVisible(span);
    pointActions->setVisible(!isPassage);
    QString text;
    if (isPassage) {
        auto ids = routePassages(*trip);
        auto n = std::lower_bound(ids.begin(), ids.end(), passage) - ids.begin() + 1;
        text = QString("P%1 · nº %2").arg(n).arg(passage + 1);
        if (joins)
            text += QString("   %1 → %2").arg(joins->first + 1).arg(joins->last + 1);
        else
            text += " · borne fixe";
    } else if (multiple()) {
        double length = 0;
        for (auto r : selected)
            length += r.length(*trip);
        text = QString("%1 plages · %2").arg(selected.size()).arg(km(length));
    } else if (span) {
        auto r = selected.front();
        text = QString("A %1   →   B %2   ·   %3").arg(r.first + 1).arg(r.last + 1).arg(km(r.length(*trip)));
    } else
        text =
            QString("Nº %1 · %2    Maj+clic pour étendre").arg(point + 1).arg(km(trip->points[point].metres));
    pointerInfo->setText(text);
    positionPointerBar();
}
void TracePanel::resetGrips() {
    cancelRemoval();
    passage = -1;
    picked = false;
    vacant = false;
    anchor = -1;
    ranges.clear();
    w.map->flash({});
    w.map->highlightHistory({});
    w.chart->range();
    sync();
    remember();
}
void TracePanel::selectPassage(int index, bool remove) {
    if (!unifiedPointer() || mode != Select || w.live || w.working)
        return;
    auto ids = routePassages(*trip);
    if (!std::binary_search(ids.begin(), ids.end(), index))
        return;
    auto r = boundsFor(index);
    if (!r && !pinned().empty()) {
        message("Passage hors sélection · Échap pour libérer les bornes.");
        return;
    }
    if (passage != index)
        cancelRemoval();
    QSignalBlocker guard(tabs);
    tabs->setCurrentIndex(Points);
    anchorMode->setChecked(false);
    if (r) {
        anchor = r->first;
        point = r->last;
    } else {
        ranges.clear();
        point = index;
        anchor = -1;
    }
    vacant = false;
    passage = index;
    picked = true;
    sync();
    w.map->setFocus();
    if (remove)
        removeSelectedPassage();
}
void TracePanel::releasePoint(int index, bool fixed) {
    if (!trip || mode != Select || w.live || w.working)
        return;
    cancelRemoval();
    perform(C(fixed ? C::ImposePassage : C::ReleasePassage, index));
    if (fixed)
        selectPassage(index);
}
void TracePanel::pointerMenu(QMenu *menu, int index) {
    if (!unifiedPointer() || index < 0 || index >= int(trip->points.size()))
        return;
    auto part = partAt(*trip, index);
    auto ids = routePassages(*trip);
    int id = index;
    if (index + 1 < part.last && trip->points[index].geo == trip->points[index + 1].geo &&
        std::binary_search(ids.begin(), ids.end(), index + 1))
        ++id;
    bool fixed = std::binary_search(ids.begin(), ids.end(), id);
    menu->addAction("Placer A ici", this, [this, index] { selectRange(index, index, false); })
        ->setObjectName("placeA");
    if (hasGrip())
        menu->addAction("Étendre jusqu’à B", this,
                        [this, index] { selectRange(anchor < 0 ? point : anchor, index, false); })
            ->setObjectName("placeB");
    for (int row = w.changes.cursor(); row > 0; --row) {
        auto part = w.changes.visiblePart(row);
        if (!part || index < part->start || index > part->finish)
            continue;
        const auto &step = w.changes.entries().at(row);
        if (!step.patch)
            continue;
        auto *action =
            menu->addAction(QString("Rétablir le tracé précédent ici · M%1").arg(step.id), this, [this, row] {
                if (row <= w.changes.cursor())
                    w.removeHistory(row);
            });
        action->setObjectName("restoreHere");
        action->setToolTip(step.title + " · " + step.detail);
        break;
    }
    if (id <= part.first || id >= part.last)
        return;
    menu->addAction(fixed ? "Libérer ce passage sans recalcul" : "Imposer ce point de passage", this,
                    [this, id, fixed] {
                        if (!fixed)
                            selectRange(id, id, false);
                        releasePoint(id, !fixed);
                    })
        ->setObjectName("togglePassage");
    if (fixed)
        menu->addAction("Retirer le passage et recalculer", this, [this, id] { selectPassage(id, true); })
            ->setObjectName("removePassage");
}

void TracePanel::visitMark(int index) {
    if (!trip || index < 0 || index >= int(trip->marks.size()) || mode != Select || w.working || w.live)
        return;
    if (multiple()) {
        message("Choisissez une seule plage pour passer par ce repère.");
        return;
    }
    const auto via = trip->marks[index].point;
    const auto settings = active() ? routingOptions() : w.plan.options;
    auto bounds = pinned();
    try {
        TracePart range{-1, -1};
        if (!bounds.empty() && bounds.front().first < bounds.front().last)
            range = bounds.front();
        auto at = nearestPoint(*trip, via, std::numeric_limits<double>::infinity(), -1, nullptr,
                               std::max(range.first, 0), range.last);
        if (!at)
            throw Error("Choisissez A et B pour placer le détour.");
        if (range.first < 0) {
            const auto view = w.map->view();
            auto local =
                dragSection(*trip, TraceHit{*at}, metresPerUnit(view.center.y) / pixels(view.zoom), settings);
            range = {int(local.part.start), int(local.part.finish)};
        }
        // Un repère libre reste un wpt. On insère sa position parmi les
        // passages imposés, dans l'ordre de parcours entre A et B.
        std::vector<Geo> positions;
        bool added = false;
        for (int p : routePassages(*trip))
            if (p > range.first && p < range.last) {
                if (!added && p > *at) {
                    positions.push_back(via);
                    added = true;
                }
                positions.push_back(trip->points[p].geo);
            }
        if (!added)
            positions.push_back(via);
        if (!active())
            open(true);
        if (!active())
            return;
        selectRange(range.first, range.last, false);
        routeSection(range.first, range.last, settings.mode, false, 30., false, positions, true, settings);
    } catch (const Error &e) {
        message(QString::fromUtf8(e.what()));
    }
}
void TracePanel::showRemovalCost() {
    if (!removalPreview)
        return;
    const auto length = removalPreview->change.track.length();
    const auto change = length - trip->length();
    if (removalPreview->detour)
        w.map->showRemoval(removalPreview->detour, removalPreview->part);
    pointerInfo->setText(km(length) + "   " + (change < 0 ? "−" : "+") + km(std::abs(change)));
    positionPointerBar();
}
void TracePanel::cancelRemoval() {
    if (removalCancel)
        *removalCancel = true;
    removalCancel.reset();
    removalPreview.reset();
    removalOptions.reset();
    w.map->showRemoval({});
}
void TracePanel::previewRemoval() {
    if (!unifiedPointer() || passage < 0 || w.working || w.live || mode != Select)
        return;
    if (removalPreview) {
        showRemovalCost();
        return;
    }
    cancelRemoval();
    TracePart r;
    try {
        r = passageBounds(*trip, passage, boundsFor(passage));
    } catch (const Error &e) {
        message(QString::fromUtf8(e.what()));
        return;
    }
    auto settings = active() ? routingOptions() : w.plan.options;
    w.applyRoutingRules(settings);
    removalOptions = settings;
    auto stop = removalCancel = std::make_shared<std::atomic_bool>(false);
    auto result = std::make_shared<RouteChange>();
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this,
            [this, watcher, stop, result, base = trip, id = passage] {
                watcher->deleteLater();
                if (*stop || !unifiedPointer() || trip != base || passage != id || w.live || mode != Select)
                    return;
                auto error = watcher->result();
                if (!error.isEmpty()) {
                    if (removePassage->underMouse())
                        w.map->flash(error);
                    return;
                }
                removalPreview = result;
                if (!removePassage->underMouse())
                    return;
                showRemovalCost();
            });
    watcher->setFuture(QtConcurrent::run([maps = w.maps, base = trip, settings, r, stop, result] {
        try {
            *result = withoutPassage(maps, base, r, settings, [stop] { return stop->load(); });
        } catch (const std::exception &e) {
            return QString::fromUtf8(e.what());
        }
        return QString{};
    }));
}
void TracePanel::removeSelectedPassage() {
    if (passage < 0 || !unifiedPointer() || mode != Select || w.live || w.working)
        return;
    int id = passage;
    TracePart r;
    try {
        r = passageBounds(*trip, id, boundsFor(id));
    } catch (const Error &e) {
        message(QString::fromUtf8(e.what()));
        return;
    }
    auto settings = active() ? routingOptions() : w.plan.options;
    w.applyRoutingRules(settings);
    auto ready = removalOptions && *removalOptions == settings ? removalPreview : nullptr;
    cancelRemoval();
    if (ready) {
        applyRemoval(std::move(*ready), id);
        return;
    }
    auto result = std::make_shared<RouteChange>();
    runJob(
        "Retirer le passage",
        [base = trip, maps = w.maps, r, settings, result](const Stop &stop) {
            *result = withoutPassage(maps, base, r, settings, stop);
            return TrackChange{};
        },
        [this, result, id, base = trip](TrackChange) {
            if (base == trip && passage == id)
                applyRemoval(std::move(*result), id);
        });
}
void TracePanel::applyRemoval(RouteChange next, int id) {
    auto range = passageBounds(*trip, id, boundsFor(id));
    auto mode = active() ? routingOptions().mode : w.plan.options.mode;
    bool review = next.detour && next.detour->partialRouting;
    QStringList profiles;
    for (const auto &s : sections) {
        if (s.first >= range.last || s.last <= range.first)
            continue;
        if (s.mode != mode)
            review = true;
        const QString label = s.mode.isEmpty() ? "Dessin GPS" : modeLabel(s.mode);
        if (!profiles.contains(label))
            profiles << label;
    }
    for (int i = range.first + 1; i < range.last; ++i) {
        auto &p = trip->points[i];
        if (p.timeMs >= 0 || p.routeJoin || (i != id && trip->annotations.contains(i))) {
            review = true;
            break;
        }
    }
    if (!next.detour || trip->partialRouting || next.change.track.length() < 1.)
        review = true;
    if (review && !active())
        open(true);
    auto change = next.change.track.length() - trip->length();
    QString summary = QString("Nº %1 à %2 · %3%4")
                          .arg(range.first + 1)
                          .arg(range.last + 1)
                          .arg(change < 0 ? "−" : "+")
                          .arg(km(std::abs(change)));
    if (review)
        summary += "\n" + profiles.join(" / ") + " → " + modeLabel(mode) + " · Vérifiez le dessin remplacé.";
    std::optional<TraceEdit> patch;
    if (next.detour)
        patch = TraceEdit{next.part, next.detour, next.shift};
    stage(std::move(next.change), "Retirer le passage", summary, review, std::move(patch), next.action);
}
} // namespace offroad
