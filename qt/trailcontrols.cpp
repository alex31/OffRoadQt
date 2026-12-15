// SPDX-License-Identifier: GPL-3.0-or-later
#include "trailcontrols.h"
#include "profile.h"
#include "render.h"
#include "style.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QScreen>
#include <QScrollArea>
#include <QStackedWidget>

namespace offroad {
namespace {
class ScaleSelector final : public QComboBox {
    QIcon arrow = icon("down", theme().brand);
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QPainter p(this);
        arrow.paint(&p, width() - 29, (height() - 20) / 2, 20, 20);
    }
};

class SampleLine final : public QWidget {
    TrailScale scale;
    int level;

  public:
    SampleLine(TrailScale s, int row) : scale(s), level(row) { setFixedSize(58, 22); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f5f2e7"));
        p.drawRoundedRect(rect(), 5, 5);
        if (level < 0) {
            p.setBrush(privateHatch());
            p.drawRoundedRect(rect(), 5, 5);
            return;
        }
        // Le même trait que sur la carte au zoom 16.
        p.setPen(trailPen(scale, level, 2.7));
        p.drawLine(4, height() / 2, width() - 4, height() / 2);
    }
};

class RuleBox final : public QCheckBox {
  public:
    RuleBox(TrailScale scale, int row, bool detail) {
        const auto &group = trailGroup(scale);
        const auto &item = group.levels[row];
        setCursor(Qt::PointingHandCursor);
        setFont(typeface(13, QFont::Medium));
        setFixedHeight(detail ? 35 : 26);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto title = (*item.code ? QString(item.code) + "   " : QString()) + item.title;
        setText(detail ? title + "   ·   " + item.description : title);
        setAccessibleName(QString("%1 · %2").arg(group.title, title));
        auto tag = scale == TrailScale::Tracks && row >= 6 ? "highway" : group.key;
        setToolTip(QString("%1 · %2\n%3 = %4\nDécocher pour exclure de tous les calculs avec ce profil.")
                       .arg(title, item.description, tag, row ? item.value : "non renseigné"));
        setAccessibleDescription(item.description);
        QPixmap swatch(96, 36);
        swatch.setDevicePixelRatio(2);
        swatch.fill(Qt::transparent);
        QPainter p(&swatch);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f5f2e7"));
        p.drawRoundedRect(QRect(0, 0, 48, 18), 4, 4);
        p.setPen(trailPen(scale, row, 2.7));
        p.drawLine(4, 9, 44, 9);
        p.end();
        setIcon(QIcon(swatch));
        setIconSize(QSize(48, 18));
    }
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
    void paintEvent(QPaintEvent *) override {
        const auto &c = theme();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || hasFocus()) {
            p.setBrush(QColor(c.low));
            p.setPen(hasFocus() ? QPen(QColor(c.brand)) : QPen(Qt::NoPen));
            p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 5, 5);
        }
        const int center = height() / 2;
        if (!isEnabled())
            p.setOpacity(.63);
        p.setPen(QPen(QColor(isChecked() ? c.brand : c.muted), 1.25));
        p.setBrush(QColor(isChecked() ? c.brand : c.bg));
        p.drawRoundedRect(QRectF(3.5, center - 7.5, 15, 15), 3.5, 3.5);
        if (isChecked()) {
            p.setPen(QPen(Qt::white, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{7., center + .1}, {10., center + 3.}, {15., center - 3.}});
        }
        icon().paint(&p, QRect(QPoint(25, center - iconSize().height() / 2), iconSize()));
        const auto area = rect().adjusted(31 + iconSize().width(), 0, -1, 0);
        p.setPen(QColor(isChecked() ? c.text : c.caution));
        p.drawText(area, Qt::AlignVCenter | Qt::AlignLeft,
                   fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
    }
};

QScrollArea *scrollPanel(QWidget *contents) {
    auto *s = new QScrollArea;
    contents->setObjectName("panel");
    s->setWidget(contents);
    s->setWidgetResizable(true);
    s->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s->setFocusPolicy(Qt::NoFocus);
    return s;
}

QHBoxLayout *levelRow(TrailScale scale, int index) {
    const auto &group = trailGroup(scale);
    const auto &item = group.levels[index];
    auto *row = new QHBoxLayout;
    row->setSpacing(9);
    row->addWidget(new SampleLine(scale, index));
    auto *code = label(item.code, 12, true, theme().muted);
    code->setFixedWidth(23);
    row->addWidget(code);
    auto *title = label(item.title, 13, true);
    {
        auto *text = new QVBoxLayout;
        text->setSpacing(0);
        text->addWidget(title);
        text->addWidget(label(item.description, 12, false, theme().muted));
        row->addLayout(text, 1);
    }
    const auto key = scale == TrailScale::Tracks && index >= 6 ? "highway" : group.key;
    title->setToolTip(
        QString("%1\n%2 = %3").arg(item.description, key, index ? item.value : "non renseigné"));
    return row;
}
} // namespace

TrailLegend::TrailLegend(QWidget *parent) : QFrame(parent) {
    const auto &c = theme();
    setObjectName("trailLegend");
    setAttribute(Qt::WA_NoMousePropagation);
    setStyleSheet(
        QString("QFrame#trailLegend{background:%1;border:1px solid %2;border-radius:12px;}"
                "QComboBox{background:%3;color:%4;border:1px solid %2;border-radius:7px;padding:5px 9px;}"
                "QComboBox::drop-down{border:none;width:26px;}"
                "QComboBox::down-arrow{image:none;}"
                "QComboBox QAbstractItemView{background:%1;color:%4;selection-background-color:%3;}")
            .arg(c.bg, c.edge, c.low, c.text));
    floating(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(13, 11, 13, 10);
    layout->setSpacing(7);
    auto *top = new QHBoxLayout;
    selector = new ScaleSelector;
    selector->setCursor(Qt::PointingHandCursor);
    selector->setObjectName("legendScale");
    selector->setAccessibleName("Niveaux affichés sur la carte");
    selector->setFont(typeface(14, QFont::Bold));
    selector->setMinimumHeight(34);
    top->addWidget(selector, 1);
    auto *close = button({}, "close", "tool", "Fermer la légende");
    close->setObjectName("closeLegend");
    connect(close, &QPushButton::clicked, this, &TrailLegend::dismissed);
    top->addWidget(close);
    layout->addLayout(top);
    auto *pages = new QStackedWidget;
    for (int i = 0; i < trailScaleCount; ++i) {
        auto scale = TrailScale(i);
        const auto &g = trailGroup(scale);
        selector->addItem(g.title);
        auto *page = new QWidget;
        auto *entries = new QVBoxLayout(page);
        entries->setContentsMargins(0, 0, 0, 0);
        entries->setSpacing(6);
        auto *hint = label(g.caption, 12, false, c.muted);
        hint->setWordWrap(true);
        entries->addWidget(hint);
        auto *access = new QHBoxLayout;
        access->addWidget(new SampleLine(scale, -1));
        access->addWidget(label("Accès privé · Autorisation à vérifier", 12, true, theme().caution), 1);
        entries->addLayout(access);
        entries->addSpacing(2);
        for (int j = 0; j < int(g.levels.size()); ++j)
            entries->addLayout(levelRow(scale, j));
        entries->addSpacing(2);
        QString key = "Chevrons blancs · Sens du parcours\n";
        if (scale == TrailScale::Tracks)
            key += "Tirets verts · Itinéraire VTT\n";
        auto *detail = label(key + "E · Point d’eau     ! · Accès limité ou gué", 12, false, c.muted);
        entries->addWidget(detail);
        entries->addStretch();
        pages->addWidget(scrollPanel(page));
    }
    layout->addWidget(pages, 1);
    connect(selector, &QComboBox::currentIndexChanged, pages, &QStackedWidget::setCurrentIndex);
    connect(selector, &QComboBox::currentIndexChanged, this,
            [this](int i) { emit scaleChanged(TrailScale(i)); });
    auto *settings = button(" Chemins autorisés…", "settings", "outline");
    settings->setObjectName("legendRules");
    connect(settings, &QPushButton::clicked, this, &TrailLegend::settingsRequested);
    layout->addWidget(settings);
}
void TrailLegend::setScale(TrailScale scale) {
    selector->setCurrentIndex(int(scale));
}
void TrailLegend::mousePressEvent(QMouseEvent *e) {
    e->accept();
}
void TrailLegend::mouseReleaseEvent(QMouseEvent *e) {
    e->accept();
}
void TrailLegend::wheelEvent(QWheelEvent *e) {
    e->accept();
}

TrailPanel::TrailPanel(QWidget *parent, bool inDialog) : QFrame(parent), dialog(inDialog) {
    const auto &c = theme();
    setObjectName(dialog ? "trailDialogBody" : "allowedTrails");
    setStyleSheet(
        QString("QFrame#allowedTrails {background:%1;border-left:1px solid %2;border-bottom:1px solid %2;}"
                "QComboBox {background:%3;color:%4;border:1px solid %2;border-radius:6px;padding:4px 5px;}"
                "QComboBox QAbstractItemView{background:%1;color:%4;selection-background-color:%3;}"
                "QPushButton{padding:0 4px;}"
                "QPushButton#trailHeading{background:%1;color:%4;text-align:left;}"
                "QPushButton#trailHeading:hover{background:%3;}"
                "QPushButton[role='mode']:checked{background:%5;color:%6;}"
                "QCheckBox{color:%4;background:%1;spacing:9px;border-radius:5px;padding:0 4px;}"
                "QCheckBox:hover{background:%3;} QCheckBox:focus{border:1px solid %6;}"
                "QCheckBox:disabled{color:%7;} QCheckBox:unchecked:enabled{color:%8;}"
                "QCheckBox::indicator{width:16px;height:16px;}")
            .arg(c.bg, c.edge, c.low, c.text, c.tint, c.brand, c.muted, c.caution));
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(dialog ? 0 : 12, dialog ? 0 : 8, dialog ? 0 : 10, dialog ? 0 : 9);
    outer->setSpacing(6);
    auto *top = new QHBoxLayout;
    top->setSpacing(4);
    heading = button(" Chemins autorisés", "down", "plain", "Déplier ou replier les catégories autorisées");
    heading->setObjectName("trailHeading");
    heading->setFont(typeface(16, QFont::Bold));
    heading->setCheckable(true);
    heading->setFixedHeight(34);
    top->addWidget(heading);
    profile = new QComboBox;
    profile->setObjectName("trailProfile");
    profile->setAccessibleName("Profil de routage actif");
    profile->setToolTip("Profil pour la trace, les portions et les glissements");
    profile->setFont(typeface(13, QFont::DemiBold));
    profile->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    profile->setMinimumContentsLength(6);
    profile->setMinimumHeight(33);
    for (const auto &mode : {"vtt", "enduro", "rando", "bicycle", "pedestrian", "motorcycle", "car", "truck"})
        profile->addItem(modeLabel(mode), QString(mode));
    top->addWidget(profile, 1);
    outer->addLayout(top);
    heading->setVisible(!dialog);
    profile->setVisible(!dialog);
    connect(profile, &QComboBox::activated, this, [this] { emit profileSelected(mode()); });

    body = new QWidget;
    auto *column = new QVBoxLayout(body);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    auto *categories = new QHBoxLayout;
    categories->setSpacing(1);
    auto *group = new QButtonGroup(this);
    column->addLayout(categories);
    const QStringList shortNames{"Pistes", "Niv. VTT", "Sol", "Rando"};
    for (int i = 0; i < trailScaleCount; ++i) {
        const auto scale = TrailScale(i);
        const auto &g = trailGroup(scale);
        auto *tab = button(shortNames[i], {}, "mode", g.caption);
        tabs[i] = tab;
        tab->setObjectName("scale_" + QString(g.key));
        tab->setProperty("caption", shortNames[i]);
        tab->setAccessibleName(g.title);
        tab->setCheckable(true);
        tab->setFixedHeight(28);
        tab->setFont(typeface(12, QFont::DemiBold));
        tab->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        categories->addWidget(tab, 1);
        group->addButton(tab, i);
        connect(tab, &QPushButton::clicked, this, [this, scale] { reveal(scale); });

        labels[i] = label(g.title, 13, true, c.brand);
        labels[i]->setToolTip(g.caption);
        labels[i]->setStyleSheet("color:" + c.brand + ";background:" + c.low +
                                 ";padding:3px 6px;border-radius:4px;");
        column->addWidget(labels[i]);
        auto *sheet = new QWidget;
        sections[i] = sheet;
        auto *levels = new QGridLayout(sheet);
        levels->setAlignment(Qt::AlignTop);
        levels->setContentsMargins(0, 0, 0, 0);
        levels->setSpacing(0);
        for (int j = 0; j < int(g.levels.size()); ++j) {
            const auto &item = g.levels[j];
            auto *check = new RuleBox(scale, j, dialog);
            check->setObjectName(QString("general_%1_%2").arg(g.key, item.value));
            choices[i].push_back(check);
            levels->addWidget(check, j, 0);
            connect(check, &QCheckBox::clicked, this, [this, scale, j](bool on) {
                rules.set(scale, j, on ? TrailUse::General : TrailUse::Excluded);
                updateCounts();
                emit rulesChanged();
            });
        }
        column->addWidget(sheet);
    }
    auto *foot = new QHBoxLayout;
    summary = label({}, 12, true, c.muted);
    summary->setObjectName("trailSummary");
    foot->addWidget(summary, 1);
    reset = button("Tout autoriser", "undo", "action", "Recocher les quatre groupes du profil courant");
    reset->setObjectName("resetTrailRules");
    reset->setFixedHeight(24);
    reset->setFont(typeface(12, QFont::DemiBold));
    foot->addWidget(reset);
    column->addLayout(foot);
    connect(reset, &QPushButton::clicked, this, [this] {
        rules = {};
        updateCounts();
        emit rulesChanged();
    });
    outer->addWidget(body);
    whole = button(" Recalculer toute la trace", "route", "primary",
                   "Adapter tous les tronçons à ce profil et à ces chemins");
    whole->setObjectName("recalculateTrack");
    whole->setFixedHeight(35);
    outer->addWidget(whole);
    whole->hide();
    connect(whole, &QPushButton::clicked, this, &TrailPanel::recalculate);
    connect(heading, &QPushButton::toggled, this, [this](bool on) {
        body->setVisible(on);
        heading->setIcon(icon(on ? "down" : "up", theme().brand));
        updateCounts();
    });
    setExpanded(true);
    reveal(TrailScale::Tracks);
}
QString TrailPanel::mode() const {
    return profile->currentData().toString();
}
void TrailPanel::setExpanded(bool on) {
    heading->setChecked(on);
}
bool TrailPanel::expanded() const {
    return heading->isChecked();
}
void TrailPanel::fitAvailableSpace(int height) {
    if (dialog)
        return;
    const bool all = height >= 1100;
    const bool small = height < 400;
    if (all == overview && small == compact)
        return;
    overview = all;
    compact = small;
    const int cols = compact ? 2 : 1;
    for (int i = 0; i < trailScaleCount; ++i) {
        auto *layout = static_cast<QGridLayout *>(sections[i]->layout());
        for (auto *item : choices[i])
            layout->removeWidget(item);
        for (int j = 0; j < int(choices[i].size()); ++j) {
            auto *box = choices[i][j];
            auto &item = trailGroup(TrailScale(i)).levels[j];
            QString title = item.title;
            if (compact) {
                if (i == 0)
                    title = QStringList{"Non cotée",     "Dur",    "Ferme",   "Mixte",
                                        "Plutôt meuble", "Meuble", "Sentier", "Équestre"}[j];
                if (i == 2 && j == 7)
                    title = "Très accidenté";
                if (i == 3 && j == 4)
                    title = "Exigeante";
                if (i == 3 && j == 6)
                    title = "Alpin exigeant";
                if (i == 3 && j == 7)
                    title = "Alpin difficile";
            }
            box->setText((*item.code ? QString(item.code) + "  " : QString()) + title);
            box->setIconSize(compact ? QSize(27, 16) : QSize(48, 18));
            box->setFont(typeface(compact ? 12 : 13, QFont::Medium));
            layout->addWidget(box, j / cols, j % cols);
        }
    }
    updateCounts();
}
void TrailPanel::reveal(TrailScale scale) {
    setExpanded(true);
    int i = int(scale);
    tabs.at(i)->setChecked(true);
    selected = i;
    updateCounts();
}
void TrailPanel::display(const QString &name, const TrailRules &active, bool editable, bool canRecalculate) {
    profile->setCurrentIndex(profile->findData(name));
    profile->setEnabled(editable);
    for (auto *sheet : sections)
        sheet->setEnabled(editable);
    reset->setEnabled(editable && rules.excludedCount() > 0);
    whole->setVisible(!dialog && canRecalculate);
    whole->setEnabled(editable);
    if (active != rules) {
        rules = active;
        updateCounts();
    }
}
void TrailPanel::updateCounts() {
    const int total = rules.excludedCount();
    QStringList details;
    for (int i = 0; i < trailScaleCount; ++i) {
        auto scale = TrailScale(i);
        const auto &g = trailGroup(scale);
        int n = rules.excludedCount(scale);
        auto *tab = tabs[i];
        auto text = tab->property("caption").toString();
        if (n) {
            text += QString(" · %1").arg(n);
            details << QString("%1 · %2").arg(g.title).arg(n);
        }
        tab->setVisible(!overview);
        labels[i]->setVisible(overview);
        labels[i]->setText(QString(g.title) +
                           (n ? QString(" · %1 exclu%2").arg(n).arg(n > 1 ? "s" : "") : QString{}));
        sections[i]->setVisible(overview || selected == i);
        tab->setText(text);
        for (int j = 0; j < int(choices[i].size()); ++j)
            choices[i][j]->setChecked(rules.get(scale, j) == TrailUse::General);
    }
    auto count = total == 0   ? QString("Toutes les catégories")
                 : total == 1 ? QString("1 catégorie exclue")
                              : QString("%1 catégories exclues").arg(total);
    summary->setText(count);
    summary->setToolTip(details.join("\n"));
    heading->setToolTip(
        count + "\nLes quatre filtres se cumulent. Les modifications valent pour les prochains calculs.");
    reset->setEnabled(profile->isEnabled() && total > 0);
}
bool editTrailRules(QWidget *parent, const QString &mode, TrailScale initial, TrailRules &rules) {
    QDialog d(parent);
    d.setObjectName("trailRules");
    d.setWindowTitle("Chemins autorisés · " + modeLabel(mode));
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->addWidget(label("Chemins autorisés · " + modeLabel(mode), 19, true));
    auto *note = label("Décochez une catégorie pour l’exclure de tous les calculs, glissements compris. Les "
                       "quatre filtres se cumulent.",
                       13, false, theme().muted);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *panel = new TrailPanel(&d, true);
    panel->display(mode, rules, true, false);
    panel->reveal(initial);
    layout->addWidget(panel, 1);
    auto *actions = new QHBoxLayout;
    auto *cancel = button("Annuler", {}, "outline");
    cancel->setObjectName("cancelTrailRules");
    auto *accept = button(" Enregistrer", "check", "primary");
    accept->setObjectName("applyTrailRules");
    accept->setDefault(true);
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(accept);
    layout->addLayout(actions);
    QObject::connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(accept, &QPushButton::clicked, &d, &QDialog::accept);
    d.resize(660, std::min(550, d.screen()->availableGeometry().height() - 48));
    if (d.exec() != QDialog::Accepted || panel->value() == rules)
        return false;
    rules = panel->value();
    return true;
}
} // namespace offroad
