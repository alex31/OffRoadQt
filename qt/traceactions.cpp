// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QListView>
#include <QProgressDialog>
#include <QSemaphore>
#include <QTabBar>
#include <QtConcurrentRun>

namespace offroad {
namespace {
using C = TraceCommand;
QString commandName(C::Type type) {
    switch (type) {
    case C::ExtractRanges:
        return "Extraire les plages";
    case C::RemoveRanges:
        return "Supprimer les plages";
    case C::LeaveGaps:
        return "Retirer sans relier";
    case C::PasteAfter:
        return "Coller après";
    case C::PasteBefore:
        return "Coller avant";
    case C::ReplaceRanges:
        return "Remplacer les plages";
    case C::PasteParts:
        return "Coller en tronçons séparés";
    case C::TerrainHeight:
        return "Reporter les altitudes du terrain";
    case C::ImposePassage:
        return "Imposer un point de passage";
    case C::ReleasePassage:
        return "Libérer un point de passage";
    case C::CollapseDetour:
        return "Enlever l’aller-retour";
    case C::InsertBefore:
    case C::InsertAfter:
        return "Insérer des points";
    case C::Move:
        return "Déplacer un point";
    case C::Remove:
        return "Supprimer des points";
    case C::Reorder:
        return "Réordonner les points";
    case C::TrimBefore:
        return "Couper le début";
    case C::TrimAfter:
        return "Couper la fin";
    case C::SplitBefore:
    case C::SplitAfter:
        return "Scinder le tronçon";
    case C::Join:
        return "Joindre les tronçons";
    case C::Reverse:
        return "Inverser la trace";
    case C::ReversePart:
        return "Inverser un tronçon";
    case C::RemovePart:
        return "Supprimer un tronçon";
    case C::ReorderPart:
        return "Réordonner les tronçons";
    case C::NewPart:
        return "Dessiner un tronçon";
    case C::Append:
        return "Ajouter un GPX";
    case C::SetStart:
        return "Déplacer le départ de la boucle";
    case C::CloseLoop:
        return "Fermer le tronçon";
    case C::Filter:
        return "Filtrer les points GPS";
    case C::FillAltitude:
        return "Compléter les altitudes";
    case C::Rename:
        return "Informations de la trace";
    case C::AddMark:
        return "Ajouter un repère";
    case C::MoveMark:
        return "Déplacer un repère";
    case C::ChangeMark:
        return "Modifier un repère";
    case C::RemoveMark:
        return "Supprimer un repère";
    case C::ReplacePart:
        return "Recalculer un tronçon";
    case C::InsertPartAfter:
    case C::InsertPartBefore:
        return "Prolonger le tronçon";
    case C::Extract:
        return "Extraire la sélection";
    case C::ReorderRange:
        return "Trier les points";
    case C::RemoveSection:
        return "Supprimer une section";
    case C::GroupMarks:
        return "Modifier un groupe de repères";
    case C::PointDetails:
        return "Modifier les données du point";
    case C::SortMarks:
        return "Trier les repères";
    case C::ClearMarks:
        return "Retirer des repères";
    }
    return {};
}
} // namespace

void TracePanel::message(const QString &text) {
    w.map->flash(text);
    if (active()) {
        hint->setText(text);
        hint->setToolTip(text.toHtmlEscaped());
    }
}

void TracePanel::runJob(const QString &label, std::function<TrackChange(const Stop &)> fn,
                        std::function<void(TrackChange)> publish, std::atomic_int *progress) {
    if (w.working || w.live)
        return;
    std::atomic_bool canceled = false;
    QProgressDialog dialog(label + "…", "Annuler", 0, progress ? 100 : 0, &w);
    QTimer clock;
    if (progress) {
        dialog.setAutoClose(false);
        dialog.setAutoReset(false);
        dialog.setValue(0);
        connect(&clock, &QTimer::timeout, &dialog, [&] { dialog.setValue(progress->load()); });
        clock.start(100);
    }
    dialog.setObjectName("traceProgress");
    dialog.setWindowTitle("Éditer la trace");
    dialog.setMinimumDuration(0);
    QFutureWatcher<QString> watcher;
    QSemaphore ready;
    TrackChange change;
    connect(&watcher, &QFutureWatcher<QString>::finished, &dialog, &QDialog::accept);
    watcher.setFuture(QtConcurrent::run([&] {
        QString issue;
        try {
            change = fn([&] { return canceled.load(); });
        } catch (const std::exception &e) {
            issue = QString::fromUtf8(e.what());
        }
        ready.release();
        return issue;
    }));
    if (!ready.tryAcquire(1, 80) && dialog.exec() != QDialog::Accepted)
        canceled = true;
    clock.stop();
    auto error = watcher.result();
    if (canceled)
        message("Opération annulée · Trace conservée");
    else if (!error.isEmpty())
        message(error);
    else
        publish(std::move(change));
}

void TracePanel::perform(TraceCommand cmd, bool preview) {
    if ((!active() && !unifiedPointer()) || w.working || w.live || w.detached || mode == Preview)
        return;
    auto title = commandName(cmd.type);
    auto type = cmd.type;
    int index = cmd.point;
    auto name = cmd.mark.name;
    auto original = trip;
    auto command = std::make_shared<const TraceCommand>(std::move(cmd));
    runJob(
        title,
        [original, command](const Stop &stop) {
            Track blank;
            return editTrack(original ? *original : blank, *command, stop);
        },
        [=, this](TrackChange result) {
            if (original != w.result)
                return;
            if (type == C::Filter && result.affected == 0) {
                message("Aucun point à retirer avec ces critères.");
                return;
            }
            QString detail;
            if (type == C::Filter || type == C::Remove)
                detail = result.affected == 1 ? "1 point retiré"
                                              : QString("%1 points retirés").arg(result.affected);
            else if (type == C::TrimBefore || type == C::TrimAfter) {
                const int removed = int(original->points.size()) - int(result.track.points.size());
                detail =
                    (type == C::TrimBefore ? QString("Départ au nº %1") : QString("Arrivée au nº %1"))
                        .arg(index + 1) +
                    " · " +
                    (removed == 1 ? QString("1 point retiré") : QString("%1 points retirés").arg(removed));
            } else if (type == C::FillAltitude || type == C::TerrainHeight)
                detail = result.affected == 1
                             ? "1 altitude estimée à ajouter à la copie."
                             : QString("%1 altitudes estimées à ajouter à la copie.").arg(result.affected);
            else if (type == C::LeaveGaps || type == C::RemoveRanges || type == C::ExtractRanges)
                detail = QString("Plages traitées · %1   Points · %2   Tronçons · %3")
                             .arg(command->ranges.size())
                             .arg(result.affected)
                             .arg(traceParts(result.track).size());
            else if (type == C::PasteBefore || type == C::PasteAfter || type == C::ReplaceRanges)
                detail =
                    (command->ranges.size() == 1 ? QString("1 destination")
                                                 : QString("%1 destinations").arg(command->ranges.size())) +
                    " · Vérifiez les raccords directs.";
            else if (type == C::AddMark || type == C::MoveMark || type == C::ChangeMark ||
                     type == C::RemoveMark) {
                detail = name;
                if (type == C::AddMark)
                    mark = int(result.track.marks.size()) - 1;
            } else if (type == C::Rename)
                detail = result.track.name;
            else if (type == C::Reverse || type == C::ReversePart)
                detail = "Géométrie inversée · Vérifiez le sens de circulation avant le départ.";
            else if (type == C::Join)
                detail = "Les deux extrémités seront reliées en ligne droite.";
            else if (type == C::Append || type == C::NewPart)
                detail = QString("%1 tronçon%2")
                             .arg(traceParts(result.track).size())
                             .arg(traceParts(result.track).size() == 1 ? "" : "s");
            else if (original && index >= 0 && index < int(original->points.size()))
                detail = QString("Nº %1 · %2").arg(index + 1).arg(km(original->points[index].metres));
            stage(std::move(result), title, detail, preview, {}, command);
        });
}

void TracePanel::stage(TrackChange result, QString title, QString detail, bool preview,
                       std::optional<TraceEdit> patch, std::shared_ptr<const TraceCommand> command) {
    if ((!active() && !unifiedPointer()) || result.track.empty())
        return;
    if (preview && !active()) {
        open(true);
        if (!active())
            return;
    }
    if (trip && gpx(result.track) == gpx(*trip)) {
        message("Aucun changement sur la trace.");
        return;
    }
    proposal = Proposal{std::make_shared<const Track>(std::move(result.track)),
                        std::move(result.oldToNew),
                        std::move(title),
                        std::move(detail),
                        result.selected,
                        std::move(patch),
                        std::move(command)};
    previousMode = mode;
    mode = Preview;
    if (preview) {
        if (w.useProject)
            w.changes.markChanged();
        w.updateButtons();
        w.map->setFocus();
        w.map->flash(keptAfterTrim() ? "Aperçu de coupe · Vert conservé · Orange retiré"
                                     : "Aperçu en vert · Ctrl+Entrée pour appliquer");
    } else
        apply();
}
void TracePanel::apply() {
    if (!proposal || w.result != trip)
        return;
    const auto kept = keptAfterTrim();
    const bool retainSelection =
        kept && tabs->currentIndex() == Points && anchor >= 0 && anchor != point && !multiple();
    const int priorAnchor = anchor, priorPoint = point;
    const auto priorRanges = unifiedPointer() && !adaptation ? pinned() : Ranges{};
    const bool retainPoint = unifiedPointer() && hasGrip() && !adaptation;
    cancelRemoval();
    auto change = std::move(*proposal);
    proposal.reset();
    mode = Select;
    pending.clear();
    names.clear();
    undone.clear();
    w.syncHistory();
    auto old = w.snapshot();
    auto next = afterTraceChange(old, change.track, change.mapping);
    if (modes.contains(change.track->mode) &&
        (!trip || adaptation ||
         (!change.track->mixedProfiles && !change.track->partialRouting && !change.track->sections.empty() &&
          change.track->mode != trip->mode)))
        next.plan.options = optionsFor(change.track->mode);
    auto mapped = [&](int i) { return i >= 0 && i < int(change.mapping.size()) ? change.mapping[i] : -1; };
    if (change.selected >= 0)
        point = change.selected;
    else if (int n = mapped(point); n >= 0)
        point = n;
    w.changes.recordChange(next, change.title, change.detail, std::move(change.command),
                           std::move(change.patch));
    const auto newPoint = point;
    w.restoreState(w.changes.current().state);
    if (!retainSelection && !priorRanges.empty()) {
        restoreRanges(priorRanges, mapped, priorPoint);
    } else if (retainPoint && priorRanges.empty() && newPoint >= 0 && newPoint < int(trip->points.size()) &&
               tabs->currentIndex() == Points && !anchorsOnly()) {
        point = newPoint;
        picked = true;
    }
    if (retainSelection) {
        // La borne de coupe devient le point actif. La seconde borne reste
        // disponible pour enchaîner l’autre coupe sans refaire le rectangle.
        int a = mapped(std::min(priorAnchor, priorPoint)), b = mapped(std::max(priorAnchor, priorPoint));
        if (a >= 0 && b >= 0) {
            if (kept->first > 0)
                std::swap(a, b);
            selectRange(a, b, false);
        }
    }
    sync();
    if (unifiedPointer() || active())
        remember();
    if (list->isVisible())
        list->setFocus();
    w.map->flash(change.title + " · Ctrl+Z pour annuler");
}

void TracePanel::deleteSelected() {
    if (!trip || mode != Select)
        return;
    if (vacant)
        return;
    if (passage >= 0 && unifiedPointer()) {
        removeSelectedPassage();
        return;
    }
    if (multiple()) {
        rangeCommand(C::LeaveGaps);
        return;
    }
    if (tabs->currentIndex() == Marks) {
        if (mark < int(trip->marks.size())) {
            C cmd(C::RemoveMark, mark);
            cmd.mark = trip->marks[mark];
            perform(cmd);
        }
    } else if (tabs->currentIndex() == Parts)
        perform(C(C::RemovePart, point), true);
    else if (tabs->currentIndex() == Sections) {
        auto s = sections[sectionIndex()];
        perform(C(C::RemoveSection, s.first, s.last), true);
    } else if (anchor >= 0 && point != anchor) {
        auto range = selectedRange();
        if (range.count() == parts[partIndex()].count()) {
            if (parts.size() > 1)
                perform(C(C::RemovePart, point), true);
            else
                message("Utilisez Outils → Effacer le parcours pour supprimer toute la trace.");
        } else
            perform(C(C::Remove, range.first, range.last), true);
    } else if (anchorsOnly() && row() > 0 && row() + 1 < int(anchors.size()) &&
               point > parts[partIndex()].first && point < parts[partIndex()].last) {
        auto mode = sections[sectionIndex()].mode;
        routeSection(anchors[row() - 1], anchors[row() + 1], mode, false, 30., false);
    } else
        perform(C(C::Remove, point));
}

void TracePanel::menuForPoint(QMenu *menu, int i) {
    if (!trip || i < 0 || i >= int(trip->points.size()))
        return;
    auto part = partAt(*trip, i);
    auto selectHere = [this, i] { select(Points, i); };
    menu->addSection(QString("Point nº %1 · %2").arg(i + 1).arg(km(trip->points[i].metres)));
    auto choose = [&](QString text, Mode tool, QString id) {
        auto *action = menu->addAction(text, this, [this, selectHere, tool] {
            selectHere();
            begin(tool);
        });
        action->setObjectName(id);
    };
    choose("Déplacer ce point", Move, "moveVertex");
    menu->addAction("Nom et altitude…", this,
                    [this, i, selectHere] {
                        selectHere();
                        pointDetails(i);
                    })
        ->setObjectName("pointDetails");
    choose("Insérer avant", Before, "insertBefore");
    choose("Insérer après", After, "insertAfter");
    auto operation = [&](QString title, C::Type type, QString id, bool enabled = true, bool preview = false) {
        auto *action = menu->addAction(title, this, [=, this] {
            selectHere();
            perform(C(type, i), preview);
        });
        action->setObjectName(id);
        action->setEnabled(enabled);
    };
    menu->addSeparator();
    operation("Couper avant · " + km(trip->points[i].metres), C::TrimBefore, "trimBefore", i > 0, true);
    operation("Couper après · " + km(trip->length() - trip->points[i].metres), C::TrimAfter, "trimAfter",
              i + 1 < int(trip->points.size()), true);
    operation("Scinder avant", C::SplitBefore, "splitBefore", i >= part.first + 2);
    operation("Scinder après", C::SplitAfter, "splitAfter", i + 2 <= part.last);
    if (i == part.first && i > 0)
        menu->addAction("Joindre au précédent", this, [this, i, selectHere] {
            selectHere();
            perform(C(C::Join, i - 1), true);
        });
    if (i == part.last && i + 1 < int(trip->points.size()))
        operation("Joindre au suivant", C::Join, "joinNext", true, true);
    if (distance(trip->points[part.first].geo, trip->points[part.last].geo) < 2.)
        operation("Commencer la boucle ici", C::SetStart, "startLoopHere", i != part.first && i != part.last);
    auto *routing = menu->addMenu("Routage avant ou après…");
    routingMenu(routing, i);
    menu->addAction(icon("star"), "Ajouter un repère ici…", this, [this, i, selectHere] {
        selectHere();
        editMark(-1, trip->points[i].geo);
    });
    operation("Supprimer ce point", C::Remove, "removeVertex", part.count() > 1);
}

void TracePanel::menuForPart(QMenu *menu, int i) {
    if (!trip || i < 0)
        return;
    auto part = partAt(*trip, i);
    auto add = [&](QString text, C::Type type, QString id, int at, bool preview = false) {
        auto *a = menu->addAction(text, this, [=, this] {
            select(Parts, i);
            perform(C(type, at), preview);
        });
        a->setObjectName(id);
    };
    menu->addSection(QString("Tronçon · %1").arg(km(part.length(*trip))));
    menu->addAction("Voir les points", this, [this, part] { select(Points, part.first, true); });
    menu->addAction("Prolonger au début", this, [this, part] {
        select(Points, part.first);
        begin(Before);
    });
    menu->addAction("Prolonger à la fin", this, [this, part] {
        select(Points, part.last);
        begin(After);
    });
    add("Inverser le tronçon", C::ReversePart, "reversePart", i);
    if (part.first > 0)
        add("Joindre au précédent", C::Join, "joinPrevious", part.first - 1, true);
    if (part.last + 1 < int(trip->points.size()))
        add("Joindre au suivant", C::Join, "joinNext", i, true);
    if (part.last + 1 < int(trip->points.size())) {
        menu->addAction("Calculer le raccord au suivant", this, [this, i] {
            select(Parts, i);
            routeJoin(i);
        });
    }
    if (distance(trip->points[part.first].geo, trip->points[part.last].geo) > .5)
        add("Fermer en ligne droite", C::CloseLoop, "closePart", i, true);
    menu->addAction("Rattacher aux chemins…", this, [this, i] {
        select(Parts, i);
        routeOptions(i, true);
    });
    menu->addAction("Optimiser l’ordre des points…", this, [this, i, part] {
        select(Parts, i);
        optimize(part.first, part.last);
    });
    menu->addAction("Exporter ce tronçon…", this, [this, part] { exportRange(part.first, part.last); })
        ->setObjectName("exportPart");
    if (parts.size() > 1)
        add("Supprimer ce tronçon", C::RemovePart, "removePart", i, true);
}
void TracePanel::menuForSection(QMenu *menu, int i) {
    if (i < 0 || i >= int(sections.size()))
        return;
    auto s = sections[i];
    menu->addSection(
        QString("Section %1 · %2").arg(i + 1).arg(s.mode.isEmpty() ? "Ligne droite" : modeLabel(s.mode)));
    auto *profiles = menu->addMenu("Changer de profil");
    for (int k = 0; k < profile->count(); ++k) {
        auto name = profile->itemData(k).toString();
        profiles->addAction(profile->itemText(k), this, [this, s, name] {
            planMode(name);
            routeSection(s.first, s.last, name, false);
        });
    }
    menu->addAction("Recalculer avec le même profil", this,
                    [this, s] { routeSection(s.first, s.last, s.mode, false); });
    menu->addAction("Optimiser l’ordre des points…", this, [this, s] { optimize(s.first, s.last); });
    menu->addAction("Exporter cette section…", this, [this, s] { exportRange(s.first, s.last); });
    menu->addAction("Supprimer cette section…", this, &TracePanel::deleteSelected)
        ->setEnabled(sections.size() > 1);
}
void TracePanel::exportRange(int a, int b) {
    if (!trip)
        return;
    try {
        auto segment = editTrack(*trip, C(C::Extract, a, b));
        w.exportFile(false, &segment.track);
    } catch (const std::exception &e) {
        message(QString::fromUtf8(e.what()));
    }
}

void TracePanel::menuForMark(QMenu *menu, int index) {
    if (!trip || index < 0 || index >= int(trip->marks.size()))
        return;
    if (unifiedPointer() && !multiple())
        menu->addAction("Passer par ici en gardant le repère", this, [this, index] { visitMark(index); })
            ->setObjectName("visitMark");
    menu->addAction("Modifier le repère…", this, [this, index] {
        select(Marks, index);
        editMark(index);
    });
    menu->addAction("Déplacer le repère", this, [this, index] {
        select(Marks, index);
        begin(MoveMark);
    });
    menu->addAction("Supprimer le repère", this, [this, index] {
        select(Marks, index);
        deleteSelected();
    });
    if (active())
        groupsMenu(menu);
}
void TracePanel::menuForRange(QMenu *menu) {
    menu->addAction("Raccourcir par les chemins    S", this, &TracePanel::shorten)
        ->setObjectName("shortenSelection");
    menu->addAction("Recalculer…", this, [this] { routeOptions(point, false); });
    menu->addAction("Rattacher aux chemins…", this, [this] { routeOptions(point, true); });
    menu->addAction("Filtrer les points GPS…", this, &TracePanel::filter)->setObjectName("filterRange");
    menu->addAction(multiple() ? "Garder ces plages séparément" : "Garder uniquement cette plage", this,
                    [this] { rangeCommand(C::ExtractRanges); });
    menu->addAction("Exporter la sélection…", this, &TracePanel::exportSelection);
    menu->addAction(multiple() ? "Supprimer les plages sans relier" : "Supprimer cette plage", this,
                    &TracePanel::deleteSelected)
        ->setObjectName("deleteRange");
    pasteMenu(menu->addMenu("Copier et coller"));
}
void TracePanel::showMenu(QPoint position, int at) {
    if (!trip || mode != Select)
        return;
    auto *menu = new QMenu(this);
    menu->setObjectName("traceContextMenu");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (tabs->currentIndex() == Points && anchor < 0)
        pointerMenu(menu, point);
    if (tabs->currentIndex() == Marks)
        menuForMark(menu, mark);
    else if (tabs->currentIndex() == Parts)
        menuForPart(menu, point);
    else if (tabs->currentIndex() == Sections)
        menuForSection(menu, sectionIndex());
    else if (anchor >= 0) {
        auto range = selectedRange();
        menu->addSection(multiple() ? QString("%1 plages").arg(ranges.size())
                                    : QString("Plage nº %1 – %2").arg(range.first + 1).arg(range.last + 1));
        menuForRange(menu);
        at = at < 0 ? point : at;
        menuForPoint(menu->addMenu(QString("Actions sur le point nº %1").arg(at + 1)), at);
    } else
        menuForPoint(menu, point);
    menu->popup(position);
}
void TracePanel::contextMenu(QMenu *menu, int index, Geo p, int tag) {
    if (!trip || w.working || w.detached || mode == Preview)
        return;
    if (pendingEdit()) {
        menu->addAction("Annuler l’action", this, [this] { escape(); });
        return;
    }
    if ((active() || unifiedPointer()) && anchor >= 0 && (point != anchor || multiple()) &&
        tabs->currentIndex() == Points) {
        auto range = selectedRange();
        auto *sub =
            menu->addMenu(multiple() ? QString("%1 plages").arg(ranges.size())
                                     : QString("Plage nº %1 – %2").arg(range.first + 1).arg(range.last + 1));
        menuForRange(sub);
    }
    if (tag >= 0)
        menuForMark(menu, tag);
    if (index >= 0) {
        pointerMenu(menu, index);
        menu->addAction(icon("pencil"), QString("Éditer le point nº %1").arg(index + 1), this,
                        [this, index] { select(Points, index); })
            ->setObjectName("inspectVertex");
        auto *sub = menu->addMenu("Actions sur ce point");
        sub->setObjectName("vertexMenu");
        menuForPoint(sub, index);
        menuForPart(menu->addMenu("Actions sur ce tronçon"), index);
        auto at = w.map->pick(p);
        if (at && *at > 0 && *at < int(trip->points.size()) - 1 && *at != std::floor(*at)) {
            int after = int(*at);
            menu->addAction("Insérer un point sur la ligne", this,
                            [this, after, g = tracePoint(*trip, *at).geo] {
                                select(Points, after);
                                C cmd(C::InsertAfter, after);
                                cmd.positions = {g};
                                perform(cmd);
                            })
                ->setObjectName("insertOnLine");
        }
    }
    if (tag < 0)
        menu->addAction(icon("star"), "Créer un repère GPX ici…", this,
                        [this, p] {
                            if (!active())
                                open(true);
                            editMark(-1, p);
                        })
            ->setObjectName("createMark");
}
void TracePanel::actionMenu() {
    auto *menu = new QMenu(this);
    menu->setObjectName("traceActions");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto add = [&](QString title, QString id, auto callback) {
        auto *a = menu->addAction(title, this, callback);
        a->setObjectName(id);
        return a;
    };
    pasteMenu(menu->addMenu("Copier et coller"));
    add("Dessiner un nouveau tronçon", "newPart", [this] { begin(Draw); });
    if (trip) {
        add("Recalculer toute la trace…    Ctrl+Alt+R", "adaptAll", [this] { w.recalculateTrack(); });
        add("Ajouter un GPX à cette trace…", "appendGpx", [this] { appendFile(false); });
        add("Ajouter cette trace à un GPX…", "prependGpx", [this] { appendFile(true); });
        add("Inverser toute la trace", "reverseTrack", [this] { perform(C(C::Reverse), true); });
        add("Filtrer les points GPS…", "filterTrack", [this] { filter(); })->setEnabled(!vacant);
        add("Compléter les altitudes depuis la carte", "fillHeights", [this] {
            fillHeights();
        })->setEnabled(!vacant && w.chart->ready() && w.chart->profile().completable > 0);
        add("Informations de la trace…", "traceProperties", [this] { rename(); });
        groupsMenu(menu);
        auto *display = menu->addMenu("Affichage");
        auto *vertices = display->addAction("Afficher tous les points GPS");
        vertices->setCheckable(true);
        vertices->setChecked(w.map->verticesVisible());
        auto *marks = display->addAction("Repères GPX");
        marks->setCheckable(true);
        marks->setChecked(w.map->marksVisible());
        connect(vertices, &QAction::triggered, this,
                [this](bool on) { w.map->setPointVisibility(on, w.map->marksVisible()); });
        connect(marks, &QAction::triggered, this,
                [this](bool on) { w.map->setPointVisibility(w.map->verticesVisible(), on); });
        menu->addSeparator();
        add("Exporter un GPX simplifié…", "simplifyGpx", [this] { exportSimple(); });
        add("Exporter le GPX complet…", "fullGpx", [this] { w.exportFile(); });
        menu->addSeparator();
        add("Effacer le parcours", "traceClear", [this] { w.clear->click(); });
    }
    menu->popup(tools->mapToGlobal(QPoint(0, tools->height())));
}
} // namespace offroad
