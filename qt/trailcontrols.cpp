// SPDX-License-Identifier: GPL-3.0-or-later
#include "trailcontrols.h"
#include "profile.h"
#include "render.h"
#include "style.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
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
    QColor color;

  public:
    explicit RuleBox(bool exception) : color(exception ? "#ae590d" : "#00745e") {
        setCursor(Qt::PointingHandCursor);
        setFixedSize(94, 32);
    }
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(width() / 2, height() / 2);
        if (hasFocus() || underMouse()) {
            p.setBrush(QColor(theme().low));
            p.setPen(hasFocus() ? QPen(QColor(theme().brand)) : QPen(Qt::NoPen));
            p.drawRoundedRect(QRectF(-15, -14, 30, 28), 6, 6);
        }
        p.setPen(QPen(isChecked() ? color : QColor(theme().muted), 1.4));
        p.setBrush(isChecked() ? color : QColor(theme().bg));
        p.drawRoundedRect(QRectF(-8.5, -8.5, 17, 17), 4, 4);
        if (isChecked()) {
            p.setPen(QPen(Qt::white, 2., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{-4.5, 0}, {-1., 3.5}, {5., -3.5}});
        }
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

QHBoxLayout *levelRow(TrailScale scale, int index, bool detail) {
    const auto &group = trailGroup(scale);
    const auto &item = group.levels[index];
    auto *row = new QHBoxLayout;
    row->setSpacing(9);
    row->addWidget(new SampleLine(scale, index));
    auto *code = label(item.code, 12, true, theme().muted);
    code->setFixedWidth(23);
    row->addWidget(code);
    auto *title = label(item.title, 13, true);
    if (detail) {
        title->setFixedWidth(155);
        row->addWidget(title);
        row->addWidget(label(item.description, 13, false, theme().muted), 1);
    } else {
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
            entries->addLayout(levelRow(scale, j, false));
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

bool editTrailRules(QWidget *parent, const QString &mode, TrailScale initial, TrailRules &rules) {
    const auto &c = theme();
    QDialog d(parent);
    d.setObjectName("trailRules");
    d.setWindowTitle("Chemins autorisés · " + modeLabel(mode));
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(22, 18, 22, 16);
    layout->setSpacing(10);
    auto *header = new QHBoxLayout;
    header->addWidget(label("Chemins autorisés", 21, true));
    header->addStretch();
    auto *badge = label(modeLabel(mode), 14, true);
    badge->setStyleSheet("background:" + c.tint + "; color:" + c.brand +
                         "; border-radius:9px; padding:5px 12px;");
    header->addWidget(badge);
    layout->addLayout(header);
    layout->addWidget(label(
        "Général pour tous les calculs, Exception pour les détours par glissement.\n"
        "Sans case cochée, un chemin peut être choisi en le pointant directement pendant le glissement.",
        14, false, c.muted));
    auto *bar = new QWidget;
    bar->setObjectName("scaleBar");
    bar->setStyleSheet("QWidget#scaleBar{background:" + c.low + "; border-radius:10px;}");
    auto *tabs = new QHBoxLayout(bar);
    tabs->setContentsMargins(3, 3, 3, 3);
    tabs->setSpacing(2);
    layout->addWidget(bar);
    QButtonGroup group(&d);
    auto *pages = new QStackedWidget;
    layout->addWidget(pages, 1);
    auto *reset = button(" Réinitialiser", "undo", "plain", "Rétablir les réglages de ce profil");
    reset->setObjectName("resetTrailRules");
    TrailRules draft = rules;
    auto *summary = label({}, 13, true, c.muted);
    auto updateSummary = [&draft, summary, &group] {
        int exceptions = 0, excluded = 0;
        for (int i = 0; i < trailScaleCount; ++i) {
            auto scale = TrailScale(i);
            const auto &g = trailGroup(scale);
            int changed = 0;
            for (int j = 0; j < int(g.levels.size()); ++j) {
                auto state = draft.get(scale, j);
                exceptions += state == TrailUse::Exception;
                excluded += state == TrailUse::Excluded;
                changed += state != TrailUse::General;
            }
            group.button(i)->setText(QString(g.title) +
                                     (changed ? QString(" · %1").arg(changed) : QString{}));
        }
        QStringList items;
        if (exceptions)
            items << QString("%1 exception%2").arg(exceptions).arg(exceptions > 1 ? "s" : "");
        if (excluded)
            items << QString("%1 exclusion%2").arg(excluded).arg(excluded > 1 ? "s" : "");
        summary->setText(items.join("   ·   "));
    };
    for (int i = 0; i < trailScaleCount; ++i) {
        auto scale = TrailScale(i);
        const auto &g = trailGroup(scale);
        auto *tab = button(g.title, {}, "mode");
        tab->setCheckable(true);
        tab->setObjectName("scale_" + QString(g.key));
        tab->setFixedHeight(34);
        group.addButton(tab, i);
        tabs->addWidget(tab, 1);
        auto *content = new QWidget;
        auto *column = new QVBoxLayout(content);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(6);
        auto *caption = label(QString(g.caption) + "  ·  " + g.key, 13, false, c.muted);
        caption->setWordWrap(true);
        column->addWidget(caption);
        auto *table = new QWidget;
        auto *rows = new QVBoxLayout(table);
        rows->setContentsMargins(8, 0, 8, 0);
        rows->setSpacing(2);
        auto *titles = new QHBoxLayout;
        titles->setSpacing(9);
        titles->addWidget(label("Tracé et niveau", 13, true, c.muted), 1);
        for (auto title : {"Général", "Exception"}) {
            auto *h = label(title, 13, true, c.muted);
            h->setFixedSize(94, 23);
            h->setAlignment(Qt::AlignCenter);
            titles->addWidget(h);
        }
        rows->addLayout(titles);
        for (int j = 0; j < int(g.levels.size()); ++j) {
            const auto &item = g.levels[j];
            auto *row = levelRow(scale, j, true);
            auto *general = new RuleBox(false);
            auto *exception = new RuleBox(true);
            auto name = QString("%1_%2").arg(g.key, item.value);
            general->setObjectName("general_" + name);
            exception->setObjectName("exception_" + name);
            general->setAccessibleName(QString("Général · %1 · %2").arg(g.title, item.title));
            exception->setAccessibleName(QString("Exception · %1 · %2").arg(g.title, item.title));
            general->setToolTip("Autoriser pour tous les calculs de ce profil");
            exception->setToolTip("Autoriser uniquement pendant un glissement de la trace");
            row->addWidget(general);
            row->addWidget(exception);
            rows->addLayout(row);
            general->setChecked(rules.get(scale, j) == TrailUse::General);
            exception->setChecked(rules.get(scale, j) == TrailUse::Exception);
            auto choose = [=, &draft](TrailUse use) {
                general->setChecked(use == TrailUse::General);
                exception->setChecked(use == TrailUse::Exception);
                draft.set(scale, j, use);
                updateSummary();
            };
            QObject::connect(general, &QCheckBox::clicked, &d,
                             [choose](bool on) { choose(on ? TrailUse::General : TrailUse::Excluded); });
            QObject::connect(exception, &QCheckBox::clicked, &d,
                             [choose](bool on) { choose(on ? TrailUse::Exception : TrailUse::Excluded); });
            QObject::connect(reset, &QPushButton::clicked, &d, [choose] { choose(TrailUse::General); });
        }
        rows->addStretch();
        column->addWidget(scrollPanel(table), 1);
        pages->addWidget(content);
    }
    updateSummary();
    QObject::connect(&group, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    group.button(int(initial))->setChecked(true);
    pages->setCurrentIndex(int(initial));
    auto *note = label("Les accès privés sont évités hors glissement. Les hachures rouges indiquent les "
                       "accès privés à vérifier. Les autres restrictions du véhicule restent actives.",
                       13, false, c.muted);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *actions = new QHBoxLayout;
    actions->addWidget(reset);
    actions->addWidget(summary);
    actions->addStretch();
    auto *cancel = button("Annuler", {}, "outline");
    cancel->setObjectName("cancelTrailRules");
    auto *accept = button(" Enregistrer", "check", "primary");
    accept->setObjectName("applyTrailRules");
    accept->setDefault(true);
    actions->addWidget(cancel);
    actions->addWidget(accept);
    layout->addLayout(actions);
    QObject::connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(accept, &QPushButton::clicked, &d, &QDialog::accept);
    d.resize(790, std::min(636, d.screen()->availableGeometry().height() - 48));
    if (d.exec() != QDialog::Accepted || draft == rules)
        return false;
    rules = draft;
    return true;
}
} // namespace offroad
