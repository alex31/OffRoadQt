// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "basemenu.h"
#include "circuit.h"
#include "comparison.h"
#include "editdesk.h"
#include "historypanel.h"
#include "maps.h"
#include "project.h"
#include "roadbook.h"
#include "search.h"
#include "style.h"
#include "terrain.h"
#include "tracepanel.h"
#include "trailcontrols.h"
#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QtConcurrentRun>

namespace offroad {
std::vector<Geo> Plan::coordinates(bool close) const {
    std::vector<Geo> result;
    for (auto &p : points)
        result.push_back(p.point);
    if (loop && close && result.size() > 1)
        result.push_back(result.front());
    return result;
}
std::optional<Geo> parseCoord(QString text) {
    text = text.simplified();
    if (text.contains(';'))
        text = text.replace(',', '.').replace(';', ',');
    auto values = text.split(QRegularExpression("\\s*,\\s*|\\s+"), Qt::SkipEmptyParts);
    if (values.size() != 2)
        return {};
    bool a = false, b = false;
    Geo p{values[0].toDouble(&a), values[1].toDouble(&b)};
    if (!a || !b || !p.valid())
        return {};
    return p;
}

namespace {
QString vehicleIcon(const QString &mode) {
    if (mode == "bicycle" || mode == "vtt")
        return "bike";
    if (mode == "enduro" || mode == "motorcycle")
        return "motor";
    if (mobileProfile(mode) == "pedestrian")
        return "walk";
    return mode;
}
QFrame *line(bool vertical = false) {
    auto *l = new QFrame;
    if (vertical)
        l->setFixedWidth(1);
    else
        l->setFixedHeight(1);
    l->setStyleSheet("background:" + theme().edge);
    return l;
}
QHBoxLayout *row(int spacing = 6) {
    auto *l = new QHBoxLayout;
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(spacing);
    return l;
}
class CueDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {100, 59}; }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        auto &c = theme();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        QRect r = opt.rect;
        bool selected = opt.state & QStyle::State_Selected;
        bool warn = index.data(Qt::UserRole + 3).toBool();
        QColor accent(warn ? c.caution : c.brand);
        if (selected || (opt.state & QStyle::State_MouseOver)) {
            p->setBrush(QColor(selected ? c.tint : c.low));
            p->setPen(Qt::NoPen);
            p->drawRoundedRect(r.adjusted(0, 1, 0, -1), 8, 8);
        }
        p->translate(r.topLeft());
        int w = r.width();
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(warn ? c.cautionBg : selected ? c.bg : c.low));
        p->drawRoundedRect(QRectF(5, 12, 35, 35), 10, 10);
        QFont arrow("DejaVu Sans");
        arrow.setPixelSize(21);
        p->setFont(arrow);
        p->setPen(accent);
        p->drawText(QRect(5, 12, 35, 35), Qt::AlignCenter, index.data(Qt::UserRole).toString());
        p->setFont(typeface(14, QFont::Bold));
        p->setPen(QColor(c.text));
        QString title = index.data().toString();
        QString detail = index.data(Qt::UserRole + 1).toString();
        QString distance = index.data(Qt::UserRole + 2).toString();
        int max = w - 56 - QFontMetrics(typeface(12, QFont::DemiBold)).horizontalAdvance(distance) - 10;
        p->drawText(QRect(50, 9, max, 20), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(title, Qt::ElideRight, max));
        p->setFont(typeface(12, QFont::DemiBold));
        p->setPen(QColor(c.muted));
        p->drawText(QRect(0, 9, w - 6, 20), Qt::AlignVCenter | Qt::AlignRight, distance);
        p->setFont(typeface(12));
        if (warn)
            p->setPen(accent);
        p->drawText(QRect(50, 29, w - 58, 20), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(detail, Qt::ElideRight, w - 58));
        p->restore();
    }
};
} // namespace

Planner::Planner(Maps atlas, bool saveSettings, bool readRoutingProfiles, QString directory)
    : maps(std::move(atlas)), remember(saveSettings),
      settings(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner") {
    if (directory.isEmpty())
        directory =
            maps->files.empty() ? settings.value("directory").toString() : maps->files.front()->directory;
    mapDirectory = directory.isEmpty() ? QDir::homePath() + "/.OffRoad/maps" : QDir(directory).absolutePath();
    setWindowTitle("OffRoad — Itinéraires hors ligne");
    setAcceptDrops(true);
    setMinimumSize(900, 600);
    auto screen = QGuiApplication::primaryScreen()->availableSize();
    resize(std::max(940, screen.width() - 80), std::max(640, screen.height() - 90));
    auto *root = new QWidget;
    root->setObjectName("panel");
    pages = new QStackedWidget;
    pages->addWidget(root);
    setCentralWidget(pages);
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *bar = header();
    layout->addWidget(bar);
    layout->addWidget(line());
    body = row(0);
    layout->addLayout(body, 1);
    graphSplit = new QSplitter(Qt::Vertical);
    graphSplit->setObjectName("profileSplitter");
    graphSplit->setChildrenCollapsible(false);
    graphSplit->setHandleWidth(5);
    graphSplit->setStyleSheet("QSplitter::handle{background:" + theme().edge +
                              ";} QSplitter::handle:hover{background:" + theme().brand + ";}");
    map = new MapWidget;
    baseMenu = new BaseMapMenu(*map, remember);
    historyPanel = new HistoryPanel(root);
    connect(historyButton, &QPushButton::clicked, this, &Planner::openHistory);
    connect(historyPanel, &HistoryPanel::dismissed, this, &Planner::openHistory);
    connect(historyPanel, &HistoryPanel::step, this, &Planner::history);
    connect(historyPanel, &HistoryPanel::navigate, this, &Planner::navigateHistory);
    connect(historyPanel, &HistoryPanel::remove, this, &Planner::removeHistory);
    connect(historyPanel, &HistoryPanel::highlight, this, &Planner::showHistoryPart);
    connect(historyPanel, &HistoryPanel::resume, this, [this] {
        if (!selection && changes.current().draft && !live && !working)
            toggleEdit();
    });
    chart = new Chart;
    chart->useTerrain(remember ? settings.value("terrainDirectory", defaultTerrainPath()).toString()
                               : defaultTerrainPath());
    mapPanes = new QSplitter(Qt::Horizontal);
    mapPanes->setObjectName("mapPanes");
    mapPanes->setChildrenCollapsible(false);
    mapPanes->setHandleWidth(5);
    mapPanes->addWidget(map);
    graphSplit->addWidget(mapPanes);
    graphSplit->addWidget(chart);
    graphSplit->setStretchFactor(0, 1);
    map->setMinimumHeight(190);
    connect(graphSplit, &QSplitter::splitterMoved, this, [this] {
        if (height() > 0 && chart->isVisible())
            graphFraction = std::clamp(chart->height() / double(height()), .10, .48);
    });
    panel = side();
    tracePanel = new TracePanel(*this, root);
    comparisonPanel = new ComparisonPanel(*this, root);
    layout->addWidget(comparisonPanel);
    layout->insertWidget(2, tracePanel->desk->toolbar());
    connect(traceButton, &QPushButton::clicked, tracePanel, &TracePanel::open);
    connect(chart, &Chart::profileChanged, this, [this] {
        const auto &profile = chart->profile();
        QString text = "—";
        if (profile.covered > 0) {
            text = QString::number(qRound(profile.up)) + " m";
            if (profile.estimated)
                text.prepend("≈ ");
            if (profile.partial())
                text += "*";
        }
        ascent->setText(text);
        QString detail = "Somme brute des montées.";
        if (profile.fromTerrain)
            detail += QString(" %1 points sur le MNT IGN.").arg(profile.fromTerrain);
        if (profile.estimated > profile.fromTerrain)
            detail += " ≈ Altitudes complétées d’après les chemins de la carte.";
        if (profile.partial())
            detail += " * Altitudes partielles.";
        ascent->setToolTip(detail);
        colorTrace();
    });
    body->addWidget(panel);
    body->addWidget(tracePanel);
    body->addWidget(line(true));
    body->addWidget(graphSplit, 1);
    rightDock = new QScrollArea;
    rightDock->setObjectName("editDock");
    rightDock->setWidgetResizable(true);
    rightDock->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rightDock->setFrameShape(QFrame::NoFrame);
    auto *stack = new QWidget;
    stack->setObjectName("panel");
    rightDock->setWidget(stack);
    auto *rightLayout = new QVBoxLayout(stack);
    rightLayout->setSizeConstraint(QLayout::SetMinimumSize);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addWidget(tracePanel->desk->inspector());
    trailPanel = new TrailPanel(stack);
    rightLayout->addWidget(trailPanel);
    connect(trailPanel, &TrailPanel::profileSelected, this, [this](const QString &name) {
        if (!working && !live && !tracePanel->proposal) {
            selectMode(name, false);
            map->setFocus();
        }
    });
    connect(trailPanel, &TrailPanel::rulesChanged, this,
            [this] { setTrailRules(trailPanel->mode(), trailPanel->value()); });
    connect(trailPanel, &TrailPanel::recalculate, this, &Planner::recalculateTrack);
    rightLayout->addWidget(historyPanel, 1);
    rightSpace = new QWidget;
    rightLayout->addWidget(rightSpace, 1);
    body->addWidget(rightDock);
    rightDock->hide();
    suggestions = new QListWidget(root);
    suggestions->setObjectName("suggestions");
    suggestions->setStyleSheet("QListWidget {border:1px solid " + theme().edge +
                               "; border-radius:10px; padding:6px;}"
                               "QListWidget::item {height:29px; padding:3px 8px;}");
    suggestions->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    suggestions->setFocusPolicy(Qt::NoFocus);
    suggestions->hide();
    floating(suggestions);
    picker = new PlacePicker(*this, layout);
    search->installEventFilter(this);
    typing.setSingleShot(true);
    typing.setInterval(165);
    connect(search, &QLineEdit::textEdited, this, [this] {
        picker->cancelQuery();
        suggestions->hide();
        typing.start();
    });
    connect(&typing, &QTimer::timeout, this, [this] { picker->local(); });
    connect(suggestions, &QListWidget::itemClicked, this,
            [this](auto *item) { picker->choose(suggestions->row(item)); });
    map->setMaps(maps);
    if (remember) {
        graphFraction = std::clamp(settings.value("profileFraction", .19).toDouble(), .10, .48);
        if (settings.contains("geometry"))
            restoreGeometry(settings.value("geometry").toByteArray());
        else if (screen.width() >= 1550 && screen.height() >= 1000)
            setWindowState(windowState() | Qt::WindowMaximized);
        auto mode = settings.value("mode").toString();
        if (modes.contains(mode))
            plan.options.mode = mode;
        plan.options.avoidFords = settings.value("fords", false).toBool();
        map->setTrails(settings.value("trails", true).toBool());
        map->setTrailScale(trailScale(settings.value("trailScale").toString()));
        if (auto g = parseCoord(settings.value("center").toString()))
            map->locate(*g, settings.value("zoom", 14).toDouble());
        for (auto &s : settings.value("favourites").toStringList())
            if (auto g = parseCoord(s.section('|', 0, 0)))
                favourites.push_back({*g, s.section('|', 1)});
    }
    if (remember || readRoutingProfiles)
        for (const auto &name : modes) {
            const auto key = "chemins/" + name;
            if (settings.contains(key))
                trailRules.insert(name, TrailRules::load(settings.value(key).toStringList()));
        }
    connect(map, &MapWidget::exclusionMenu, this, &Planner::offerExclusion);
    connect(map, &MapWidget::pullStarted, this, &Planner::startDrag);
    connect(map, &MapWidget::pullTarget, this, [this](Geo p, bool release) {
        if (live)
            live->move(p, release);
    });
    connect(map, &MapWidget::pullCanceled, this, &Planner::cancelDrag);
    connect(map, &MapWidget::editRequested, this, &Planner::toggleEdit);
    connect(map, &MapWidget::trailRulesRequested, this, &Planner::chooseTrailRules);
    connect(map, &MapWidget::boundaryRequested, this, [this](double at, bool first) {
        if (!selection)
            toggleEdit();
        if (selection)
            setBoundary(at, first ? 0 : 1);
    });
    connect(map, &MapWidget::clicked, this, &Planner::pickPoint);
    connect(map, &MapWidget::pointRequested, this, [this](Geo p, int type) { add(p, type); });
    connect(map, &MapWidget::favourite, this, &Planner::pinFavourite);
    connect(map, &MapWidget::moved, this, [this](int i, Geo p) {
        if (selection) {
            moveHandle(i, p);
            return;
        }
        if (i >= 0 && i < int(plan.points.size())) {
            auto d = plan;
            d.points[i] = {p, {}};
            change(std::move(d));
        }
    });
    connect(map, &MapWidget::removed, this, &Planner::remove);
    connect(chart, &Chart::hoverPoint, this, [this](int i) { map->showPoint(i); });
    connect(chart, &Chart::rangePoint, this, [this](int i) {
        if (tracePanel->active() || tracePanel->unifiedPointer())
            tracePanel->selectOnChart(i, true);
        else
            emit chart->selectedPoint(i);
    });
    connect(chart, &Chart::rangeSelected, this, [this](int a, int b) {
        if (tracePanel->active() || tracePanel->unifiedPointer())
            tracePanel->selectRange(a, b, false);
    });
    connect(chart, &Chart::selectedPoint, this, [this](int i) {
        if (!result)
            return;
        if (tracePanel->active() || tracePanel->unifiedPointer()) {
            tracePanel->selectOnChart(i);
            return;
        }
        if (selection) {
            setBoundary(i, armed >= 0 ? armed : selection->start < 0 ? 0 : 1);
            return;
        }
        auto &cues = result->cues;
        auto it = std::min_element(cues.begin(), cues.end(), [&](auto &a, auto &b) {
            return std::abs(result->points[a.point].metres - result->points[i].metres) <
                   std::abs(result->points[b.point].metres - result->points[i].metres);
        });
        directions->setCurrentRow(int(it - cues.begin()));
        map->showPoint(i, true);
    });
    connect(&worker, &QFutureWatcher<Calculation>::finished, this, [this] {
        working = false;
        if (queued) {
            queued = false;
            calculate();
            return;
        }
        updateButtons();
        if (stop && *stop) {
            if (selection)
                refresh();
            return;
        }
        auto response = worker.result();
        if (!response.track) {
            auto message = response.error;
            if ((selection ? portionOptions : plan.options).paths != TrailRules{})
                message += " Vérifiez aussi les catégories dans Chemins autorisés.";
            warn(message);
            return;
        }
        if (response.detour) {
            if (!selection)
                return;
            proposal = std::move(response);
            nextSelections.clear();
            refresh();
        } else {
            bool recalculated = bool(result);
            syncHistory();
            modified = modified || retained;
            retained = retained || modified;
            detached = false;
            showTrack(response.track);
            if (plan.loop)
                map->flash("Boucle fermée · aucun tronçon repris");
            changes.record(snapshot(), HistoryEntry::CalculationResult,
                           (recalculated ? "Recalcul complet · " : "Calcul · ") +
                               modeLabel(plan.options.mode),
                           km(result->length()));
            updateButtons();
        }
        emit calculated();
    });
    shortcuts();
    refresh();
    changes.sync(snapshot());
    if (!maps->warnings.isEmpty())
        map->flash(maps->warnings.join(" · "));
}
Planner::~Planner() {
    // QWidget désactive la fenêtre après la destruction des membres de Planner.
    // Détacher le geste avant que la carte ne reçoive cette désactivation.
    cancelDrag();
    if (stop)
        *stop = true;
    search->removeEventFilter(this);
    map->removeEventFilter(tracePanel);
    tracePanel->cancelRemoval();
    tracePanel->list->removeEventFilter(tracePanel);
    tracePanel->list->viewport()->removeEventFilter(tracePanel);
    qApp->disconnect(tracePanel->desk);
    if (hintStop)
        *hintStop = true;
}
void Planner::closeEvent(QCloseEvent *event) {
    cancelDrag();
    if (useProject ? !projectPrompt(true) : !confirmClose()) {
        event->ignore();
        return;
    }
    auto other = changes.otherUnsaved();
    if (!useProject && !other.isEmpty() &&
        QMessageBox::question(
            this, "Autres parcours modifiés",
            "Ces parcours contiennent des modifications non exportées.\n" + other.join("\n") +
                "\n\nRetrouvez-les dans Historique (Ctrl+H). Fermer OffRoad sans les exporter ?",
            QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Close) {
        event->ignore();
        return;
    }
    if (remember) {
        settings.setValue("geometry", map->isMapOnly() ? workspace.geometry : saveGeometry());
        settings.setValue("profileFraction", graphFraction);
        settings.setValue("mode", plan.options.mode);
        settings.setValue("fords", plan.options.avoidFords);
        settings.setValue("center", unproject(map->view().center).text(7));
        settings.setValue("zoom", map->view().zoom);
        settings.setValue("trails", map->view().trails);
        settings.setValue("trailScale", trailGroup(map->view().scale).key);
        QStringList list;
        for (auto &s : favourites)
            list << s.point.text(7) + "|" + s.name;
        settings.setValue("favourites", list);
    }
    if (stop)
        *stop = true;
    QMainWindow::closeEvent(event);
}

QWidget *Planner::header() {
    auto *header = new QWidget;
    header->setObjectName("header");
    header->setFixedHeight(68);
    auto *layout = new QHBoxLayout(header);
    layout->setContentsMargins(22, 0, 18, 0);
    layout->setSpacing(9);
    auto *logo = label({});
    logo->setPixmap(icon("logo").pixmap(QSize(37, 37), devicePixelRatioF()));
    auto *name = label("OffRoad", 24, true);
    name->setToolTip("OffRoad en C++ et Qt 6 · Cartes OsmAnd hors ligne");
    layout->addWidget(logo);
    layout->addWidget(name);
    layout->addSpacing(25);
    search = new QLineEdit;
    search->setObjectName("search");
    search->setFont(typeface(14));
    search->setPlaceholderText("Lieu ou coordonnées");
    search->setToolTip(
        "Ctrl+K · Lieu, adresse ou latitude, longitude\nMaj+Entrée · Monde via Photon / OpenStreetMap");
    search->addAction(icon("search", theme().muted), QLineEdit::LeadingPosition);
    search->setClearButtonEnabled(true);
    search->setMaxLength(160);
    search->setFixedHeight(40);
    search->setMinimumWidth(215);
    search->setMaximumWidth(440);
    layout->addWidget(search, 2);
    auto *stars = button({}, "star", "tool", "Favoris");
    stars->setObjectName("favourites");
    connect(stars, &QPushButton::clicked, this, [this, stars] { placesMenu(stars); });
    layout->addWidget(stars);
    layout->addStretch(1);
    auto *open = button(" Ouvrir", "open", "plain", "Ouvrir un GPX · Ctrl+O");
    traceButton =
        button(" Détails", "pencil", "plain", "Afficher ou replier les détails du parcours · Ctrl+T");
    traceButton->setObjectName("traceTools");
    traceButton->setCheckable(true);
    historyButton = button(" Historique", "history", "plain", "Historique de la session · Ctrl+H");
    historyButton->setObjectName("history");
    historyButton->setCheckable(true);
    open->setObjectName("open");
    save = button(" Exporter GPX", "export", "outline", "Exporter le parcours GPX · Ctrl+S");
    save->setObjectName("save");
    book = button(" Roadbook", "book", "primary", "Roadbook, PDF et impression · Ctrl+B");
    book->setObjectName("book");
    projects = button("Projet ▾", {}, "plain", "Projets, variantes et chemins exclus");
    projects->setObjectName("projects");
    compareButton = button(" Comparer", "layers", "plain", "Parcours et variantes · F10");
    compareButton->setCheckable(true);
    compareButton->setObjectName("showComparison");
    terrainButton = button(" Relief", "mountain", "plain", "Modèle de terrain IGN hors ligne · Ctrl+Alt+M");
    terrainButton->setObjectName("terrainButton");
    colors = new QComboBox;
    colors->setObjectName("traceColor");
    colors->addItems({"Couleur unie", "Pente", "Niveau VTT", "Revêtement", "Accès"});
    colors->setToolTip("Colorer la trace active · Ctrl+Alt+C pour parcourir les modes");
    colors->setAccessibleName("Coloration de la trace");
    colors->setFont(typeface(14, QFont::DemiBold));
    colors->setFixedWidth(152);
    colors->setMinimumHeight(36);
    colors->setStyleSheet(
        QString("QComboBox{background:%1;color:%2;border:1px solid %3;border-radius:7px;padding:5px 8px;}")
            .arg(theme().low, theme().text, theme().edge));
    for (auto *b : {projects, compareButton, terrainButton})
        b->setVisible(width() >= 1490);
    colors->setVisible(width() >= 1490);
    layout->addWidget(projects);
    layout->addWidget(compareButton);
    layout->addWidget(terrainButton);
    layout->addWidget(colors);
    layout->addWidget(traceButton);
    layout->addWidget(historyButton);
    connect(projects, &QPushButton::clicked, this, &Planner::showProjects);
    connect(compareButton, &QPushButton::clicked, this, &Planner::showComparison);
    connect(terrainButton, &QPushButton::clicked, this, &Planner::openRelief);
    connect(colors, &QComboBox::currentIndexChanged, this, [this] {
        if (!updatingProject && map && chart) {
            colorTrace();
            if (useProject) {
                changes.markChanged();
                updateWorkspace();
            }
        }
    });
    layout->addWidget(open);
    layout->addWidget(save);
    layout->addWidget(book);
    fullScreenButton =
        button({}, "fullScreen", "tool", "Plein écran · F11\nCarte seule · Maj+F11 ou Maj+clic");
    fullScreenButton->setObjectName("fullScreen");
    layout->addWidget(fullScreenButton);
    connect(fullScreenButton, &QPushButton::clicked, this, [this] {
        if (QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier))
            toggleMapOnly();
        else
            toggleFullScreen();
    });
    connect(open, &QPushButton::clicked, this, &Planner::chooseFile);
    connect(save, &QPushButton::clicked, this, [this] { exportFile(); });
    connect(book, &QPushButton::clicked, this, [this] {
        if (result) {
            syncHistory();
            roadbook(this, *result, notes);
            changes.record(snapshot(), HistoryEntry::Notes, "Notes du roadbook");
            updateButtons();
        }
    });
    return header;
}
QWidget *Planner::side() {
    auto *side = new QWidget;
    side->setObjectName("panel");
    side->setFixedWidth(358);
    auto *l = new QVBoxLayout(side);
    l->setContentsMargins(19, 17, 19, 12);
    l->setSpacing(10);
    auto *heading = row(1);
    sectionTitle = label("Itinéraire", 22, true);
    forward = button({}, "redo", "tool", "Rétablir la modification · Ctrl+Maj+Z");
    forward->setObjectName("redo");
    back = button({}, "undo", "tool", "Annuler la dernière modification · Ctrl+Z");
    swap = button({}, "swap", "tool", "Inverser le parcours");
    clear = button({}, "trash", "tool", "Effacer le parcours");
    clear->setObjectName("clear");
    swap->setObjectName("reverse");
    back->setObjectName("undo");
    heading->addWidget(sectionTitle);
    heading->addStretch();
    heading->addWidget(back);
    heading->addWidget(forward);
    heading->addWidget(swap);
    heading->addWidget(clear);
    l->addLayout(heading);
    auto *modeBar = new QWidget;
    modeBar->setObjectName("modeBar");
    modeBar->setStyleSheet("QWidget#modeBar {border-radius:10px;background:" + theme().low + ";}");
    auto *lineModes = new QHBoxLayout(modeBar);
    lineModes->setContentsMargins(4, 4, 4, 4);
    lineModes->setSpacing(2);
    vtt = button(" VTT", "bike", "mode", "VTT · F6");
    motor = button(" Moto", "motor", "mode", "Moto · trail et enduro · F7");
    hiking = button(" Rando", "walk", "mode", "Rando pédestre · Maj+F3");
    other = button("Autres ▾", "", "mode", "Autres profils · F1 à F5");
    for (auto *b : {vtt, motor, hiking, other}) {
        b->setCheckable(true);
        b->setFixedHeight(36);
        lineModes->addWidget(b, 1);
    }
    vtt->setObjectName("vtt");
    motor->setObjectName("enduro");
    hiking->setObjectName("rando");
    connect(hiking, &QPushButton::clicked, this, [this] { selectMode("rando", true); });
    other->setObjectName("modes");
    connect(vtt, &QPushButton::clicked, this, [this] { selectMode("vtt", true); });
    connect(motor, &QPushButton::clicked, this, [this] { selectMode("enduro", true); });
    auto *menu = new QMenu(other);
    for (int i = 0; i < 5; ++i) {
        auto mode = modes[i];
        menu->addAction(icon(vehicleIcon(mode)), modeLabel(mode) + "    F" + QString::number(i + 1), this,
                        [this, mode] { selectMode(mode, true); });
    }
    other->setMenu(menu);
    l->addWidget(modeBar);
    waypoints = new QScrollArea;
    waypoints->setObjectName("waypoints");
    waypoints->setWidgetResizable(true);
    waypoints->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *container = new QWidget;
    container->setObjectName("panel");
    rows = new QVBoxLayout(container);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    waypoints->setWidget(container);
    l->addWidget(waypoints);
    setupEditor(l);
    auto *actions = row();
    loop = button(
        " Boucle", "loop", "plain",
        "Boucle sans aller-retour · Ctrl+L · Les carrefours peuvent être communs à plusieurs boucles.");
    loop->setCheckable(true);
    loop->setObjectName("loop");
    adjust = button(" Options", "settings", "plain", "Paramètres du calcul");
    adjust->setObjectName("options");
    connect(loop, &QPushButton::clicked, this, &Planner::toggleLoop);
    connect(adjust, &QPushButton::clicked, this, &Planner::settingMenu);
    actions->addWidget(loop);
    actions->addWidget(resetSelection);
    actions->addStretch();
    actions->addWidget(adjust);
    l->addLayout(actions);
    go = button(" Calculer l’itinéraire", "route", "primary", "Lancer le calcul hors ligne · Ctrl+Entrée");
    go->setObjectName("calculate");
    go->setFixedHeight(44);
    go->setFont(typeface(15, QFont::Bold));
    connect(go, &QPushButton::clicked, this, [this] {
        if (working) {
            queued = false;
            *stop = true;
            return;
        }
        calculate();
    });
    l->addWidget(go);
    l->addWidget(applyEdit);
    l->addWidget(comparison, 1);
    l->addWidget(cancelEdit);
    notice = label({}, 13, false, theme().caution);
    notice->setObjectName("warning");
    notice->setWordWrap(true);
    notice->setStyleSheet("background:" + theme().cautionBg + ";color:" + theme().caution +
                          ";padding:8px;border-radius:7px;");
    notice->hide();
    l->addWidget(notice);
    stats = new QWidget;
    auto *summary = new QVBoxLayout(stats);
    summary->setContentsMargins(0, 4, 0, 0);
    summary->setSpacing(7);
    auto *numbers = row(3);
    auto metric = [&](QString text) {
        auto *box = new QVBoxLayout;
        box->setSpacing(1);
        auto *num = label("—", 19, true);
        box->addWidget(label(text, 12, false, theme().muted));
        box->addWidget(num);
        numbers->addLayout(box, 1);
        return num;
    };
    length = metric("Distance");
    ascent = metric("Dénivelé +");
    time = metric("Durée estimée");
    summary->addLayout(numbers);
    surfaceInfo = label({}, 12, false, theme().muted);
    summary->addWidget(surfaceInfo);
    summary->addSpacing(4);
    summary->addWidget(line());
    l->addWidget(stats);
    directions = new QListWidget;
    directions->setObjectName("directions");
    directions->setMinimumSize(32, 16);
    directions->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    directions->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    directions->setItemDelegate(new CueDelegate(directions));
    connect(directions, &QListWidget::currentRowChanged, this, &Planner::jump);
    l->addWidget(directions, 1);
    guide = emptyState();
    l->addWidget(guide, 1);
    l->addWidget(line());
    auto *bottom = row(4);
    catalogue = button("Cartes", "map", "action", "Cartes locales et fonds du lieu recherché · Ctrl+G");
    catalogue->setObjectName("maps");
    connect(catalogue, &QPushButton::clicked, this, &Planner::manageMaps);
    bottom->addWidget(catalogue);
    bottom->addStretch();
    auto *status = label("●   Calcul local", 12, true, theme().brand);
    status->setToolTip("Le routage utilise les cartes OBF de ce poste, quel que soit le fond affiché.");
    bottom->addWidget(status);
    bottom->addSpacing(6);
    l->addLayout(bottom);
    connect(clear, &QPushButton::clicked, this, [this] {
        Plan empty;
        empty.options = plan.options;
        syncHistory();
        replacePlan(empty);
        changes.record(snapshot(), HistoryEntry::Clear, "Effacer le parcours");
        updateButtons();
    });
    connect(swap, &QPushButton::clicked, this, [this] {
        Plan d = plan;
        std::reverse(d.points.begin() + (d.loop ? 1 : 0), d.points.end());
        change(d);
    });
    connect(back, &QPushButton::clicked, this, [this] { history(true); });
    connect(forward, &QPushButton::clicked, this, [this] { history(false); });
    return side;
}
QWidget *Planner::emptyState() {
    auto *box = new QWidget;
    auto *l = new QVBoxLayout(box);
    l->setContentsMargins(2, 8, 2, 2);
    l->setSpacing(10);
    l->addWidget(line());
    l->addSpacing(4);
    l->addWidget(label("Sur la carte", 15, true));
    auto hint = [&](QString pic, QString text) {
        auto *r = row(11);
        auto *i = label({});
        i->setPixmap(icon(pic, theme().brand).pixmap(QSize(19, 19), devicePixelRatioF()));
        auto *v = label(text, 13, false, theme().muted);
        v->setWordWrap(true);
        r->addWidget(i);
        r->addWidget(v, 1);
        l->addLayout(r);
    };
    hint("pin", "Cliquez pour placer le départ, puis l’arrivée. Chaque clic suivant ajoute une étape.");
    hint("route", "Faites glisser un repère pour le déplacer. Un clic droit donne accès aux autres actions.");
    auto *example = button(" Autour de Foix", "mountain", "action");
    example->setObjectName("foix");
    connect(example, &QPushButton::clicked, this, [this] { map->locate({42.940, 1.598}, 13); });
    auto *lac = button(" Lac du Salagou", "mountain", "action");
    connect(lac, &QPushButton::clicked, this, [this] { map->locate({43.659, 3.368}, 14); });
    auto *spots = row(3);
    spots->addWidget(example);
    spots->addWidget(lac);
    spots->addStretch();
    l->addLayout(spots);
    l->addStretch();
    return box;
}

void Planner::toggleMapOnly() {
    if (live || map->gestureInProgress()) {
        map->flash("Relâchez la souris pour changer de vue.");
        return;
    }
    if (!map->isMapOnly()) {
        // La page de travail garde ses panneaux, sa sélection et ses
        // séparateurs. La même carte reste dans la même fenêtre OpenGL.
        workspace = {windowState(),       saveGeometry(), size(), mapPanes->sizes(),
                     graphSplit->sizes(), focusWidget(),  {}};
        typing.stop();
        suggestions->hide();
        if (auto *viewer = findChild<QWidget *>("ignViewer");
            viewer && viewer->isWindow() && viewer->isVisible()) {
            workspace.viewer = viewer;
            viewer->hide();
        }
        map->setMapOnly(true);
        tracePanel->pointerBar->hide();
        pages->addWidget(map);
        pages->setCurrentWidget(map);
        if (!isFullScreen())
            setWindowState(windowState() | Qt::WindowFullScreen);
        map->setFocus();
        return;
    }
    if (!workspace.windowState.testFlag(Qt::WindowFullScreen))
        setWindowState(workspace.windowState);
    pages->removeWidget(map);
    mapPanes->insertWidget(0, map);
    map->show();
    map->setMapOnly(false);
    restoreMapSplitters();
    tracePanel->syncPointer();
    refreshHistory();
    if (workspace.viewer)
        workspace.viewer->show();
    if (workspace.focus && workspace.focus->isVisible() && workspace.focus->isEnabled())
        workspace.focus->setFocus();
    else
        map->setFocus();
}

void Planner::restoreMapSplitters() {
    // Sous Wayland la taille demandée peut n'arriver qu'après la
    // réapparition des volets. Restaurer les pixels une fois cette taille reçue.
    if (map->isMapOnly() || workspace.size != size())
        return;
    graphSplit->setSizes(workspace.profile);
    mapPanes->setSizes(workspace.panes);
    workspace.size = {};
}

void Planner::toggleFullScreen() {
    if (map->isMapOnly()) {
        toggleMapOnly();
        return;
    }
    if (isFullScreen()) {
        if (wasMaximized)
            showMaximized();
        else
            showNormal();
    } else {
        wasMaximized = isMaximized();
        // Conserver l'état maximisé lors de l'entrée en plein écran sous KWin.
        setWindowState(windowState() | Qt::WindowFullScreen);
    }
    fullScreenButton->setIcon(icon(isFullScreen() ? "restoreScreen" : "fullScreen"));
    fullScreenButton->setToolTip(
        QString(isFullScreen() ? "Quitter le plein écran · F11" : "Plein écran · F11") +
        "\nCarte seule · Maj+F11 ou Maj+clic");
}
void Planner::shortcuts() {
    auto key = [&](QKeySequence sequence, auto action) {
        auto *k = new QShortcut(sequence, this);
        connect(k, &QShortcut::activated, this, action);
        return k;
    };
    // Une commande qui demande un panneau doit pouvoir lui donner le focus.
    auto panelKey = [&](QKeySequence sequence, auto action) {
        key(sequence, [this, action] {
            if (map->isMapOnly())
                toggleMapOnly();
            if (!map->isMapOnly())
                action();
        });
    };
    panelKey(QKeySequence::Open, [this] { chooseFile(); });
    key(QKeySequence("Shift+F8"), [this] { workshopGuide(); });
    panelKey(QKeySequence("F10"), [this] { showComparison(comparisonPanel->isHidden()); });
    panelKey(QKeySequence("Ctrl+Alt+O"), [this] { chooseOverlay(); });
    panelKey(QKeySequence("Ctrl+Shift+D"), [this] { addVariant(); });
    key(QKeySequence("Ctrl+Alt+P"), [this] { writeProject(); });
    panelKey(QKeySequence("Ctrl+Shift+P"), [this] { chooseProject(); });
    panelKey(QKeySequence("Ctrl+Alt+R"), [this] { recalculateTrack(); });
    key(QKeySequence("Ctrl+Alt+M"), [this] { openRelief(); });
    key(QKeySequence("Ctrl+Alt+C"),
        [this] { colors->setCurrentIndex((colors->currentIndex() + 1) % colors->count()); });
    key(QKeySequence("Ctrl+Alt+B"), [this] { manageExclusions(); });
    key(QKeySequence("Shift+F"), [this] {
        if (!live)
            map->fitOverlays();
    });
    key(QKeySequence::Save, [this] { save->click(); });
    key(QKeySequence("Ctrl+Shift+S"), [this] {
        if (save->isEnabled())
            exportFile(true);
    });
    key(QKeySequence::Print, [this] { book->click(); });
    key(QKeySequence::Quit, [this] { close(); });
    key(QKeySequence(Qt::Key_F11), [this] { toggleFullScreen(); })->setAutoRepeat(false);
    key(QKeySequence("Shift+F11"), [this] { toggleMapOnly(); })->setAutoRepeat(false);
    key(QKeySequence("Shift+A"), [this] { map->toggleTraceOpacity(); })->setAutoRepeat(false);
    panelKey(QKeySequence("Ctrl+H"), [this] { openHistory(); });
    panelKey(QKeySequence("Ctrl+T"), [this] { traceButton->click(); });
    key(QKeySequence::Undo, [this] {
        if (live)
            cancelDrag();
        else
            back->click();
    });
    key(QKeySequence("Ctrl+Shift+Z"), [this] { forward->click(); });
    key(QKeySequence("Ctrl+Y"), [this] { forward->click(); });
    panelKey(QKeySequence("Ctrl+E"), [this] { toggleEdit(); });
    key(QKeySequence(Qt::Key_Escape), [this] {
        if (live) {
            cancelDrag();
            return;
        }
        if (map->isMapOnly()) {
            toggleMapOnly();
            return;
        }
        if (map->selectingRectangle()) {
            map->cancelPointDrag();
            return;
        }
        if (map->closeLegend())
            return;
        if ((tracePanel->active() || tracePanel->unifiedPointer()) && tracePanel->escape())
            return;
        if (historyPanel->isVisible()) {
            openHistory();
            return;
        }
        if (search->hasFocus()) {
            focusSearch();
            suggestions->hide();
            map->setFocus();
        } else if (selection)
            toggleEdit();
    })->setAutoRepeat(false);
    panelKey(QKeySequence::Find, [this] { focusSearch(); });
    panelKey(QKeySequence("Ctrl+K"), [this] { focusSearch(); });
    key(QKeySequence("Ctrl+G"), [this] { manageMaps(); });
    panelKey(QKeySequence("Ctrl+Alt+F"), [this] {
        if (!live)
            baseMenu->showMenu();
    });
    key(QKeySequence("F12"), [this] {
        if (!live)
            baseMenu->previous();
    });
    key(QKeySequence("Ctrl+L"), [this] {
        if (!tracePanel->active())
            toggleLoop();
    });
    panelKey(QKeySequence("Ctrl+Shift+L"), [this] {
        if (!live)
            map->toggleLegend();
    });
    key(QKeySequence("Ctrl+B"), [this] { book->click(); });
    key(QKeySequence("Ctrl+Return"), [this] {
        if (tracePanel->active())
            tracePanel->confirmAction();
        else
            go->click();
    });
    key(QKeySequence("F"), [this] {
        if (!live)
            map->fit();
    });
    key(QKeySequence("Shift+F3"), [this] { selectMode("rando", true); });
    for (int i = 0; i < 7; ++i)
        key(QKeySequence(int(Qt::Key_F1) + i), [this, i] {
            // F2 est réservé aux propriétés dans l'éditeur de points.
            if (i == 1 && tracePanel->desktop)
                tracePanel->editDetails();
            else
                selectMode(modes[i], true);
        });
}
void Planner::setPlan(Plan draft) {
    syncHistory();
    replacePlan(std::move(draft));
    changes.open(snapshot(), "Nouveau parcours");
    updateButtons();
}
void Planner::replacePlan(Plan draft) {
    if (stop)
        *stop = true;
    queued = false;
    finishEditing();
    retained = detached = modified = false;
    sourceFile.clear();
    plan = std::move(draft);
    edit = -1;
    search->setPlaceholderText("Lieu ou coordonnées");
    if (plan.points.size() != 1)
        plan.arrivalFirst = false;
    if (plan.points.empty())
        plan.loop = false;
    result.reset();
    setWindowModified(false);
    setWindowTitle("OffRoad — Itinéraires hors ligne");
    notes.clear();
    problem.clear();
    directions->clear();
    map->setTrack({});
    chart->setTrack({});
    refresh();
}
void Planner::change(Plan p) {
    cancelDrag();
    if (p == plan) {
        edit = -1;
        refresh();
        return;
    }
    syncHistory();
    const bool settingsOnly = retained && result && plan.points == p.points && plan.loop == p.loop;
    QString title;
    if (p.loop != plan.loop)
        title = p.loop ? "Fermer la boucle" : "Ouvrir la boucle";
    else if (p.points.size() > plan.points.size())
        title = plan.points.empty()       ? "Placer le départ"
                : plan.points.size() == 1 ? "Placer l’arrivée"
                                          : "Ajouter une étape";
    else if (p.points.size() < plan.points.size())
        title = "Retirer une étape";
    else if (p.points != plan.points)
        title = std::equal(p.points.begin(), p.points.end(), plan.points.rbegin()) && p.points.size() > 1
                    ? "Inverser le parcours"
                    : "Déplacer un repère";
    else
        title = "Paramètres · " + modeLabel(p.options.mode);
    if (retained && result) {
        // La géométrie d'un GPX n'est pas réductible à ses étapes.
        if (stop)
            *stop = true;
        queued = false;
        detached |= plan.points != p.points || plan.loop != p.loop;
        plan = std::move(p);
        if (plan.points.size() != 1)
            plan.arrivalFirst = false;
        if (plan.points.empty())
            plan.loop = false;
        edit = -1;
        search->setPlaceholderText("Lieu ou coordonnées");
        problem.clear();
        refresh();
    } else
        replacePlan(std::move(p));
    changes.record(snapshot(), settingsOnly ? HistoryEntry::Settings : HistoryEntry::PlanChange, title);
    updateButtons();
}
void Planner::selectMode(QString mode, bool run) {
    if (tracePanel->active()) {
        tracePanel->planMode(mode);
        return;
    }
    cancelDrag();
    Plan d = plan;
    if (selection)
        d.options = portionOptions;
    if (d.options.mode != mode)
        d.options.paths = trailRules.value(mode);
    d.options.mode = mode;
    if (mode == "vtt" || mode == "enduro")
        d.options.avoidUnpaved = false;
    if (mode != "bicycle" && mobileProfile(mode) != "pedestrian")
        d.options.avoidStairs = false;
    if (mode != "car" && mode != "motorcycle" && mode != "truck") {
        d.options.avoidTolls = false;
        d.options.avoidMotorways = false;
    }
    if (selection) {
        if (d.options != portionOptions) {
            previousSelections.push_back(draftState());
            nextSelections.clear();
            portionOptions = d.options;
            invalidatePreview();
        }
        refresh();
        if (run && selection->complete())
            calculate();
        return;
    }
    // Le sélecteur du volet prépare le prochain calcul, sans effacer
    // un parcours déjà calculé, même si celui-ci ne vient pas d’un GPX.
    if (!run && result && !retained && d != plan)
        retained = true;
    if (d != plan)
        change(std::move(d));
    else
        updateButtons();
    if (run && !retained && plan.points.size() >= 2)
        calculate();
    else if (retained && !detached)
        map->flash(modeLabel(mode) + " · Recalculer toute la trace pour adapter le parcours");
}
void Planner::toggleLoop() {
    if (selection)
        return;
    if (plan.points.empty() || plan.arrivalFirst) {
        loop->setChecked(false);
        return;
    }
    auto d = plan;
    d.loop = !d.loop;
    change(d);
}
void Planner::add(Geo p, int role, QString name) {
    Plan d = plan;
    if (d.points.size() >= 128 && role != 0 && (role != 2 || d.loop) && edit < 0) {
        warn("Le trajet est limité à 128 points.");
        return;
    }
    if (name.isEmpty()) {
        auto where = project(p);
        double closest = 1750;
        for (auto &file : maps->files) {
            if (!file->coverage.contains(where))
                continue;
            for (auto &place : file->places) {
                if (place.rank > 4)
                    continue;
                double metres = distance(place.xy, where);
                if (metres < closest) {
                    closest = metres;
                    name = place.name;
                }
            }
        }
    }
    Destination dest{p, name};
    if (role == -1 && edit != -1)
        role = edit == -2 ? 0 : edit == -3 ? (d.loop ? 1 : 2) : role;
    if (role == -1 && edit >= 0 && edit < int(d.points.size()))
        d.points[edit] = dest;
    else if (d.points.empty()) {
        d.points.push_back(dest);
        d.arrivalFirst = role == 2;
    } else if (d.arrivalFirst) {
        if (role == 2)
            d.points[0] = dest;
        else {
            d.points.insert(d.points.begin(), dest);
            d.arrivalFirst = false;
        }
    } else if (role == 0)
        d.points.front() = dest;
    else if (role == 2) {
        if (d.loop || d.points.size() == 1)
            d.points.push_back(dest);
        else
            d.points.back() = dest;
        d.loop = false;
    } else if (d.loop || d.points.size() == 1)
        d.points.push_back(dest);
    else
        d.points.insert(d.points.end() - 1, dest);
    change(d);
}
void Planner::remove(int i) {
    if (selection) {
        removeHandle(i);
        return;
    }
    if (i < 0 || i >= int(plan.points.size()))
        return;
    auto d = plan;
    d.points.erase(d.points.begin() + i);
    if (!d.loop && i == 0 && d.points.size() == 1)
        d.arrivalFirst = true;
    change(d);
}

void Planner::updateRows() {
    int scroll = waypoints->verticalScrollBar()->value();
    while (auto *item = rows->takeAt(0)) {
        if (auto *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    int number = 0;
    auto append = [&](int i, QString letter, QString text, QColor color) {
        auto *w = new QWidget;
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(1, 1, 1, 1);
        l->setSpacing(6);
        w->setFixedHeight(47);
        // Une fois le parcours tracé, réserver A et B aux limites de la
        // sélection. Les identifiants des champs du plan restent stables.
        auto symbol = letter;
        if (result && !result->airLine && !detached && width() >= 1500 && height() >= 980) {
            symbol = letter == "A" ? "D" : letter == "B" ? "F" : "P" + letter;
            if (symbol.startsWith("P"))
                color = QColor("#006b58");
        }
        auto *badge = label(symbol, symbol.size() > 2 ? 10 : 12, true, "white");
        badge->setToolTip(text);
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedSize(std::max(25, badge->fontMetrics().horizontalAdvance(symbol) + 5), 25);
        badge->setStyleSheet("color:white; border-radius:12px;background:" + color.name() + ";");
        l->addWidget(badge);
        bool has = i >= 0;
        QString title = text;
        if (has) {
            auto &pt = plan.points[i];
            title = pt.name.isEmpty() ? pt.point.text() : pt.name + "   ·   " + pt.point.text(4);
        }
        auto *field = button({}, "", "plain");
        field->setMaximumWidth(QWIDGETSIZE_MAX);
        field->setMinimumWidth(60);
        field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        field->setObjectName("point" + letter);
        field->setStyleSheet(QString("QPushButton{text-align:left; background:%1; color:%2; "
                                     "border-radius:8px; padding:0 10px;} QPushButton:hover{background:%3;}")
                                 .arg(theme().low, has ? theme().text : theme().muted, theme().tint));
        field->setText(field->fontMetrics().elidedText(title, Qt::ElideRight, has ? 220 : 243));
        field->setToolTip(has ? title + " · Modifier avec la recherche" : text);
        connect(field, &QPushButton::clicked, this, [this, i] {
            if (i >= 0 && i < int(plan.points.size()))
                map->locate(plan.points[i].point, std::max(14., map->view().zoom));
            focusSearch(i);
        });
        l->addWidget(field, 1);
        if (has) {
            auto *removePoint = button({}, "close", "tool", "Retirer le point");
            removePoint->setFixedSize(25, 30);
            removePoint->setIconSize(QSize(15, 15));
            connect(removePoint, &QPushButton::clicked, this, [this, i] { remove(i); });
            l->addWidget(removePoint);
        }
        rows->addWidget(w);
        ++number;
    };
    int n = int(plan.points.size());
    append(n > 0 && !plan.arrivalFirst ? 0 : -2, "A", "Départ", QColor("#00765f"));
    for (int i = 1; i < n - (plan.loop ? 0 : 1); ++i)
        append(i, QString::number(i), "Étape", QColor("#3954bb"));
    if (!plan.loop || n < 2)
        append(n >= 2 || plan.arrivalFirst ? n - 1 : -3, plan.loop ? "1" : "B",
               plan.loop ? "Point de passage" : "Arrivée", QColor("#cc5135"));
    int visible = std::min(number, height() >= 825 ? 4 : height() >= 725 ? 3 : 2);
    waypoints->setFixedHeight(visible * 47);
    QTimer::singleShot(0, waypoints, [this, scroll] { waypoints->verticalScrollBar()->setValue(scroll); });
}

void Planner::refresh() {
    applyRoutingRules(plan.options);
    if (selection) {
        auto paths = portionOptions.paths;
        auto exclusions = portionOptions.avoidedWays;
        applyRoutingRules(portionOptions);
        if (proposal.track && (paths != portionOptions.paths || exclusions != portionOptions.avoidedWays)) {
            // Un brouillon peut avoir été suspendu pendant le changement
            // des autorisations, éventuellement depuis un autre parcours.
            proposal = {};
            problem = "Les chemins autorisés ont changé. Recalculez la portion.";
        }
    }
    updateEditor();
    if (map->traceStyle().mode == TraceColor::Access)
        colorTrace();
    if (!selection) {
        map->setPlan(plan.coordinates(), plan.loop, plan.arrivalFirst);
        updateRows();
    }
    updateButtons();
    catalogue->setText(QString(" %1 carte%2").arg(maps->routable()).arg(maps->routable() == 1 ? "" : "s"));
    stats->setVisible(result && !selection);
    directions->setVisible(result && !selection);
    guide->setVisible(!result && problem.isEmpty());
    QString text = problem.isEmpty() ? (result ? result->warning() : QString()) : problem;
    if (detached && problem.isEmpty())
        text = "Étapes modifiées. La trace reste visible jusqu’au recalcul complet. Ctrl+Z pour revenir.";
    notice->setToolTip(text.toHtmlEscaped());
    if (text.size() > 178 && result && problem.isEmpty()) {
        double largest =
            result->offsets.empty() ? 0 : *std::max_element(result->offsets.begin(), result->offsets.end());
        text.clear();
        if (result->hasPrivateAccess())
            text += result->privateWarning() + " ";
        if (!result->reviewClasses.isEmpty())
            text += "Catégories à vérifier. ";
        if (largest > 30.)
            text += QString("Écart maximal au réseau · %1 m. ").arg(qRound(largest));
        if (result->mixedProfiles)
            text += "Plusieurs profils. ";
        if (result->partialRouting)
            text += "Routage partiel. ";
        if (mobileProfile(result->mode) == "motorcycle" || result->mixedProfiles || result->uncertain > 0)
            text += "Vérifier l’accès moto sur tout le trajet.";
        if (text.isEmpty())
            text = "Vérifier les restrictions du trajet.";
    }
    notice->setText(text);
    notice->setVisible(!selection && !text.isEmpty());
}
void Planner::updateButtons() {
    const auto &o = selection ? portionOptions : plan.options;
    updateTrailPanel();
    bool bike = o.mode == "vtt", moto = o.mode == "enduro", hike = o.mode == "rando";
    vtt->setChecked(bike);
    motor->setChecked(moto);
    vtt->setIcon(icon("bike", bike ? theme().brand : theme().muted));
    motor->setIcon(icon("motor", moto ? theme().brand : theme().muted));
    hiking->setChecked(hike);
    hiking->setIcon(icon("walk", hike ? theme().brand : theme().muted));
    other->setChecked(!bike && !moto && !hike);
    other->setText((bike || moto || hike     ? QString("Autres")
                    : o.mode == "motorcycle" ? QString("Route")
                    : o.mode == "truck"      ? QString("PL")
                                             : modeLabel(o.mode)) +
                   " ▾");
    bool localUndo = selection && (working || !previousSelections.empty() || bool(proposal.track));
    bool localRedo = selection && !nextSelections.empty();
    if (tracePanel && tracePanel->active()) {
        localUndo |= tracePanel->canStep(true);
        localRedo |= tracePanel->canStep(false);
    }
    bool resumeOnly = !selection && !changes.canMove(true) && changes.current().draft;
    back->setEnabled(live || localUndo || changes.canMove(true) || resumeOnly);
    forward->setEnabled(!live && (localRedo || changes.canMove(false)));
    back->setToolTip(resumeOnly                              ? "Récupérer le brouillon · Ctrl+Z"
                     : !localUndo && changes.isRemoval(true) ? "Annuler la suppression · Ctrl+Z"
                                                             : "Annuler · Ctrl+Z");
    forward->setToolTip(!localRedo && changes.isRemoval(false) ? "Rétablir la suppression · Ctrl+Maj+Z"
                                                               : "Rétablir · Ctrl+Maj+Z");
    refreshHistory();
    swap->setEnabled(plan.points.size() >= 2);
    clear->setEnabled(!plan.points.empty() || result);
    loop->setEnabled(!plan.points.empty() && !plan.arrivalFirst);
    loop->setChecked(plan.loop);
    int flags =
        o.avoidFords + o.avoidFerries + o.avoidTolls + o.avoidMotorways + o.avoidStairs + o.avoidUnpaved;
    flags += o.paths != TrailRules{};
    adjust->setText(flags ? QString(" Options · %1").arg(flags) : " Options");
    go->setEnabled(working || (selection ? selection->complete() : plan.points.size() >= 2));
    go->setText(working     ? " Arrêter le calcul"
                : selection ? " Recalculer la portion"
                : retained  ? " Recalculer les étapes"
                : result    ? " Recalculer"
                            : " Calculer l’itinéraire");
    go->setToolTip(selection ? "Proposer un détour entre les bornes · Ctrl+Entrée"
                             : "Calculer l’itinéraire complet · Ctrl+Entrée");
    go->setIcon(icon(working ? "close" : "route", "#ffffff"));
    save->setEnabled(result && !selection && !detached && !live);
    book->setEnabled(result && !selection && !detached && !live);
    map->allowPull(canDragTrace());
    traceButton->setEnabled(!working && !live);
    updateWorkspace();
    if (tracePanel) {
        tracePanel->sync();
        if (tracePanel->active() && tracePanel->pendingEdit()) {
            save->setEnabled(false);
            book->setEnabled(false);
        }
    }
    if (live) {
        go->setEnabled(false);
        applyEdit->setEnabled(false);
    } else
        applyEdit->setEnabled(true);
}
void Planner::applyRoutingRules(Options &o) const {
    // Une seule source de vérité par activité, indépendante de la géométrie
    // et des options présentes dans une ancienne étape d'historique.
    o.paths = trailRules.value(o.mode);
    o.avoidedWays.clear();
    for (const auto &item : blocked)
        o.avoidedWays.insert(item.id);
}
void Planner::updateTrailPanel() {
    if (!trailPanel || !tracePanel || !map)
        return;
    auto active =
        tracePanel->active() ? tracePanel->routingOptions() : (selection ? portionOptions : plan.options);
    applyRoutingRules(active);
    map->setTrailRules(active.paths);
    bool available = !working && !live && !tracePanel->proposal;
    trailPanel->display(active.mode, active.paths, available,
                        result && result->length() >= 1. && !detached && !selection);
}
void Planner::setTrailRules(const QString &mode, const TrailRules &rules) {
    if (!modes.contains(mode) || working || live || tracePanel->proposal) {
        updateTrailPanel();
        return;
    }
    if (trailRules.value(mode) == rules)
        return;
    trailRules.insert(mode, rules);
    if (useProject)
        changes.markChanged();
    if (remember) {
        settings.setValue("chemins/" + mode, rules.save());
        settings.sync();
    }
    if (selection && portionOptions.mode == mode) {
        nextSelections.clear();
        invalidatePreview();
    }
    refresh();
    map->flash(modeLabel(mode) + " · Choix enregistré pour les prochains calculs");
}
void Planner::chooseTrailRules() {
    if (trailPanel && trailPanel->isVisible()) {
        trailPanel->reveal(map->view().scale);
        rightDock->ensureWidgetVisible(trailPanel, 0, 6);
        return;
    }
    if (working || live || tracePanel->proposal) {
        map->flash("Terminez le calcul ou l’aperçu avant de changer les chemins autorisés.");
        return;
    }
    const auto active =
        tracePanel->active() ? tracePanel->routingOptions() : (selection ? portionOptions : plan.options);
    auto rules = active.paths;
    if (editTrailRules(this, active.mode, map->view().scale, rules))
        setTrailRules(active.mode, rules);
}

void Planner::settingMenu() {
    if (!isVisible())
        return;
    // À l'ouverture une fenêtre de menu peut devancer la première composition
    // OpenGL. Attendre la présentation du widget, sans bloquer sur les OBF.
    if (map->awaitingFirstFrame()) {
        connect(map, &MapWidget::firstFramePresented, this, &Planner::settingMenu,
                Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));
        return;
    }
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    const auto &o = selection ? portionOptions : plan.options;
    auto option = [&](QString title, bool Options::*field) {
        auto *a = m->addAction(title);
        a->setCheckable(true);
        a->setChecked(o.*field);
        connect(a, &QAction::triggered, this, [this, field](bool flag) {
            if (selection) {
                previousSelections.push_back(draftState());
                nextSelections.clear();
                portionOptions.*field = flag;
                invalidatePreview();
                refresh();
                return;
            }
            auto d = plan;
            d.options.*field = flag;
            change(d);
        });
        return a;
    };
    option("Éviter les gués", &Options::avoidFords)->setObjectName("avoidFords");
    option("Éviter les ferries", &Options::avoidFerries);
    if (o.mode != "vtt" && o.mode != "enduro")
        option("Éviter les voies non revêtues", &Options::avoidUnpaved);
    if (o.mode == "bicycle" || mobileProfile(o.mode) == "pedestrian")
        option("Éviter les escaliers", &Options::avoidStairs);
    if (o.mode == "car" || o.mode == "motorcycle" || o.mode == "truck") {
        option("Éviter les autoroutes", &Options::avoidMotorways);
        option("Éviter les péages", &Options::avoidTolls);
    }
    m->addSeparator();
    auto *paths = m->addAction(icon("layers"), "Chemins autorisés…", this, &Planner::chooseTrailRules);
    paths->setObjectName("trailRulesAction");
    paths->setEnabled(!working && !live);
    auto *drag = m->addAction("Autoriser les glissements sur la trace");
    drag->setObjectName("directDrag");
    drag->setCheckable(true);
    drag->setChecked(directDrag);
    drag->setEnabled(!working && !live);
    connect(drag, &QAction::triggered, this, [this](bool on) {
        directDrag = on;
        updateButtons();
        map->flash(on ? "Glissement actif · Maj pour déplacer la carte"
                      : "Glissement en pause · Ctrl+E pour modifier");
    });
    m->popup(adjust->mapToGlobal(QPoint(0, adjust->height())));
}
void Planner::calculate() {
    cancelDrag();
    if (working) {
        *stop = true;
        queued = true;
        return;
    }
    if (selection) {
        if (!selection->complete()) {
            map->flash("Placez les deux bornes sur la trace.");
            return;
        }
        invalidatePreview();
        nextSelections.clear();
        working = true;
        stop = std::make_shared<std::atomic_bool>(false);
        refresh();
        worker.setFuture(QtConcurrent::run([atlas = maps, base = result, part = *selection,
                                            options = portionOptions, flag = stop]() -> Calculation {
            try {
                auto p = reroute(*atlas, *base, part, options, [flag] { return flag->load(); });
                return {std::make_shared<const Track>(std::move(p.updated)),
                        {},
                        std::make_shared<const Track>(std::move(p.detour)),
                        p.shift};
            } catch (const std::exception &e) {
                return {{}, QString::fromUtf8(e.what())};
            }
        }));
        return;
    }
    if (plan.points.size() < 2) {
        map->flash("Placez d’abord deux points sur la carte.");
        return;
    }
    working = true;
    stop = std::make_shared<std::atomic_bool>(false);
    problem.clear();
    notice->hide();
    updateButtons();
    worker.setFuture(
        QtConcurrent::run([atlas = maps, previous = result, points = plan.coordinates(), closed = plan.loop,
                           options = plan.options, flag = stop]() -> Calculation {
            try {
                auto cancel = [flag] { return flag->load(); };
                auto t = closed ? routeLoop(atlas, points, options, cancel)
                                : route(*atlas, points, options, cancel);
                if (previous)
                    t = retainTrackDetails(*previous, std::move(t));
                return {std::make_shared<const Track>(std::move(t)), {}};
            } catch (const std::exception &e) {
                return {{}, QString::fromUtf8(e.what())};
            }
        }));
}
void Planner::warn(QString error) {
    problem = error;
    if (selection)
        refresh();
    else {
        guide->hide();
        notice->setText(error);
        notice->show();
    }
    emit failed(error);
}
void Planner::useBaseMap(LocalMapPtr source) {
    baseMenu->activate(std::move(source), false);
}
void Planner::fit() {
    map->fit();
}
void Planner::openTrack(Track t, QString file) {
    picker->reset();
    syncHistory();
    replacePlan({});
    sourceFile = std::move(file);
    if (!sourceFile.isEmpty() && QFileInfo::exists(sourceFile))
        protectedFiles.insert(QFileInfo(sourceFile).canonicalFilePath());
    retained = !t.airLine;
    plan = tracePlan(t);
    auto label = sourceFile.isEmpty() ? t.name : QFileInfo(sourceFile).fileName();
    showTrack(std::make_shared<const Track>(std::move(t)));
    changes.open(snapshot(), label);
    colorTrace();
    updateButtons();
    map->setFocus();
}
void Planner::showTrack(Journey t, bool reframe) {
    result = std::move(t);
    setWindowTitle(result->name + "[*] — " + km(result->length()) + " · OffRoad");
    setWindowModified(modified);
    problem.clear();
    notes.clear();
    map->setTrack(result);
    chart->setTrack(result, maps);
    length->setText(km(result->length()));
    time->setText(result->seconds > 0 ? duration(result->seconds) : "—");
    surfaceInfo->setText(result->sections.empty() ? "Trace importée"
                                                  : QString("Pistes %1    ·    Sentiers %2    ·    Gués %3")
                                                        .arg(km(result->tracks, 1), km(result->trails, 1))
                                                        .arg(result->fords));
    directions->clear();
    for (auto &cue : result->cues) {
        QString title = cue.text.section(" · ", 0, 0);
        QString detail = cue.text.section(" · ", 1);
        if (!cue.detail.isEmpty())
            detail += (detail.isEmpty() ? "" : " · ") + cue.detail;
        auto *item = new QListWidgetItem(title, directions);
        item->setData(Qt::UserRole, sign(cue.turn));
        item->setData(Qt::UserRole + 1, detail);
        item->setData(Qt::UserRole + 2, km(result->points[cue.point].metres));
        item->setData(Qt::UserRole + 3, cue.warning);
        item->setToolTip((cue.text + "\n" + cue.detail).trimmed().toHtmlEscaped());
    }
    refresh();
    if (reframe)
        map->fitAfterLayout();
}
void Planner::jump(int row) {
    if (!result || row < 0 || row >= int(result->cues.size()))
        return;
    int i = result->cues[row].point;
    map->showPoint(i, true);
    chart->highlight(i);
}
void Planner::focusSearch(int index) {
    picker->cancelQuery();
    typing.stop();
    suggestions->hide();
    edit = index;
    search->setPlaceholderText(index == -1 ? "Lieu ou coordonnées" : "Chercher ou cliquer sur la carte");
    search->clear();
    search->setFocus();
    if (index != -1)
        map->flash("Recherchez le point ou placez-le sur la carte.");
}
bool Planner::eventFilter(QObject *watched, QEvent *event) {
    if (watched == search) {
        if (event->type() == QEvent::FocusOut) {
            typing.stop();
            QTimer::singleShot(100, this, [this] {
                if (!search->hasFocus()) {
                    picker->cancelQuery();
                    suggestions->hide();
                }
            });
        }
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            int k = key->key();
            const bool undo = key->matches(QKeySequence::Undo);
            if (search->text().isEmpty() &&
                ((undo && !search->isUndoAvailable()) ||
                 (key->matches(QKeySequence::Redo) && !search->isRedoAvailable()))) {
                map->setFocus();
                history(undo);
                return true;
            }
            if (k == Qt::Key_Escape) {
                focusSearch();
                suggestions->hide();
                map->setFocus();
                return true;
            }
            if (k == Qt::Key_Down || k == Qt::Key_Up) {
                if (!suggestions->isVisible())
                    picker->local();
                else {
                    int step = k == Qt::Key_Down ? 1 : -1;
                    for (int i = suggestions->currentRow() + step; i >= 0 && i < suggestions->count();
                         i += step) {
                        if (suggestions->item(i)->flags().testFlag(Qt::ItemIsSelectable)) {
                            suggestions->setCurrentRow(i);
                            break;
                        }
                    }
                }
                return true;
            }
            if (k == Qt::Key_Return || k == Qt::Key_Enter) {
                if (key->isAutoRepeat())
                    return true;
                if (key->modifiers().testFlag(Qt::ShiftModifier)) {
                    picker->worldwide();
                    return true;
                }
                if (!suggestions->isVisible())
                    picker->local();
                picker->choose(suggestions->currentRow());
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
void Planner::resizeEvent(QResizeEvent *e) {
    QMainWindow::resizeEvent(e);
    if (!guide || map->isMapOnly())
        return;
    suggestions->hide();
    guide->setVisible(!result && problem.isEmpty());
    if (height() >= 980) {
        chart->setMinimumHeight(128);
        chart->setMaximumHeight(height() / 2);
        graphSplit->setSizes(
            {height() - qRound(height() * graphFraction) - 72, qRound(height() * graphFraction)});
    } else
        chart->setFixedHeight(std::clamp(height() / 5, 132, 184));
    bool compact = height() < 725;
    const bool wide = width() >= 1110;
    fullScreenButton->setVisible(wide);
    for (auto *b : {projects, compareButton, terrainButton})
        b->setVisible(width() >= 1490);
    colors->setVisible(width() >= 1490);
    if (comparisonPanel)
        comparisonPanel->setFixedHeight(std::clamp(height() / 6, 165, 310));
    search->setMinimumWidth(width() < 970 ? 108 : width() < 1550 ? 178 : 215);
    historyButton->setText(wide ? " Historique" : "");
    historyButton->setFixedWidth(wide ? 123 : 36);
    traceButton->setText(wide ? " Détails" : "");
    traceButton->setFixedWidth(wide ? 92 : 36);
    layoutHistory();
    panel->layout()->setSpacing(compact ? 4 : 10);
    panel->layout()->setContentsMargins(19, compact ? 8 : 17, 19, compact ? 5 : 12);
    auto *header = centralWidget()->findChild<QWidget *>("header");
    header->setFixedHeight(compact ? 55 : 68);
    for (auto *b : {loop, adjust, catalogue})
        b->setFixedHeight(compact ? 30 : 38);
    go->setFixedHeight(compact ? 36 : 44);
    if ((e->oldSize().height() >= 725) != (height() >= 725) ||
        (e->oldSize().height() >= 825) != (height() >= 825))
        updateRows();
    if (workspace.size == size())
        QTimer::singleShot(0, this, &Planner::restoreMapSplitters);
}
void Planner::pinFavourite(Geo p) {
    bool ok;
    auto name =
        QInputDialog::getText(this, "Ajouter un favori", "Nom du lieu", QLineEdit::Normal, p.text(), &ok)
            .trimmed();
    if (ok && !name.isEmpty()) {
        favourites.push_back({p, name});
        map->flash("Favori enregistré · " + name);
    }
}
void Planner::placesMenu(QPushButton *origin) {
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addAction(icon("star"), "Ajouter le centre de la carte…", this,
                 [this] { pinFavourite(unproject(map->view().center)); });
    m->addSeparator();
    for (auto &s : favourites)
        m->addAction(icon("pin"), s.name, this,
                     [this, s] { map->locate(s.point, 15, !tracePanel->place(s.point, s.name)); });
    if (favourites.empty())
        m->addAction("Clic droit sur la carte pour ajouter un lieu")->setEnabled(false);
    else {
        m->addSeparator();
        auto *remove = m->addMenu("Retirer un favori");
        for (size_t i = 0; i < favourites.size(); ++i)
            remove->addAction(favourites[i].name, this,
                              [this, i] { favourites.erase(favourites.begin() + i); });
    }
    m->popup(origin->mapToGlobal(QPoint(0, origin->height())));
}
void Planner::manageMaps() {
    cancelDrag();
    auto before = maps;
    auto library = manageLibrary(this, maps, mapDirectory, baseMenu);
    if (library.files != before && library.files != maps) {
        picker->reset();
        maps = library.files;
        mapDirectory = library.directory;
        if (remember)
            settings.setValue("directory", library.directory);
        map->setMaps(maps);
        chart->setTrack(result, maps);
        if (working) {
            *stop = true;
            queued = false;
        }
        if (selection)
            invalidatePreview();
        refresh();
    }
    if (library.selected >= 0) {
        auto &m = library.files->files.at(library.selected);
        if (m->basemap)
            map->locate({43.63, 2.1}, 8);
        else if (!m->places.empty()) {
            Bounds b;
            for (auto &place : m->places)
                if (place.rank <= 2)
                    b.include(place.xy);
            if (!b.valid())
                b = m->coverage;
            View v = map->view();
            v.fit(b, 25);
            map->locate(unproject(v.center), v.zoom);
        } else if (m->coverage.valid())
            map->locate(unproject(m->coverage.center()), 10);
    }
}
void Planner::chooseFile() {
    cancelDrag();
    auto files = QFileDialog::getOpenFileNames(this, "Ouvrir des traces ou un projet", QDir::homePath(),
                                               "Traces et projets (*.gpx *.GPX *.gpw *.GPW *.orqt *.ORQT)");
    try {
        openFiles(files);
    } catch (const std::exception &e) {
        warn(QString::fromUtf8(e.what()));
        map->flash(problem);
    }
}
namespace {
QStringList droppedFiles(const QList<QUrl> &urls) {
    QStringList files;
    for (const auto &url : urls) {
        if (!url.isLocalFile())
            return {};
        auto file = url.toLocalFile();
        if (!isGpxFile(file) && !(urls.size() == 1 && isProject(file)))
            return {};
        files << file;
    }
    return files;
}
} // namespace
void Planner::dragEnterEvent(QDragEnterEvent *e) {
    if (e->possibleActions().testFlag(Qt::CopyAction) && !droppedFiles(e->mimeData()->urls()).isEmpty()) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
}
void Planner::dropEvent(QDropEvent *e) {
    auto files = droppedFiles(e->mimeData()->urls());
    if (!e->possibleActions().testFlag(Qt::CopyAction) || files.isEmpty())
        return;
    try {
        openFiles(files, e->modifiers().testFlag(Qt::ControlModifier) || compareButton->isChecked());
        e->setDropAction(Qt::CopyAction);
        e->accept();
    } catch (const std::exception &ex) {
        warn(QString::fromUtf8(ex.what()));
        map->flash(problem);
    }
}
bool Planner::exportFile(bool simplified, const Track *subset) {
    if (!result)
        return false;
    auto path = QDir::homePath() + (simplified ? "/parcours-simple.gpx" : "/parcours.gpx");
    if (!sourceFile.isEmpty()) {
        QFileInfo src(sourceFile);
        path =
            src.absolutePath() + "/" + src.completeBaseName() + (simplified ? "-simple.gpx" : "-modifie.gpx");
    }
    if (subset) {
        QFileInfo src(sourceFile.isEmpty() ? path : sourceFile);
        path = src.absolutePath() + "/" + src.completeBaseName() + "-troncon.gpx";
    }
    auto file = QFileDialog::getSaveFileName(this,
                                             subset       ? "Exporter la sélection"
                                             : simplified ? "Exporter la géométrie et les repères"
                                                          : "Exporter le parcours GPX",
                                             path, "Itinéraire GPX (*.gpx)");
    if (file.isEmpty())
        return false;
    bool ext = file.endsWith(".gpx", Qt::CaseInsensitive);
    if (!ext)
        file += ".gpx";
    try {
        if (QFileInfo::exists(file) && protectedFiles.contains(QFileInfo(file).canonicalFilePath()))
            throw Error("Le GPX d’origine est protégé. Choisissez un autre nom.");
        if (subset) {
            saveGpx(file, *subset, ext);
            map->flash("Tronçon exporté · " + QFileInfo(file).fileName());
            return true;
        }
        if (simplified) {
            saveGpx(file, simplifiedTrack(*result), ext);
            map->flash("GPX simplifié · " + QFileInfo(file).fileName());
            return true;
        }
        saveGpx(file, *result, ext);
        modified = false;
        setWindowModified(false);
        syncHistory();
        map->flash("GPX enregistré · " + QFileInfo(file).fileName());
        return true;
    } catch (const std::exception &e) {
        warn(QString::fromUtf8(e.what()));
        return false;
    }
}
} // namespace offroad
