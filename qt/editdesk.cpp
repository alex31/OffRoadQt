// SPDX-License-Identifier: GPL-3.0-or-later
#include "editdesk.h"
#include "historypanel.h"
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QListView>
#include <QShortcut>
#include <QSpinBox>
#include <QTabBar>
#include <QTreeWidget>

namespace offroad {
namespace {
using C = TraceCommand;
using P = TracePanel;
} // namespace
void EditDesk::add(QString id, QString title, QString key, QString glyph, std::function<void()> invoke) {
    auto *action = new QAction(icon(glyph), title, this);
    action->setObjectName("cmd_" + id);
    bool existing = key.startsWith('=');
    if (existing)
        key.remove(0, 1);
    action->setShortcut(QKeySequence(key));
    action->setEnabled(false);
    action->setToolTip(title +
                       (key.isEmpty() ? "" : " · " + action->shortcut().toString(QKeySequence::NativeText)));
    connect(action, &QAction::triggered, this, [this, action, id, invoke = std::move(invoke)] {
        if (!panel.active() && panel.unifiedPointer() && id != "fit" &&
            !(id == "delete" && panel.passage >= 0)) {
            panel.open(true);
            if (!panel.active() || !action->isEnabled())
                return;
        }
        invoke();
    });
    if (!existing)
        w.addAction(action);
    catalog.append(action);
    commands.insert(id, action);
}

QPushButton *EditDesk::buttonFor(QString id, QString caption, QString role, bool keys) {
    auto *action = commands.value(id);
    auto *b = button(caption.isEmpty() ? action->text() : caption, {}, role, action->toolTip());
    b->setObjectName("desk_" + id);
    if (!action->icon().isNull()) {
        b->setIcon(action->icon());
        b->setText(" " + b->text());
    }
    b->setFixedHeight(34);
    b->setFont(typeface(13, QFont::DemiBold));
    b->setFocusPolicy(Qt::NoFocus);
    b->setEnabled(action->isEnabled());
    if (keys)
        b->setProperty("shortTitle", b->text());
    connect(b, &QPushButton::clicked, action, &QAction::trigger);
    connect(action, &QAction::enabledChanged, b, &QPushButton::setEnabled);
    return b;
}

EditDesk::EditDesk(TracePanel &owner, Planner &planner, QWidget *parent)
    : QObject(&owner), panel(owner), w(planner) {
    const auto &c = theme();
    add("pointer", "Sélectionner un point", "V", "pointer", [this] {
        if (stopRectangle() && !panel.pendingEdit())
            return;
        if (panel.pendingEdit())
            panel.escape();
        if (panel.active() && panel.trip)
            panel.selectOnChart(panel.point);
    });
    add("rect", "Sélection rectangulaire", "U", "", [this] { rectangle->toggle(); });
    add("joinSelection", "Ajouter un rectangle", "", "", [this] {
        rectMode->setCurrentIndex(1);
        rectangle->setChecked(true);
        rectState();
    });
    add("subtractSelection", "Soustraire un rectangle", "", "", [this] {
        rectMode->setCurrentIndex(2);
        rectangle->setChecked(true);
        rectState();
    });
    add("copy", "Copier les points ou les plages", "Ctrl+C", "", [this] { panel.copy(); });
    add("cut", "Couper la sélection", "Ctrl+X", "cut", [this] { panel.copy(true); });
    add("paste", "Coller ou remplacer la sélection", "Ctrl+V", "", [this] { panel.paste(); });
    add("pasteParts", "Coller en tronçons séparés", "Ctrl+Shift+V", "addPart",
        [this] { panel.paste(C::PasteParts); });
    add("gaps", "Retirer sans relier", "Shift+Delete", "cut", [this] { panel.rangeCommand(C::LeaveGaps); });
    add("adapt", "Recalculer toute la trace", "=Ctrl+Alt+R", "route", [this] { w.recalculateTrack(); });
    add("trails", "Chemins autorisés", "", "layers", [this] { w.chooseTrailRules(); });
    add("showPoints", "Afficher ou masquer tous les points GPS", "", "layers",
        [this] { w.map->setPointVisibility(!w.map->verticesVisible(), w.map->marksVisible()); });
    add("lock", "Verrouiller ou déverrouiller le glissement", "", "lock", [this] {
        w.directDrag = !w.directDrag;
        w.updateButtons();
    });
    add("impose", "Imposer ce point de passage", "", "pin",
        [this] { panel.releasePoint(panel.point, true); });
    add("release", "Libérer le passage sans recalcul", "", "minus",
        [this] { panel.releasePoint(panel.passage >= 0 ? panel.passage : panel.point, false); });
    add("removeVia", "Retirer le passage et recalculer", "", "route",
        [this] { panel.selectPassage(panel.passage >= 0 ? panel.passage : panel.point, true); });
    add("shorten", "Raccourcir par les chemins", "S", "route", [this] { panel.shorten(); });
    add("compare", "Afficher ou masquer les variantes", "=F10", "layers",
        [this] { w.showComparison(!w.compareButton->isChecked()); });
    add("variant", "Conserver en variante", "=Ctrl+Shift+D", "plus", [this] { w.addVariant(); });
    add("overlay", "Superposer des GPX", "=Ctrl+Alt+O", "open", [this] { w.chooseOverlay(); });
    add("fitAll", "Cadrer les parcours visibles", "=Shift+F", "fit", [this] { w.map->fitOverlays(); });
    add("relief", "Relief IGN hors ligne", "=Ctrl+Alt+M", "mountain", [this] { w.openRelief(); });
    add("blocked", "Gérer les voies exclues", "=Ctrl+Alt+B", "route", [this] { w.manageExclusions(); });
    add("color", "Changer la coloration", "=Ctrl+Alt+C", "layers",
        [this] { w.colors->setCurrentIndex((w.colors->currentIndex() + 1) % w.colors->count()); });
    add("openProject", "Ouvrir un projet", "=Ctrl+Shift+P", "open", [this] { w.chooseProject(); });
    add("saveProject", "Enregistrer le projet", "=Ctrl+Alt+P", "export", [this] { w.writeProject(); });
    add("move", "Déplacer la sélection", "M", "move",
        [this] { panel.begin(panel.tabs->currentIndex() == P::Marks ? P::MoveMark : P::Move); });
    add("insert", "Insérer après le point", "I", "plus", [this] { panel.begin(P::After); });
    add("before", "Insérer avant le point", "Shift+I", "plus", [this] { panel.begin(P::Before); });
    add("extend", "Prolonger le tronçon", "E", "addPart", [this] {
        auto range = panel.parts.at(panel.partIndex());
        panel.select(P::Points, range.last, true);
        panel.begin(P::After);
    });
    add("draw", "Nouveau tronçon", "N", "addPart", [this] { panel.begin(P::Draw); });
    add("mark", "Placer un repère", "P", "star", [this] { panel.begin(P::NewMark); });
    add("fit", "Cadrer la sélection", "C", "fit", [this] { center(); });
    add("range", "Sélectionner tout le tronçon", "Ctrl+A", "", [this] {
        auto part = panel.parts[panel.partIndex()];
        panel.selectRange(part.first, part.last, false);
    });
    add("previous", "Remonter dans la liste", "Alt+Up", "arrowUp", [this] { panel.step(-1); });
    add("next", "Descendre dans la liste", "Alt+Down", "arrowDown", [this] { panel.step(1); });
    add("delete", "Supprimer la sélection", "Delete", "trash", [this] { panel.deleteSelected(); });
    add("keep", "Garder seulement la sélection", "Ctrl+Shift+K", "cut",
        [this] { panel.rangeCommand(C::ExtractRanges); });
    add("cutStart", "Couper avant", "Ctrl+Left", "cut", [this] { cut(true); });
    add("cutEnd", "Couper après", "Ctrl+Right", "cut", [this] { cut(false); });
    commands["cutStart"]->setToolTip("Proposer le premier point sélectionné comme nouveau départ · Ctrl+←");
    commands["cutEnd"]->setToolTip("Proposer le dernier point sélectionné comme nouvelle arrivée · Ctrl+→");
    add("splitStart", "Scinder avant", "Alt+Left", "", [this] { split(true); });
    add("splitEnd", "Scinder après", "Alt+Right", "", [this] { split(false); });
    add("joinBefore", "Joindre au précédent", "Shift+J", "", [this] { join(true); });
    add("joinAfter", "Joindre au suivant", "J", "", [this] { join(false); });
    add("routeJoin", "Calculer le raccord au suivant", "Ctrl+Alt+J", "route",
        [this] { panel.routeJoin(panel.point); });
    add("reverse", "Inverser le tronçon", "Ctrl+I", "swap",
        [this] { panel.perform(C(C::ReversePart, panel.point), true); });
    add("export", "Exporter la sélection", "Ctrl+Alt+S", "export", [this] { panel.exportSelection(); });
    add("calculate", "Recalculer la plage ou le tronçon", "R", "route", [this] { recalculate(false); });
    add("match", "Rattacher aux chemins", "A", "map", [this] { recalculate(true); });
    add("opacity", "Transparence de la trace et des pistes · 80 % ou 50 %", "=Shift+A", "layers",
        [this] { w.map->toggleTraceOpacity(); });
    add("filters", "Filtrer les points GPS", "G", "filter", [this] { panel.filter(); });
    add("analysis", "Analyser le parcours", "F9", "analysis", [this] { panel.analyzeTrack(); });
    add("direct", "Choisir une liaison en ligne droite", "D", "", [this] { panel.planMode({}); });
    add("jump", "Aller à un point ou un kilomètre", "Ctrl+J", "search", [this] {
        jump->setFocus();
        jump->selectAll();
    });
    add("manual", "Guide d’utilisation hors ligne", "=Shift+F8", "info", [this] { w.workshopGuide(); });
    add("catalog", "Commandes et raccourcis", "F8", "info", [this] { commandsList(); });
    add("settings", "Routage et évitements…", "Shift+R", "settings",
        [this] { panel.routeOptions(panel.point, false); });
    add("reverseAll", "Inverser toute la trace", "Ctrl+Shift+R", "swap",
        [this] { panel.perform(C(C::Reverse), true); });
    add("loop", "Fermer en ligne droite", "L", "loop",
        [this] { panel.perform(C(C::CloseLoop, panel.point), true); });
    add("start", "Faire commencer la boucle ici", "B", "pin",
        [this] { panel.perform(C(C::SetStart, panel.point)); });
    add("optimize", "Optimiser l’ordre des points", "Ctrl+Shift+T", "swap", [this] {
        auto s = panel.selectedRange();
        if (s.first == s.last)
            s = panel.parts.at(panel.partIndex());
        panel.optimize(s.first, s.last);
    });
    add("properties", "Nom, description et activité", "Ctrl+M", "pencil", [this] { panel.rename(); });
    add("point", "Modifier le point ou le repère", "=F2", "pencil", [this] { panel.editDetails(); });
    add("append", "Ajouter un GPX à la trace", "Ctrl+Shift+O", "open", [this] { panel.appendFile(false); });
    add("joinFile", "Ajouter la trace à un GPX", "", "open", [this] { panel.appendFile(true); });
    add("height", "Inscrire les altitudes estimées", "Ctrl+Shift+E", "mountain",
        [this] { panel.fillHeights(); });
    add("vtt", "Choisir le VTT", "=F6", "bike", [this] { panel.planMode("vtt"); });
    add("rando", "Choisir la randonnée pédestre", "=Shift+F3", "walk", [this] { panel.planMode("rando"); });
    add("enduro", "Choisir le profil Moto", "=F7", "motor", [this] { panel.planMode("enduro"); });
    add("all", "Cadrer tout le parcours", "=F", "fit", [this] { w.map->fit(); });
    add("bounds", "Recalculer entre deux bornes", "=Ctrl+E", "pencil", [this] { w.toggleEdit(); });
    add("save", "Exporter le GPX complet", "=Ctrl+S", "export", [this] { w.exportFile(); });
    add("simple", "Exporter un GPX simplifié", "=Ctrl+Shift+S", "export", [this] { panel.exportSimple(); });
    add("book", "Ouvrir le roadbook", "=Ctrl+B", "book", [this] { w.book->click(); });
    add("undo", "Annuler", "=Ctrl+Z", "undo", [this] { w.history(true); });
    add("redo", "Rétablir", "=Ctrl+Y", "redo", [this] { w.history(false); });
    add("history", "Afficher ou masquer l’historique", "=Ctrl+H", "history", [this] { w.openHistory(); });
    add("fullscreen", "Plein écran de l’application", "=F11", "fullScreen", [this] { w.toggleFullScreen(); });
    add("mapOnly", "Carte seule en plein écran", "=Shift+F11", "fullScreen", [this] { w.toggleMapOnly(); });
    add("validate", "Valider le dessin ou l’aperçu", "=Ctrl+Return", "check",
        [this] { panel.confirmAction(); });
    add("cancel", "Annuler le geste ou la sélection", "=Esc", "close", [this] { panel.escape(); });

    bar = new QFrame(parent);
    bar->setObjectName("editToolbar");
    bar->hide();
    bar->setStyleSheet(
        QString("QFrame#editToolbar{background:%1;border-bottom:1px solid %2;}"
                "QPushButton{padding:0 8px;} QComboBox{background:%3;color:%4;border:1px solid "
                "%2;border-radius:6px;padding:5px 8px;}"
                "QComboBox QAbstractItemView{background:%1;color:%4;selection-background-color:%5;}")
            .arg(c.bg, c.edge, c.low, c.text, c.tint));
    auto *strip = new QHBoxLayout(bar);
    strip->setContentsMargins(15, 7, 15, 8);
    strip->setSpacing(5);
    auto addButton = [&](QString id, QString text) { strip->addWidget(buttonFor(id, text, "plain", true)); };
    auto separate = [&] {
        auto *line = new QFrame;
        line->setFixedSize(1, 24);
        line->setStyleSheet("background:" + c.edge);
        strip->addSpacing(4);
        strip->addWidget(line);
        strip->addSpacing(4);
    };
    addButton("pointer", "Sélection");
    addButton("move", "Déplacer");
    addButton("insert", "Insérer");
    addButton("extend", "Prolonger");
    addButton("draw", "Tronçon");
    addButton("mark", "Repère");
    separate();
    profile = new QComboBox;
    profile->setObjectName("deskProfile");
    profile->setAccessibleName("Liaison pour la sélection et les prochains points");
    profile->setFont(typeface(14, QFont::DemiBold));
    profile->setMinimumWidth(146);
    for (int i = 0; i < panel.profile->count(); ++i) {
        auto name = panel.profile->itemData(i).toString();
        QString key = name == "vtt" ? " · F6" : name == "enduro" ? " · F7" : name.isEmpty() ? " · D" : "";
        profile->addItem(panel.profile->itemText(i) + key, name);
    }
    connect(profile, &QComboBox::activated, panel.profile, &QComboBox::setCurrentIndex);
    strip->addWidget(profile);
    addButton("calculate", "Recalculer");
    addButton("shorten", "Raccourcir");
    addButton("match", "Rattacher");
    separate();
    addButton("filters", "Filtre GPS");
    addButton("analysis", "Analyse");
    strip->addStretch();
    auto *help = buttonFor("catalog", "Raccourcis · F8", "outline");
    strip->addWidget(help);
    side = new QFrame(parent);
    side->setObjectName("editInspector");
    side->hide();
    side->setStyleSheet(
        QString("QFrame#editInspector{background:%1;border-left:1px solid %2;border-bottom:1px solid %2;}"
                "QPushButton{padding:0 "
                "6px;}QSpinBox{padding:6px;border-radius:6px;background:%3;color:%4;border:1px solid %2;}")
            .arg(c.bg, c.edge, c.low, c.text));
    auto *inspector = new QVBoxLayout(side);
    inspector->setContentsMargins(15, 13, 15, 13);
    inspector->setSpacing(7);
    auto *top = new QHBoxLayout;
    headline = label("Sélection", 18, true);
    top->addWidget(headline, 1);
    top->addWidget(buttonFor("fit", "Cadrer", "action"));
    inspector->addLayout(top);
    metrics = label({}, 13, true, c.brand);
    metrics->setObjectName("selectionMetrics");
    metrics->setWordWrap(true);
    inspector->addWidget(metrics);

    // L’action de coupe est déclenchée ici, souvent loin du panneau de
    // gauche. Montrer le résultat et sa validation à portée de souris.
    trimReview = new QWidget;
    trimReview->setObjectName("trimReview");
    trimReview->hide();
    inspector->addWidget(trimReview);
    auto *review = new QVBoxLayout(trimReview);
    review->setContentsMargins(0, 3, 0, 3);
    review->setSpacing(10);
    auto summary = [&](QString id, QString fg, QString bg) {
        auto *text = label({}, 14, true);
        text->setObjectName(id);
        text->setStyleSheet(QString("color:%1;background:%2;padding:10px;border-radius:7px;").arg(fg, bg));
        text->setWordWrap(true);
        review->addWidget(text);
        return text;
    };
    keptSummary = summary("trimKept", c.brand, c.tint);
    removedSummary = summary("trimRemoved", c.caution, c.cautionBg);
    auto *directions = label("Appliquez ou annulez la coupe pour continuer à éditer les points. Maintenez "
                             "Espace sur la carte pour revoir l’original.",
                             13, false, c.muted);
    directions->setWordWrap(true);
    // Les boutons de confirmation restent au-dessus de la ligne des
    // commandes de coupe pour qu'un double clic ne valide pas l'aperçu.
    auto *choices = new QHBoxLayout;
    choices->addWidget(buttonFor("cancel", "Annuler", "outline"), 2);
    auto *validate = buttonFor("validate", "Appliquer la coupe", "primary");
    validate->setIcon(icon("check", "#ffffff"));
    choices->addWidget(validate, 3);
    review->addLayout(choices);
    auto *shortcuts = label("Ctrl+Entrée pour appliquer, Échap pour annuler.", 12, false, c.muted);
    shortcuts->setWordWrap(true);
    review->addWidget(shortcuts);
    review->addWidget(directions);

    selectionTools = new QWidget;
    inspector->addWidget(selectionTools);
    auto *box = new QVBoxLayout(selectionTools);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(7);
    auto *rectBar = new QHBoxLayout;
    rectangle = button(
        "Rectangle", {}, "mode",
        "Glisser sur le fond avec Ctrl · Maj ajoute · Alt soustrait · U active le rectangle sans Ctrl");
    rectangle->setObjectName("desk_rect");
    rectangle->setCheckable(true);
    rectangle->setFixedHeight(33);
    rectMode = new QComboBox;
    rectMode->setObjectName("rectMode");
    rectMode->setAccessibleName("Opération du rectangle");
    rectMode->addItems({"Remplacer", "+ Ajouter", "− Soustraire"});
    rectMode->setToolTip("Choisir le mode puis tracer des rectangles · V termine l’outil.");
    connect(rectMode, &QComboBox::activated, this, [this] {
        rectangle->setChecked(true);
        rectState();
        w.map->setFocus();
    });
    connect(rectangle, &QPushButton::toggled, this, [this](bool on) {
        if (!on)
            rectMode->setCurrentIndex(0);
        rectState();
    });
    clipboard = button("Copier ▾", {}, "outline", "Copier, couper, ajouter, coller ou remplacer");
    clipboard->setObjectName("desk_clipboard");
    clipboard->setFixedHeight(33);
    connect(clipboard, &QPushButton::clicked, this, [this] {
        auto *m = new QMenu(&w);
        m->setObjectName("clipboardMenu");
        m->setAttribute(Qt::WA_DeleteOnClose);
        panel.pasteMenu(m);
        m->popup(clipboard->mapToGlobal(QPoint(0, clipboard->height())));
    });
    rectBar->addWidget(rectangle);
    rectBar->addWidget(rectMode, 1);
    rectBar->addWidget(clipboard);
    box->addLayout(rectBar);
    auto *spans = new QHBoxLayout;
    span = new QComboBox;
    span->setObjectName("selectedRanges");
    span->setAccessibleName("Plage active à ajuster");
    span->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    unselect = button({}, "close", "tool", "Retirer cette plage de la sélection");
    unselect->setObjectName("dropRange");
    spans->addWidget(span, 1);
    spans->addWidget(unselect);
    connect(span, &QComboBox::activated, this, &EditDesk::chooseSpan);
    connect(unselect, &QPushButton::clicked, this, [this] {
        int i = span->currentIndex();
        if (i >= 0 && i < int(panel.ranges.size()))
            panel.combineRanges({panel.ranges[i]}, SelectionOp::Subtract);
    });
    box->addLayout(spans);
    auto *interval = new QHBoxLayout;
    from = new QSpinBox;
    to = new QSpinBox;
    from->setObjectName("deskFirst");
    to->setObjectName("deskLast");
    from->setAccessibleName("Premier point de la sélection");
    to->setAccessibleName("Dernier point de la sélection");
    for (auto *n : {from, to}) {
        n->setPrefix(n == from ? "A  nº " : "B  nº ");
        n->setKeyboardTracking(false);
        n->setMinimum(1);
    }
    interval->addWidget(from, 1);
    interval->addWidget(label("→", 15));
    interval->addWidget(to, 1);
    connect(from, &QSpinBox::valueChanged, this, [this] { changeRange(true); });
    connect(to, &QSpinBox::valueChanged, this, [this] { changeRange(false); });
    // Une fois les deux numéros saisis, R, S et Maj+R doivent viser le
    // parcours. Les raccourcis d'édition de texte restent locaux en saisie.
    connect(to->findChild<QLineEdit *>(), &QLineEdit::returnPressed, this, [this] {
        QTimer::singleShot(0, this, [this] {
            if (to->hasFocus())
                w.map->setFocus();
        });
    });
    box->addLayout(interval);
    auto *position = new QHBoxLayout;
    coordinates = new QLineEdit;
    coordinates->setObjectName("deskCoordinates");
    coordinates->setMinimumHeight(34);
    coordinates->setAccessibleName("Coordonnées du point sélectionné");
    coordinates->setToolTip("Latitude, longitude · Entrée pour déplacer le point");
    auto *set = button({}, "check", "tool", "Appliquer les coordonnées · Entrée");
    setCoordinates = set;
    position->addWidget(coordinates, 1);
    position->addWidget(set);
    box->addLayout(position);
    connect(set, &QPushButton::clicked, coordinates, &QLineEdit::returnPressed);
    connect(coordinates, &QLineEdit::returnPressed, this, [this] {
        if (!panel.trip || !coordinates->isEnabled())
            return;
        auto at = parseCoord(coordinates->text());
        if (!at) {
            panel.message("Coordonnées incorrectes · Utilisez latitude, longitude.");
            return;
        }
        panel.drag(panel.tabs->currentIndex() == P::Marks ? panel.mark : panel.point, *at);
        w.map->setFocus();
    });
    connect(coordinates, &QLineEdit::textChanged, set, [this, set] {
        set->setEnabled(coordinates->isEnabled() && parseCoord(coordinates->text()).has_value());
    });
    positionHint = label({}, 12, false, c.muted);
    positionHint->setWordWrap(true);
    box->addWidget(positionHint);
    auto *pairs = new QGridLayout;
    pairs->setHorizontalSpacing(7);
    pairs->setVerticalSpacing(5);
    auto pair = [&](int i, QString left, QString right, QString a = {}, QString b = {}) {
        pairs->addWidget(buttonFor(left, a, "outline"), i, 0);
        pairs->addWidget(buttonFor(right, b, "outline"), i, 1);
    };
    pair(0, "before", "insert", "Insérer avant", "Insérer après");
    pair(1, "cutStart", "cutEnd");
    pair(2, "splitStart", "splitEnd");
    pair(3, "joinBefore", "joinAfter", "Joindre avant", "Joindre après");
    pair(4, "keep", "delete", "Garder la plage", "Supprimer");
    pair(5, "reverse", "export", "Inverser tronçon", "Exporter");
    pairs->setColumnStretch(0, 1);
    pairs->setColumnStretch(1, 1);
    box->addLayout(pairs);
    profileHint = label({}, 13, false, c.muted);
    profileHint->setWordWrap(true);
    profileHint->setMinimumHeight(34);
    box->addWidget(profileHint);
    side->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    jump = new QLineEdit(&panel);
    jump->setObjectName("traceJump");
    jump->setPlaceholderText("Point ou distance · 195 ou 3,5 km    Ctrl+J");
    jump->setClearButtonEnabled(true);
    jump->setFixedHeight(36);
    jump->setAccessibleName("Aller à un point ou une distance");
    jump->hide();
    static_cast<QVBoxLayout *>(panel.layout())->insertWidget(3, jump);
    connect(jump, &QLineEdit::returnPressed, this, &EditDesk::findPosition);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        if (!now)
            return;
        if (!panel.desktop) {
            if (panel.unifiedPointer() && !panel.active())
                refresh();
            return;
        }
        bool inHistory = w.historyPanel->isAncestorOf(now);
        commands["delete"]->setEnabled(!inHistory && panel.remove->isEnabled() && !panel.pendingEdit());
    });
}
void EditDesk::refresh() {
    bool visible = panel.desktop && panel.active() && !panel.isHidden();
    bar->setVisible(visible);
    side->setVisible(visible);
    jump->setVisible(visible);
    if (!visible || w.live) {
        for (auto *action : catalog)
            action->setEnabled(false);
        if (!w.live && !w.working && !panel.active() && panel.unifiedPointer() && !panel.pendingEdit()) {
            commands["catalog"]->setEnabled(true);
            commands["opacity"]->setEnabled(true);
            auto *current = QApplication::focusWidget();
            if (panel.hasGrip() && !panel.vacant &&
                (!current ||
                 (!w.historyPanel->isAncestorOf(current) && !qobject_cast<QLineEdit *>(current)))) {
                for (auto id : {"fit", "copy", "cut", "paste", "pasteParts", "calculate", "shorten", "match",
                                "settings", "delete", "cutStart", "cutEnd", "keep"})
                    commands[id]->setEnabled(true);
            }
        }
        return;
    }
    const auto &trip = panel.trip;
    bool pending = panel.pendingEdit();
    int tab = panel.tabs->currentIndex();
    bool marks = tab == P::Marks;
    bool hasMark = marks && trip && panel.mark >= 0 && panel.mark < int(trip->marks.size());
    bool geometry = trip && !marks && !panel.vacant;
    bool multi = panel.multiple();
    auto range = panel.selectedRange();
    int segment = panel.partIndex();
    TracePart part = segment < 0 ? TracePart{-1, -1} : panel.parts[segment];
    bool rangeSelected = geometry && (range.first != range.last || multi);
    for (auto *a : catalog)
        a->setEnabled(geometry && !pending);
    auto enabled = [&](QString id, bool on) { commands.value(id)->setEnabled(on); };
    enabled("pointer", bool(trip));
    enabled("draw", !pending);
    enabled("mark", trip && !pending);
    enabled("point", !pending && (hasMark || (geometry && tab == P::Points && !rangeSelected)));
    enabled("catalog", true);
    enabled("manual", true);
    enabled("fullscreen", true);
    enabled("mapOnly", true);
    enabled("opacity", true);
    for (auto id : {"saveProject", "openProject", "compare", "color", "overlay", "fitAll"})
        enabled(id, true);
    enabled("relief", !pending);
    enabled("blocked", !pending);
    enabled("variant", bool(panel.proposal) || (trip && !pending));
    enabled("history", true);
    enabled("validate", pending && panel.accept->isEnabled());
    enabled("cancel", pending || panel.anchor >= 0 || panel.vacant || rectangle->isChecked());
    enabled("undo", w.back->isEnabled());
    enabled("redo", w.forward->isEnabled());
    for (auto id : {"save", "simple", "book", "properties", "append", "joinFile", "all"})
        enabled(id, trip && !pending);
    enabled("height",
            trip && !pending && !panel.vacant && w.profileReady() && w.chart->profile().completable > 0);
    enabled("vtt", panel.mode != P::Preview);
    enabled("enduro", panel.mode != P::Preview);
    enabled("rando", panel.mode != P::Preview);
    if (geometry) {
        bool loop = distance(trip->points[part.first].geo, trip->points[part.last].geo) < 2.;
        enabled("loop", !pending && !loop);
        enabled("start", !pending && loop && panel.point > part.first && panel.point < part.last);
    }
    enabled("jump", trip && !pending);
    enabled("analysis", bool(panel.proposal) || (trip && !pending));
    enabled("filters", trip && !pending && !panel.vacant);
    enabled("move", !pending && ((tab == P::Points && geometry && !rangeSelected) || hasMark));
    enabled("before", !pending && geometry);
    enabled("insert", !pending && geometry);
    enabled("direct", panel.mode != P::Preview);
    enabled("fit", panel.proposal || (!pending && (geometry || hasMark)));
    auto *current = QApplication::focusWidget();
    bool focusHistory = current && w.historyPanel->isAncestorOf(current);
    enabled("delete", !focusHistory && !pending && (geometry || hasMark) && panel.remove->isEnabled());
    enabled("previous", !pending && trip && (tab == P::Parts || tab == P::Points) && panel.up->isEnabled());
    enabled("next", !pending && trip && (tab == P::Parts || tab == P::Points) && panel.down->isEnabled());
    enabled("keep",
            !pending && rangeSelected && (range.first > 0 || range.last + 1 < int(trip->points.size())));
    enabled("cutStart", !pending && geometry && range.first > 0);
    enabled("cutEnd", !pending && geometry && range.last + 1 < int(trip->points.size()));
    enabled("splitStart", !pending && geometry && range.first >= part.first + 2);
    enabled("splitEnd", !pending && geometry && range.last + 2 <= part.last);
    enabled("joinBefore", !pending && geometry && segment > 0);
    enabled("joinAfter", !pending && geometry && segment + 1 < int(panel.parts.size()));
    enabled("routeJoin", !pending && geometry && segment + 1 < int(panel.parts.size()));
    bool boxReady = !pending && tab == P::Points && trip;
    const bool mayPaste = (!trip && panel.mode == P::Draw && panel.pending.empty()) || (!pending && !marks);
    for (auto id : {"rect", "joinSelection", "subtractSelection"})
        enabled(id, boxReady);
    rectangle->setEnabled(boxReady);
    rectMode->setEnabled(boxReady);
    clipboard->setEnabled(mayPaste && trip && !panel.vacant);
    enabled("paste", mayPaste);
    enabled("pasteParts", mayPaste);
    enabled("shorten", !pending && geometry);
    enabled("adapt", trip && !pending);
    enabled("trails", !pending);
    enabled("lock", trip && !pending);
    enabled("showPoints", trip && !pending);
    const auto pass = panel.passage >= 0 ? panel.passage : panel.point;
    const bool internal = geometry && !pending && tab == P::Points && pass > part.first && pass < part.last;
    auto fixed = internal ? routePassages(*trip) : std::vector<int>{};
    bool via = std::binary_search(fixed.begin(), fixed.end(), pass);
    enabled("removeVia", via && (!rangeSelected || panel.passage >= 0));
    enabled("release", via && (!rangeSelected || panel.passage >= 0));
    enabled("impose", internal && !via && !rangeSelected);
    side->findChild<QPushButton *>("desk_keep")->setText(multi ? " Garder les plages" : " Garder la plage");
    side->findChild<QPushButton *>("desk_delete")
        ->setText(panel.passage >= 0 ? " Retirer le passage"
                  : multi            ? " Retirer sans relier"
                                     : " Supprimer");
    enabled("point", !pending && (hasMark || (geometry && tab == P::Points && !rangeSelected)));
    if (!pending && !panel.ranges.empty() && panel.ranges.front().count() == 1 && trip &&
        trip->points.size() > 1)
        enabled("keep", true);
    if (multi) {
        for (auto id : {"cutStart", "cutEnd", "splitStart", "splitEnd", "joinBefore", "joinAfter",
                        "routeJoin", "reverse", "optimize", "start", "loop", "bounds", "extend"})
            enabled(id, false);
        enabled("keep", !pending);
    }
    rectState();
    span->setVisible(multi);
    unselect->setVisible(multi);
    span->setEnabled(!pending);
    unselect->setEnabled(!pending);
    if (multi) {
        QSignalBlocker stop(span);
        span->clear();
        int index = 0;
        for (auto r : panel.ranges) {
            span->addItem(QString("Plage %1 · nº %2 à %3").arg(++index).arg(r.first + 1).arg(r.last + 1));
            if (r.first == range.first)
                span->setCurrentIndex(index - 1);
        }
    }
    for (auto *button : bar->findChildren<QPushButton *>()) {
        auto title = button->property("shortTitle").toString();
        if (title.isEmpty())
            continue;
        auto *action = commands.value(button->objectName().mid(5));
        if (action && w.width() >= 1940)
            title += "  ·  " + action->shortcut().toString(QKeySequence::NativeText);
        button->setText(title);
    }
    for (auto it : {"pointer", "move", "insert", "draw", "mark", "extend"}) {
        auto *b = bar->findChild<QPushButton *>(QString("desk_") + it);
        if (!b)
            continue;
        b->setCheckable(true);
        b->setChecked(panel.mode == P::Select                              ? b->objectName() == "desk_pointer"
                      : panel.mode == P::Move || panel.mode == P::MoveMark ? b->objectName() == "desk_move"
                      : panel.mode == P::Draw                              ? b->objectName() == "desk_draw"
                      : panel.mode == P::Before || panel.mode == P::After
                          ? b->objectName() == "desk_insert"
                          : panel.mode == P::NewMark && b->objectName() == "desk_mark");
    }
    profile->setEnabled(panel.mode != P::Preview);
    profile->setCurrentIndex(panel.profile->currentIndex());
    panel.profile->hide();
    jump->setEnabled(!pending && bool(trip));
    if (!pending) {
        panel.buttons->setVisible(marks);
        panel.analysis->hide();
    }
    const auto kept = panel.keptAfterTrim();
    selectionTools->setVisible(!kept && !panel.adaptation);
    trimReview->setVisible(bool(kept));
    if (panel.adaptation && panel.proposal) {
        headline->setText("Aperçu de la trace");
        metrics->setText(modeLabel(panel.proposal->track->mode) + " · " + km(trip->length()) + " → " +
                         km(panel.proposal->track->length()));
        return;
    }
    if (kept) {
        const bool start = kept->first > 0;
        const int boundary = start ? kept->first : kept->last;
        const auto &after = *panel.proposal->track;
        headline->setText("Aperçu de coupe");
        metrics->setText(
            (start ? QString("Nouveau départ au point nº %1") : QString("Nouvelle arrivée au point nº %1"))
                .arg(boundary + 1));
        auto describe = [](TracePart range, double length) {
            const QString scope = range.count() == 1 ? QString("Point nº %1").arg(range.first + 1)
                                                     : QString("Nº %1 à %2 · %3 points")
                                                           .arg(range.first + 1)
                                                           .arg(range.last + 1)
                                                           .arg(range.count());
            return km(length) + "\n" + scope;
        };
        TracePart removed =
            start ? TracePart{0, boundary - 1} : TracePart{boundary + 1, int(trip->points.size()) - 1};
        keptSummary->setText("Conservé · " + describe(*kept, after.length()));
        removedSummary->setText("À retirer · " + describe(removed, trip->length() - after.length()));
        return;
    }
    QSignalBlocker firstBlocked(from), lastBlocked(to);
    from->setEnabled(!pending && geometry);
    to->setEnabled(!pending && geometry);
    from->setMaximum(trip ? int(trip->points.size()) : 1);
    to->setMaximum(from->maximum());
    from->setValue(range.first + 1);
    to->setValue(range.last + 1);
    coordinates->setEnabled(!pending && (hasMark || (geometry && !rangeSelected)));
    setCoordinates->setVisible(!multi && !panel.vacant);
    coordinates->setVisible(!multi && !panel.vacant);
    if (!trip) {
        headline->setText("Nouveau parcours");
        metrics->setText("Aucun point validé");
        coordinates->clear();
        positionHint->setText("Cliquez sur la carte pour dessiner un premier tronçon.");
    } else if (panel.vacant) {
        headline->setText("Sélection vide");
        metrics->setText("0 point");
        positionHint->setText("Faites un rectangle ou cliquez dans la liste.");
    } else if (marks) {
        headline->setText("Repères libres");
        metrics->setText(hasMark ? trip->marks[panel.mark].name : "Aucun repère");
        coordinates->setText(hasMark ? trip->marks[panel.mark].point.text(7) : "");
        positionHint->setText("Un repère est indépendant du tracé.");
    } else {
        const auto &p = trip->points[range.first];
        const auto &end = trip->points[range.last];
        auto &heights = w.chart->profile();
        headline->setText(rangeSelected ? "Plage sélectionnée" : QString("Point nº %1").arg(range.first + 1));
        if (rangeSelected) {
            double gain = 0, loss = 0;
            int samples = 0;
            bool estimated = false;
            for (int i = range.first + 1; i <= range.last && i < int(heights.heights.size()); ++i) {
                double d = heights.heights[i] - heights.heights[i - 1];
                if (std::isfinite(d) && !trip->points[i].newPart) {
                    gain += std::max(0., d);
                    loss -= std::min(0., d);
                    ++samples;
                    estimated |= !std::isfinite(trip->points[i].height) ||
                                 !std::isfinite(trip->points[i - 1].height) || trip->points[i].terrainStep ||
                                 trip->points[i - 1].terrainStep;
                }
            }
            auto text = QString("%1 points   ·   %2").arg(range.count()).arg(km(end.metres - p.metres));
            if (samples > 0) {
                text += QString("   ·   %1D+ %2 m   D− %3 m")
                            .arg(estimated ? "≈ " : "")
                            .arg(qRound(gain))
                            .arg(qRound(loss));
                if (samples < range.count() - 1)
                    text += "   ·   partiel";
            } else
                text += "   ·   Dénivelé inconnu";
            metrics->setText(text);
            coordinates->setText(km(p.metres) + "  →  " + km(end.metres));
        } else {
            QString summary = QString("Tronçon %1   ·   %2").arg(segment + 1).arg(km(p.metres));
            if (range.first < int(heights.heights.size()) && std::isfinite(heights.heights[range.first]))
                summary += QString("   ·   %1%2 m")
                               .arg(std::isfinite(p.height) && !p.terrainStep ? "" : "≈ ")
                               .arg(decimal(heights.heights[range.first]));
            metrics->setText(summary);
            if (!coordinates->hasFocus())
                coordinates->setText(p.geo.text(7));
        }
        positionHint->setText(rangeSelected ? "Échap pour revenir à un point."
                                            : "Maj + clic pour sélectionner une plage.");
    }
    if (multi) {
        headline->setText(QString("%1 plages").arg(panel.ranges.size()));
        double length = 0, gain = 0, loss = 0;
        int count = 0, samples = 0;
        bool approx = false;
        const auto &h = w.chart->profile().heights;
        for (auto s : panel.ranges) {
            count += s.count();
            length += s.length(*trip);
            for (int i = s.first + 1; i <= s.last && i < int(h.size()); ++i) {
                double delta = h[i] - h[i - 1];
                if (!std::isfinite(delta))
                    continue;
                gain += std::max(0., delta);
                loss -= std::min(0., delta);
                approx |= !std::isfinite(trip->points[i].height) ||
                          !std::isfinite(trip->points[i - 1].height) || trip->points[i].terrainStep ||
                          trip->points[i - 1].terrainStep;
                ++samples;
            }
        }
        auto text = QString("%1 points · %2").arg(count).arg(km(length));
        if (samples)
            text += QString(" · %1D+ %2 m  D− %3 m%4")
                        .arg(approx ? "≈ " : "")
                        .arg(qRound(gain))
                        .arg(qRound(loss))
                        .arg(samples < count - int(panel.ranges.size()) ? " *" : "");
        metrics->setText(text);
        positionHint->setText("Les numéros ajustent uniquement la plage active.");
    }
    if (panel.proposal && multi)
        positionHint->setText("Orange · retiré. Vert · ajouté. Les intervalles restent intacts.");
    else if (panel.proposal)
        positionHint->setText(panel.proposal->patch ? "Orange · trajet initial. Vert · nouveau trajet."
                                                    : "C pour cadrer les deux tracés.");
    profileHint->setText(pending ? "Ctrl+Entrée pour appliquer, Échap pour annuler."
                         : multi ? "Suppr laisse des coupures. Ctrl+V remplace chaque plage."
                         : rangeSelected
                             ? "Le recalcul s’arrête aux deux bornes de la sélection."
                             : "R ouvre le choix de la portion. A rattache la trace aux chemins.");
}
void EditDesk::findPosition() {
    if (!panel.trip)
        return;
    auto text = jump->text().simplified().toLower().replace(',', '.');
    auto &pts = panel.trip->points;
    bool ok = false;
    int index = 0;
    if (text.endsWith("m") || text.contains('.')) {
        bool metres = text.endsWith("m") && !text.endsWith("km");
        text.remove("km").remove("m");
        double target = text.trimmed().toDouble(&ok) * (metres ? 1. : 1000.);
        if (!std::isfinite(target) || target < 0 || target > panel.trip->length())
            ok = false;
        auto it = std::lower_bound(pts.begin(), pts.end(), target,
                                   [](const Point &pt, double m) { return pt.metres < m; });
        index = std::min(int(it - pts.begin()), int(pts.size()) - 1);
        if (index && target - pts[index - 1].metres < pts[index].metres - target)
            --index;
    } else
        index = text.remove('#').toInt(&ok) - 1;
    if (!ok || index < 0 || index >= int(pts.size())) {
        panel.message("Indiquez un numéro de point ou une distance en km.");
        jump->selectAll();
        return;
    }
    panel.selectOnChart(index);
    center();
    jump->clear();
    panel.list->setFocus();
}
void EditDesk::changeRange(bool start) {
    if (!panel.trip)
        return;
    int a = from->value() - 1, b = to->value() - 1;
    if (start && a > b)
        b = a;
    if (!start && b < a)
        a = b;
    if (panel.multiple()) {
        auto chosen = panel.ranges;
        if (a <= b && b <= partAt(*panel.trip, a).last && span->currentIndex() >= 0 &&
            span->currentIndex() < int(chosen.size())) {
            chosen.at(span->currentIndex()) = {a, b};
            panel.setRanges(selectRanges(*panel.trip, {}, std::move(chosen), SelectionOp::Replace), b);
        } else
            panel.message("Gardez les deux bornes dans le même tronçon.");
    } else
        panel.selectRange(a, b, false);
    refresh();
}
bool EditDesk::stopRectangle() {
    if (!rectangle->isChecked())
        return false;
    rectangle->setChecked(false);
    return true;
}
void EditDesk::rectState() {
    if (!panel.desktop || !panel.active())
        return;
    bool on = rectangle->isEnabled() && rectangle->isChecked();
    w.map->rectangleTool(on, on ? SelectionOp(rectMode->currentIndex()) : SelectionOp::Replace);
}
void EditDesk::chooseSpan(int i) {
    if (i < 0 || i >= int(panel.ranges.size()))
        return;
    auto r = panel.ranges[i];
    panel.setRanges(panel.ranges, r.first);
    w.map->focusVertex(r.first);
}
void EditDesk::cut(bool before) {
    auto range = panel.selectedRange();
    panel.perform(C(before ? C::TrimBefore : C::TrimAfter, before ? range.first : range.last), true);
}
void EditDesk::split(bool before) {
    auto range = panel.selectedRange();
    panel.perform(C(before ? C::SplitBefore : C::SplitAfter, before ? range.first : range.last));
}
void EditDesk::join(bool previous) {
    auto part = panel.parts.at(panel.partIndex());
    panel.perform(C(C::Join, previous ? part.first - 1 : part.last), true);
}
void EditDesk::center() {
    if (panel.proposal) {
        w.map->fitPortion();
        w.map->setFocus();
        return;
    }
    if (panel.multiple()) {
        w.map->highlightRanges(panel.ranges, true);
        return;
    }
    auto range = panel.selectedRange();
    if (panel.tabs->currentIndex() == P::Marks || range.first == range.last)
        panel.focus->click();
    else
        w.map->highlightHistory(Portion{double(range.first), double(range.last), {}}, true);
}
void EditDesk::recalculate(bool attach) {
    auto s = panel.selectedRange();
    auto mode = profile->currentData().toString();
    if (panel.multiple() && !attach)
        panel.routeMany(mode, false, false);
    else if (s.first == s.last || attach)
        panel.routeOptions(panel.point, attach);
    else
        panel.routeSection(s.first, s.last, mode, false);
}

void EditDesk::commandsList() {
    QDialog d(&w);
    d.setObjectName("editCommands");
    d.setWindowTitle("Commandes d’édition");
    d.resize(1020, std::min(w.height() - 104, 1140));
    auto *l = new QVBoxLayout(&d);
    l->setContentsMargins(17, 15, 17, 15);
    auto *search = new QLineEdit;
    search->setObjectName("commandSearch");
    search->setPlaceholderText("Rechercher une commande ou un raccourci…");
    l->addWidget(search);
    auto *list = new QTreeWidget;
    list->setObjectName("commandList");
    list->setHeaderLabels({"Commande", "À la souris", "Clavier"});
    list->setRootIsDecorated(false);
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    list->setColumnWidth(2, 185);
    l->addWidget(list, 1);
    static const QHash<QString, QString> gestures{
        {"pointer", "Clic sur le point, la liste ou le profil"},
        {"move", "Glisser le point blanc ou le repère"},
        {"rect", "Ctrl + glisser sur le fond de carte"},
        {"compare", "Comparer dans la barre du haut"},
        {"variant", "Comparer → Variante ou Variante de l’aperçu"},
        {"overlay", "Comparer → Ajouter GPX"},
        {"fitAll", "Comparer → Cadrer"},
        {"relief", "Relief dans la barre du haut"},
        {"blocked", "Clic droit sur une voie ou Projet → Voies exclues"},
        {"color", "Liste des couleurs de la trace en haut"},
        {"openProject", "Projet → Ouvrir un projet"},
        {"saveProject", "Projet → Enregistrer le projet"},
        {"joinSelection", "Ctrl + Maj + glisser sur le fond"},
        {"subtractSelection", "Ctrl + Alt + glisser sur le fond"},
        {"adapt", "Chemins autorisés → Recalculer toute la trace"},
        {"trails", "Chemins autorisés dans le volet droit"},
        {"showPoints", "Tous les points sur la carte"},
        {"lock", "Cadenas en haut de la carte"},
        {"impose", "Cliquer sur un relevé puis Imposer ce passage"},
        {"release", "Losange → Libérer sans recalcul"},
        {"removeVia", "Losange → Retirer le passage ou Suppr"},
        {"shorten", "Sélectionner puis cliquer sur Raccourcir"},
        {"copy", "Copier → Copier la sélection"},
        {"cut", "Copier → Couper la sélection"},
        {"paste", "Copier → Remplacer ou coller après"},
        {"pasteParts", "Copier → Coller en tronçons séparés"},
        {"gaps", "Copier → Retirer sans relier"},
        {"insert", "Ctrl + clic sur la carte ou Insérer"},
        {"before", "Insérer avant à droite puis cliquer"},
        {"extend", "Prolonger puis cliquer sur la carte"},
        {"draw", "Tronçon puis cliquer sur la carte"},
        {"mark", "Clic droit sur la carte → Créer un repère"},
        {"fit", "Cadrer à droite ou double-clic dans la liste"},
        {"range", "Sélectionner la ligne dans Tronçons"},
        {"previous", "Glisser la ligne de la liste vers le haut"},
        {"next", "Glisser la ligne de la liste vers le bas"},
        {"keep", "Garder la plage à droite"},
        {"delete", "Corbeille dans la liste ou Supprimer"},
        {"cutStart", "Couper avant à droite"},
        {"cutEnd", "Couper après à droite"},
        {"splitStart", "Scinder avant à droite"},
        {"splitEnd", "Scinder après à droite"},
        {"joinBefore", "Joindre avant à droite"},
        {"joinAfter", "Joindre après à droite"},
        {"routeJoin", "Routage → Raccorder au tronçon suivant"},
        {"reverse", "Inverser tronçon dans le panneau de droite"},
        {"export", "Exporter à droite"},
        {"calculate", "Choisir la liaison puis Recalculer"},
        {"match", "Rattacher dans la barre d’outils"},
        {"filters", "Filtre GPS dans la barre d’outils"},
        {"analysis", "Analyse dans la barre d’outils"},
        {"direct", "Liste des liaisons → Ligne droite"},
        {"jump", "Champ de recherche à gauche"},
        {"settings", "Routage → Choisir la portion et le profil"},
        {"optimize", "Profils → Actions → Optimiser l’ordre"},
        {"start", "Actions du point → Commencer la boucle ici"},
        {"loop", "Tronçons → Actions → Fermer"},
        {"vtt", "Liste des liaisons → VTT"},
        {"point", "Actions → Nom et altitude ou Modifier le repère"},
        {"enduro", "Liste des liaisons → Moto"},
        {"rando", "Liste des liaisons → Rando pédestre"},
        {"bounds", "Modifier une portion sur la carte"},
        {"all", "Cadrage sur la carte"},
        {"history", "Historique en haut à droite"},
        {"book", "Roadbook en haut à droite"},
        {"save", "Exporter GPX en haut à droite"},
        {"undo", "Flèche gauche au-dessus de la liste"},
        {"redo", "Flèche droite au-dessus de la liste"},
        {"fullscreen", "Icône en haut à droite"},
        {"mapOnly", "Maj+clic sur l’icône plein écran"},
        {"opacity", "Carte seule ou éditeur"},
        {"cancel", "Annuler sous la liste"},
        {"validate", "Appliquer sous la liste"},
        {"manual", "Projet → Guide d’utilisation"},
        {"catalog", "Raccourcis en haut à droite"}};
    auto update = [&] {
        list->clear();
        for (int i = 0; i < catalog.size(); ++i) {
            auto *action = catalog[i];
            auto key = action->shortcut().toString(QKeySequence::NativeText);
            auto mouse = gestures.value(action->objectName().mid(4), "Menu Outils sous la liste");
            if (!(action->text() + " " + key + " " + mouse)
                     .contains(search->text().trimmed(), Qt::CaseInsensitive))
                continue;
            auto *row = new QTreeWidgetItem(list, {action->text(), mouse, key});
            row->setIcon(0, action->icon());
            row->setData(0, Qt::UserRole, i);
            row->setSizeHint(0, QSize(100, 31));
            row->setDisabled(!action->isEnabled() || action == commands["catalog"]);
            if (!row->isDisabled() && !list->currentItem())
                list->setCurrentItem(row);
        }
    };
    connect(search, &QLineEdit::textChanged, &d, update);
    update();
    auto *action = label("Ctrl + glisser sur le fond sélectionne un rectangle. Sur la trace, le même geste "
                         "recalcule le trajet.",
                         13, false, theme().muted);
    action->setWordWrap(true);
    l->addWidget(action);
    auto run = [&] {
        if (list->currentItem() && !list->currentItem()->isDisabled())
            d.accept();
    };
    connect(search, &QLineEdit::returnPressed, &d, run);
    connect(list, &QTreeWidget::itemActivated, &d, run);
    if (d.exec() == QDialog::Accepted && list->currentItem())
        catalog.at(list->currentItem()->data(0, Qt::UserRole).toInt())->trigger();
}
} // namespace offroad
