// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "style.h"
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QShortcut>
#include <QTextBrowser>
#include <QTextTable>

namespace offroad {
namespace {
QString searchKey(QString s) {
    auto chars = s.toCaseFolded().normalized(QString::NormalizationForm_D);
    chars.removeIf([](QChar c) { return c.isMark() || c == '*' || c == QChar(0x60); });
    return chars.simplified();
}
void loadGuide(QListWidget *toc, const QString &name) {
    QFile f(":/" + name);
    if (!f.open(QFile::ReadOnly))
        return;
    auto pages = QString::fromUtf8(f.readAll()).split("\n## ");
    for (auto page : pages) {
        bool start = page.startsWith("# ");
        if (start)
            page.remove(0, 2);
        auto title = page.section('\n', 0, 0).trimmed();
        if (title == "Provenance") // Renvois aux fichiers de la distribution, consultables dans README.md.
            break;
        auto *item = new QListWidgetItem(title, toc);
        item->setData(Qt::UserRole, "## " + page);
        item->setData(Qt::UserRole + 1, searchKey(page));
        auto target = start ? name : name + "#" + title.toLower().replace(' ', '-');
        item->setData(Qt::UserRole + 2, target);
        if (start) {
            item->setFont(typeface(14, QFont::DemiBold));
            item->setForeground(QColor(theme().brand));
        }
    }
}
} // namespace
void Planner::workshopGuide() {
    if (auto *open = findChild<QDialog *>("workshopGuide")) {
        open->showNormal();
        open->raise();
        open->activateWindow();
        return;
    }
    // Une fenêtre non modale peut rester à côté de la carte pendant l'exercice.
    auto *d = new QDialog(this);
    d->setObjectName("workshopGuide");
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    d->setWindowTitle("Guide d’utilisation · OffRoad Qt");
    d->resize(1160, 860);
    auto *outer = new QVBoxLayout(d);
    outer->setContentsMargins(18, 14, 18, 12);
    auto *header = new QHBoxLayout;
    header->addWidget(label("Guide d’utilisation", 19, true));
    header->addStretch();
    auto *filter = new QLineEdit;
    filter->setObjectName("guideFilter");
    filter->setClearButtonEnabled(true);
    filter->setPlaceholderText("Rechercher un geste, un raccourci…   Ctrl+F");
    filter->setMinimumWidth(355);
    header->addWidget(filter);
    auto *close = button("Fermer", {}, "outline");
    close->setAutoDefault(false);
    header->addWidget(close);
    connect(close, &QPushButton::clicked, d, &QDialog::close);
    outer->addLayout(header);

    auto *split = new QSplitter;
    outer->addWidget(split, 1);
    auto *toc = new QListWidget(split);
    toc->setObjectName("guideContents");
    toc->setWordWrap(true);
    toc->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    toc->setStyleSheet("QListWidget::item{padding:7px;}");
    auto *page = new QTextBrowser(split);
    page->setObjectName("guidePage");
    page->setOpenLinks(false);
    page->setFont(typeface(16));
    page->document()->setDocumentMargin(18);
    page->setStyleSheet(QString("QTextBrowser{border:0;background:%1;color:%2;border-radius:10px;}")
                            .arg(theme().low, theme().text));
    split->setSizes({337, 791});
    split->setStretchFactor(1, 1);
    loadGuide(toc, "atelier.md");
    loadGuide(toc, "edition.md");
    loadGuide(toc, "README.md");

    auto display = [page, filter](QListWidgetItem *item) {
        if (!item) {
            page->setPlainText("Aucun chapitre ne correspond à la recherche.");
            return;
        }
        page->setMarkdown(item->data(Qt::UserRole).toString());
        for (auto block = page->document()->begin(); block.isValid(); block = block.next()) {
            QTextCursor cursor(block);
            if (cursor.currentTable() || block.text().isEmpty())
                continue;
            auto format = block.blockFormat();
            format.setBottomMargin(cursor.currentList() ? 6. : 10.);
            format.setNonBreakableLines(false);
            if (format.hasProperty(QTextFormat::BlockCodeLanguage)) {
                format.setBackground(QColor(theme().tint));
                format.setLeftMargin(8.);
            }
            cursor.setBlockFormat(format);
        }
        for (auto *frame : page->document()->rootFrame()->childFrames()) {
            auto *table = qobject_cast<QTextTable *>(frame);
            if (!table)
                continue;
            auto fmt = table->format();
            fmt.setCellPadding(7);
            fmt.setBorder(1);
            fmt.setBorderBrush(QColor(theme().edge));
            fmt.setBorderCollapse(true);
            fmt.setWidth(QTextLength(QTextLength::PercentageLength, 100));
            table->setFormat(fmt);
        }
        page->moveCursor(QTextCursor::Start);
        if (!filter->text().isEmpty())
            page->find(filter->text().trimmed());
    };
    connect(toc, &QListWidget::currentItemChanged, page, display);
    connect(filter, &QLineEdit::textChanged, toc, [toc, display](const QString &text) {
        auto words = searchKey(text).split(' ', Qt::SkipEmptyParts);
        QListWidgetItem *first = nullptr;
        for (int i = 0; i < toc->count(); ++i) {
            auto *item = toc->item(i);
            auto key = item->data(Qt::UserRole + 1).toString();
            item->setHidden(!std::all_of(words.begin(), words.end(),
                                         [&](const QString &word) { return key.contains(word); }));
            if (!first && !item->isHidden())
                first = item;
        }
        if (toc->currentItem() == first)
            display(first);
        else
            toc->setCurrentItem(first);
    });
    connect(filter, &QLineEdit::returnPressed, toc, [toc] { toc->setFocus(); });
    connect(new QShortcut(QKeySequence::Find, d), &QShortcut::activated, filter, [filter] {
        filter->setFocus();
        filter->selectAll();
    });
    connect(page, &QTextBrowser::anchorClicked, toc, [toc, filter](const QUrl &url) {
        if (url.scheme() == "https") {
            QDesktopServices::openUrl(url);
            return;
        }
        auto target = url.fileName();
        if (url.hasFragment())
            target += "#" + url.fragment();
        for (int i = 0; i < toc->count(); ++i)
            if (toc->item(i)->data(Qt::UserRole + 2).toString() == target) {
                filter->clear();
                toc->setCurrentRow(i);
                return;
            }
    });
    toc->setCurrentRow(1);
    filter->setFocus();
    d->show();
}
} // namespace offroad
