// SPDX-License-Identifier: GPL-3.0-or-later
#include "comparison.h"
#include "historypanel.h"
#include "planner.h"
#include "project.h"
#include "search.h"
#include "style.h"
#include "terrainmanager.h"
#include "tracepanel.h"
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QMessageBox>
#include <QProgressDialog>
#include <QScopedValueRollback>
#include <QSemaphore>
#include <QTabBar>
#include <QTreeWidget>
#include <QtConcurrentRun>

namespace offroad {
namespace {
template <typename F> bool projectTask(QWidget *owner, QString title, F run) {
    std::atomic_bool canceled = false;
    QProgressDialog task(title + "…", "Annuler", 0, 0, owner);
    task.setObjectName("projectProgress");
    task.setWindowTitle("Projet OffRoad");
    task.setMinimumDuration(0);
    QFutureWatcher<QString> watcher;
    QSemaphore complete;
    QObject::connect(&watcher, &QFutureWatcher<QString>::finished, &task, &QDialog::accept);
    watcher.setFuture(QtConcurrent::run([&] {
        QString issue;
        try {
            run([&] { return canceled.load(); });
        } catch (const std::exception &e) {
            issue = QString::fromUtf8(e.what());
        }
        complete.release();
        return issue;
    }));
    if (!complete.tryAcquire(1, 100) && task.exec() != QDialog::Accepted)
        canceled = true;
    auto error = watcher.result();
    if (canceled)
        return false;
    if (!error.isEmpty())
        throw Error(error);
    return true;
}
} // namespace
void Planner::updateWorkspace() {
    if (updatingProject || !comparisonPanel)
        return;
    const bool ready = !live && !working;
    auto title = blocked.empty() ? QString("Projet") : QString("Projet · %1").arg(blocked.size());
    if (useProject && (projectFile.isEmpty() || changes.revision() != projectRevision))
        title += " *";
    projects->setText(title + " ▾");
    projects->setEnabled(ready);
    terrainButton->setEnabled(ready && !selection && !tracePanel->pendingEdit());
    colors->setEnabled(ready);
    compareButton->setEnabled(ready);
    comparisonPanel->schedule();
}
void Planner::colorTrace() {
    if (!result || updatingProject || !map || !colors)
        return;
    auto display = changes.display(changes.document());
    auto mode = TraceColor(colors->currentIndex());
    if (hintTrack.lock() != result || hintMaps.lock() != maps) {
        if (hintStop)
            *hintStop = true;
        hintStop.reset();
        roadHints.clear();
        hintTrack = result;
        hintMaps = maps;
    }
    if (mode != TraceColor::Normal && mode != TraceColor::Slope && !hintStop && maps->routable() &&
        needsRoadHints(*result)) {
        hintStop = std::make_shared<std::atomic_bool>(false);
        auto *job = new QFutureWatcher<std::vector<Segment>>(this);
        connect(job, &QFutureWatcher<std::vector<Segment>>::finished, this, [this, job, flag = hintStop] {
            job->deleteLater();
            if (flag != hintStop || *flag || !result)
                return;
            roadHints = job->result();
            colorTrace();
        });
        job->setFuture(QtConcurrent::run([atlas = maps, track = result, flag = hintStop] {
            try {
                return nearbyAttributes(*track, *atlas, [&] { return flag->load(); });
            } catch (const std::exception &) {
                return std::vector<Segment>{};
            }
        }));
    }
    QString vehicle;
    if (mode == TraceColor::Access) {
        if (tracePanel->active())
            vehicle = tracePanel->profile->currentData().toString();
        else if (selection)
            vehicle = portionOptions.mode;
        if (vehicle.isEmpty() && (!modes.contains(result->mode) || tracePanel->unifiedPointer()) &&
            !result->mixedProfiles)
            vehicle = plan.options.mode;
    }
    map->setTraceStyle(tracePaint(*result, chart->profile(), mode, vehicle, roadHints),
                       documentColor(changes.document(), display.color));
}
void Planner::showComparison(bool show) {
    if (live)
        return;
    compareButton->setChecked(show);
    comparisonPanel->setVisible(show);
    layoutHistory();
    comparisonPanel->refresh();
}
void Planner::addVariant() {
    if (working || live || detached)
        return;
    if (!result && !tracePanel->proposal) {
        map->flash("Ouvrez un GPX ou créez une trace pour conserver une variante.");
        return;
    }
    if ((tracePanel->pendingEdit() && !tracePanel->proposal) || (selection && !proposal.track)) {
        map->flash("Terminez d’abord la saisie ou le calcul de la portion.");
        return;
    }
    syncHistory();
    auto names = changes.names();
    QString name;
    int index = 0;
    do {
        name = QString("Variante %1").arg(++index);
    } while (names.contains(name));
    changes.duplicate(name);
    useProject = true;
    if (tracePanel->proposal)
        tracePanel->apply();
    else if (proposal.track)
        applyProposal(false);
    colorTrace();
    refreshHistory();
    showComparison(true);
    updateButtons();
    map->flash(name + " active · La version précédente reste disponible dans Comparer.");
}
void Planner::openFiles(const QStringList &paths, bool overlay) {
    if (paths.isEmpty())
        return;
    if (live || working)
        throw Error("Terminez le calcul avant l’ouverture.");
    if (paths.size() == 1 && isProject(paths.front())) {
        openProjectFile(paths.front());
        return;
    }
    // Lire le lot avant d'intégrer le premier GPX. Un fichier défectueux
    // laisse ainsi toute la session d'origine et sa sélection intactes.
    std::vector<Track> tracks;
    for (const auto &filename : paths) {
        if (!isGpxFile(filename))
            throw Error("Ouvrez un seul projet ou une liste de GPX.");
        QFile file(filename);
        if (!file.open(QFile::ReadOnly))
            throw Error(file.errorString());
        try {
            tracks.push_back(importGpx(file.read(32 * 1024 * 1024 + 1)));
        } catch (const std::exception &e) {
            throw Error(QFileInfo(filename).fileName() + " · " + QString::fromUtf8(e.what()));
        }
    }
    overlay |= paths.size() > 1;
    auto visible = [this] {
        auto style = changes.display(changes.document());
        style.visible = true;
        changes.setDisplay(changes.document(), style);
    };
    if (overlay && result)
        visible();
    bool pending = modified || selection.has_value();
    int n = 0;
    for (auto &t : tracks) {
        openTrack(std::move(t), paths[n++]);
        if (overlay)
            visible();
    }
    colorTrace();
    if (overlay) {
        useProject = true;
        showComparison(true);
        map->fitAfterLayout(true);
    } else if (pending)
        map->flash("Parcours précédent conservé dans Historique · Ctrl+H");
}
void Planner::chooseOverlay() {
    auto paths = QFileDialog::getOpenFileNames(this, "Ajouter des GPX à comparer", QDir::homePath(),
                                               "Traces GPX (*.gpx *.GPX *.gpw *.GPW)");
    try {
        openFiles(paths, true);
    } catch (const std::exception &e) {
        map->flash(QString::fromUtf8(e.what()));
    }
}
void Planner::showProjects() {
    if (live || working)
        return;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName("projectMenu");
    menu->addSection(projectFile.isEmpty() ? "Projet en mémoire" : QFileInfo(projectFile).fileName());
    menu->addAction("Nouveau projet…", this, &Planner::newProject)->setObjectName("newProject");
    menu->addAction("Ouvrir un projet…    Ctrl+Maj+P", this, &Planner::chooseProject)
        ->setObjectName("openProject");
    menu->addAction("Enregistrer le projet    Ctrl+Alt+P", this, [this] { writeProject(); })
        ->setObjectName("saveProject");
    menu->addAction("Enregistrer le projet sous…", this, [this] { writeProject(true); })
        ->setObjectName("saveProjectAs");
    menu->addSeparator();
    menu->addAction("Ajouter des GPX…    Ctrl+Alt+O", this, &Planner::chooseOverlay);
    menu->addAction("Parcours et variantes    F10", this, [this] { showComparison(true); });
    menu->addAction(tracePanel->proposal || proposal.track ? "Conserver l’aperçu en variante    Ctrl+Maj+D"
                                                           : "Dupliquer en variante    Ctrl+Maj+D",
                    this, &Planner::addVariant)
        ->setEnabled(result || tracePanel->proposal);
    menu->addAction("Cadrer les parcours visibles    Maj+F", map, &MapWidget::fitOverlays);
    menu->addSeparator();
    menu->addAction("Relief hors ligne…    Ctrl+Alt+M", this, &Planner::openRelief);
    menu->addAction(QString("Voies exclues (%1)…    Ctrl+Alt+B").arg(blocked.size()), this,
                    &Planner::manageExclusions)
        ->setObjectName("excludedWays");
    menu->addSeparator();
    menu->addAction("Guide d’utilisation    Maj+F8", this, &Planner::workshopGuide)->setObjectName("guide");
    menu->popup(projects->mapToGlobal(QPoint(0, projects->height())));
}
bool Planner::projectPrompt(bool closing) {
    if (updatingProject)
        return true;
    if (!projectFile.isEmpty() && changes.revision() == projectRevision)
        return true;
    if (!useProject && !result && plan.points.empty() && !changes.canMove(true) &&
        changes.documentCount() == 1 && !tracePanel->pendingEdit())
        return true;
    if (!useProject && closing)
        return true;
    auto text = closing
                    ? "Enregistrer les modifications du projet avant de fermer OffRoad ?"
                    : "Enregistrer le projet actuel avant de remplacer les parcours et leurs historiques ?";
    auto answer = QMessageBox::question(this, "Projet OffRoad", text,
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                        QMessageBox::Save);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && writeProject());
}
void Planner::newProject() {
    if (working || live || !projectPrompt(false))
        return;
    if (tracePanel->active())
        tracePanel->open(false);
    picker->reset();
    changes = EditHistory{};
    blocked.clear();
    map->setExclusions(blocked);
    projectFile.clear();
    projects->setToolTip("Projets, variantes et chemins exclus");
    protectedFiles.clear();
    useProject = false;
    compareButton->setChecked(false);
    comparisonPanel->hide();
    historyButton->setChecked(false);
    historyPanel->hide();
    colors->setCurrentIndex(0);
    layoutHistory();
    replacePlan({});
    changes.sync(snapshot());
    map->flash("Nouveau projet");
}
void Planner::saveProjectFile(const QString &path) {
    if (working || live)
        throw Error("Terminez le calcul avant l’enregistrement.");
    QFileInfo target(path);
    if (target.exists() &&
        (protectedFiles.contains(target.canonicalFilePath()) || !isProject(target.canonicalFilePath())))
        throw Error("Le fichier source est protégé. Choisissez un nom de projet .orqt.");
    syncHistory();
    Project p;
    p.history = changes;
    p.profiles = trailRules;
    p.exclusions = blocked;
    p.sources = protectedFiles.values();
    p.center = unproject(map->view().center);
    p.zoom = map->view().zoom;
    p.graphFraction = graphFraction;
    p.coloring = TraceColor(colors->currentIndex());
    p.editing = tracePanel->active();
    p.portion = bool(selection);
    p.showHistory = historyButton->isChecked();
    p.compare = compareButton->isChecked();
    p.marks = map->marksVisible();
    p.vertices = map->verticesVisible();
    p.preview = tracePanel->proposal;
    if (!projectTask(this, "Enregistrement du projet",
                     [&](const Stop &cancel) { saveProject(path, std::move(p), cancel); })) {
        map->flash("Enregistrement annulé");
        return;
    }
    projectFile = target.absoluteFilePath();
    projectRevision = changes.revision();
    useProject = true;
    projects->setToolTip(projectFile);
    updateWorkspace();
    map->flash("Projet enregistré · " + target.fileName());
}
bool Planner::writeProject(bool saveAs) {
    if (working || live)
        return false;
    auto filename = projectFile;
    if (saveAs || filename.isEmpty()) {
        filename = QFileDialog::getSaveFileName(
            this, "Enregistrer le projet OffRoad",
            filename.isEmpty() ? QDir::homePath() + "/parcours.orqt" : filename, "Projets OffRoad (*.orqt)");
        if (filename.isEmpty())
            return false;
        if (!isProject(filename)) {
            filename += ".orqt";
            if (QFileInfo::exists(filename) &&
                QMessageBox::question(this, "Remplacer le projet ?",
                                      QFileInfo(filename).fileName() + " existe déjà. Le remplacer ?",
                                      QMessageBox::Yes | QMessageBox::Cancel,
                                      QMessageBox::Cancel) != QMessageBox::Yes)
                return false;
        }
    }
    try {
        saveProjectFile(filename);
        return projectFile == QFileInfo(filename).absoluteFilePath() && changes.revision() == projectRevision;
    } catch (const std::exception &e) {
        QMessageBox::warning(this, "Enregistrement impossible", QString::fromUtf8(e.what()));
        return false;
    }
}
void Planner::openProjectFile(const QString &path) {
    if (working || live)
        throw Error("Terminez le calcul avant de changer de projet.");
    Project incoming;
    if (!projectTask(this, "Lecture du projet",
                     [&](const Stop &cancel) { incoming = readProject(path, cancel); })) {
        map->flash("Ouverture annulée");
        return;
    }
    if (!projectPrompt(false))
        return;
    {
        QScopedValueRollback<bool> loading(updatingProject, true);
        picker->reset();
        if (tracePanel->active())
            tracePanel->open(false);
        finishEditing();
        changes = std::move(incoming.history);
        // Les réglages du poste restent prioritaires. Un projet portable
        // fournit les profils qui n’ont pas encore été réglés ici.
        for (auto it = incoming.profiles.cbegin(); it != incoming.profiles.cend(); ++it)
            if (!trailRules.contains(it.key()))
                trailRules.insert(it.key(), it.value());
        blocked = std::move(incoming.exclusions);
        protectedFiles = QSet<QString>(incoming.sources.begin(), incoming.sources.end());
        graphFraction = incoming.graphFraction;
        colors->setCurrentIndex(int(incoming.coloring));
        map->setPointVisibility(incoming.vertices, incoming.marks);
        map->setExclusions(blocked);
        auto state = changes.current().state;
        restoreState(state, false);
        if (incoming.editing) {
            tracePanel->open(true);
            if (incoming.preview) {
                tracePanel->previousMode = tracePanel->mode;
                tracePanel->mode = TracePanel::Preview;
                tracePanel->proposal = std::move(incoming.preview);
            }
        } else if (incoming.portion && result && !result->airLine && !detached)
            toggleEdit();
        tracePanel->automaticHistory = incoming.editing && incoming.showHistory;
        historyButton->setChecked(incoming.showHistory);
        historyPanel->setVisible(incoming.showHistory);
        layoutHistory();
        graphSplit->setSizes(
            {height() - qRound(height() * graphFraction) - 72, qRound(height() * graphFraction)});
        projectFile = QFileInfo(path).absoluteFilePath();
        useProject = true;
        projects->setToolTip(projectFile);
    }
    updateButtons();
    showComparison(incoming.compare);
    colorTrace();
    map->locate(incoming.center, incoming.zoom);
    projectRevision = changes.revision();
    updateWorkspace();
    map->setFocus();
    map->flash("Projet ouvert · " + QFileInfo(path).fileName());
}
void Planner::chooseProject() {
    auto file = QFileDialog::getOpenFileName(this, "Ouvrir un projet OffRoad", QDir::homePath(),
                                             "Projets OffRoad (*.orqt *.ORQT)");
    if (file.isEmpty())
        return;
    try {
        openProjectFile(file);
    } catch (const std::exception &e) {
        QMessageBox::warning(this, "Projet non ouvert", QString::fromUtf8(e.what()));
    }
}
void Planner::openRelief() {
    if (working || live || selection || tracePanel->pendingEdit()) {
        map->flash("Terminez l’édition en cours avant de charger le relief.");
        return;
    }
    Ranges limits;
    if (tracePanel->active() && (tracePanel->anchor >= 0 || !tracePanel->ranges.empty() ||
                                 tracePanel->tabs->currentIndex() == TracePanel::Parts ||
                                 tracePanel->tabs->currentIndex() == TracePanel::Sections))
        limits = tracePanel->selectedRanges();
    auto config = reliefDialog(this, chart->terrainPath(), result.get(), map->view().bounds(), limits);
    if (remember)
        settings.setValue("terrainDirectory", config.directory);
    chart->useTerrain(config.directory);
    chart->setTrack(result, maps);
    tracePanel->sync();
    comparisonPanel->stale();
    if (!config.write)
        return;
    if (!tracePanel->active())
        tracePanel->open(true);
    if (tracePanel->active())
        tracePanel->fillHeights(true, config.replace, std::move(config.ranges));
}
void Planner::refreshExclusions() {
    map->setExclusions(blocked);
    if (selection) {
        invalidatePreview();
        nextSelections.clear();
    }
    if (tracePanel->proposal)
        tracePanel->escape();
    useProject = true;
    changes.markChanged();
    refresh();
}
void Planner::toggleExclusion(WayExclusion way) {
    if (working || live)
        return;
    auto it = std::find_if(blocked.begin(), blocked.end(), [&](const auto &w) { return w.id == way.id; });
    const bool add = it == blocked.end();
    if (add)
        blocked.push_back(way);
    else
        blocked.erase(it);
    refreshExclusions();
    map->flash(way.name + (add ? " exclue des prochains calculs · Ctrl+Alt+B" : " de nouveau disponible"));
}
void Planner::offerExclusion(QMenu *menu, Geo at) {
    if (live || working || !maps->routable() || tracePanel->pendingEdit())
        return;
    double pixel = metresPerUnit(map->view().center.y) / pixels(map->view().zoom);
    auto hit = std::find_if(blocked.begin(), blocked.end(),
                            [&](const WayExclusion &item) { return distance(at, item.point) <= 12 * pixel; });
    std::optional<WayExclusion> candidate;
    if (hit != blocked.end())
        candidate = *hit;
    else {
        quint64 preferred = 0;
        if (result)
            if (auto p = map->pick(at)) {
                for (auto &section : result->sections)
                    if (*p >= section.from && *p <= section.to) {
                        preferred = section.id;
                        break;
                    }
            }
        try {
            candidate = nearestWay(*maps, at, std::clamp(pixel * 13., 4., 42.), preferred);
        } catch (const std::exception &e) {
            map->flash(QString::fromUtf8(e.what()));
            return;
        }
    }
    if (!candidate)
        return;
    auto way = *candidate;
    bool already = std::any_of(blocked.begin(), blocked.end(), [&](auto &v) { return v.id == way.id; });
    auto title =
        (already ? QString("Réautoriser cette voie · ") : QString("Exclure cette voie · ")) + way.name;
    auto *action =
        menu->addAction(icon("route"), title.replace("&", "&&"), this, [this, way] { toggleExclusion(way); });
    action->setObjectName("toggleWay");
    action->setToolTip(QString("Voie OSM %1 · pour tous les profils et les variantes du projet").arg(way.id));
}
void Planner::manageExclusions() {
    if (live || working)
        return;
    QDialog d(this);
    d.setObjectName("blockedDialog");
    d.setWindowTitle("Voies exclues");
    d.resize(710, 405);
    auto *box = new QVBoxLayout(&d);
    box->addWidget(label("Voies exclues du projet", 19, true));
    auto *description =
        label("Clic droit sur une route ou une piste pour l’exclure des prochains calculs. Le tracé déjà "
              "validé reste inchangé. Les exclusions s’appliquent aussi au glissement.",
              14);
    description->setWordWrap(true);
    box->addWidget(description);
    auto *tree = new QTreeWidget;
    tree->setObjectName("blockedTable");
    tree->setHeaderLabels({"Voie", "Identifiant OSM", "Position"});
    tree->setRootIsDecorated(false);
    tree->header()->setSectionResizeMode(QHeaderView::Stretch);
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    box->addWidget(tree, 1);
    auto *line = new QHBoxLayout;
    auto *go = button(" Localiser", "fit", "outline"), *remove = button(" Réautoriser", "check", "outline"),
         *close = button("Fermer", {}, "primary");
    go->setObjectName("showBlocked");
    remove->setObjectName("allowBlocked");
    line->addWidget(go);
    line->addWidget(remove);
    line->addStretch();
    line->addWidget(close);
    box->addLayout(line);
    auto populate = [&] {
        tree->clear();
        for (auto &v : blocked)
            new QTreeWidgetItem(tree, {v.name, QString::number(v.id), v.point.text(6)});
        if (tree->topLevelItemCount())
            tree->setCurrentItem(tree->topLevelItem(0));
        go->setEnabled(!blocked.empty());
        remove->setEnabled(!blocked.empty());
    };
    populate();
    auto locate = [&] {
        int n = tree->indexOfTopLevelItem(tree->currentItem());
        if (n >= 0) {
            map->locate(blocked.at(n).point, 16);
            d.accept();
        }
    };
    connect(go, &QPushButton::clicked, &d, locate);
    connect(tree, &QTreeWidget::itemDoubleClicked, &d, locate);
    connect(remove, &QPushButton::clicked, &d, [&] {
        QSet<quint64> ids;
        for (auto *it : tree->selectedItems())
            ids.insert(it->text(1).toULongLong());
        std::erase_if(blocked, [&](auto &item) { return ids.contains(item.id); });
        refreshExclusions();
        populate();
    });
    connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    d.exec();
}
} // namespace offroad
