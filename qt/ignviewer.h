// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "geo.h"
#include <QUrl>

namespace offroad {
class MapWidget;
QUrl ignLink(Geo center, int zoom, bool detailed, bool embedded);
void openIgnViewer(MapWidget &map, bool detailed);
} // namespace offroad
