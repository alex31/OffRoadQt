// SPDX-License-Identifier: GPL-3.0-or-later
#include "adaptation.h"
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include <QComboBox>
#include <QSlider>

namespace offroad {
void Planner::recalculateTrack() {
    if (!result || result->length() < 1.) {
        map->flash("Ouvrez une trace à recalculer.");
        return;
    }
    if (live || working || selection || detached || tracePanel->pendingEdit()) {
        map->flash("Terminez la modification en cours avant de recalculer la trace.");
        return;
    }
    auto settings = tracePanel->active() ? tracePanel->routingOptions() : plan.options;
    applyRoutingRules(settings);
    if (!tracePanel->active())
        tracePanel->open(true);
    if (!tracePanel->active() || tracePanel->pendingEdit()) {
        map->flash("Terminez le dessin en cours avant de recalculer la trace.");
        return;
    }
    tracePanel->planMode(settings.mode);
    tracePanel->adaptWhole(settings);
}

void TracePanel::setupAdaptation(QVBoxLayout *layout) {
    const auto &c = theme();
    auto *frame = new QFrame;
    shapeControls = frame;
    shapeControls->setObjectName("shapeControls");
    shapeControls->setStyleSheet(
        QString("QFrame#shapeControls{background:%1;border-radius:9px;}"
                "QSlider::groove:horizontal{height:5px;border-radius:2px;background:%2;}"
                "QSlider::handle:horizontal{width:16px;margin:-6px 0;background:%3;border-radius:8px;}"
                "QSlider:focus{border:1px solid %3;}")
            .arg(c.low, c.edge, c.brand));
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(11, 10, 11, 10);
    box->setSpacing(4);
    auto *title = new QHBoxLayout;
    title->addWidget(label("Respect de la forme", 14, true), 1);
    shapeValue = label({}, 14, true, c.brand);
    shapeValue->setObjectName("shapeValue");
    title->addWidget(shapeValue);
    box->addLayout(title);
    fidelity = new QSlider(Qt::Horizontal);
    fidelity->setObjectName("shapeSlider");
    fidelity->setAccessibleName("Respect de la forme du parcours");
    fidelity->setRange(-100, 100);
    fidelity->setSingleStep(5);
    fidelity->setPageStep(25);
    fidelity->setFixedHeight(26);
    fidelity->setToolTip("0,5 · distance totale la plus proche\n1 · équilibre\n2 · tracé le plus fidèle\nLes "
                         "chemins décochés restent exclus.");
    box->addWidget(fidelity);
    auto *ends = new QHBoxLayout;
    ends->addWidget(label("0,5 · Longueur", 12, true, c.muted));
    ends->addStretch();
    auto *center = button("1 · Équilibre", {}, "action", "Revenir au compromis entre forme et longueur");
    center->setFixedHeight(23);
    center->setFont(typeface(12, QFont::DemiBold));
    connect(center, &QPushButton::clicked, this, [this] {
        if (fidelity->value() == 0)
            updateAdaptation();
        else
            fidelity->setValue(0);
        w.map->setFocus();
    });
    ends->addWidget(center);
    ends->addStretch();
    ends->addWidget(label("Forme · 2", 12, true, c.muted));
    box->addLayout(ends);
    shapeVariants = new QComboBox;
    shapeVariants->setObjectName("shapeVariants");
    shapeVariants->setAccessibleName("Propositions de recalcul");
    shapeVariants->setToolTip(
        "Comparer directement les tracés, classés de la distance la plus proche à la forme la plus fidèle.");
    shapeVariants->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    shapeVariants->setMinimumContentsLength(12);
    shapeVariants->setFont(typeface(13, QFont::DemiBold));
    connect(shapeVariants, &QComboBox::activated, this, [this](int n) {
        updateAdaptation(n);
        w.map->setFocus();
    });
    box->addWidget(shapeVariants);
    shapeSummary = label({}, 13, false, c.muted);
    shapeSummary->setWordWrap(true);
    shapeSummary->setObjectName("shapeSummary");
    shapeSummary->setToolTip("Écart moyen entre les deux tracés, estimé dans l’ordre du parcours. Les "
                             "coupures sont traitées séparément.");
    box->addWidget(shapeSummary);
    connect(fidelity, &QSlider::valueChanged, this, [this] { updateAdaptation(); });
    connect(fidelity, &QSlider::sliderReleased, w.map, [this] { w.map->setFocus(); });
    layout->addWidget(shapeControls);
    shapeControls->hide();
}
void TracePanel::adaptWhole(Options settings) {
    if (!active() || mode != Select || !trip)
        return;
    const auto base = trip;
    auto candidates = std::make_shared<Adaptation>();
    std::atomic_int progress = 0;
    runJob(
        "Recalcul de toute la trace · " + modeLabel(settings.mode),
        [base, maps = w.maps, settings, candidates, &progress](const Stop &cancel) {
            *candidates = adaptTrack(maps, *base, settings, cancel,
                                     [&progress](int n, int total) { progress = 100 * n / total; });
            return TrackChange{};
        },
        [this, base, candidates](TrackChange) {
            if (base != trip || base != w.result)
                return;
            adaptation = candidates;
            shapeVariants->clear();
            for (auto &v : candidates->choices) {
                shapeVariants->addItem(QString("%1 / %2    %3    ·    écart %4 m")
                                           .arg(shapeVariants->count() + 1)
                                           .arg(candidates->choices.size())
                                           .arg(km(v.track->length()))
                                           .arg(qRound(v.shapeError)));
            }
            shapeVariants->setVisible(candidates->choices.size() > 1);
            previousMode = mode;
            mode = Preview;
            if (w.useProject)
                w.changes.markChanged();
            updateAdaptation();
            w.map->setFocus();
            w.map->fit();
            w.map->flash("Original en tirets bleus · Proposition en vert · Espace pour comparer");
        },
        &progress);
}
void TracePanel::updateAdaptation(int overrideIndex) {
    if (!adaptation || mode != Preview || !trip)
        return;
    const auto ratio = std::exp2(fidelity->value() / 100.);
    const auto count = adaptation->choices.size();
    const bool manual = overrideIndex >= 0 && size_t(overrideIndex) < count;
    const auto index = manual ? size_t(overrideIndex) : adaptation->best(ratio);
    shapeVariants->setCurrentIndex(int(index));
    const auto &v = adaptation->choices[index];
    shapeValue->setText(count == 1 ? "Choix unique" : manual ? "Choix manuel" : decimal(ratio, 2));
    fidelity->setEnabled(count > 1);
    double change = v.track->length() - trip->length();
    const auto magnitude = std::abs(change);
    const auto percentage = 100. * magnitude / trip->length();
    const QString sign = change < 0 ? "−" : "+";
    const auto gain = magnitude < 100. ? QString("%1 m").arg(qRound(magnitude)) : km(magnitude);
    const auto percent = percentage < .05 ? QString("< 0,1") : sign + decimal(percentage, 1);
    QString delta = magnitude < .5 ? QString("Longueur inchangée") : sign + gain + " (" + percent + " %)";
    auto error = QString("Écart moyen de forme · %1 m").arg(qRound(v.shapeError));
    QString info = count == 1 ? QString("Un seul tracé trouvé.\n") + error : error;
    if (adaptation->circuits == 1)
        info.prepend("Boucle fermée sans aller-retour\n");
    else if (adaptation->circuits > 1)
        info.prepend(QString("%1 boucles sans aller-retour\n").arg(adaptation->circuits));
    if (v.skippedStops)
        info += QString("\n%1 points de route utilisés comme dessin.").arg(v.skippedStops);
    if (v.alternateJoins)
        info += "\nRaccord de remplacement · vérifiez les extrémités.";
    if (std::max(v.startOffset, v.endOffset) > 10) {
        const auto text = traceParts(*v.track).size() == 1
                              ? QString("\nDépart décalé de %1 m · arrivée de %2 m.")
                              : QString("\nÉcarts max. · départs %1 m · arrivées %2 m.");
        info += text.arg(qRound(v.startOffset)).arg(qRound(v.endOffset));
    }
    if (v.maxOffset > 30 && v.maxOffset > std::max(v.startOffset, v.endOffset) + 1.)
        info += QString("\nDécalage max. des appuis · %1 m").arg(qRound(v.maxOffset));
    if (v.track->uncertain > 0)
        info += "\nAccès moto à vérifier sur " + km(v.track->uncertain) + ".";
    if (std::abs(change) > trip->length() * .5)
        info += "\nÉcart de longueur important · vérifiez les détours.";
    shapeSummary->setStyleSheet(QString("color:%1;")
                                    .arg(std::abs(change) > trip->length() * .5 || v.maxOffset > 100
                                             ? theme().caution
                                             : theme().muted));
    shapeSummary->setText(info);
    auto detail = count == 1 ? delta
                             : delta + (manual ? QString(" · choix %1").arg(index + 1)
                                               : " · forme " + decimal(ratio, 2));
    if (proposal && proposal->track == v.track) {
        if (proposal->detail != detail) {
            proposal->detail = detail;
            // Une variation du curseur ne doit pas relancer l'analyse
            // ou la construction de la liste de points pour le même candidat.
            hint->setText(detail + "\n" + km(trip->length()) + " → " + km(v.track->length()) + "   ·   " +
                          QString::number(v.track->points.size()) + " points");
        }
        return;
    }
    if (proposal && w.useProject)
        w.changes.markChanged();
    auto name = QString("Trace entière · ") + modeLabel(v.track->mode);
    proposal = Proposal{v.track, v.oldToNew, name, detail, 0, {}, {}};
    w.updateButtons();
}
} // namespace offroad
