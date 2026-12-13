// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QMap>
#include <QString>

namespace offroad {
inline const QMap<QString, QString> departments{{"ariege", "Ariège"},
                                                {"aude", "Aude"},
                                                {"aveyron", "Aveyron"},
                                                {"gard", "Gard"},
                                                {"gers", "Gers"},
                                                {"haute-garonne", "Haute-Garonne"},
                                                {"hautes-pyrenees", "Hautes-Pyrénées"},
                                                {"herault", "Hérault"},
                                                {"lot", "Lot"},
                                                {"lozere", "Lozère"},
                                                {"pyrenees-orientales", "Pyrénées-Orientales"},
                                                {"tarn", "Tarn"},
                                                {"tarn-et-garonne", "Tarn-et-Garonne"}};
inline const QString prefix = "France_occitania_", suffix = "_europe", worldMini = "World_basemap_mini";
inline QString baseName(QString name) {
    if (name.endsWith(".zip"))
        name.chop(4);
    if (name.endsWith(".obf"))
        name.chop(4);
    if (name.endsWith("_2"))
        name.chop(2);
    return name;
}
inline QString mapTitle(const QString &name) {
    auto base = baseName(name);
    if (base == worldMini)
        return "Fond mondial allégé";
    if (base == "World_basemap")
        return "Fond mondial";
    if (base.startsWith(prefix) && base.endsWith(suffix)) {
        auto key = base.mid(prefix.size(), base.size() - prefix.size() - suffix.size());
        return departments.value(key, base);
    }
    return base.replace('_', ' ');
}
} // namespace offroad
