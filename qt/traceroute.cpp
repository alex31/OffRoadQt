// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include "trackrouting.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QSpinBox>
#include <QTabBar>
#include <numeric>

namespace offroad {
void TracePanel::routeJoin(int index) {
    if (!trip)
        return;
    auto o = routingOptions();
    QString title = "Raccorder les tronçons · " + modeLabel(o.mode);
    runJob(
        title,
        [base = trip, maps = w.maps, index, o](const Stop &stop) {
            return joinByRoute(maps, *base, index, o, stop);
        },
        [this, title](TrackChange result) {
            auto added = result.track.length() - trip->length();
            stage(std::move(result), title, "Liaison calculée de " + km(added), true);
        });
}
Options TracePanel::routingOptions() const {
    return optionsFor(profile->currentData().toString());
}
Options TracePanel::optionsFor(const QString &name) const {
    auto o = w.plan.options;
    if (!name.isEmpty() && o.mode != name) {
        o.mode = name;
        if (name == "vtt" || name == "enduro")
            o.avoidUnpaved = false;
        if (mobileProfile(name) != "pedestrian" && name != "bicycle")
            o.avoidStairs = false;
        if (name != "car" && name != "truck" && name != "motorcycle")
            o.avoidTolls = o.avoidMotorways = false;
    }
    w.applyRoutingRules(o);
    return o;
}

void TracePanel::drawPoints() {
    auto kind = mode == Before  ? TraceCommand::InsertBefore
                : mode == After ? TraceCommand::InsertAfter
                                : TraceCommand::NewPart;
    auto name = profile->currentData().toString();
    if (multiple() && mode != Draw) {
        SectionOptions config;
        config.direct = name.isEmpty();
        config.profile = optionsFor(name);
        config.names = names.mid(0, pending.size());
        QString title = QString("Ajouter à %1 plages").arg(ranges.size());
        runJob(
            title,
            [base = trip, maps = w.maps, kind, coords = pending, chosen = ranges,
             config](const Stop &cancel) {
                TrackChange result;
                result.oldToNew.resize(base->points.size());
                std::iota(result.oldToNew.begin(), result.oldToNew.end(), 0);
                for (auto i = chosen.rbegin(); i != chosen.rend(); ++i) {
                    int index = kind == TraceCommand::InsertBefore ? i->first : i->last;
                    auto part = drawSection(maps, result.track.empty() ? base.get() : &result.track, index,
                                            kind, coords, config, cancel);
                    for (int &v : result.oldToNew)
                        if (v >= 0)
                            v = part.oldToNew.at(v);
                    result.track = std::move(part.track);
                    result.selected = part.selected;
                }
                return result;
            },
            [this, title](TrackChange result) {
                stage(std::move(result), title, "Les passages sont répétés sur chaque plage.", true);
            });
        return;
    }
    if (anchorsOnly() && mode != Draw) {
        int adjacent = row() + (mode == Before ? -1 : 1);
        if (adjacent >= 0 && adjacent < int(anchors.size()) &&
            anchors[adjacent] >= parts[partIndex()].first && anchors[adjacent] <= parts[partIndex()].last) {
            routeSection(std::min(point, anchors[adjacent]), std::max(point, anchors[adjacent]), name, false,
                         30., false, pending);
            return;
        }
    }
    if (name.isEmpty()) {
        TraceCommand cmd(kind, point);
        cmd.positions = pending;
        cmd.names = names.mid(0, pending.size());
        perform(std::move(cmd));
        return;
    }
    SectionOptions o;
    o.profile = optionsFor(name);
    o.names = names.mid(0, pending.size());
    runJob(
        "Calcul du tracé",
        [initial = trip, index = point, kind, coords = pending, maps = w.maps, o](const Stop &cancel) {
            return drawSection(maps, initial.get(), index, kind, coords, o, cancel);
        },
        [this, name](TrackChange result) {
            stage(std::move(result), "Tracer en " + modeLabel(name),
                  QString("%1 points de passage").arg(pending.size()), true);
        });
}

void TracePanel::routingMenu(QMenu *menu, int index) {
    if (!trip || index < 0 || index >= int(trip->points.size()))
        return;
    menu->setObjectName("traceRoutingMenu");
    if (active() &&
        (multiple() || anchor >= 0 || tabs->currentIndex() == Parts || tabs->currentIndex() == Sections))
        menu->addAction("Raccourcir par les chemins    S", this, &TracePanel::shorten);
    auto choose = [this, index](bool attach) {
        if (!active())
            select(Points, index);
        if (active())
            routeOptions(index, attach);
    };
    menu->addAction(icon("route"), "Choisir la portion et le profil…", this, [choose] { choose(false); })
        ->setObjectName("changeProfile");
    menu->addAction(icon("map"), "Rattacher aux chemins…", this, [choose] { choose(true); })
        ->setObjectName("attachRoads");
    if (partAt(*trip, index).last + 1 < int(trip->points.size())) {
        menu->addAction(icon("route"), "Raccorder au tronçon suivant", this,
                        [this, index] {
                            if (!active())
                                select(Parts, index);
                            if (active())
                                routeJoin(index);
                        })
            ->setObjectName("connectNext");
    }
    menu->addSeparator();
    auto mode = profile->currentData().toString();
    menu->addSection(mode.isEmpty() ? "Ligne droite" : modeLabel(mode));
    auto bounds = partAt(*trip, index);
    auto quick = [&](QString text, QString id, int a, int b) {
        if (a >= b || trip->points[b].metres - trip->points[a].metres < 1.)
            return;
        auto distance = km(trip->points[b].metres - trip->points[a].metres);
        auto *action = menu->addAction(text + " · " + distance, this, [=, this] {
            if (!active())
                select(Points, index);
            if (active())
                routeSection(a, b, mode, false);
        });
        action->setObjectName(id);
    };
    quick("Du début du tronçon à ce point", "profileBefore", bounds.first, index);
    quick("De ce point à la fin", "profileAfter", index, bounds.last);
    quick("Tout le tronçon", "profilePart", bounds.first, bounds.last);
    menu->addSeparator();
    menu->addAction(icon("pencil"), "Recalculer entre deux bornes…", this, [this] { w.toggleEdit(); })
        ->setEnabled(!trip->airLine);
    menu->addAction(icon("settings"), "Choisir les chemins autorisés…", &w, &Planner::chooseTrailRules);
}

void TracePanel::routeOptions(int at, bool attach) {
    if (!trip || mode != Select)
        return;
    if (!multiple() && partAt(*trip, at).count() < 2) {
        message("Prolongez ce tronçon avant de le recalculer.");
        return;
    }
    const auto &c = theme();
    QDialog d(&w);
    d.setObjectName("traceRouter");
    d.setMinimumWidth(440);
    auto title = attach ? "Rattacher aux chemins" : "Routage par portion";
    d.setWindowTitle(title);
    d.setStyleSheet(
        QString(
            "QDialog{background:%1;} QCheckBox{color:%2;} "
            "QSpinBox,QComboBox{background:%3;color:%2;border:1px solid %4;border-radius:6px;padding:6px;}")
            .arg(c.bg, c.text, c.low, c.edge));
    auto *box = new QVBoxLayout(&d);
    box->setContentsMargins(21, 17, 21, 16);
    box->setSpacing(13);
    box->addWidget(label(title, 19, true));
    auto *form = new QFormLayout;
    form->setVerticalSpacing(10);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    box->addLayout(form);
    auto *scope = new QComboBox;
    scope->setObjectName("routeScope");
    auto part = partAt(*trip, at);
    auto distance = [&](int a, int b) { return km(trip->points[b].metres - trip->points[a].metres); };
    std::vector<std::pair<int, int>> scopes;
    auto add = [&](QString name, int a, int b) {
        if (a >= b || trip->points[b].metres - trip->points[a].metres < 1.)
            return;
        scope->addItem(name + " · " + distance(a, b));
        scopes.emplace_back(a, b);
    };
    add("Tronçon sélectionné", part.first, part.last);
    if (parts.size() > 1) {
        scope->addItem("Toute la trace · " + km(trip->length()));
        scopes.emplace_back(-1, -1);
        if (tabs->currentIndex() != Parts)
            scope->setCurrentIndex(scope->count() - 1);
    }
    int previous = part.first, next = part.last;
    auto range = selectedRange();
    if (multiple()) {
        scope->addItem(QString("Sélection · %1 plages disjointes").arg(ranges.size()));
        scopes.emplace_back(-2, -2);
        scope->setCurrentIndex(scope->count() - 1);
    } else if (range.first < range.last && tabs->currentIndex() != Parts) {
        add("Plage sélectionnée", range.first, range.last);
        scope->setCurrentIndex(scope->count() - 1);
    }
    for (int id : routePassages(*trip)) {
        if (id > previous && id < at)
            previous = id;
        if (id < next && id > at)
            next = id;
    }
    add("Étape précédente → ici", previous, at);
    add("Ici → étape suivante", at, next);
    if (previous != part.first)
        add("Début → ici", part.first, at);
    if (next != part.last)
        add("Ici → fin", at, part.last);
    if (at > part.first)
        add("Point précédent → ici", at - 1, at);
    if (at < part.last)
        add("Ici → point suivant", at, at + 1);
    scope->addItem("Deux points du tronçon…");
    scopes.emplace_back(part.first, part.last);
    form->addRow(label("Portée"), scope);
    auto *pair = new QWidget;
    auto *row = new QHBoxLayout(pair);
    row->setContentsMargins(0, 0, 0, 0);
    auto *from = new QSpinBox, *to = new QSpinBox;
    from->setObjectName("routeFirst");
    to->setObjectName("routeLast");
    from->setRange(part.first + 1, part.last);
    from->setValue(std::min(at + 1, part.last));
    to->setRange(part.first + 2, part.last + 1);
    to->setValue(part.last + 1);
    from->setPrefix("Nº ");
    to->setPrefix("Nº ");
    row->addWidget(from, 1);
    row->addWidget(label("→"));
    row->addWidget(to, 1);
    form->addRow(pair);
    auto *profiles = new QComboBox;
    profiles->setObjectName("sectionProfile");
    for (int i = attach ? 1 : 0; i < profile->count(); ++i)
        profiles->addItem(profile->itemText(i), profile->itemData(i));
    auto name = profile->currentData().toString();
    if (name.isEmpty() && attach)
        name = w.plan.options.mode;
    profiles->setCurrentIndex(std::max(0, profiles->findData(name)));
    form->addRow(label("Liaison"), profiles);
    auto *tolerance = new QSpinBox;
    tolerance->setObjectName("matchDistance");
    tolerance->setRange(1, 1000);
    tolerance->setSuffix(" m");
    tolerance->setValue(30);
    auto *stops = new QCheckBox("Garder les étapes intermédiaires");
    stops->setChecked(true);
    stops->setObjectName("keepVia");
    if (attach) {
        form->addRow(label("Écart maximal"), tolerance);
        delete stops;
        stops = nullptr;
    } else {
        form->addRow(stops);
        delete tolerance;
        tolerance = nullptr;
    }
    auto *fords = new QCheckBox("Éviter les gués");
    auto *ferries = new QCheckBox("Éviter les ferries");
    auto *stairs = new QCheckBox("Éviter les escaliers");
    auto *unpaved = new QCheckBox("Éviter les voies non revêtues");
    auto *motorways = new QCheckBox("Éviter les autoroutes");
    auto *tolls = new QCheckBox("Éviter les péages");
    for (auto *b : {fords, ferries, stairs, unpaved, motorways, tolls})
        form->addRow(b);
    fords->setObjectName("sectionFords");
    auto vehicle = [&] {
        auto name = profiles->currentData().toString();
        auto cfg = optionsFor(name);
        fords->setVisible(!name.isEmpty());
        fords->setChecked(cfg.avoidFords);
        ferries->setVisible(!name.isEmpty());
        ferries->setChecked(cfg.avoidFerries);
        stairs->setVisible(mobileProfile(name) == "pedestrian" || name == "bicycle");
        stairs->setChecked(cfg.avoidStairs);
        unpaved->setVisible(!name.isEmpty() && name != "vtt" && name != "enduro");
        unpaved->setChecked(cfg.avoidUnpaved);
        motorways->setVisible(name == "car" || name == "truck" || name == "motorcycle");
        tolls->setVisible(!motorways->isHidden());
        motorways->setChecked(cfg.avoidMotorways);
        tolls->setChecked(cfg.avoidTolls);
    };
    connect(profiles, &QComboBox::currentIndexChanged, &d, vehicle);
    vehicle();
    auto *tip = label(
        attach ? "Le moteur recherche les voies compatibles proches de la trace. Les parties trop éloignées "
                 "restent hors réseau. Les données GPS seront remplacées sur la partie recalculée."
               : "Le nouveau profil s’applique uniquement à la portion choisie. Vérifiez le tracé en vert "
                 "avant de valider.",
        13, false, c.muted);
    tip->setWordWrap(true);
    box->addWidget(tip);
    auto *actions = new QHBoxLayout;
    auto *quit = button("Annuler", "", "outline");
    quit->setAutoDefault(false);
    auto *start = button(" Prévisualiser", "route", "primary");
    start->setDefault(true);
    start->setObjectName("routePreview");
    actions->addStretch();
    actions->addWidget(quit);
    actions->addWidget(start);
    box->addLayout(actions);
    connect(quit, &QPushButton::clicked, &d, &QDialog::reject);
    connect(start, &QPushButton::clicked, &d, &QDialog::accept);
    auto update = [&] {
        bool custom = scope->currentIndex() + 1 == scope->count();
        pair->setVisible(custom);
        start->setEnabled(!custom || from->value() < to->value());
    };
    connect(scope, &QComboBox::currentIndexChanged, &d, update);
    connect(from, &QSpinBox::valueChanged, &d, update);
    connect(to, &QSpinBox::valueChanged, &d, update);
    update();
    if (d.exec() != QDialog::Accepted)
        return;
    auto [a, b] = scopes.at(scope->currentIndex());
    if (!pair->isHidden()) {
        a = from->value() - 1;
        b = to->value() - 1;
    }
    auto chosen = profiles->currentData().toString();
    planMode(chosen);
    auto settings = optionsFor(chosen);
    settings.avoidFords = fords->isChecked();
    settings.avoidFerries = ferries->isChecked();
    settings.avoidStairs = stairs->isChecked();
    settings.avoidUnpaved = unpaved->isChecked();
    settings.avoidMotorways = motorways->isChecked();
    settings.avoidTolls = tolls->isChecked();
    if (a == -2) {
        routeMany(chosen, attach, false, attach ? tolerance->value() : 30., !attach && stops->isChecked(),
                  settings);
        return;
    }
    routeSection(a, b, chosen, attach, attach ? tolerance->value() : 30., !attach && stops->isChecked(), {},
                 true, settings);
}
void TracePanel::routeSection(int a, int b, const QString &name, bool attach, double tolerance, bool preserve,
                              std::optional<std::vector<Geo>> ordered, bool useOptions, Options settings) {
    if (!trip || mode == Preview)
        return;
    SectionOptions options{useOptions ? settings : optionsFor(name),
                           name.isEmpty(),
                           attach,
                           tolerance,
                           preserve,
                           std::move(ordered)};
    if (mode == Before || mode == After)
        options.names = names.mid(0, pending.size());
    QString label =
        name.isEmpty() ? "Ligne droite" : (attach ? "Rattachement · " : "Recalcul · ") + modeLabel(name);
    auto computed = std::make_shared<RouteChange>();
    runJob(
        label,
        [initial = trip, maps = w.maps, a, b, computed, options](const Stop &stop) {
            *computed = routeBetween(maps, *initial, a, b, options, stop);
            return std::move(computed->change);
        },
        [this, label, attach, computed](TrackChange result) {
            QString detail = attach ? QString("%1 rattachés · %2 conservés hors réseau")
                                          .arg(km(computed->attached), km(computed->unmatched))
                                    : "Vérifiez la liaison proposée en vert.";
            std::optional<TraceEdit> patch;
            if (computed->detour)
                patch = TraceEdit{computed->part, computed->detour, computed->shift};
            stage(std::move(result), label, detail, true, std::move(patch));
        });
}
void TracePanel::reorderAnchors(int from, int to) {
    if (from <= 0 || to <= 0 || from + 1 >= int(anchors.size()) || to + 1 >= int(anchors.size())) {
        message("Les extrémités d’une section restent fixes.");
        return;
    }
    const auto &s = sections.at(sectionIndex());
    int lo = std::min(from, to), hi = std::max(from, to);
    if (anchors[lo] <= s.first || anchors[hi] >= s.last) {
        message("Les étapes doivent rester dans leur section.");
        return;
    }
    auto order = anchors;
    int moved = order[from];
    order.erase(order.begin() + from);
    order.insert(order.begin() + to, moved);
    std::vector<Geo> via;
    for (int i = lo; i <= hi; ++i)
        via.push_back(trip->points[order[i]].geo);
    routeSection(anchors[lo - 1], anchors[hi + 1], s.mode, false, 30., false, std::move(via));
}
void TracePanel::optimize(int a, int b) {
    if (!trip)
        return;
    auto section = sections[sectionIndex()];
    if (a < section.first || b > section.last) {
        message("Plusieurs profils. Sélectionnez une section dans Profils.");
        return;
    }
    if (section.mode.isEmpty()) {
        perform(TraceCommand(TraceCommand::ReorderRange, a, b), true);
        return;
    }
    std::vector<int> stops{a};
    for (int id : anchors)
        if (id > a && id < b && trip->points[id].metres > trip->points[a].metres &&
            trip->points[id].metres < trip->points[b].metres)
            stops.push_back(id);
    stops.push_back(b);
    if (stops.size() < 4) {
        message("Deux étapes intermédiaires sont nécessaires pour le tri.");
        return;
    }
    auto order = visitOrder(*trip, stops);
    if (order == stops) {
        message("Aucun ordre plus court trouvé.");
        return;
    }
    std::vector<Geo> via;
    for (size_t i = 1; i + 1 < order.size(); ++i)
        via.push_back(trip->points[order[i]].geo);
    routeSection(a, b, section.mode, false, 30., false, std::move(via));
}
} // namespace offroad
