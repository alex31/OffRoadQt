// SPDX-License-Identifier: GPL-3.0-or-later
#include "roadbook.h"
#include "render.h"
#include "style.h"
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QMessageBox>
#include <QPageLayout>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QSaveFile>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace offroad {
namespace {
template <class Write> void publish(const QString &path, bool replace, Write write) {
    // Une destination en ligne de commande s'ouvre exclusivement. Le sélecteur
    // graphique, lui, demande confirmation avant un remplacement atomique.
    if (!replace) {
        QFile f(path);
        if (!f.open(QFile::WriteOnly | QFile::NewOnly))
            throw Error(path + " · " + f.errorString());
        try {
            write(f);
            if (!f.flush())
                throw Error(f.errorString());
        } catch (...) {
            f.remove();
            throw;
        }
    } else {
        QSaveFile f(path);
        if (!f.open(QFile::WriteOnly))
            throw Error(f.errorString());
        write(f);
        if (!f.commit())
            throw Error(f.errorString());
    }
}

struct Row {
    double y, h;
    int index;
    QString detail;
};
constexpr int width = 744, contentWidth = width - 188;
const QColor ink("#183337"), green("#006953"), grey("#516a70");
void drawBook(QPagedPaintDevice &device, const Track &track, const QStringList &notes) {
    if (track.empty())
        throw Error("Aucun parcours.");
    device.setPageSize(QPageSize(QPageSize::A4));
    device.setPageOrientation(QPageLayout::Portrait);
    device.setPageMargins(QMarginsF(12, 12, 12, 12), QPageLayout::Millimeter);
    double scale = device.width() / double(width);
    double height = device.height() / scale;
    QFont heading = typeface(15, QFont::Bold), body = typeface(13);
    QFontMetricsF metrics(body, &device), strong(heading, &device);
    auto wrapping = [](const QFontMetricsF &m, const QString &s, int w) {
        auto box = m.boundingRect(QRectF(0, 0, w, 10000), Qt::TextWordWrap, s);
        return box.width() > w + .5 ? Qt::TextWrapAnywhere : Qt::TextWordWrap;
    };
    auto wrapped = [&](const QFontMetricsF &m, const QString &s, int w) {
        if (s.isEmpty())
            return 0.;
        auto box = m.boundingRect(QRectF(0, 0, w, 10000), wrapping(m, s, w), s);
        return std::ceil(box.height()) + 2;
    };
    QString warning = track.warning();
    double caution = warning.isEmpty() ? 0. : wrapped(metrics, warning, width - 26) + 18;
    const double tableY = 281 + caution;
    if (tableY > height - 160)
        throw Error("Trop de points éloignés des voies pour la première page.");
    std::vector<std::vector<Row>> pages(1);
    double y = tableY + 32;
    for (int i = 0; i < int(track.cues.size()); ++i) {
        auto &cue = track.cues[i];
        QString detail = cue.detail;
        if (!notes.value(i).trimmed().isEmpty())
            detail += (detail.isEmpty() ? "" : "\n") + notes.value(i).trimmed();
        double h = std::max(41., wrapped(strong, cue.text, contentWidth) +
                                     wrapped(metrics, detail, contentWidth) + 18);
        if (h > height - 145)
            throw Error(QString("La note du repère %1 ne tient pas sur une page.").arg(i + 1));
        if (y + h > height - 36) {
            pages.emplace_back();
            y = 92;
        }
        pages.back().push_back({y, h, i, detail});
        y += h;
    }
    QPainter p;
    if (!p.begin(&device))
        throw Error("Impossible d’ouvrir le périphérique d’impression.");
    for (size_t page = 0; page < pages.size(); ++page) {
        if (page && !device.newPage())
            throw Error("Erreur de pagination.");
        p.save();
        p.scale(scale, scale);
        p.setRenderHint(QPainter::Antialiasing);
        auto text = [&](QRectF r, QString content, QFont f, QColor color = ink,
                        int flags = Qt::AlignVCenter | Qt::AlignLeft) {
            p.setFont(f);
            p.setPen(color);
            p.drawText(r, flags, content);
        };
        auto title = typeface(23, QFont::Bold);
        auto headingText =
            track.name == "OffRoad · " + modeLabel(track.mode) ? QString("Roadbook") : track.name;
        text({0, 0, width - 165., 40},
             QFontMetrics(title).elidedText(headingText, Qt::ElideRight, width - 172), title);
        text({width - 160., 1, 160, 40}, "OffRoad  /  " + modeLabel(track.mode), typeface(16, QFont::Bold),
             green, Qt::AlignRight | Qt::AlignVCenter);
        if (page == 0) {
            QString summary = km(track.length());
            if (track.seconds > 0)
                summary += "     " + duration(track.seconds);
            if (!track.sections.empty())
                summary += "     Pistes " + km(track.tracks) + "     Sentiers " + km(track.trails);
            if (track.fords)
                summary += "     Gués signalés " + QString::number(track.fords);
            text({0, 43, width, 32}, summary, typeface(15, QFont::DemiBold), grey);
            elevation(p, {0, 82, width, 177}, track);
            if (caution) {
                p.fillRect(QRectF(0, 266, width, caution), QColor("#fff4e3"));
                text({12, 273, width - 24, caution - 10}, warning, body, QColor("#804516"),
                     wrapping(metrics, warning, width - 26));
            }
        }
        double top = page ? 60. : tableY;
        p.fillRect(QRectF(0, top, width, 31), green);
        auto small = typeface(12, QFont::Bold);
        text({12, top, 70, 31}, "Km total", small, Qt::white);
        text({83, top, 58, 31}, "Écart", small, Qt::white);
        text({180, top, 390, 31}, "Manœuvre, terrain et notes", small, Qt::white);
        for (auto &row : pages[page]) {
            auto &cue = track.cues[row.index];
            double d = track.points[cue.point].metres;
            double prev = row.index ? track.points[track.cues[row.index - 1].point].metres : 0;
            if (row.index % 2)
                p.fillRect(QRectF(0, row.y, width, row.h), QColor("#f2f6f5"));
            if (cue.warning)
                p.fillRect(QRectF(0, row.y, 3, row.h), QColor("#d38838"));
            text({10, row.y + 7, 68, 24}, decimal(d / 1000., 2), heading);
            text({81, row.y + 7, 56, 24}, decimal((d - prev) / 1000., 2), body, grey);
            QFont arrow("DejaVu Sans");
            arrow.setPixelSize(22);
            text({130, row.y + 4, 40, 30}, sign(cue.turn), arrow, cue.warning ? QColor("#a1550a") : green,
                 Qt::AlignCenter);
            double th = wrapped(strong, cue.text, contentWidth);
            text({180, row.y + 8, contentWidth, th}, cue.text, heading, ink,
                 wrapping(strong, cue.text, contentWidth));
            text({180, row.y + 9 + th, contentWidth, row.h - th - 10}, row.detail, body,
                 cue.warning ? QColor("#864915") : grey, wrapping(metrics, row.detail, contentWidth));
        }
        p.fillRect(QRectF(0, height - 30, width, 1), QColor("#cedad5"));
        text({0, height - 28, width - 120, 27},
             "© Les contributeurs d’OpenStreetMap   ·   openstreetmap.org/copyright", typeface(12), grey);
        text({width - 120, height - 28, 120, 27}, QString("Page %1 / %2").arg(page + 1).arg(pages.size()),
             small, grey, Qt::AlignRight | Qt::AlignVCenter);
        p.restore();
    }
    if (!p.end())
        throw Error("Impossible de terminer l’impression.");
}
} // namespace

void saveGpx(const QString &path, const Track &track, bool replace) {
    auto data = mobileGpx(track);
    if (track.original.isEmpty()) {
        auto check = importGpx(data);
        if (track.sections.size() != check.sections.size() || track.stops != check.stops ||
            check.points.size() != track.points.size())
            throw Error("Contrôle du GPX exporté en échec.");
    }
    publish(path, replace, [&](QIODevice &f) {
        if (f.write(data) != data.size())
            throw Error(f.errorString());
    });
}
void savePdf(const QString &path, const Track &track, const QStringList &notes, bool replace) {
    publish(path, replace, [&](QIODevice &f) {
        QPdfWriter pdf(&f);
        pdf.setTitle(track.name);
        pdf.setCreator("OffRoad Qt");
        pdf.setResolution(300);
        drawBook(pdf, track, notes);
    });
}

void roadbook(QWidget *parent, const Track &track, QStringList &notes) {
    QDialog d(parent);
    d.setWindowTitle("Roadbook · " + track.name);
    d.resize(std::clamp(parent->width() - 50, 710, 950), std::clamp(parent->height() - 52, 520, 690));
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(22, 20, 22, 18);
    layout->setSpacing(13);
    layout->addWidget(label("Roadbook    " + km(track.length()), 22, true));
    layout->addWidget(
        label("Double-cliquez dans la colonne Notes pour annoter l’impression. Le GPX reste inchangé.", 14,
              false, theme().muted));
    if (!track.warning().isEmpty()) {
        auto *l = label(track.warning(), 13, false, theme().caution);
        l->setWordWrap(true);
        layout->addWidget(l);
    }
    auto *table = new QTableWidget(int(track.cues.size()), 5);
    table->setObjectName("roadbookTable");
    table->setHorizontalHeaderLabels({"Km total", "Écart", "Sens", "Manœuvre et terrain", "Notes"});
    table->verticalHeader()->hide();
    table->setShowGrid(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->setColumnWidth(0, 92);
    table->setColumnWidth(1, 75);
    table->setColumnWidth(2, 64);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    table->setColumnWidth(4, d.width() / 4);
    layout->addWidget(table, 1);
    notes.resize(table->rowCount());
    auto *wordWrap = table->horizontalHeader();
    QObject::connect(wordWrap, &QHeaderView::sectionResized, table, [table](int col, int, int) {
        if (col == 3 || col == 4)
            table->resizeRowsToContents();
    });
    double last = 0;
    for (int i = 0; i < table->rowCount(); ++i) {
        auto &cue = track.cues[i];
        double m = track.points[cue.point].metres;
        QStringList cells{decimal(m / 1000., 2), decimal((m - last) / 1000., 2), sign(cue.turn),
                          cue.text + (cue.detail.isEmpty() ? "" : "\n" + cue.detail), notes[i]};
        for (int j = 0; j < cells.size(); ++j) {
            auto *item = new QTableWidgetItem(cells[j]);
            if (j < 4)
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            if (j == 2) {
                item->setFont(typeface(20, QFont::Bold));
                item->setTextAlignment(Qt::AlignCenter);
            }
            if (cue.warning)
                item->setForeground(QColor(theme().caution));
            table->setItem(i, j, item);
        }
        last = m;
    }
    QObject::connect(table, &QTableWidget::cellChanged, &d, [&](int i, int j) {
        if (j == 4) {
            notes[i] = table->item(i, j)->text();
            table->resizeRowToContents(i);
        }
    });
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto *close = button("Fermer", "", "outline");
    auto *print = button("Imprimer…", "printer", "outline");
    auto *save = button(" Exporter le PDF…", "export", "primary");
    save->setObjectName("pdf");
    buttons->addWidget(close);
    buttons->addStretch();
    buttons->addWidget(print);
    buttons->addWidget(save);
    QObject::connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    QObject::connect(save, &QPushButton::clicked, &d, [&] {
        auto path = QFileDialog::getSaveFileName(&d, "Exporter le roadbook",
                                                 QDir::homePath() + "/roadbook.pdf", "Document PDF (*.pdf)");
        if (path.isEmpty())
            return;
        bool ext = path.endsWith(".pdf", Qt::CaseInsensitive);
        if (!ext)
            path += ".pdf";
        try {
            savePdf(path, track, notes, ext);
            d.accept();
        } catch (const std::exception &e) {
            QMessageBox::warning(&d, "Export PDF", QString::fromUtf8(e.what()));
        }
    });
    QObject::connect(print, &QPushButton::clicked, &d, [&] {
        QPrinter device(QPrinter::HighResolution);
        QPrintDialog dialog(&device, &d);
        if (dialog.exec() == QDialog::Accepted) {
            try {
                drawBook(device, track, notes);
            } catch (const std::exception &e) {
                QMessageBox::warning(&d, "Impression", QString::fromUtf8(e.what()));
            }
        }
    });
    QTimer::singleShot(0, table, &QTableWidget::resizeRowsToContents);
    d.exec();
}
} // namespace offroad
