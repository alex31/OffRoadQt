// SPDX-License-Identifier: GPL-3.0-or-later
#include "traceanalysis.h"
#include "planner.h"
#include "style.h"
#include "tracepaint.h"
#include "tracepanel.h"
#include <QComboBox>
#include <QDialog>
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainterPath>
#include <QTabBar>
#include <QTreeWidget>

namespace offroad {
Analysis analyze(const Track &track, const ElevationProfile &profile) {
    if (track.points.size() != profile.heights.size())
        throw Error("Le profil ne correspond pas à la trace.");
    Analysis stats;
    auto n = track.points.size();
    stats.speed.resize(n, missing);
    double sum = 0;
    for (size_t i = 0; i < n; ++i) {
        stats.speed[i] = recordedKmh(track, int(i));
        if (!i || track.points[i].newPart || !std::isfinite(profile.heights[i]) ||
            !std::isfinite(profile.heights[i - 1]))
            continue;
        sum += (profile.heights[i] + profile.heights[i - 1]) * .5 *
               (track.points[i].metres - track.points[i - 1].metres);
    }
    if (profile.covered > 0)
        stats.meanAltitude = sum / profile.covered;
    stats.slope = slopes(track, profile);
    static const QHash<QByteArray, QString> roads{{"path", "Sentier"},
                                                  {"track", "Piste"},
                                                  {"bridleway", "Chemin équestre"},
                                                  {"footway", "Chemin piéton"},
                                                  {"cycleway", "Piste cyclable"},
                                                  {"residential", "Rue résidentielle"},
                                                  {"primary", "Route principale"},
                                                  {"secondary", "Route secondaire"},
                                                  {"tertiary", "Route tertiaire"},
                                                  {"service", "Desserte"},
                                                  {"unclassified", "Route locale"},
                                                  {"unmatched", "Hors réseau calculé"}};
    double described = 0;
    for (const auto &seg : track.sections) {
        double d = track.points[seg.to].metres - track.points[seg.from].metres;
        described += d;
        auto tags = view(seg.tags);
        auto type = tags.get("highway");
        stats.roads[roads.value(type, type.isEmpty() ? "Inconnu" : QString::fromUtf8(type))] += d;
        stats.surfaces[surfaceLabel(tags)] += d;
        auto value = tags.get("smoothness");
        QString name = "Inconnu";
        for (auto &level : trailGroup(TrailScale::Smoothness).levels)
            if (!value.isEmpty() && value == level.value)
                name = level.title;
        stats.smoothness[name] += d;
        if (seg.seconds <= 0 || d <= 0)
            continue;
        for (int i = seg.from; i <= seg.to; ++i)
            if (!std::isfinite(stats.speed[i])) {
                stats.speed[i] = 3.6 * d / seg.seconds;
                stats.estimatedSpeed = true;
            }
    }
    if (track.length() - described > .01)
        for (auto *table : {&stats.roads, &stats.surfaces, &stats.smoothness})
            (*table)["Inconnu"] += track.length() - described;
    return stats;
}
namespace {
class Plot final : public QWidget {
    const Track &track;
    const std::vector<double> *series = nullptr;
    QString unit;
    double low = 0, high = 0;
    int cursor = -1;
    int pick(double x) const {
        auto d = track.length() * std::clamp((x - 76) / std::max(1, width() - 100), 0., 1.);
        auto &points = track.points;
        auto it = std::lower_bound(points.begin(), points.end(), d,
                                   [](const Point &pt, double s) { return pt.metres < s; });
        int i = std::min(int(it - points.begin()), int(points.size()) - 1);
        if (i > 0 && d - points[i - 1].metres < points[i].metres - d)
            --i;
        return i;
    }

  public:
    std::function<void(int, bool)> select;
    explicit Plot(const Track &t) : track(t) {
        setMinimumSize(420, 122);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        setObjectName("tracePlot");
    }
    void showSeries(const std::vector<double> &values, QString suffix) {
        series = &values;
        unit = std::move(suffix);
        low = high = missing;
        cursor = -1;
        for (double v : values)
            if (std::isfinite(v)) {
                if (!std::isfinite(low))
                    low = high = v;
                low = std::min(low, v);
                high = std::max(high, v);
            }
        update();
    }
    void paintEvent(QPaintEvent *) override {
        if (!series)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto &c = theme();
        p.setPen(QColor(c.muted));
        p.setFont(typeface(12));
        if (!std::isfinite(low) || track.length() <= 0) {
            p.drawText(rect(), Qt::AlignCenter, "Aucune donnée disponible pour cette courbe");
            return;
        }
        auto x = [&](double d) { return 76. + (width() - 100) * d / track.length(); };
        auto y = [&](double v) {
            return 14. + (height() - 52) * (high > low ? (high - v) / (high - low) : .5);
        };
        for (int i = 0; i <= 2; ++i) {
            if (high == low && i != 1)
                continue;
            double v = low + (high - low) * i / 2.;
            p.setPen(QColor(c.edge));
            p.drawLine(QPointF(76, y(v)), QPointF(width() - 24, y(v)));
            p.setPen(QColor(c.muted));
            p.drawText(QRectF(0, y(v) - 10, 70, 20), Qt::AlignVCenter | Qt::AlignRight, decimal(v, 1) + unit);
        }
        for (int i = 0; i <= 5; ++i) {
            double d = track.length() * i / 5.;
            p.drawText(QRectF(std::min(x(d) - 38., double(width() - 78)), height() - 27, 76, 23),
                       Qt::AlignCenter, km(d, 1));
        }
        QPainterPath path;
        bool start = true;
        for (size_t i = 0; i < series->size(); ++i) {
            auto &pt = track.points[i];
            double v = (*series)[i];
            if (pt.newPart || !std::isfinite(v))
                start = true;
            if (!std::isfinite(v))
                continue;
            auto at = QPointF(x(pt.metres), y(v));
            if (start)
                path.moveTo(at);
            else
                path.lineTo(at);
            start = false;
        }
        p.strokePath(path, QPen(QColor(c.brand), 2));
        if (cursor >= 0) {
            double at = x(track.points[cursor].metres), v = (*series)[cursor];
            p.setPen(QPen(QColor(c.text), 1.2));
            p.drawLine(QPointF(at, 8), QPointF(at, height() - 32));
            if (std::isfinite(v)) {
                p.setBrush(QColor(c.brand));
                p.setPen(Qt::white);
                p.drawEllipse(QPointF(at, y(v)), 5, 5);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        cursor = pick(e->position().x());
        select(cursor, false);
        update();
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton)
            select(pick(e->position().x()), true);
    }
};
} // namespace

void TracePanel::analyzeTrack() {
    auto t = proposal ? proposal->track : trip;
    if (!t)
        return;
    const auto heights =
        proposal ? elevationProfile(*t, w.maps.get(), {}, w.chart->terrainPath()) : w.chart->profile();
    auto stats = analyze(*t, heights);
    QDialog d(&w);
    d.setObjectName("trackAnalysis");
    d.setWindowTitle("Analyse de la trace");
    d.resize(std::clamp(w.width() - 110, 600, 900), std::clamp(w.height() - 68, 510, 730));
    const auto &c = theme();
    d.setStyleSheet(
        QString("QDialog,QTreeWidget{background:%1;color:%2;border:0;} "
                "QTabBar::tab{background:%3;color:%2;padding:8px 18px;margin:2px;border-radius:7px;}"
                "QTabBar::tab:selected{background:%4;color:%5;} "
                "QComboBox{background:%3;color:%2;border-radius:6px;padding:5px;}")
            .arg(c.bg, c.text, c.low, c.tint, c.brand));
    auto *box = new QVBoxLayout(&d);
    auto *head = new QHBoxLayout;
    head->addWidget(label(proposal ? "Analyse de l’aperçu" : "Analyse de la trace", 19, true), 1);
    head->addWidget(label(QString("%1   ·   %2 points   ·   %3 tronçons")
                              .arg(km(t->length()))
                              .arg(t->points.size())
                              .arg(traceParts(*t).size()),
                          14, true, c.brand));
    box->addLayout(head);
    if (heights.available()) {
        auto altitude = [](double z) { return std::isfinite(z) ? decimal(z, 1) + " m" : QString("—"); };
        auto text = QString("Min %1     Moy. %2     Max %3     D+ %4     D− %5")
                        .arg(altitude(heights.minimum), altitude(stats.meanAltitude),
                             altitude(heights.maximum), altitude(heights.up), altitude(heights.down));
        if (heights.estimated)
            text += "     ·     estimations";
        if (heights.partial())
            text += "     ·     partiel";
        auto *summary = label(text, 13, false, c.muted);
        summary->setWordWrap(true);
        box->addWidget(summary);
    }
    auto *tabs = new QTabBar;
    tabs->setObjectName("analysisTabs");
    for (auto text : {"Altitude", "Pente", "Vitesse"})
        tabs->addTab(text);
    box->addWidget(tabs);
    auto *plot = new Plot(*t);
    box->addWidget(plot, 2);
    auto *value = label("", 13, true, c.brand);
    value->setObjectName("analysisReadout");
    box->addWidget(value);
    std::array<const std::vector<double> *, 3> values{&heights.heights, &stats.slope, &stats.speed};
    QStringList units{" m", " %", " km/h"};
    int goTo = -1;
    plot->select = [&](int i, bool jump) {
        int tab = tabs->currentIndex();
        double v = values[tab]->at(i);
        value->setText(QString("Nº %1     %2     %3")
                           .arg(i + 1)
                           .arg(km(t->points[i].metres),
                                std::isfinite(v) ? decimal(v, 1) + units[tab] : "Valeur inconnue"));
        if (jump && !proposal) {
            goTo = i;
            d.accept();
        }
    };
    auto change = [&](int i) {
        plot->showSeries(*values[i], units[i]);
        value->setText(i == 1 ? "Pente moyenne sur environ 50 m"
                       : i == 2 && stats.estimatedSpeed ? "La vitesse des voies calculées est une estimation."
                       : proposal ? "Survolez la courbe pour lire une valeur."
                                  : "Cliquez sur la courbe pour atteindre un point.");
    };
    connect(tabs, &QTabBar::currentChanged, &d, change);
    change(0);
    auto *kind = new QComboBox;
    kind->setObjectName("analysisBreakdown");
    kind->addItems({"Type de voie", "Revêtement", "État du sol"});
    box->addWidget(kind);
    auto *table = new QTreeWidget;
    table->setRootIsDecorated(false);
    table->setObjectName("analysisTable");
    table->setHeaderLabels({"Catégorie", "Distance", "Part du parcours"});
    table->header()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumHeight(78);
    box->addWidget(table, 1);
    auto show = [&](int i) {
        table->clear();
        const auto &items = i == 0 ? stats.roads : i == 1 ? stats.surfaces : stats.smoothness;
        for (auto it = items.cbegin(); it != items.cend(); ++it) {
            if (it.value() < .01)
                continue;
            new QTreeWidgetItem(table,
                                {it.key(), km(it.value()), decimal(it.value() / t->length() * 100) + " %"});
        }
    };
    connect(kind, &QComboBox::currentIndexChanged, &d, show);
    show(0);
    auto *close = button("Fermer", "", "primary");
    box->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    d.exec();
    if (goTo >= 0)
        selectOnChart(goTo);
}
} // namespace offroad
