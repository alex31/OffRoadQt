// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include <QComboBox>
#include <QMessageBox>
#include <QScrollBar>
#include <QTabBar>

namespace offroad {
Snapshot Planner::snapshot() const {
    return {plan,     result,   notes,    sourceFile,
            retained, detached, modified, directions->verticalScrollBar()->value()};
}

DraftState Planner::draftState() const {
    return {*selection, portionOptions, proposal};
}
void Planner::restoreDraft(DraftState state) {
    invalidatePreview();
    selection = std::move(state.selection);
    portionOptions = std::move(state.options);
    proposal = std::move(state.proposal);
    armed = -1;
    refresh();
}
void Planner::updateDraft(bool keep) {
    auto &saved = changes.current().draft;
    if (!keep) {
        saved.reset();
        return;
    }
    if (!selection)
        return;
    if (selection->start < 0 && previousSelections.empty() && nextSelections.empty()) {
        saved.reset();
        return;
    }
    saved = std::make_shared<Draft>(Draft{draftState(), previousSelections, nextSelections});
}
void Planner::syncHistory() {
    if (tracePanel && (tracePanel->active() || (tracePanel->unifiedPointer() && tracePanel->hasGrip())))
        tracePanel->remember();
    updateDraft(true);
    changes.sync(snapshot());
}
void Planner::restoreState(const Snapshot &s, bool reframe) {
    replacePlan(s.plan);
    if (s.track) {
        retained = s.retained;
        detached = s.detached;
        modified = s.modified;
        sourceFile = s.source;
        showTrack(s.track, reframe);
        notes = s.notes;
        directions->verticalScrollBar()->setValue(s.scroll);
    }
    map->flash({});
    if (tracePanel->active() ||
        (tracePanel->unifiedPointer() && changes.current().cursor && changes.current().cursor->mode == 0))
        tracePanel->resume();
}

void Planner::history(bool previous) {
    if (tracePanel->active() && tracePanel->history(previous))
        return;
    if (live) {
        cancelDrag();
        return;
    }
    if (selection) {
        if (previous && working) {
            invalidatePreview();
            refresh();
            return;
        }
        auto &from = previous ? previousSelections : nextSelections;
        auto &to = previous ? nextSelections : previousSelections;
        if (previous && proposal.track) {
            to.push_back(draftState());
            invalidatePreview();
            refresh();
            return;
        }
        if (!from.empty()) {
            to.push_back(draftState());
            auto state = std::move(from.back());
            from.pop_back();
            restoreDraft(std::move(state));
            return;
        }
    }
    if (!changes.canMove(previous)) {
        if (previous && !selection && changes.current().draft)
            toggleEdit();
        return;
    }
    bool editing = bool(selection);
    syncHistory();
    try {
        bool removal = changes.isRemoval(previous);
        if (!runHistory(
                changes.needsReplayForMove(previous),
                [previous](EditHistory &history, const Stop &cancel) { history.move(previous, cancel); }))
            return;
        restoreState(changes.current().state);
        if (editing && result && !result->airLine && !detached)
            toggleEdit();
        if (removal)
            map->flash(previous ? "Suppression annulée" : "Suppression rétablie");
    } catch (const std::exception &error) {
        map->flash(QString::fromUtf8(error.what()));
    }
}

bool Planner::confirmClose() {
    if (!modified || !result)
        return true;
    QString message = "Exporter la dernière trace validée avant de fermer OffRoad ?";
    if (proposal.track)
        message += " L’aperçu en cours ne sera pas exporté.";
    auto answer = QMessageBox::question(this, "Trace modifiée", message,
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                        QMessageBox::Save);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && exportFile());
}

void Planner::setupEditor(QVBoxLayout *layout) {
    boundaries = new QWidget;
    auto *box = new QVBoxLayout(boundaries);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(10);
    auto *anchors = new QHBoxLayout;
    anchors->setSpacing(5);
    startMark = button("A   Début", "", "outline", "Placer ou déplacer la première borne");
    endMark = button("B   Fin", "", "outline", "Placer ou déplacer la deuxième borne");
    startMark->setObjectName("startMark");
    endMark->setObjectName("endMark");
    for (auto *b : {startMark, endMark}) {
        b->setCheckable(true);
        anchors->addWidget(b, 1);
    }
    fitEdit = button({}, "fit", "tool", "Cadrer la portion et la proposition");
    fitEdit->setObjectName("fitPortion");
    anchors->addWidget(fitEdit);
    box->addLayout(anchors);
    helpEdit = label({}, 13, false, theme().muted);
    helpEdit->setWordWrap(true);
    helpEdit->setMinimumHeight(36);
    box->addWidget(helpEdit);
    layout->addWidget(boundaries);
    resetSelection =
        button(" Recommencer", "undo", "plain", "Effacer les bornes et les passages de cette proposition");
    resetSelection->setObjectName("resetPortion");
    cancelEdit = button("Abandonner le brouillon", "", "outline", "Abandonner ce brouillon et ses bornes");
    cancelEdit->setObjectName("cancelEdit");
    applyEdit =
        button(" Appliquer la modification", "check", "primary", "Remplacer uniquement la portion en orange");
    applyEdit->setObjectName("applyEdit");
    applyEdit->setFixedHeight(43);
    applyEdit->setFont(typeface(15, QFont::Bold));
    comparison = new QScrollArea;
    comparison->setWidgetResizable(true);
    comparison->setMinimumSize(32, 32);
    comparison->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *card = new QWidget;
    card->setObjectName("panel");
    auto *details = new QVBoxLayout(card);
    details->setContentsMargins(1, 7, 5, 4);
    details->setSpacing(11);
    auto summary = [&](QString color, int size, bool bold) {
        auto *l = label({}, size, bold, color);
        l->setWordWrap(true);
        details->addWidget(l);
        return l;
    };
    beforeText = summary(theme().caution, 15, true);
    afterText = summary(theme().brand, 15, true);
    compareEdit = button(" Maintenir pour voir l’original", "layers", "outline",
                         "Maintenez le bouton pour masquer le détour vert");
    compareEdit->setObjectName("compareEdit");
    details->addWidget(compareEdit);
    connect(compareEdit, &QPushButton::pressed, this, [this] { map->setPortion(selection); });
    connect(compareEdit, &QPushButton::released, this,
            [this] { map->setPortion(selection, proposal.detour); });
    summaryEdit = summary(theme().text, 14, false);
    warningEdit = summary(theme().caution, 13, false);
    warningEdit->setObjectName("portionWarning");
    warningEdit->setStyleSheet("color:" + theme().caution + ";background:" + theme().cautionBg +
                               ";padding:9px;border-radius:8px;");
    details->addStretch();
    comparison->setWidget(card);
    connect(startMark, &QPushButton::clicked, this, [this] {
        armed = armed == 0 ? -1 : 0;
        updateEditor();
    });
    connect(endMark, &QPushButton::clicked, this, [this] {
        armed = armed == 1 ? -1 : 1;
        updateEditor();
    });
    connect(fitEdit, &QPushButton::clicked, map, &MapWidget::fitPortion);
    connect(resetSelection, &QPushButton::clicked, this, [this] { newSelection({}); });
    connect(cancelEdit, &QPushButton::clicked, this, [this] {
        updateDraft(false);
        finishEditing();
        refresh();
    });
    connect(applyEdit, &QPushButton::clicked, this, [this] { applyProposal(); });
}

void Planner::invalidatePreview() {
    cancelDrag();
    if (stop)
        *stop = true;
    queued = false;
    proposal = {};
    problem.clear();
}
void Planner::finishEditing() {
    invalidatePreview();
    selection.reset();
    previousSelections.clear();
    nextSelections.clear();
    armed = -1;
    chart->range();
    map->setPortion({});
}
void Planner::previewRange(Portion range, Options options) {
    if (!result)
        throw Error("Ouvrez une trace GPX.");
    range = checkedPortion(*result, std::move(range));
    if (!selection)
        toggleEdit();
    portionOptions = std::move(options);
    newSelection(std::move(range));
    calculate();
}
void Planner::toggleEdit() {
    if (!result || result->airLine || result->length() < 1.)
        return;
    std::optional<Portion> selected;
    const auto leaving = selection;
    auto activeOptions = plan.options;
    if (tracePanel->active() || (tracePanel->unifiedPointer() && tracePanel->hasGrip())) {
        if (tracePanel->active())
            activeOptions = tracePanel->routingOptions();
        if (tracePanel->multiple()) {
            map->flash("Ctrl+E utilise deux bornes. Utilisez R pour traiter toutes les plages.");
            return;
        }
        auto range = tracePanel->selectedRange();
        if ((tracePanel->desktop || tracePanel->unifiedPointer()) && !tracePanel->pendingEdit() &&
            range.first >= 0 && range.first < range.last)
            selected = Portion{double(range.first), double(range.last), {}};
        tracePanel->open(false);
    }
    if (live && live->released()) {
        // Le bouton a déjà été relâché. Laisser la fusion enregistrer son
        // unique modification, même si Ctrl+E arrive avant la fin du calcul.
        map->setPortion(selection, proposal.detour);
        return;
    }
    if (selection) {
        updateDraft(true);
        finishEditing();
    } else {
        // En affichage compact, rendre la colonne à l'éditeur et à ses
        // commandes dès qu'on reprend une sélection sur la carte.
        if (panel->isHidden() && historyButton->isChecked())
            openHistory();
        invalidatePreview();
        selection = Portion{};
        portionOptions = activeOptions;
        if (const auto &draft = changes.current().draft;
            draft && (!selected || (qRound(draft->state.selection.start) == selected->start &&
                                    qRound(draft->state.selection.finish) == selected->finish))) {
            selected.reset();
            selection = draft->state.selection;
            portionOptions = draft->state.options;
            proposal = draft->state.proposal;
            previousSelections = draft->previous;
            nextSelections = draft->next;
        }
        edit = -1;
        suggestions->hide();
        search->clear();
        map->setFocus();
    }
    refresh();
    if (selected && selection)
        newSelection(*selected);
    if (leaving && leaving->complete() && tracePanel->unifiedPointer()) {
        tracePanel->selectRange(qRound(leaving->start), qRound(leaving->finish), false);
        tracePanel->remember();
    }
}
void Planner::newSelection(Portion value) {
    if (!selection || !result)
        return;
    if (value.finish >= 0) {
        try {
            value = checkedPortion(*result, std::move(value));
        } catch (const std::exception &e) {
            map->flash(QString::fromUtf8(e.what()));
            return;
        }
    }
    if (*selection != value) {
        if (useProject)
            changes.markChanged();
        previousSelections.push_back(draftState());
        nextSelections.clear();
        selection = std::move(value);
        invalidatePreview();
    }
    armed = -1;
    refresh();
}
void Planner::setBoundary(double at, int which) {
    if (!selection || !result)
        return;
    auto change = *selection;
    if (which == 0 || change.start < 0)
        change.start = at;
    else
        change.finish = at;
    newSelection(std::move(change));
}
void Planner::pickPoint(Geo p) {
    if (!selection) {
        if (result && !result->airLine && edit == -1 && !detached) {
            if (auto at = map->pick(p)) {
                toggleEdit();
                newSelection({*at, -1, {}});
                return;
            }
        }
        add(p, -1);
        return;
    }
    if (!selection->complete() || armed >= 0) {
        int which = armed >= 0 ? armed : selection->start < 0 ? 0 : 1;
        auto at = map->pick(p, which ? selection->start : -1);
        if (!at) {
            map->flash("Choisissez un point sur la trace ou sur le profil d’altitude.");
            return;
        }
        setBoundary(*at, which);
    } else {
        if (selection->via.size() >= 126) {
            map->flash("Limite de 126 passages atteinte.");
            return;
        }
        auto d = *selection;
        d.via.push_back(p);
        newSelection(std::move(d));
    }
}
void Planner::moveHandle(int i, Geo p) {
    if (!selection)
        return;
    if (i < 2) {
        auto at = map->pick(p, i ? selection->start : -1);
        if (at)
            setBoundary(*at, i);
        else
            map->flash("Une borne doit rester sur la trace.");
    } else if (i - 2 < int(selection->via.size())) {
        auto d = *selection;
        d.via[i - 2] = p;
        newSelection(std::move(d));
    }
}
void Planner::removeHandle(int i) {
    if (!selection || i < 0)
        return;
    auto d = *selection;
    if (i < 2) {
        if (i == 0)
            d.start = d.finish;
        d.finish = -1;
        d.via.clear();
    } else if (i - 2 < int(d.via.size()))
        d.via.erase(d.via.begin() + i - 2);
    newSelection(std::move(d));
}

void Planner::updateEditor() {
    bool active = bool(selection);
    sectionTitle->setText(active ? "Passages entre A et B" : "Itinéraire");
    boundaries->setVisible(active);
    comparison->setVisible(active);
    resetSelection->setVisible(active);
    cancelEdit->setVisible(active);
    loop->setVisible(!active);
    waypoints->setVisible(!active);
    swap->setVisible(!active);
    clear->setVisible(!active);
    forward->show();
    go->setVisible(!proposal.track);
    applyEdit->setVisible(bool(proposal.track));
    compareEdit->setVisible(bool(proposal.track));
    if (!selection || !result)
        return;
    auto &s = *selection;
    auto &base = *result;
    bool first = s.start >= 0, ready = s.complete();
    double from = first ? tracePoint(base, s.start).metres : -1;
    double to = ready ? tracePoint(base, s.finish).metres : -1;
    std::vector<Geo> handles;
    if (first)
        handles.push_back(tracePoint(base, s.start).geo);
    if (ready)
        handles.push_back(tracePoint(base, s.finish).geo);
    handles.insert(handles.end(), s.via.begin(), s.via.end());
    map->setPlan(std::move(handles), false);
    map->setPortion(s, proposal.detour);
    chart->range(from, to);
    startMark->setText(first ? "A    " + km(from) : "A    Début");
    endMark->setText(ready ? "B    " + km(to) : "B    Fin");
    startMark->setChecked(!first || armed == 0);
    endMark->setChecked(first && (armed == 1 || (!ready && armed != 0)));
    endMark->setEnabled(first);
    fitEdit->setEnabled(ready);
    resetSelection->setEnabled(first);
    QString hint;
    if (!first && canDragTrace())
        hint = "Tirez la trace pour la modifier ou cliquez sur la trace ou le profil pour poser le début.";
    else if (!first || armed == 0)
        hint = "Cliquez sur le début de la portion, sur la trace bleue ou sur le profil.";
    else if (!ready || armed == 1)
        hint = "Cliquez sur la fin de la portion. Le reste de la trace sera conservé.";
    else if (working)
        hint = "Recherche d’un itinéraire entre les deux bornes…";
    else if (proposal.track)
        hint = "Comparez l’original en orange et la proposition en vert. Cliquez sur un chemin pour imposer "
               "un détour.";
    else
        hint =
            "Facultatif · cliquez sur la carte pour imposer un ou plusieurs passages, dans l’ordre souhaité.";
    helpEdit->setText(hint);

    QString description = ready ? QString("●   Portion d’origine     %1").arg(km(to - from)) : "";
    beforeText->setText(description);
    beforeText->setVisible(ready);
    afterText->setVisible(bool(proposal.detour));
    QString info, warning = problem;
    if (proposal.detour) {
        const auto &newPart = *proposal.detour;
        afterText->setText("●   Proposition " + modeLabel(newPart.mode) + "     " + km(newPart.length()));
        double difference = newPart.length() - (to - from);
        QString delta = (difference >= 0 ? "+" : "−") + km(std::abs(difference));
        info =
            QString(
                "Trace complète    %1   (%2)\n\nSur le détour\nPistes %3   ·   Sentiers %4\nGués signalés %5")
                .arg(km(proposal.track->length()), delta, km(newPart.tracks), km(newPart.trails))
                .arg(newPart.fords);
        if (newPart.withAltitude > 0)
            info += QString("   ·   D+ %1 m").arg(qRound(newPart.up));
        if (warning.isEmpty()) {
            warning = newPart.warning();
            if (proposal.track->mixedProfiles)
                warning += " Vérifiez les portions conservées, calculées pour un autre véhicule.";
            if (newPart.partialRouting) {
                auto gap = std::max(newPart.offsets.front(), newPart.offsets.back());
                warning += QString(" Raccord direct de %1 m maximum.").arg(qRound(gap));
            }
        }
    } else {
        info = "Trace actuelle    " + km(base.length());
        if (!ready)
            info += "\n\nLes deux bornes délimitent la seule partie à recalculer. Vous pouvez les faire "
                    "glisser le long de la trace.";
    }
    if (ready) {
        if (!s.via.empty())
            info += QString("\n\nPassages ajoutés    %1\nClic droit sur un passage pour le retirer.")
                        .arg(s.via.size());
        int marked = 0;
        for (int i = 0; i < notes.size() && i < int(base.cues.size()); ++i)
            if (!notes[i].isEmpty() && base.cues[i].point > s.start && base.cues[i].point < s.finish)
                ++marked;
        if (marked)
            warning += QString(" Notes dans la portion remplacée · %1.").arg(marked);
        int replaced = std::count_if(base.stops.begin(), base.stops.end(),
                                     [&](int i) { return i > s.start && i < s.finish; });
        if (replaced)
            info += QString("\nÉtapes remplacées    %1").arg(replaced);
    }
    if (detached)
        info += "\n\nL’application du détour remplacera les étapes du plan en attente.";
    summaryEdit->setText(info);
    warningEdit->setText(warning);
    warningEdit->setVisible(!warning.isEmpty());
    QTimer::singleShot(0, comparison, [this] {
        if (selection && warningEdit->isVisible())
            comparison->ensureWidgetVisible(warningEdit, 0, 6);
        else
            comparison->verticalScrollBar()->setValue(0);
    });
}

bool Planner::canDragTrace() const {
    return result && result->length() >= 1. && !result->airLine && !working && !detached &&
           (selection || directDrag || (tracePanel && tracePanel->active() && !tracePanel->unifiedPointer()));
}

void Planner::startDrag(TraceHit hit) {
    if (live || !canDragTrace()) {
        map->setLiveRoute(nullptr);
        return;
    }
    const auto &v = map->view();
    auto options = selection ? portionOptions : plan.options;
    auto range = selection;
    if (tracePanel->unifiedPointer()) {
        if (tracePanel->active())
            options = tracePanel->routingOptions();
        applyRoutingRules(options);
        auto bounds = tracePanel->pinned();
        std::optional<TracePart> limits;
        for (auto s : bounds)
            if (s.first < s.last && hit.at >= s.first && hit.at <= s.last) {
                limits = s;
                break;
            }
        if (!bounds.empty() && !limits) {
            map->setLiveRoute(nullptr);
            map->flash("Tirez le trait entre les bornes ou appuyez sur Échap pour les libérer.");
            return;
        }
        try {
            if (hit.marker >= 0)
                limits = passageBounds(*result, hit.marker, limits);
            else if (limits) {
                // Ne déplacer que la liaison saisie. Les étapes déjà
                // imposées à l'intérieur de la plage restent fixes.
                for (auto id : routePassages(*result)) {
                    if (id < hit.at)
                        limits->first = std::max(limits->first, id);
                    if (id > hit.at)
                        limits->last = std::min(limits->last, id);
                }
            }
        } catch (const Error &e) {
            map->setLiveRoute(nullptr);
            map->flash(QString::fromUtf8(e.what()));
            return;
        }
        if (limits)
            range = Portion{double(limits->first), double(limits->last), {}};
    } else if (tracePanel->active()) {
        options = tracePanel->routingOptions();
        for (auto s : tracePanel->selectedRanges())
            if (s.first < s.last && hit.at >= s.first && hit.at <= s.last) {
                range = Portion{double(s.first), double(s.last), {}};
                break;
            }
        if (tracePanel->multiple() && !range) {
            map->setLiveRoute(nullptr);
            map->flash("Tirez le trait dans l’une des plages sélectionnées.");
            return;
        }
    }
    try {
        auto section = dragSection(*result, hit, metresPerUnit(v.center.y) / pixels(v.zoom), options, range,
                                   proposal.detour);
        live = new LiveRoute(maps, result, section, options, this);
        connect(live, &LiveRoute::updated, this, [this] {
            const auto &part = live->portion();
            chart->range(tracePoint(*result, part.start).metres, tracePoint(*result, part.finish).metres);
            map->updateDisplay();
            emit dragPreviewChanged();
        });
        connect(live, &LiveRoute::finished, this, &Planner::completeDrag);
        map->setLiveRoute(live);
        chart->range(tracePoint(*result, section.part.start).metres,
                     tracePoint(*result, section.part.finish).metres);
        updateButtons();
    } catch (const std::exception &e) {
        map->setLiveRoute(nullptr);
        map->flash(QString::fromUtf8(e.what()));
    }
}
void Planner::cancelDrag() {
    if (!live)
        return;
    live->cancel();
    live->disconnect(this);
    live->deleteLater();
    live = nullptr;
    map->setLiveRoute(nullptr);
    chart->range();
    if (selection)
        updateEditor();
    updateButtons();
}
void Planner::completeDrag() {
    if (!live || live != sender())
        return;
    if (!live->result() || result != live->original()) {
        auto message = live->error();
        cancelDrag();
        map->flash(message.isEmpty() ? "Trace inchangée." : message);
        emit failed(message);
        return;
    }
    auto part = live->portion();
    auto options = live->options();
    auto change = Calculation{live->result(), {}, live->preview(), live->shift()};
    bool fallback = !live->error().isEmpty();
    const bool privateAccess = live->preview()->hasPrivateAccess();
    const auto classes = live->preview()->reviewClasses;
    const bool adjusted = live->adjusted();
    cancelDrag();
    if (tracePanel->unifiedPointer() || tracePanel->active())
        tracePanel->remember();
    selection = std::move(part);
    portionOptions = std::move(options);
    proposal = std::move(change);
    applyProposal(true);
    QStringList warnings;
    if (privateAccess)
        warnings << "Accès privé à vérifier";
    if (!classes.isEmpty())
        warnings << "Catégorie à vérifier · " + classes.join(", ");
    if (adjusted)
        warnings << "Raccord ajusté";
    if (fallback)
        warnings << "Dernier tracé valide appliqué";
    if (!warnings.isEmpty())
        map->flash(warnings.join(" · ") + " · Ctrl+Z pour annuler");
    emit calculated();
}

void Planner::applyProposal(bool dragged) {
    if (!result || !selection || !proposal.track || !proposal.detour || working)
        return;
    const auto edited = *selection;
    const auto current = tracePanel->point;
    auto bounds = tracePanel->pinned();
    if (!dragged && edited.complete() && width() >= 1500 && height() >= 980)
        bounds = {{int(std::ceil(edited.start)), int(std::floor(edited.finish))}};
    const int shift = proposal.shift;
    auto before = snapshot();
    auto state = afterDetour(before, *selection, proposal.track, proposal.shift, portionOptions);
    changes.sync(std::move(before));
    updateDraft(false);
    changes.recordDetour(state, {*selection, proposal.detour, proposal.shift}, dragged);
    finishEditing();
    retained = true;
    modified = true;
    detached = false;
    plan = std::move(state.plan);
    showTrack(std::move(state.track), false);
    notes = std::move(state.notes);
    if (tracePanel->unifiedPointer()) {
        tracePanel->restoreRanges(
            bounds, [&](int i) { return i <= edited.start    ? i
                                        : i >= edited.finish ? i + shift
                                                             : -1; },
            current);
        tracePanel->remember();
    }
    map->flash("Portion modifiée · Ctrl+Z pour annuler · Ctrl+S pour exporter");
}
} // namespace offroad
