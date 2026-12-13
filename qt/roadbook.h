// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"
#include <QWidget>

namespace offroad {
void saveGpx(const QString &path, const Track &track, bool replace = false);
void savePdf(const QString &path, const Track &track, const QStringList &notes = {}, bool replace = false);
void roadbook(QWidget *parent, const Track &track, QStringList &notes);
} // namespace offroad
