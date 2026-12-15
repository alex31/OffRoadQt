// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemap.h"
#include "bayo.h"
#include "bayoarchive.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#include <optional>
#include <set>

namespace offroad {
namespace {
using namespace bayo;
void poll(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Lecture des cartes annulée.");
}
QPointF origin(Zone zone) {
    return zone == Zone::Corsica ? QPointF(510000, 310000) : QPointF(0, 2680000);
}
struct Cell {
    int x, y;
    Zone zone = Zone::Mainland;
    auto operator<=>(const Cell &) const = default;
    QString key() const {
        if (zone == Zone::Corsica)
            return QString("CO_%1%2").arg(x, 2, 10, QChar('0')).arg(y, 2, 10, QChar('0'));
        return QString("F%1_%2").arg(x, 3, 10, QChar('0')).arg(y, 3, 10, QChar('0'));
    }
    QPointF corner(double col, double row) const {
        return origin(zone) + QPointF((x + col) * 10000., -(y + row) * 10000.);
    }
};
std::optional<Cell> fromName(QString s) {
    static const QRegularExpression standard("^F([0-9]{3})_([0-9]{3})$");
    static const QRegularExpression shortName("^([0-9]{3})_([0-9]{3})F$");
    static const QRegularExpression corsica("^CO_([0-9]{2})([0-9]{2})$");
    static const QRegularExpression corsicaShort("^([0-9]{4})_OC$");
    if (auto r = corsica.match(s); r.hasMatch())
        return Cell{r.captured(1).toInt(), r.captured(2).toInt(), Zone::Corsica};
    if (auto r = corsicaShort.match(s); r.hasMatch()) {
        auto code = r.captured(1);
        std::reverse(code.begin(), code.end());
        int n = 9999 - code.toInt();
        return Cell{n / 100, n % 100, Zone::Corsica};
    }
    if (auto r = standard.match(s); r.hasMatch())
        return Cell{r.captured(1).toInt(), r.captured(2).toInt()};
    if (auto r = shortName.match(s); r.hasMatch()) {
        // Les noms 8.3 des CD sont le complément à neuf des deux
        // indices en ordre inverse. Vérifier l'identifiant interne à la lecture.
        auto number = [](QString a) {
            std::reverse(a.begin(), a.end());
            return 999 - a.toInt();
        };
        return Cell{number(r.captured(2)), number(r.captured(1))};
    }
    return {};
}
struct Entry {
    int volume;
    Span span;
};
struct Metadata {
    Sheet sheet;
    std::map<int, Grid> grids;
};
struct Volume {
    QString path;
    qint64 size, mtime;
};
using Jobs = std::map<int, std::vector<Cell>>;

// Le catalogue ne stocke que les noms des feuilles et leurs positions.
// Il est réutilisable tant que ni la taille ni la date du CD n'ont changé.
Directory catalog(const QFileInfo &info, const Stop &cancel) {
    auto key = info.absoluteFilePath().toUtf8() + '\0' + QByteArray::number(info.size()) + ':' +
               QByteArray::number(info.lastModified().toMSecsSinceEpoch());
    auto file = cacheDirectory() + "/" +
                QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex()) +
                ".orcd";
    Directory result;
    QFile prior(file);
    if (prior.open(QIODevice::ReadOnly) && prior.size() <= 256 * 1024) {
        auto bytes = prior.readAll();
        if (bytes.size() > 36 && bytes.mid(32, 4) == "OCD1" &&
            QCryptographicHash::hash(QByteArrayView(bytes).sliced(32), QCryptographicHash::Sha256) ==
                bytes.first(32)) {
            const auto rows = bytes.mid(36).split('\n');
            for (auto &row : rows) {
                auto fields = row.split('\t');
                if (fields.size() == 3)
                    result.emplace(QString::fromLatin1(fields[0]),
                                   Span{fields[1].toLongLong(), fields[2].toLongLong()});
            }
            if (!result.empty())
                return result;
        }
    }
    Disc disc(info.absoluteFilePath());
    result = disc.directory(cancel);
    QByteArray data("OCD1");
    for (auto &[n, s] : result)
        data += n.toLatin1() + '\t' + QByteArray::number(s.offset) + '\t' + QByteArray::number(s.size) + '\n';
    data.prepend(QCryptographicHash::hash(data, QCryptographicHash::Sha256));
    if (QDir().mkpath(cacheDirectory())) {
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly) && out.write(data) == data.size())
            out.commit();
    }
    return result;
}

class BayoMap final : public LocalMap {
    std::map<Cell, Entry> cells;
    std::vector<Volume> volumes;
    mutable std::mutex paintLock;
    mutable QCache<int, Disc> readers{6};
    mutable QCache<int, Metadata> metadata{640};
    mutable QCache<quint64, QImage> bitmaps{92 * 1024};
    void addVolume(const QFileInfo &info, const Stop &cancel);
    Disc &open(int volume, const Stop &cancel) const;
    int drawCells(int volume, const std::vector<Cell> &visible, const View &view, QPainter &painter,
                  double ratio, const Stop &cancel) const;

  public:
    BayoMap(const QString &path, const Stop &cancel);
    bool covers(Geo point, const Stop &cancel) const override;
    Backdrop paint(const View &view, const Stop &cancel) const override;
};
bool BayoMap::covers(Geo point, const Stop &cancel) const {
    if (point.lat < 38. || point.lat > 55. || point.lon < -9. || point.lon > 13.)
        return false;
    for (Zone zone : {Zone::Mainland, Zone::Corsica}) {
        poll(cancel);
        auto p = lambert(point, zone) - origin(zone);
        auto it = cells.find({int(std::floor(p.x() / 10000.)), int(std::floor(-p.y() / 10000.)), zone});
        if (it == cells.end())
            continue;
        const auto &volume = volumes.at(it->second.volume);
        QFileInfo info(volume.path);
        if (info.isReadable() && info.size() == volume.size &&
            info.lastModified().toMSecsSinceEpoch() == volume.mtime)
            return true;
    }
    return false;
}
void BayoMap::addVolume(const QFileInfo &info, const Stop &cancel) {
    auto suffix = info.suffix().toLower();
    const int volume = int(volumes.size());
    const auto timestamp = info.lastModified().toMSecsSinceEpoch();
    bool known = false;
    auto record = [&](Cell position, Span span) {
        if (position.x > 130 || position.y > 120 || span.offset < 0 || span.size < headerSize ||
            span.size > 128 * 1024 * 1024 || span.offset > qint64(32) * 1024 * 1024 * 1024)
            return;
        auto it = cells.find(position);
        if (it == cells.end() ||
            (it->second.volume != volume && timestamp > volumes.at(it->second.volume).mtime))
            cells[position] = {volume, span};
        known = true;
    };
    if (suffix == "byo") {
        Disc input(info.absoluteFilePath());
        auto sheet = readSheet(input.readAt(0, headerSize, cancel), info.size());
        if (auto pos = fromName(sheet.name))
            record(*pos, {0, info.size()});
    } else {
        for (auto &[name, span] : catalog(info, cancel)) {
            if (!name.endsWith(".BYO"))
                continue;
            if (auto pos = fromName(name.chopped(4)))
                record(*pos, span);
        }
    }
    if (!known)
        throw Error("Aucune feuille CartoExploreur compatible (métropole ou Corse).");
    volumes.push_back({info.absoluteFilePath(), info.size(), timestamp});
}

BayoMap::BayoMap(const QString &file, const Stop &cancel) : LocalMap(Carto, file) {
    QFileInfo info(file);
    int missing = 0;
    if (info.isDir()) {
        auto files = QDir(file).entryInfoList({"*.iso.bz2", "*.iso", "*.byo"}, QDir::Files | QDir::Readable,
                                              QDir::Name);
        for (auto &f : files) {
            poll(cancel);
            try {
                addVolume(f, cancel);
            } catch (const Error &e) {
                poll(cancel);
                if (files.size() == 1)
                    throw;
                ++missing;
            }
        }
    } else
        addVolume(info, cancel);
    if (cells.empty())
        throw Error("Aucun CD CartoExploreur compatible. Sélectionnez un dossier de fichiers .iso.bz2, .iso "
                    "ou .byo.");
    title = "IGN · CartoExploreur";
    description = QString("%1 fichier(s) · %2 dalles de 10 km").arg(volumes.size()).arg(cells.size());
    if (missing)
        description += QString(" · %1 ignoré(s)").arg(missing);
}

Disc &BayoMap::open(int id, const Stop &cancel) const {
    auto &src = volumes.at(id);
    auto *reader = readers.object(id);
    QFileInfo info(src.path);
    if (info.size() != src.size || info.lastModified().toMSecsSinceEpoch() != src.mtime)
        throw Error("Le CD a changé ou n’est plus disponible. Rechargez le dossier.");
    if (!reader) {
        reader = new Disc(src.path);
        readers.insert(id, reader);
    }
    reader->index(cancel);
    return *reader;
}

struct Piece {
    quint64 key;
    Span area;
    const Grid *grid;
    QTransform placement;
};
int BayoMap::drawCells(int volume, const std::vector<Cell> &visible, const View &view, QPainter &painter,
                       double ratio, const Stop &cancel) const {
    Disc &file = open(volume, cancel);
    auto choose = [&](const Sheet &s, Span span) -> const Pyramid & {
        auto &desired = s.best(ratio);
        if (file.readable({span.offset + desired.offset, desired.bytes}))
            return desired;
        // La même feuille existe à plusieurs résolutions indépendantes.
        for (auto &other : s.levels)
            if (file.readable({span.offset + other.offset, other.bytes}))
                return other;
        throw Error("Aucun niveau intact sur cette feuille.");
    };
    int count = 0;
    // Petits lots pour que les blocs préchargés ne soient pas évincés
    // avant leur affichage. Les décompressions sont indépendantes.
    for (size_t start = 0; start < visible.size(); start += 8) {
        auto end = std::min(start + 8, visible.size());
        std::vector<Span> areas;
        auto localKey = [](Cell c) { return c.x * 1024 + c.y + int(c.zone) * 1024 * 1024; };
        for (size_t i = start; i < end; ++i) {
            auto c = visible[i];
            if (!metadata.contains(localKey(c)))
                areas.push_back({cells.at(c).span.offset, headerSize});
        }
        file.prepare(areas, cancel);
        areas.clear();
        for (size_t i = start; i < end; ++i) {
            auto c = visible[i];
            auto span = cells.at(c).span;
            auto id = localKey(c);
            if (!metadata.contains(id)) {
                auto s = readSheet(file.readAt(span.offset, headerSize, cancel), span.size);
                if (s.name != c.key())
                    throw Error("Le pavé indiqué ne correspond pas au nom de la feuille.");
                metadata.insert(id, new Metadata{std::move(s), {}});
            }
            auto &meta = *metadata.object(id);
            auto &l = choose(meta.sheet, span);
            if (!meta.grids.contains(l.index))
                areas.push_back({span.offset + l.offset, std::min<qint64>(l.bytes, blockHeader + 1600)});
        }
        file.prepare(areas, cancel);
        areas.clear();
        std::vector<Piece> pieces;
        const auto target = QRectF(QPointF(), view.size).adjusted(-2, -2, 2, 2);
        for (size_t i = start; i < end; ++i) {
            poll(cancel);
            auto c = visible[i];
            auto span = cells.at(c).span;
            auto id = localKey(c);
            auto &meta = *metadata.object(id);
            const auto &l = choose(meta.sheet, span);
            if (!meta.grids.contains(l.index)) {
                auto grid = readGrid(l, file.readAt(span.offset + l.offset,
                                                    std::min<qint64>(l.bytes, blockHeader + 1600), cancel));
                if (grid.side * grid.tile.width() * l.factor != 4000 ||
                    grid.tile.width() != grid.tile.height())
                    throw Error("Taille de feuille CartoExploreur non reconnue.");
                meta.grids.emplace(l.index, std::move(grid));
            }
            const auto &grid = meta.grids.at(l.index);
            const auto n = grid.side;
            const double w = grid.tile.width(), h = grid.tile.height();
            QPolygonF input{{0., 0.}, {w, 0.}, {w, h}, {0., h}};
            auto line = [&](int row) {
                QPolygonF out;
                for (int col = 0; col <= n; ++col) {
                    auto p = fromLambert(c.corner(double(col) / n, double(row) / n), c.zone);
                    out << view.screen(project(p));
                }
                return out;
            };
            auto top = line(0);
            for (int y = 0; y < n; ++y) {
                auto bottom = line(y + 1);
                for (int x = 0; x < n; ++x) {
                    const QPolygonF dst{top[x], top[x + 1], bottom[x + 1], bottom[x]};
                    if (!target.intersects(dst.boundingRect()))
                        continue;
                    const int j = (n - 1 - y) * n + x;
                    quint64 key = (quint64(id) << 24) | (quint64(l.index) << 16) | unsigned(j);
                    Span bytes{span.offset + grid.starts.at(j), grid.starts.at(j + 1) - grid.starts.at(j)};
                    QTransform transform;
                    if (!QTransform::quadToQuad(input, dst, transform))
                        continue;
                    pieces.push_back({key, bytes, &grid, transform});
                    if (!bitmaps.contains(key))
                        areas.push_back(bytes);
                }
                top = std::move(bottom);
            }
        }
        file.prepare(areas, cancel);
        for (auto &piece : pieces) {
            poll(cancel);
            const auto *img = bitmaps.object(piece.key);
            if (!img) {
                auto indexed = decode(*piece.grid, file.readAt(piece.area.offset, piece.area.size, cancel));
                auto *bitmap = new QImage(indexed.convertToFormat(QImage::Format_RGB32));
                const auto cost = 1 + int(bitmap->sizeInBytes() / 1024);
                if (!bitmaps.insert(piece.key, bitmap, cost))
                    continue;
                img = bitmap;
            }
            painter.setTransform(piece.placement);
            painter.drawImage(QPointF(), *img);
            ++count;
        }
    }
    return count;
}

Backdrop BayoMap::paint(const View &view, const Stop &cancel) const {
    Backdrop out;
    if (view.zoom < 10.75) {
        out.note = "Vue d’ensemble OSM · rapprochez-vous pour voir les archives IGN";
        return out;
    }
    auto center = unproject(view.center);
    if (center.lat < 38. || center.lat > 55. || center.lon < -9. || center.lon > 13.) {
        out.note = "Hors des feuilles IGN · fond OSM";
        return out;
    }
    Jobs jobs;
    for (Zone zone : {Zone::Mainland, Zone::Corsica}) {
        if (zone == Zone::Corsica && (center.lat > 45 || center.lon < 6))
            continue;
        if (zone == Zone::Mainland && center.lat < 42.75 && center.lon > 8.2)
            continue;
        QRectF bounds;
        for (int y = 0; y <= 4; ++y)
            for (int x = 0; x <= 4; ++x) {
                auto p =
                    lambert(
                        unproject(view.worldPoint({x * view.size.width() / 4., y * view.size.height() / 4.})),
                        zone) -
                    origin(zone);
                bounds |= QRectF(p, QSizeF(.01, .01));
            }
        auto x1 = int(std::floor(bounds.left() / 10000.)), x2 = int(std::floor(bounds.right() / 10000.));
        auto y1 = int(std::floor(-bounds.bottom() / 10000.)), y2 = int(std::floor(-bounds.top() / 10000.));
        int count = 0;
        for (int y = y1; y <= y2; ++y)
            for (int x = x1; x <= x2; ++x) {
                Cell c{x, y, zone};
                if (auto item = cells.find(c); item != cells.end()) {
                    jobs[item->second.volume].push_back(c);
                    ++count;
                }
            }
        if (count && count < (x2 - x1 + 1) * (y2 - y1 + 1))
            out.partial = true;
    }
    if (jobs.empty()) {
        out.note = "Hors des feuilles IGN · fond OSM";
        return out;
    }
    std::lock_guard lock(paintLock);
    poll(cancel);
    const auto ratio = metresPerUnit(view.center.y) / pixels(view.zoom) / view.dpr / 2.5;
    out.image = QImage(view.size * view.dpr, QImage::Format_ARGB32_Premultiplied);
    if (out.image.isNull())
        throw Error("Image des feuilles IGN trop grande.");
    out.image.setDevicePixelRatio(view.dpr);
    out.image.fill(Qt::transparent);
    QString issue;
    {
        QPainter p(&out.image);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        for (auto &[id, grid] : jobs) {
            try {
                out.objects += drawCells(id, grid, view, p, ratio, cancel);
                if (readers.object(id)->partial())
                    issue = "CD partiellement endommagé · seuls les niveaux intacts sont utilisés";
            } catch (const Error &e) {
                poll(cancel);
                const auto *reader = readers.object(id);
                if (!reader || !reader->indexed() || !QFileInfo::exists(volumes.at(id).path)) {
                    out.partial = true;
                    issue = QString::fromUtf8(e.what());
                    continue;
                }
                // Une erreur de décompression raster locale peut être
                // indépendante de l'intégrité de l'ISO. Isoler la feuille
                // défectueuse, puis utiliser une autre résolution de celle-ci.
                issue = "Feuille IGN endommagée · autre niveau de détail";
                for (auto c : grid) {
                    bool ok = false;
                    for (double alternate : {ratio, 1., 2., 4., 10., 20., 40., 80.}) {
                        try {
                            out.objects += drawCells(id, {c}, view, p, alternate, cancel);
                            ok = true;
                            break;
                        } catch (const Error &) {
                            poll(cancel);
                        }
                    }
                    if (!ok) {
                        out.partial = true;
                        issue = "Feuille IGN illisible · complément OSM";
                    }
                }
            }
        }
    }
    if (!out.objects) {
        out.image = {};
        out.note = issue.isEmpty() ? "Pas de dalle IGN disponible · fond OSM" : issue;
    } else {
        out.credit = "© IGN · CartoExploreur 1:25 000 · archives";
        if (!issue.isEmpty())
            out.note = issue;
        else if (out.partial)
            out.note = "Couverture partielle · complément OSM";
    }
    return out;
}
} // namespace
LocalMapPtr openBayo(const QString &path, const Stop &cancel) {
    return std::make_shared<const BayoMap>(path, cancel);
}
} // namespace offroad
