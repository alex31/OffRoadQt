// SPDX-License-Identifier: GPL-3.0-or-later
#include "bayo.h"
#include <QtEndian>
#include <cstring>

namespace offroad::bayo {
namespace {
int uintAt(QByteArrayView data, qsizetype i) {
    if (i < 0 || i + 4 > data.size())
        throw Error("En-tête de dalle BAYO incomplet.");
    auto value = qFromLittleEndian<quint32>(data.data() + i);
    if (value > 0x7fffffffu)
        throw Error("Taille de dalle BAYO invalide.");
    return int(value);
}
void check(bool ok) {
    if (!ok)
        throw Error("Dalle CartoExploreur endommagée ou format incompatible.");
}
} // namespace
// Grilles CartoExploreur sur NTF / Lambert II étendu (continent)
// et NTF / Lambert IV (Corse).
// Translation standard IGN NTF -> WGS 84, sans modifier aucune mesure GPS.
namespace {
constexpr double radians = pi / 180.;
struct Ellipsoid {
    double a, e2;
};
constexpr double eccentricity(double a, double b) {
    return 1. - (b * b) / (a * a);
}
constexpr Ellipsoid wgs{6378137., eccentricity(6378137., 6356752.314245)};
constexpr Ellipsoid clarke{6378249.2, eccentricity(6378249.2, 6356515.)};
Geo datum(Geo input, bool toWgs) {
    auto from = toWgs ? clarke : wgs, to = toWgs ? wgs : clarke;
    const auto lat = input.lat * radians, lon = input.lon * radians;
    const double s = std::sin(lat), c = std::cos(lat), sign = toWgs ? 1. : -1.;
    const double n = from.a / std::sqrt(1. - from.e2 * s * s);
    const double x = n * c * std::cos(lon) - 168. * sign, y = n * c * std::sin(lon) - 60. * sign,
                 z = n * (1. - from.e2) * s + 320. * sign;
    const auto d = std::hypot(x, y);
    double phi = std::atan2(z, d * (1. - to.e2));
    for (int i = 0; i < 5; ++i) {
        double u = std::sin(phi);
        phi = std::atan2(z + to.e2 * to.a * u / std::sqrt(1. - to.e2 * u * u), d);
    }
    return {phi / radians, std::atan2(y, x) / radians};
}
double isometric(double phi) {
    const double e = std::sqrt(clarke.e2);
    auto s = std::sin(phi);
    return std::atanh(s) - e * std::atanh(e * s);
}
constexpr double meridian = 2.337229166666667 * radians;
struct Projection {
    double exponent, r0, iso0, x0, y0;
    Projection(double phi, double k, double x, double y)
        : exponent(std::sin(phi)),
          r0(clarke.a * k * std::cos(phi) / (exponent * std::sqrt(1. - clarke.e2 * exponent * exponent))),
          iso0(isometric(phi)), x0(x), y0(y) {}
};
const Projection &parameters(Zone zone) {
    static const Projection mainland(46.8 * radians, .99987742, 600000., 2200000.);
    static const Projection island(42.165 * radians, .99994471, 234.358, 185861.369);
    return zone == Zone::Corsica ? island : mainland;
}
} // namespace
QPointF lambert(Geo pos, Zone zone) {
    auto [exponent, r0, iso0, x0, y0] = parameters(zone);
    auto ll = datum(pos, false);
    auto theta = (ll.lon * radians - meridian) * exponent;
    auto r = r0 * std::exp(exponent * (iso0 - isometric(ll.lat * radians)));
    return {x0 + r * std::sin(theta), y0 + r0 - r * std::cos(theta)};
}
Geo fromLambert(QPointF xy, Zone zone) {
    auto [exponent, r0, iso0, x0, y0] = parameters(zone);
    double dx = xy.x() - x0, dy = y0 + r0 - xy.y();
    double lon = meridian + std::atan2(dx, dy) / exponent;
    double L = iso0 - std::log(std::hypot(dx, dy) / r0) / exponent;
    const double e = std::sqrt(clarke.e2);
    double lat = std::asin(std::tanh(L));
    for (int i = 0; i < 6; ++i)
        lat = std::asin(std::tanh(L + e * std::atanh(e * std::sin(lat))));
    return datum({lat / radians, lon / radians}, true);
}

const Pyramid &Sheet::best(double ratio) const {
    auto best = &levels.front();
    for (auto &l : levels)
        if (l.factor <= ratio * 1.25)
            best = &l;
    return *best;
}
Sheet readSheet(QByteArrayView header, qint64 total) {
    check(header.size() >= headerSize && header.first(4) == "BAYO");
    int count = uintAt(header, 8);
    check(count > 0 && count <= 7);
    Sheet s;
    auto name = header.sliced(192, 64);
    if (name.indexOf('\0') >= 0)
        name = name.first(name.indexOf('\0'));
    s.name = QString::fromLatin1(name).trimmed();
    for (int i = 0; i < count; ++i) {
        auto pos = uintAt(header, 44 + 4 * i);
        qint64 end = i + 1 == count ? total : uintAt(header, 48 + 4 * i);
        int k = uintAt(header, 12 + 4 * i);
        check(pos >= headerSize && end <= total && end - pos >= blockHeader && k >= 1 && k <= 256);
        s.levels.push_back({i, k, pos, end - pos});
    }
    return s;
}
Grid readGrid(const Pyramid &l, QByteArrayView a) {
    int w = uintAt(a, 16), h = uintAt(a, 20), n = uintAt(a, 24);
    check(w > 0 && w <= 1024 && h > 0 && h <= 1024 && n > 0 && n <= 4096);
    check(a.size() >= blockHeader + 4 * n && uintAt(a, 12) == l.factor);
    auto side = qRound(std::sqrt(n));
    check(side * side == n && uintAt(a, 0) == l.bytes);
    Grid g;
    g.side = side;
    g.tile = {w, h};
    const auto encoding = uintAt(a, 4);
    check(encoding == 0 || encoding == 1);
    g.compressed = encoding == 1;
    for (int i = 0; i < 256; ++i) {
        auto p = reinterpret_cast<const uchar *>(a.data() + 28 + 3 * i);
        g.palette << qRgb(p[2], p[1], p[0]);
    }
    qint64 at = blockHeader + 4 * n;
    for (int i = 0; i < n; ++i) {
        g.starts.push_back(l.offset + at);
        at += uintAt(a, blockHeader + 4 * i);
        check(at <= l.bytes);
    }
    check(at == l.bytes);
    g.starts.push_back(l.offset + at);
    return g;
}

QImage decode(const Grid &g, QByteArrayView data) {
    const int width = g.tile.width(), height = g.tile.height();
    QImage out(g.tile, QImage::Format_Indexed8);
    check(!out.isNull());
    out.setColorTable(g.palette);
    const auto *p = reinterpret_cast<const uchar *>(data.data());
    const auto *end = p + data.size();
    for (int y = 0; y < height; ++y) {
        auto dest = out.scanLine(height - 1 - y);
        int mode = 0, n = 0;
        if (g.compressed) {
            check(end - p >= 2);
            mode = *p++;
            n = *p++;
        }
        if (!mode) {
            check(width <= end - p);
            std::memcpy(dest, p, width);
            p += width;
            continue;
        }
        check(mode == 0x40 || mode == 0x80 || mode == 0xc0);
        // Longueurs moins un, compactées à partir des bits de poids
        // fort. Le masque suivant distingue répétitions et suites brutes.
        const int bits = 2 + (mode >> 6);
        const auto lengths = p;
        const int header = (n * bits + 7) / 8, mask = (n + 7) / 8;
        check(header + mask <= end - p);
        const auto repeat = p + header;
        p += header + mask;
        int x = 0;
        for (int i = 0; i < n; ++i) {
            int k = bits * i;
            int word = (int(lengths[k / 8]) << 8) | lengths[k / 8 + 1];
            int len = 1 + ((word >> (16 - bits - (k & 7))) & ((1 << bits) - 1));
            check(x + len <= width);
            if (repeat[i / 8] & (128 >> (i & 7))) {
                check(p < end);
                std::memset(dest + x, *p++, len);
            } else {
                check(len <= end - p);
                std::memcpy(dest + x, p, len);
                p += len;
            }
            x += len;
        }
        check(x == width);
    }
    check(p == end);
    return out;
}
} // namespace offroad::bayo
