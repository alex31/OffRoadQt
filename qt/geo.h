// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QPointF>
#include <QString>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace offroad {
constexpr double earth = 6371008.8;
constexpr double pi = std::numbers::pi;
constexpr double world = 2147483648.;
constexpr int last = 0x7fffffff;
constexpr double missing = std::numeric_limits<double>::quiet_NaN();

struct Error : std::runtime_error {
    explicit Error(const QString &message) : std::runtime_error(message.toStdString()) {}
};

struct Geo {
    double lat = 0, lon = 0;
    bool valid() const { return std::abs(lat) <= 85.051129 && std::abs(lon) <= 180; }
    QString text(int precision = 5) const {
        return QString::number(lat, 'f', precision) + ", " + QString::number(lon, 'f', precision);
    }
    bool operator==(const Geo &) const = default;
};

struct XY {
    int x = 0, y = 0;
    quint64 key() const { return (quint64(x) << 32) | quint32(y); }
    QPointF point() const { return {double(x), double(y)}; }
    bool operator==(const XY &) const = default;
};

inline int clamp31(double d) {
    return int(std::clamp(d, 0., double(last)));
}
inline XY project(Geo g) {
    if (!g.valid())
        throw Error("Coordonnées hors limites.");
    return {clamp31((g.lon + 180.) * world / 360.),
            clamp31((1. - std::asinh(std::tan(g.lat * pi / 180.)) / pi) * world / 2.)};
}
inline Geo unproject(double x, double y) {
    return {std::atan(std::sinh(pi * (1. - 2. * y / world))) * 180. / pi, x * 360. / world - 180.};
}
inline Geo unproject(XY p) {
    return unproject(p.x, p.y);
}
inline double pixels(double zoom) {
    return std::exp2(zoom - 23.);
}
inline double metresPerUnit(double y) {
    return (2. * pi * earth / world) / std::cosh(pi * (1. - 2. * y / world));
}
inline double distance(XY a, XY b) {
    double dx = std::abs(double(a.x) - b.x);
    return std::hypot(std::min(dx, world - dx), double(a.y) - b.y) * metresPerUnit((double(a.y) + b.y) * .5);
}
inline double distance(Geo a, Geo b) {
    const double r = pi / 180.;
    const double x = std::sin((a.lat - b.lat) * r / 2.), y = std::sin((a.lon - b.lon) * r / 2.);
    return 2. * earth *
           std::asin(std::sqrt(std::min(1., x * x + std::cos(a.lat * r) * std::cos(b.lat * r) * y * y)));
}
inline XY interpolate(XY a, XY b, double f) {
    return {int(std::lround(a.x + (b.x - a.x) * f)), int(std::lround(a.y + (b.y - a.y) * f))};
}
inline double fraction(XY p, XY a, XY b) {
    QPointF d = b.point() - a.point();
    double length2 = QPointF::dotProduct(d, d);
    return length2 ? std::clamp(QPointF::dotProduct(p.point() - a.point(), d) / length2, 0., 1.) : 0.;
}

struct Bounds {
    int left = last, right = 0, top = last, bottom = 0;
    bool valid() const { return left <= right && top <= bottom; }
    bool intersects(const Bounds &b) const {
        return left <= b.right && b.left <= right && top <= b.bottom && b.top <= bottom;
    }
    bool contains(XY p) const { return p.x >= left && p.x <= right && p.y >= top && p.y <= bottom; }
    void include(XY p) {
        left = std::min(p.x, left);
        right = std::max(p.x, right);
        top = std::min(p.y, top);
        bottom = std::max(p.y, bottom);
    }
    Bounds expanded(double r) const {
        return {clamp31(left - r), clamp31(right + r), clamp31(top - r), clamp31(bottom + r)};
    }
    XY center() const { return {left + (right - left) / 2, top + (bottom - top) / 2}; }
    static Bounds around(XY p, double metres) {
        return Bounds{p.x, p.x, p.y, p.y}.expanded(metres / metresPerUnit(p.y));
    }
};
inline QString decimal(double v, int digits = 1) {
    return QString::number(v, 'f', digits).replace('.', ',');
}
inline QString km(double m, int digits = 2) {
    return decimal(m / 1000., digits) + " km";
}
inline QString duration(double seconds) {
    int mins = std::max(1, int(std::round(seconds / 60.)));
    return mins < 60 ? QString::number(mins) + " min"
                     : QString("%1 h %2").arg(mins / 60).arg(mins % 60, 2, 10, QChar('0'));
}
} // namespace offroad
