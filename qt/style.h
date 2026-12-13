// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QIcon>
#include <QLabel>
#include <QPushButton>

namespace offroad {
struct Theme {
    QString text = "#192e32", muted = "#5b6d72", bg = "#ffffff", low = "#f4f7f6", edge = "#dce4e2";
    QString brand = "#006c5a", tint = "#e3f3ec", caution = "#874911", cautionBg = "#fff4e3";
};
const Theme &theme();
void applyStyle();
QIcon icon(const QString &name, QString color = {});
QPushButton *button(QString text, QString shape, QString role = "plain", QString help = {});
QLabel *label(QString text, int size = 14, bool bold = false, QString color = {});
void floating(QWidget *widget);
} // namespace offroad
