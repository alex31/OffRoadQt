// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obf.h"
#include "regions.h"
#include <QUrl>
#include <optional>
class QWidget;
namespace offroad {
class BaseMapMenu;
struct Library {
    Maps files;
    QString directory;
    int selected = -1;
};
Library manageLibrary(QWidget *parent, Maps initial, QString dir, BaseMapMenu *funds = nullptr);
QStringList missingMaps(const Atlas &atlas);
QUrl downloadUrl(const QString &base);
void installArchive(const QString &zipPath, const QString &dir, const QString &base, const Stop &cancel = {},
                    std::optional<Geo> at = {});
void downloadMaps(QWidget *owner, const QString &dir, const QStringList &names);
} // namespace offroad
