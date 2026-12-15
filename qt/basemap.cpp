// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemap.h"
#include <QFileInfo>
#include <atomic>

namespace offroad {
namespace {
std::atomic<quint64> serialNumber = 0;
}
LocalMap::LocalMap(Kind k, QString name) : kind(k), path(std::move(name)), serial(++serialNumber) {}
LocalMapPtr openLocalMap(const QString &path, const Stop &cancel) {
    QFileInfo info(path);
    if (!info.exists())
        throw Error("Source cartographique introuvable. Vérifiez le disque ou le partage.");
    if (info.isFile() && info.suffix().compare("img", Qt::CaseInsensitive) == 0)
        return openGarmin(info.absoluteFilePath(), cancel);
    return openBayo(info.absoluteFilePath(), cancel);
}
MapImage renderLocalMap(const Atlas &atlas, View view, const LocalMapPtr &base, const Stop &cancel) {
    if (!base)
        return render(atlas, view, cancel);
    Backdrop background;
    try {
        background = base->paint(view, cancel);
    } catch (const std::exception &e) {
        background.note = "Fond OSM · " + QString::fromUtf8(e.what());
    }
    if (cancel && cancel())
        return {};
    return render(atlas, view, cancel, std::move(background));
}
} // namespace offroad
