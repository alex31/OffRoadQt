// SPDX-License-Identifier: GPL-3.0-or-later
#include "style.h"
#include "render.h"
#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QPainterPath>

namespace offroad {
const Theme &theme() {
    static Theme palette = qApp->palette().color(QPalette::Window).lightness() < 128
                               ? Theme{"#f0f6f3", "#b2c4c1", "#202a2d", "#293638", "#3d5051",
                                       "#72debf", "#26493f", "#ffc58b", "#493725"}
                               : Theme{};
    return palette;
}

QIcon icon(const QString &name, QString color) {
    // Pictogrammes de l'application, tracés sur une grille de 24 unités.
    static const QHash<QString, QString> paths{
        {"bike", "M10 17a4 4 0 1 1-8 0 4 4 0 1 1 8 0M23 17a4 4 0 1 1-8 0 4 4 0 1 1 8 0M6 17l4-8h6l-4 8H6l6 "
                 "0-3-10H6M19 17L15 5h4"},
        {"motor", "M8 17a3.3 3.3 0 1 1-6.6 0 3.3 3.3 0 1 1 6.6 0M22.7 17a3.3 3.3 0 1 1-6.6 0 3.3 3.3 0 1 1 "
                  "6.6 0M4.6 17l5-6 3.8 1.8-1 4.2h-4M2 9l6 1 3-2h4M19 17L14 5h-3M15 7l4-1-1 3h-2"},
        {"car", "M3 17v-6l3-6h12l3 6v6H3M3 11h18M6 14h2m8 0h2M5 18v2m14-2v2"},
        {"walk", "M15 4a1.6 1.6 0 1 1-3.2 0 1.6 1.6 0 1 1 3.2 0M5 12l2-4 5-1 3 4 4 1M12 7l-2 7 5 3 1 5M10 "
                 "14l-2 5-4 2"},
        {"truck", "M2 17V5h13v12H9m-5 0H2m13-8h4l3 4v4h-1M9 17a2.5 2.5 0 1 1-5 0 2.5 2.5 0 1 1 5 0m12 0a2.5 "
                  "2.5 0 1 1-5 0 2.5 2.5 0 1 1 5 0"},
        {"down", "M7 10l5 5 5-5"},
        {"up", "M7 14l5-5 5 5"},
        {"plus", "M12 5v14M5 12h14"},
        {"minus", "M5 12h14"},
        {"close", "M6 6l12 12M6 18L18 6"},
        {"lock", "M5 10h14v11H5zM8 10V7a4 4 0 1 1 8 0v3M12 14v3"},
        {"unlock", "M5 10h14v11H5zM8 10V7a4 4 0 1 1 8 0M12 14v3"},
        {"pin", "M20 10c0 6-8 12-8 12S4 16 4 10a8 8 0 1 1 16 0M15 10a3 3 0 1 1-6 0 3 3 0 1 1 6 0"},
        {"world",
         "M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M2 12h20M12 2C6 7 6 17 12 22M12 2C18 7 18 17 12 22"},
        {"search", "M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0M15 15l6 6"},
        {"open", "M3 19V5h7l2 3h8v3M3 19l3-8h16l-3 8H3"},
        {"export", "M12 3v12m-5-5 5 5 5-5M4 15v5h16v-5"},
        {"book", "M3 4q6-1 9 2 3-3 9-2v15q-6-1-9 2-3-3-9-2V4M12 6v15M6 8h3m-3 4h3m6-4h3m-3 4h3"},
        {"map", "M2 6l7-3 6 3 7-3v15l-7 3-6-3-7 3V6M9 3v15m6-12v15"},
        {"layers", "M2 8l10-5 10 5-10 5-10-5M2 12l10 5 10-5M2 16l10 5 10-5"},
        {"fit", "M3 9V4h5m8 0h5v5M3 15v5h5m8 0h5v-5M9 12h6m-3-3v6"},
        {"locate", "M20 12a8 8 0 1 1-16 0 8 8 0 1 1 16 0M12 1v5m0 12v5M1 12h5m12 0h5M14 12a2 2 0 1 1-4 0 2 2 "
                   "0 1 1 4 0"},
        {"swap", "M7 20V4L3 8m4-4 4 4m6-4v16l4-4m-4 4-4-4"},
        {"pencil", "M4 20l5-1 12-12-4-4L5 15zM14 6l4 4M4 20h15"},
        {"redo", "M15 5l6 6-6 6m6-6h-10q-7 0-7 8"},
        {"undo", "M9 5l-6 6 6 6M4 11h9q7 0 7 8"},
        {"fullScreen", "M4 9V4h5m6 0h5v5m0 6v5h-5m-6 0H4v-5"},
        {"restoreScreen", "M4 9h5V4m6 0v5h5m0 6h-5v5m-6 0v-5H4"},
        {"pointer", "M4 3l15 10-7 1-3 7z"},
        {"move", "M3 12h18m-9-9v18M6 9l-3 3 3 3m12-6 3 3-3 3M9 6l3-3 3 3M9 18l3 3 3-3"},
        {"cut", "M9 8a3.5 3.5 0 1 1-7 0 3.5 3.5 0 1 1 7 0M9 17a3.5 3.5 0 1 1-7 0 3.5 3.5 0 1 1 7 0M8 10l13 "
                "9M8 15l13-10"},
        {"addPart", "M3 18h5l4-8h4m2-6v8m-4-4h8"},
        {"filter", "M3 4h18l-7 9v6l-4 2v-8z"},
        {"analysis", "M4 4v16h17M6 15l5-6 4 3 6-7"},
        {"arrowUp", "M12 20V4m-7 7 7-7 7 7"},
        {"arrowDown", "M12 4v16m-7-7 7 7 7-7"},
        {"history", "M3 11a9 9 0 1 1 2.4 7M3 5v6h6M12 7v5l3 2"},
        {"trash", "M4 6h16M9 6V3h6v3m3 0-1 15H7L6 6m4 4v7m4-7v7"},
        {"loop", "M5 9V5h4M5 5l2 2a8 8 0 1 1-2 8"},
        {"settings", "M3 6h7m4 0h7M3 12h2m4 0h12M3 18h12m4 0h2M14 6a2 2 0 1 1-4 0 2 2 0 1 1 4 0M9 12a2 2 0 1 "
                     "1-4 0 2 2 0 1 1 4 0m10 6a2 2 0 1 1-4 0 2 2 0 1 1 4 0"},
        {"route", "M8 18a3 3 0 1 1-6 0 3 3 0 1 1 6 0M22 6a3 3 0 1 1-6 0 3 3 0 1 1 6 0M8 18h9a3 3 0 0 0 "
                  "0-6H7a3 3 0 0 1 0-6h9"},
        {"mountain", "M1 19l8-15 4 8 3-5 7 12H1M6 10l3 2 2-2"},
        {"check", "M4 12l5 5 11-11"},
        {"printer", "M6 8V3h12v5M6 17H3V8h18v9h-3M6 13h12v8H6zM17 11h1"},
        {"star", "M12 2l3 6 7 1-5 5 1 7-6-3-6 3 1-7-5-5 7-1z"},
        {"info", "M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M11 11h1v6h1m-1-10v.4"},
        {"more", "M4 12h.2M12 12h.2M20 12h.2"}};
    if (name.isEmpty())
        return {};
    if (color.isEmpty())
        color = theme().text;
    QIcon result;
    for (bool disabled : {false, true}) {
        QString ink = disabled ? theme().muted : color;
        QString content = QString("<path d='%1' stroke='%2' fill='none' stroke-width='1.85' "
                                  "stroke-linecap='round' stroke-linejoin='round'/>")
                              .arg(paths.value(name), ink);
        if (name == "logo")
            content =
                "<rect x='1' y='1' width='22' height='22' rx='6' fill='#00705c'/><path d='M4 16L10 6L14 "
                "13L16 10L20 16' stroke='#fff' stroke-width='2' stroke-linecap='round' "
                "stroke-linejoin='round' fill='none'/><circle cx='16.8' cy='6.6' r='1.55' fill='#fac37d'/>";
        QString svg = QString("<svg xmlns='http://www.w3.org/2000/svg' width='96' height='96' viewBox='0 0 "
                              "24 24' opacity='%1'>%2</svg>")
                          .arg(disabled ? "0.55" : "1", content);
        QPixmap pix;
        pix.loadFromData(svg.toUtf8(), "SVG");
        result.addPixmap(pix, disabled ? QIcon::Disabled : QIcon::Normal);
    }
    return result;
}
QPushButton *button(QString text, QString shape, QString role, QString help) {
    auto *b = new QPushButton(text);
    b->setProperty("role", role);
    b->setFont(typeface(14, QFont::DemiBold));
    b->setFlat(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setIcon(icon(shape, role == "primary"  ? "#ffffff"
                           : role == "action" ? theme().brand
                           : role == "tool"   ? theme().muted
                                              : theme().text));
    b->setIconSize(QSize(18, 18));
    b->setFixedHeight(role == "tool" ? 32 : 38);
    if (text.isEmpty())
        b->setFixedWidth(b->height());
    if (!help.isEmpty()) {
        b->setToolTip(help);
        b->setAccessibleName(help);
    }
    return b;
}
QLabel *label(QString text, int size, bool bold, QString color) {
    auto *l = new QLabel(text);
    l->setFont(typeface(size, bold ? QFont::Bold : QFont::Normal));
    l->setTextFormat(Qt::PlainText);
    if (!color.isEmpty())
        l->setStyleSheet("color:" + color + ";");
    return l;
}
void floating(QWidget *w) {
    auto *shadow = new QGraphicsDropShadowEffect(w);
    shadow->setColor(QColor(10, 32, 34, 41));
    shadow->setBlurRadius(16);
    shadow->setOffset(0, 3);
    w->setGraphicsEffect(shadow);
}
void applyStyle() {
    auto &c = theme();
    qApp->setFont(typeface(14));
    qApp->setWindowIcon(icon("logo"));
    qApp->setStyleSheet(QString(R"(
        QMainWindow, QDialog, QWidget#panel {background:%1;}
        QLabel, QCheckBox, QTableWidget, QListWidget {color:%2;}
        QPushButton {border:none; background:transparent; color:%2; border-radius:8px; padding:0 10px;}
        QPushButton:hover {background:%3;}
        QPushButton:pressed, QPushButton:checked, QPushButton[role="action"]:hover {background:%4; color:%5;}
        QPushButton:disabled {color:%6;}
        QPushButton:focus, QLineEdit:focus {border:1px solid %5;}
        QPushButton[role="primary"] {background:#00745e; color:white; padding:0 15px;}
        QPushButton[role="primary"]:hover {background:#00614f;}
        QPushButton[role="primary"]:pressed {background:#004e41;}
        QPushButton[role="primary"]:disabled {background:%3; color:%6;}
        QPushButton[role="tool"] {padding:0;}
        QPushButton[role="action"] {color:%5;}
        QPushButton[role="outline"] {border:1px solid %7;}
        QPushButton[role="mode"] {border-radius:7px; padding:0 4px;}
        QPushButton[role="mode"]:checked {color:%5; background:%1; border:1px solid %7;}
        QPushButton::menu-indicator {image:none;width:0;}
        QLineEdit {color:%2; background:%3; border:1px solid %7; border-radius:9px; padding:6px; selection-background-color:#00745e; selection-color:white;}
        QTableWidget,QListWidget {background:%1; border:none;outline:0; selection-background-color:%4; selection-color:%2;}
        QListWidget::item {border-radius:7px; padding:3px;}
        QListWidget::item:selected, QTableWidget::item:selected {background:%4;color:%2;}
        QListWidget::item:hover {background:%3;}
        QScrollArea {border:0; background:%1;}
        QScrollBar:vertical {background:transparent; width:8px; border:0;}
        QScrollBar::handle:vertical {background:%7; border-radius:4px; min-height:24px;}
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:none;}
        QToolTip {color:white;background:#203d40;border:0;padding:4px;}
        QHeaderView::section {color:%6;background:%3;border:none;padding:7px;font-weight:600;}
        QMenu {color:%2;background:%1;border:1px solid %7;padding:5px;border-radius:8px;}
        QMenu::item {padding:8px 26px 8px 26px;border-radius:5px;}
        QMenu::item:selected {background:%4;color:%5;}
        QMenu::item:disabled {color:%6;}
        QMenu::separator {background:%7;height:1px;margin:5px;}
    )")
                            .arg(c.bg, c.text, c.low, c.tint, c.brand, c.muted, c.edge));
}
} // namespace offroad
