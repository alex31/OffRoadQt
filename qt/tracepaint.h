// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "elevation.h"
#include "liveroute.h"

namespace offroad {
enum class TraceColor { Normal, Slope, Difficulty, Surface, Access };
struct ColorKey {
    QString text;
    QRgb rgb;
};
struct TracePaint {
    TraceColor mode = TraceColor::Normal;
    bool estimated = false;
    QString accessProfile;
    std::vector<ColorKey> legend;
    std::vector<QRgb> edges;
};
struct VisibleTrack {
    Journey track;
    QColor color;
    QString name;
    bool operator==(const VisibleTrack &) const = default;
};
struct TraceFacts {
    double length = 0, up = missing, down = missing, paved = 0, dirt = 0, unknown = 0, rated = 0,
           privateMetres = 0;
    bool partial = false, estimated = false, privatePoint = false, inferred = false;
    bool noRoadData = false;
    int mtb = -1, grade = 0, fords = 0;
    QString difficulty() const;
    QString elevation(bool positive = true) const;
    QString surfacePart(double metres) const;
};
// Informations d'affichage pour les relevés sans attributs de routage.
bool needsRoadHints(const Track &track);
std::vector<Segment> nearbyAttributes(const Track &track, const Atlas &atlas, const Stop &cancel = {});
TraceFacts measureTrace(const Track &track, const ElevationProfile &heights,
                        const std::vector<Segment> &hints = {});
TracePaint tracePaint(const Track &track, const ElevationProfile &profile, TraceColor mode,
                      const QString &vehicle = {}, const std::vector<Segment> &hints = {});
std::vector<double> slopes(const Track &track, const ElevationProfile &profile);
} // namespace offroad
