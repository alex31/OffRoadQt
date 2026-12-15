// SPDX-License-Identifier: GPL-3.0-or-later
#include "comparison.h"
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include <QColorDialog>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QTreeWidget>
#include <QtConcurrentRun>

namespace offroad {
QColor documentColor(int id, quint32 custom) {
    constexpr QRgb colors[] = {0xff3157da, 0xffcb4f0e, 0xff8939b8, 0xff008571,
                               0xffa23266, 0xff594523, 0xff006982, 0xff337736};
    return QColor::fromRgb(custom ? custom : colors[id % std::size(colors)]);
}
namespace {
enum Column { Name, Distance, Delta, Gain, Loss, Difficulty, Rated, Paved, Dirt, Unknown, Fords, Private };
QString percentTip(double metres, const QString &label) {
    return label + " · " + km(metres);
}
} // namespace
ComparisonPanel::ComparisonPanel(Planner &owner, QWidget *parent) : QFrame(parent), w(owner) {
    setObjectName("comparisonPanel");
    auto &c = theme();
    setStyleSheet(
        QString(
            "QFrame#comparisonPanel{background:%1;border-top:1px solid %2;}"
            "QTreeWidget{border:0;background:%1;color:%3;alternate-background-color:%4;}"
            "QTreeWidget::item{padding:3px;}QTreeWidget::item:selected{background:%5;color:%3;}"
            "QHeaderView::section{border:0;border-bottom:1px solid %2;background:%4;color:%6;padding:4px;}"
            "QPushButton{padding:0 10px;}")
            .arg(c.bg, c.edge, c.text, c.low, c.tint, c.muted));
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(15, 6, 15, 8);
    box->setSpacing(4);
    auto *head = new QHBoxLayout;
    head->setSpacing(5);
    box->addLayout(head);
    head->addWidget(label("Parcours", 17, true));
    summary = label({}, 12, false, c.muted);
    head->addWidget(summary, 1);
    auto make = [&](QString id, QString shortName, QString glyph, QString tip) {
        auto *b = button(shortName, glyph, "plain", tip);
        b->setObjectName(id);
        b->setFixedHeight(31);
        head->addWidget(b);
        return b;
    };
    auto *open = make("addGpx", " Ajouter GPX", "open", "Superposer un ou plusieurs fichiers · Ctrl+Alt+O");
    branch = make("createVariant", " Variante", "plus",
                  "Créer une variante du parcours actif ou de l’aperçu · Ctrl+Maj+D");
    activate = make("activateLayer", "Activer", {}, "Éditer cette trace · double-clic");
    only = make("hideLayers", "Isoler", {}, "Masquer les autres parcours");
    all = make("showLayers", "Tout afficher", {}, "Afficher ensemble tous les parcours");
    fit = make("fitLayers", " Cadrer", "fit", "Cadrer les parcours visibles · Maj+F");
    rename = make("renameLayer", {}, "pencil", "Renommer le parcours dans le projet");
    remove = make("removeLayer", {}, "trash", "Retirer ce parcours du projet");
    auto *close = make("closeLayers", {}, "close", "Masquer le comparateur · F10");
    table = new QTreeWidget;
    table->setObjectName("comparisonTable");
    table->setAccessibleName("Comparaison des variantes et des fichiers GPX");
    table->setRootIsDecorated(false);
    table->setAlternatingRowColors(true);
    table->setFont(typeface(13));
    table->setUniformRowHeights(true);
    table->setHeaderLabels({"Parcours · double-clic pour activer", "Distance", "Écart", "D+", "D−",
                            "Max. VTT / piste", "Coté VTT", "Revêtu", "Non revêtu", "Sol inconnu", "Gués",
                            "Privé connu"});
    auto *h = table->header();
    h->setStretchLastSection(false);
    h->setFont(typeface(12, QFont::DemiBold));
    h->setSectionResizeMode(Name, QHeaderView::Stretch);
    h->setMinimumSectionSize(54);
    const int widths[] = {0, 99, 106, 82, 82, 137, 88, 84, 108, 108, 60, 106};
    for (int i = 1; i <= Private; ++i)
        table->setColumnWidth(i, widths[i]);
    table->headerItem()->setToolTip(Delta, "Distance par rapport au parcours actif");
    table->headerItem()->setToolTip(
        Difficulty,
        "Difficulté VTT et grade de piste les plus élevés connus. ? indique une information absente.");
    table->headerItem()->setToolTip(Rated, "Part de la distance avec cotation VTT connue");
    table->headerItem()->setToolTip(Private, "Les données d’accès peuvent être incomplètes.");
    table->setMinimumHeight(78);
    box->addWidget(table, 1);
    table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table, &QTreeWidget::customContextMenuRequested, this, &ComparisonPanel::detailsMenu);
    connect(table, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *item, int) { activateDoc(item->data(Name, Qt::UserRole).toInt()); });
    connect(table, &QTreeWidget::currentItemChanged, this, [this] { updateCommands(); });
    connect(table, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int col) {
        if (col != Name)
            return;
        int n = item->data(Name, Qt::UserRole).toInt();
        if (n < 0 || n == w.changes.document() || n >= w.changes.documentCount())
            return;
        auto v = w.changes.display(n);
        v.visible = item->checkState(Name) == Qt::Checked;
        w.changes.setDisplay(n, v);
        w.useProject = true;
        w.updateWorkspace();
    });
    connect(branch, &QPushButton::clicked, &w, &Planner::addVariant);
    connect(activate, &QPushButton::clicked, this, [this] { activateDoc(selected()); });
    connect(fit, &QPushButton::clicked, w.map, &MapWidget::fitOverlays);
    connect(open, &QPushButton::clicked, &w, &Planner::chooseOverlay);
    connect(only, &QPushButton::clicked, this, [this] { showAll(false); });
    connect(all, &QPushButton::clicked, this, [this] { showAll(true); });
    connect(close, &QPushButton::clicked, this, [this] { w.showComparison(false); });
    connect(rename, &QPushButton::clicked, this, &ComparisonPanel::renameLayer);
    connect(remove, &QPushButton::clicked, this, &ComparisonPanel::deleteLayer);
    hide();
}
ComparisonPanel::~ComparisonPanel() {
    if (canceled)
        *canceled = true;
}
int ComparisonPanel::selected() const {
    return table->currentItem() ? table->currentItem()->data(Name, Qt::UserRole).toInt() : -2;
}
void ComparisonPanel::updateCommands() {
    bool ok = !w.working && !w.live;
    int index = selected();
    bool other = ok && index >= 0 && index != w.changes.document();
    rename->setEnabled(ok && index >= 0);
    remove->setEnabled(other);
    activate->setEnabled(other);
    only->setEnabled(ok && rows.size() > 1);
    all->setEnabled(ok && rows.size() > 1);
    fit->setEnabled(ok && !rows.empty());
    bool preview = bool(w.tracePanel->proposal || w.proposal.track);
    branch->setEnabled(ok && (preview || (w.result && !w.detached && !w.tracePanel->pendingEdit())));
    branch->setText(preview ? " Variante de l’aperçu" : " Variante");
}
void ComparisonPanel::activateDoc(int id) {
    if (id < 0 || id == w.changes.document() || id >= w.changes.documentCount())
        return;
    if (w.tracePanel->proposal || w.proposal.track) {
        w.map->flash("Appliquez l’aperçu, créez une variante ou annulez avant de changer de parcours.");
        return;
    }
    w.navigateHistory(id, true);
}
void ComparisonPanel::showAll(bool on) {
    for (int n = 0; n < w.changes.documentCount(); ++n) {
        auto v = w.changes.display(n);
        v.visible = on;
        w.changes.setDisplay(n, v);
    }
    w.useProject = true;
    w.updateWorkspace();
    refresh();
    if (on)
        w.map->fitOverlays();
}
void ComparisonPanel::renameLayer() {
    int n = selected();
    if (n < 0 || n >= w.changes.documentCount())
        return;
    bool ok = false;
    auto title = QInputDialog::getText(&w, "Renommer dans le projet", "Nom du parcours", QLineEdit::Normal,
                                       w.changes.names().at(n), &ok);
    if (!ok || title.trimmed().isEmpty())
        return;
    w.changes.renameDocument(n, title);
    w.useProject = true;
    w.refreshHistory();
    w.updateWorkspace();
    refresh();
}
void ComparisonPanel::deleteLayer() {
    int n = selected();
    if (n < 0 || n >= w.changes.documentCount() || n == w.changes.document())
        return;
    if (QMessageBox::question(
            &w, "Retirer un parcours",
            QString("Retirer « %1 » et son historique du projet ? Le fichier GPX reste intact.")
                .arg(w.changes.names()[n]),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return;
    w.changes.closeDocument(n);
    w.useProject = true;
    w.updateButtons();
    refresh();
}
void ComparisonPanel::detailsMenu(QPoint at) {
    auto *item = table->itemAt(at);
    if (!item)
        return;
    table->setCurrentItem(item);
    int id = selected();
    if (id < 0)
        return;
    QMenu menu(&w);
    if (id != w.changes.document())
        menu.addAction("Activer", this, [this, id] { activateDoc(id); });
    menu.addAction("Renommer dans le projet…", this, &ComparisonPanel::renameLayer);
    menu.addAction("Couleur du parcours…", this, [this, id] {
        auto view = w.changes.display(id);
        auto color = QColorDialog::getColor(documentColor(id, view.color), &w, "Couleur du parcours");
        if (!color.isValid())
            return;
        view.color = color.rgb();
        w.changes.setDisplay(id, view);
        w.useProject = true;
        w.colorTrace();
        w.updateWorkspace();
        refresh();
    });
    if (id != w.changes.document())
        menu.addAction("Retirer du projet…", this, &ComparisonPanel::deleteLayer);
    menu.exec(table->viewport()->mapToGlobal(at));
}
void ComparisonPanel::drawMetrics(QTreeWidgetItem *item, const TraceFacts &s, double baseline) {
    double delta = s.length - baseline;
    item->setText(Distance, km(s.length));
    item->setText(Delta, std::abs(delta) < .5 ? "—" : (delta > 0 ? "+" : "−") + km(std::abs(delta)));
    item->setText(Gain, s.elevation());
    item->setText(Loss, s.elevation(false));
    item->setText(Difficulty, (s.inferred ? QString("≈ ") : QString()) + s.difficulty());
    item->setText(Rated, s.surfacePart(s.rated));
    item->setText(Paved, s.surfacePart(s.paved));
    item->setText(Dirt, s.surfacePart(s.dirt));
    item->setText(Unknown, s.surfacePart(s.unknown));
    item->setText(Fords, s.noRoadData ? "?" : QString::number(s.fords));
    item->setText(Private, s.privateMetres > 0 ? (s.inferred ? "≈ " : "") + km(s.privateMetres)
                           : s.privatePoint    ? "Ponctuel"
                           : s.noRoadData      ? "?"
                                               : "—");
    item->setToolTip(Fords, s.noRoadData ? "Aucune donnée de franchissement fiable dans le GPX."
                                         : "Gués signalés dans les données du parcours.");
    item->setToolTip(Private, "Accès privés connus sur le parcours · ? indique une couverture inconnue.");
    if (s.inferred) {
        for (int c : {Rated, Paved, Dirt, Unknown})
            item->setText(c, "≈ " + item->text(c));
        item->setToolTip(Name, "Caractéristiques estimées à proximité des voies OBF. Aucun point déplacé.");
    }
    item->setToolTip(Gain, "≈ estimations incluses · * altitudes partielles");
    item->setToolTip(Loss, item->toolTip(Gain));
    item->setToolTip(Paved, percentTip(s.paved, "Revêtu"));
    item->setToolTip(Dirt, percentTip(s.dirt, "Non revêtu"));
    item->setToolTip(Unknown, percentTip(s.unknown, "Sol inconnu"));
    item->setToolTip(Rated, percentTip(s.rated, "Cotation VTT renseignée"));
    item->setToolTip(Difficulty, "S · cotation VTT maximale connue. G · grade maximal connu des pistes. Un ? "
                                 "signale une donnée manquante.");
    for (int col = 1; col <= Private; ++col)
        item->setTextAlignment(col, Qt::AlignCenter);
}
void ComparisonPanel::schedule() {
    if (scheduled)
        return;
    scheduled = true;
    QTimer::singleShot(0, this, [this] {
        scheduled = false;
        refresh();
    });
}
void ComparisonPanel::stale() {
    measuredMaps.reset();
    schedule();
}
void ComparisonPanel::refresh() {
    if (w.updatingProject)
        return;
    auto &h = w.changes;
    auto names = h.names();
    auto active = h.document();
    std::vector<Row> next;
    std::vector<VisibleTrack> overlay;
    try {
        for (int i = 0; i < h.documentCount(); ++i) {
            auto v = h.display(i);
            if (isHidden() && !v.visible)
                continue;
            auto track = i == active ? w.result : h.documentTrack(i);
            if (!track)
                continue;
            auto color = documentColor(i, v.color);
            if (v.visible && i != active)
                overlay.push_back({track, color, names[i]});
            next.push_back({i, names[i], track, color, i == active, v.visible});
        }
    } catch (const std::exception &e) {
        w.map->flash(QString::fromUtf8(e.what()));
        return;
    }
    w.map->setOverlays(std::move(overlay));
    if (isHidden()) {
        if (canceled)
            *canceled = true;
        rows.clear();
        return;
    }
    Journey preview = w.tracePanel->proposal ? w.tracePanel->proposal->track : w.proposal.track;
    if (preview)
        next.push_back({-1, "Aperçu", preview, QColor("#00765f"), false, true});
    if (next == rows && measuredMaps == w.maps && measuredTerrain == w.chart->terrainPath()) {
        updateCommands();
        return;
    }
    bool changed =
        std::none_of(rows.begin(), rows.end(), [&](auto &r) { return r.active && r.document == active; });
    int toSelect = changed ? active : selected();
    rows = std::move(next);
    measuredMaps = w.maps;
    measuredTerrain = w.chart->terrainPath();
    if (canceled)
        *canceled = true;
    QSignalBlocker block(table);
    table->clear();
    double reference = w.result ? w.result->length() : 0;
    for (const auto &row : rows) {
        auto *item = new QTreeWidgetItem(table);
        item->setData(Name, Qt::UserRole, row.document);
        item->setText(Name, (row.active ? "Actif  ·  " : "") + row.name);
        item->setToolTip(Name,
                         row.name + (row.active ? " · parcours en édition"
                                                : " · double-clic pour éditer, clic droit pour les options"));
        if (!row.active && row.document >= 0)
            item->setCheckState(Name, row.visible ? Qt::Checked : Qt::Unchecked);
        QPixmap chip(14, 14);
        chip.fill(row.color);
        item->setIcon(Name, QIcon(chip));
        if (row.active)
            item->setFont(Name, typeface(13, QFont::Bold));
        drawMetrics(item, measureTrace(*row.track, elevationProfile(*row.track)), reference);
        if (row.document == toSelect)
            table->setCurrentItem(item);
    }
    if (!table->currentItem() && table->topLevelItemCount())
        table->setCurrentItem(table->topLevelItem(0));
    summary->setText(QString("%1 · écarts par rapport au parcours actif").arg(rows.size()));
    updateCommands();
    if (rows.empty())
        return;
    canceled = std::make_shared<std::atomic_bool>(false);
    auto *job = new QFutureWatcher<std::vector<TraceFacts>>(this);
    connect(job, &QFutureWatcher<std::vector<TraceFacts>>::finished, this,
            [this, job, flag = canceled, reference] {
                job->deleteLater();
                if (*flag || flag != canceled)
                    return;
                auto data = job->result();
                QSignalBlocker guard(table);
                for (int i = 0; i < table->topLevelItemCount() && i < int(data.size()); ++i)
                    drawMetrics(table->topLevelItem(i), data[i], reference);
            });
    job->setFuture(QtConcurrent::run([saved = rows, maps = measuredMaps, dir = measuredTerrain,
                                      flag = canceled] {
        std::vector<TraceFacts> data;
        try {
            for (auto &row : saved) {
                if (*flag)
                    break;
                auto profile = elevationProfile(*row.track, maps.get(), [&] { return flag->load(); }, dir);
                if (!*flag)
                    data.push_back(measureTrace(*row.track, profile, nearbyAttributes(*row.track, *maps, [&] {
                        return flag->load();
                    })));
            }
        } catch (const std::exception &) { /* Conserver les mesures GPX. */
        }
        return data;
    }));
}
} // namespace offroad
