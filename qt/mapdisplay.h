// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QSurfaceFormat>

class QWidget;
namespace offroad {
class MapWidget;
QSurfaceFormat mapFormat();
QString checkOpenGL();
int graphicsError(const QString &reason);
QWidget *createMapDisplay(MapWidget *map);
} // namespace offroad
