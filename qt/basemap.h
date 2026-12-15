// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "render.h"

namespace offroad {
// Sources d'affichage uniquement. Les options de calcul ne dépendent jamais
// du fond. Les coordonnées restent celles du View Web Mercator d'OffRoad.
class LocalMap {
  public:
    enum Kind { Carto, Garmin };
    const Kind kind;
    const QString path;
    QString title, description;
    const quint64 serial;
    LocalMap(Kind type, QString source);
    virtual ~LocalMap() = default;
    virtual bool covers(Geo point, const Stop &cancel = {}) const = 0;
    virtual Backdrop paint(const View &view, const Stop &cancel) const = 0;
};
using LocalMapPtr = std::shared_ptr<const LocalMap>;
LocalMapPtr openLocalMap(const QString &path, const Stop &cancel = {});
LocalMapPtr openBayo(const QString &path, const Stop &cancel);
LocalMapPtr openGarmin(const QString &path, const Stop &cancel);
MapImage renderLocalMap(const Atlas &atlas, View view, const LocalMapPtr &base, const Stop &cancel = {});
} // namespace offroad
