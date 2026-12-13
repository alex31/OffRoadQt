// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obf.h"
#include <QPen>
#include <array>
#include <span>

namespace offroad {
// Les identifiants OSM servent aussi de clés stables dans les préférences.
// Une échelle est affichée à la fois, mais les filtres se cumulent.
enum class TrailScale { Tracks, Mtb, Smoothness, Hiking, Count };
enum class TrailUse { General, Exception, Excluded };
struct TrailClass {
    const char *value, *code, *title, *description;
    QRgb color;
    double dash, gap;
};
struct TrailGroup {
    const char *key, *title, *caption;
    std::span<const TrailClass> levels;
};
inline constexpr int trailScaleCount = int(TrailScale::Count);
const TrailGroup &trailGroup(TrailScale scale);
TrailScale trailScale(QStringView key);
int trailLevel(const Tags &tags, TrailScale scale);
QPen trailPen(TrailScale scale, int level, double width);

struct TrailGrades {
    explicit TrailGrades(const Tags &tags);
    int type;
    std::array<int, trailScaleCount> levels{};
};

class TrailRules {
    static constexpr int maxLevels = 9;
    std::array<std::array<TrailUse, maxLevels>, trailScaleCount> rules{};

  public:
    TrailUse get(TrailScale scale, int row) const { return rules.at(int(scale)).at(row); }
    void set(TrailScale scale, int row, TrailUse use) { rules.at(int(scale)).at(row) = use; }
    bool operator==(const TrailRules &) const = default;
    TrailUse use(const TrailGrades &grades) const;
    TrailUse use(const Tags &tags) const { return use(TrailGrades(tags)); }
    QString reviewLabel(const Tags &tags) const;
    TrailRules forPointedClass(const TrailGrades &grades) const;
    TrailRules forDrag() const;
    QStringList save() const;
    static TrailRules load(const QStringList &entries);
};
} // namespace offroad
