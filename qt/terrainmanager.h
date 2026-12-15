// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "terrain.h"
class QWidget;
namespace offroad {
struct ReliefSettings {
    QString directory;
    bool write = false;
    bool replace = false;
    Ranges ranges;
};
ReliefSettings reliefDialog(QWidget *owner, const QString &dir, const Track *track, Bounds view,
                            const Ranges &selection);
struct DownloadReport {
    int existing = 0, added = 0;
    bool canceled = false;
    QString error;
};
DownloadReport downloadTerrain(const QString &dir, const std::vector<TerrainTile> &tiles, bool refresh,
                               const Stop &stop = {}, const std::function<void(int)> &progress = {});
} // namespace offroad
