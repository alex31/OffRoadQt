// SPDX-License-Identifier: GPL-3.0-or-later
#include "terrain.h"
#include <QCryptographicHash>
#include <QDir>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#include <bit>
#include <set>

namespace offroad {
namespace {
constexpr int span = 1000;
bool validStep(int m) {
    return m == 1 || m == 5;
}
bool inFrance(Geo p) {
    return p.lon >= -5.8 && p.lon <= 10. && p.lat >= 41. && p.lat <= 51.4;
}
int kmIndex(double v) {
    return int(std::floor(v / span));
}
using Grid = std::set<std::pair<int, int>>;
void insertBox(Grid &out, QPointF a, QPointF b, int margin = 0) {
    int x0 = kmIndex(std::min(a.x(), b.x()) - margin), x1 = kmIndex(std::max(a.x(), b.x()) + margin);
    int y0 = kmIndex(std::min(a.y(), b.y()) - margin), y1 = kmIndex(std::max(a.y(), b.y()) + margin);
    if (qint64(x1 - x0 + 1) * (y1 - y0 + 1) > 20000)
        throw Error("Zone très étendue. Zoomez ou choisissez le couloir de la trace.");
    for (int x = x0; x <= x1; ++x)
        for (int y = y0; y <= y1; ++y) {
            out.emplace(x, y);
            if (out.size() > 20000)
                throw Error("Réduisez la zone de relief ou la largeur du couloir.");
        }
}
std::vector<TerrainTile> makeTiles(const Grid &grid, int step) {
    std::vector<TerrainTile> result;
    for (auto [x, y] : grid) {
        TerrainTile t{x, y, step};
        if (t.valid())
            result.push_back(t);
    }
    if (result.empty())
        throw Error("Zone hors couverture du MNT de France métropolitaine.");
    return result;
}
double cell(const QByteArray &bil, qsizetype i) {
    auto h = std::bit_cast<float>(qFromLittleEndian<quint32>(bil.constData() + 4 * i));
    return h >= -500.f && h <= 9000.f ? double(h) : missing;
}
QByteArray signature(TerrainTile t) {
    return "OffRoad-MNT-1 " + t.name().toUtf8() + "\n";
}
QByteArray readTerrain(const QString &dir, TerrainTile key) {
    if (dir.isEmpty() || !key.valid())
        return {};
    QFile f(QDir(dir).filePath(key.name()));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    auto header = signature(key);
    if (f.size() < header.size() + 36 || f.size() > key.bytes() + 65536 || f.read(header.size()) != header)
        return {};
    auto hash = f.read(32);
    auto packed = f.read(key.bytes() + 65536);
    if (packed.size() < 5 || qFromBigEndian<quint32>(packed.constData()) != key.bytes() ||
        QCryptographicHash::hash(packed, QCryptographicHash::Sha256) != hash)
        return {};
    auto data = qUncompress(packed);
    if (data.size() != key.bytes())
        return {};
    return data;
}
} // namespace
QPointF lambert93(Geo p) {
    // IGN, Les représentations planes, Lambert-93 (GRS80, EPSG:2154).
    constexpr double n = .725607765053267, c = 11754255.426096, e = .081819191042816;
    auto s = std::sin(p.lat * pi / 180.);
    auto L = std::atanh(s) - e * std::atanh(e * s);
    auto r = c * std::exp(-n * L);
    auto a = (p.lon - 3.) * pi / 180. * n;
    return {700000. + r * std::sin(a), 12655612.049876 - r * std::cos(a)};
}
QString defaultTerrainPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/OffRoadQt/relief";
}
bool TerrainTile::valid() const {
    return validStep(step) && east >= -50 && east <= 1350 && north >= 5950 && north <= 7250;
}
QString TerrainTile::name() const {
    return QString("ign-l93-%1m-%2-%3.ormnt").arg(step).arg(east).arg(north);
}
QUrl TerrainTile::url() const {
    if (!valid())
        throw Error("Dalle de relief invalide.");
    const auto box = QString("%1,%2,%3,%4")
                         .arg(east * span - step)
                         .arg(north * span - step)
                         .arg((east + 1) * span + step)
                         .arg((north + 1) * span + step);
    auto prefix = QString("https://data.geopf.fr/wms-r/wms?SERVICE=WMS&VERSION=1.3.0&REQUEST=GetMap&"
                          "LAYERS=RGEALTI-MNT_PYR-ZIP_FXX_LAMB93_WMS&STYLES=normal&CRS=EPSG:2154&BBOX=%1&"
                          "WIDTH=%2&HEIGHT=%2&FORMAT=")
                      .arg(box)
                      .arg(side());
    return QUrl::fromEncoded(prefix.toUtf8() + "image%2Fx-bil%3Bbits%3D32");
}
std::vector<TerrainTile> terrainForTrack(const Track &track, const Ranges &ranges, int step, int margin) {
    if (!validStep(step) || margin < 0 || margin > 10000)
        throw Error("Résolution ou distance de couverture invalide.");
    Grid out;
    std::optional<QPointF> last;
    for (int i = 0; i < int(track.points.size()); ++i) {
        auto &pt = track.points[i];
        if (!inFrance(pt.geo) || (!ranges.empty() && !withinRanges(ranges, i))) {
            last.reset();
            continue;
        }
        QPointF p = lambert93(pt.geo);
        if (!last || pt.newPart)
            insertBox(out, p, p, margin);
        else {
            auto delta = p - *last;
            int steps =
                std::max(1, int(std::ceil(std::max(std::abs(delta.x()), std::abs(delta.y())) / 250.)));
            auto at = *last;
            for (int j = 1; j <= steps; ++j) {
                auto next = *last + delta * (double(j) / steps);
                insertBox(out, at, next, margin);
                at = next;
            }
        }
        last = p;
    }
    return makeTiles(out, step);
}
std::vector<TerrainTile> terrainForArea(Bounds bounds, int step) {
    if (!bounds.valid() || !validStep(step))
        throw Error("Emprise de relief incorrecte.");
    // Les parallèles du Lambert-93 sont des arcs. Leur extrême nord/sud
    // se trouve sur le méridien d'origine si la vue traverse celui-ci.
    auto nw = unproject(XY{bounds.left, bounds.top}), se = unproject(XY{bounds.right, bounds.bottom});
    double west = std::max(-5.8, nw.lon), east = std::min(10., se.lon);
    double north = std::min(51.4, nw.lat), south = std::max(41., se.lat);
    if (west > east || south > north)
        throw Error("Cette carte est hors de France métropolitaine.");
    QPointF a(1e8, 1e8), b(-1e8, -1e8);
    for (double lon : {west, east, std::clamp(3., west, east)})
        for (double lat : {south, north}) {
            auto p = lambert93({lat, lon});
            a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())};
            b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
        }
    Grid out;
    insertBox(out, a, b);
    return makeTiles(out, step);
}
void saveTerrain(const QString &dir, TerrainTile key, const QByteArray &bil) {
    if (!key.valid() || bil.size() != key.bytes())
        throw Error("Dalle IGN incomplète ou de format inattendu.");
    bool any = false;
    for (qsizetype i = 0; i < bil.size() / 4; ++i) {
        auto h = std::bit_cast<float>(qFromLittleEndian<quint32>(bil.constData() + 4 * i));
        if (h >= -500.f && h <= 9000.f)
            any = true;
        else if (std::isfinite(h) && h > -9000.f && h < 90000.f)
            throw Error("Valeur de terrain incohérente.");
    }
    if (!any)
        throw Error("Le modèle IGN ne fournit pas de valeur dans cette dalle.");
    if (dir.isEmpty() || !QDir().mkpath(dir))
        throw Error("Dossier de relief inaccessible.");
    auto packed = qCompress(bil, 3);
    auto header = signature(key) + QCryptographicHash::hash(packed, QCryptographicHash::Sha256);
    QSaveFile f(QDir(dir).filePath(key.name()));
    if (!f.open(QIODevice::WriteOnly) || f.write(header) != header.size() ||
        f.write(packed) != packed.size() || !f.commit())
        throw Error("Enregistrement du relief impossible. " + f.errorString());
}
bool hasTerrain(const QString &dir, TerrainTile key) {
    return !readTerrain(dir, key).isEmpty();
}
const QByteArray *TerrainSampler::load(TerrainTile key) {
    const QString name = key.name();
    if (directory.isEmpty() || absent.contains(name))
        return nullptr;
    if (auto *bytes = cache.object(name))
        return bytes;
    auto bytes = readTerrain(directory, key);
    if (bytes.isEmpty()) {
        absent.insert(name);
        return nullptr;
    }
    auto *entry = new QByteArray(std::move(bytes));
    cache.insert(name, entry, int(key.bytes() / 1024) + 1);
    return entry;
}
TerrainSample TerrainSampler::sample(Geo g) {
    if (!inFrance(g) || directory.isEmpty())
        return {};
    auto p = lambert93(g);
    for (int step : {1, 5}) {
        TerrainTile key{kmIndex(p.x()), kmIndex(p.y()), step};
        auto *data = load(key);
        if (!data)
            continue;
        // La première ligne des données WMS est au nord. Chaque valeur est
        // au centre d'un pixel, après le pixel de bordure.
        double x = (p.x() - key.east * span) / step + .5;
        double y = ((key.north + 1) * span - p.y()) / step + .5;
        int i = int(y) * key.side() + int(x);
        auto nw = cell(*data, i), ne = cell(*data, i + 1), sw = cell(*data, i + key.side()),
             se = cell(*data, i + key.side() + 1);
        if (!std::isfinite(nw) || !std::isfinite(ne) || !std::isfinite(sw) || !std::isfinite(se))
            continue;
        auto a = std::lerp(nw, ne, x - int(x));
        auto b = std::lerp(sw, se, x - int(x));
        return {std::lerp(a, b, y - int(y)), step};
    }
    return {};
}
} // namespace offroad
