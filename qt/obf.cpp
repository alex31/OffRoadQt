// SPDX-License-Identifier: GPL-3.0-or-later
// OBF v2. Schéma de référence : OsmAnd-java/net/osmand/binary/OsmandOdb.java.
// Les blocs spatiaux ont une longueur en ordre réseau et des décalages relatifs.
#include "obf.h"
#include "regions.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#ifdef Q_OS_LINUX
#include <sys/mman.h>
#endif
#include <unordered_map>

namespace offroad {
namespace {
[[noreturn]] void malformed() {
    throw Error("Bloc OBF incomplet ou invalide.");
}

struct Cursor {
    const uchar *p, *end;
    int wire = 0;
    bool more() const { return p < end; }
    quint64 remaining() const { return quint64(end - p); }
    quint64 var() {
        quint64 result = 0;
        for (int shift = 0; shift <= 63; shift += 7) {
            if (!more())
                malformed();
            uchar b = *p++;
            if (shift == 63 && b > 1)
                malformed();
            result |= quint64(b & 127) << shift;
            if (!(b & 128))
                return result;
        }
        malformed();
    }
    int number() {
        quint64 v = var();
        if (v > last)
            malformed();
        return int(v);
    }
    qint64 delta() {
        quint64 n = var();
        return qint64(n >> 1) ^ -qint64(n & 1);
    }
    int field() {
        if (!more())
            return 0;
        int n = number();
        if (n < 8)
            malformed();
        wire = n & 7;
        return n >> 3;
    }
    quint64 big() {
        if (!more())
            malformed();
        int n = (*p & 128) ? 8 : 4;
        if (remaining() < quint64(n))
            malformed();
        quint64 v = *p++ & 127;
        while (--n)
            v = (v << 8) | *p++;
        return v;
    }
    Cursor take(quint64 n) {
        if (n > remaining())
            malformed();
        const uchar *start = p;
        p += n;
        return {start, p};
    }
    Cursor bytes() { return take(var()); }
    Cursor child() {
        if (wire == 6)
            return take(big());
        if (wire == 2)
            return bytes();
        malformed();
    }
    QByteArray text() {
        Cursor s = bytes();
        if (s.remaining() > 1024 * 1024)
            malformed();
        return QByteArray(reinterpret_cast<const char *>(s.p), qsizetype(s.remaining()));
    }
    void skip() {
        switch (wire) {
        case 0:
            var();
            break;
        case 1:
            take(8);
            break;
        case 2:
        case 6:
            child();
            break;
        case 5:
            take(4);
            break;
        default:
            malformed();
        }
    }
};

int relative(int base, qint64 delta, int step = 1) {
    if (delta < -qint64(last) || delta > last)
        malformed();
    qint64 n = base + delta * step;
    if (n < 0 || n > last)
        malformed();
    return int(n);
}
const uchar *offset(const uchar *base, const uchar *end, quint64 n) {
    if (base > end || n >= quint64(end - base))
        malformed();
    return base + n;
}
void readRule(Cursor in, Rules &table, int id) {
    Tag t;
    while (int f = in.field()) {
        switch (f) {
        case 3:
            t.key = in.text();
            break;
        case 5:
            t.value = in.text();
            break;
        case 7:
            id = in.number();
            break;
        default:
            in.skip();
        }
    }
    if (id < 1 || id > 1000000)
        malformed();
    if (table.size() <= size_t(id))
        table.resize(id + 1);
    table[id] = std::move(t);
}
void tree(Cursor in, Bounds b, const uchar *end, const Rules &table, std::vector<Block> &blocks,
          std::vector<Bounds> *oceans = nullptr, int depth = 0) {
    if (depth > 32)
        malformed();
    const uchar *origin = in.p;
    while (int f = in.field()) {
        switch (f) {
        case 1:
            b.left = relative(b.left, in.delta());
            break;
        case 2:
            b.right = relative(b.right, in.delta());
            break;
        case 3:
            b.top = relative(b.top, in.delta());
            break;
        case 4:
            b.bottom = relative(b.bottom, in.delta());
            break;
        case 5: {
            auto ptr = offset(origin, end, in.big());
            if (!b.valid())
                malformed();
            blocks.push_back({b, ptr, end, &table});
            break;
        }
        case 6:
            if (in.var() && oceans)
                oceans->push_back(b);
            break;
        case 7:
            tree(in.child(), b, end, table, blocks, oceans, depth + 1);
            break;
        default:
            in.skip();
        }
    }
}
Level level(Cursor in, const Rules &table) {
    Level result;
    while (int f = in.field()) {
        switch (f) {
        case 1:
            result.maxZoom = in.number();
            break;
        case 2:
            result.minZoom = in.number();
            break;
        case 3:
            result.box.left = in.number();
            break;
        case 4:
            result.box.right = in.number();
            break;
        case 5:
            result.box.top = in.number();
            break;
        case 6:
            result.box.bottom = in.number();
            break;
        case 7:
            tree(in.child(), result.box, in.end, table, result.blocks, &result.oceans);
            break;
        case 15:
            return result;
        default:
            in.skip();
        }
    }
    return result;
}
void index(Cursor in, Obf &file, Rules &table, bool routing) {
    int rule = 1;
    while (int f = in.field()) {
        if (f == (routing ? 1 : 2)) {
            auto name = in.text();
            if (name.startsWith("basemap"))
                file.basemap = true;
        } else if (f == (routing ? 2 : 4)) {
            readRule(in.child(), table, rule++);
        } else if (routing && f == 3) {
            tree(in.child(), {0, 0, 0, 0}, in.end, table, file.roads);
        } else if (!routing && f == 5) {
            file.levels.push_back(level(in.child(), table));
        } else if (routing && f == 5) {
            return;
        } else
            in.skip();
    }
}
void addresses(Cursor in, Obf &file) {
    while (int f = in.field()) {
        if (f != 6) {
            in.skip();
            continue;
        }
        Cursor cities = in.child();
        while (int s = cities.field()) {
            if (s == 7)
                break;
            if (s != 5) {
                cities.skip();
                continue;
            }
            const uchar *start = cities.p;
            Cursor city = cities.child();
            Place place{{}, file.region, {}, 9};
            while (int tag = city.field()) {
                switch (tag) {
                case 1:
                    place.rank = city.number();
                    break;
                case 2:
                    place.name = QString::fromUtf8(city.text());
                    break;
                case 5:
                    place.xy.x = city.number();
                    break;
                case 6:
                    place.xy.y = city.number();
                    break;
                case 10:
                    place.streets = offset(start, in.end, city.big());
                    break;
                default:
                    city.skip();
                }
            }
            if (!place.name.isEmpty() && place.xy.x && place.xy.y)
                file.places.push_back(std::move(place));
        }
    }
}
const Tag *rule(const Rules &table, int id) {
    if (size_t(id) >= table.size())
        malformed();
    return &table[id];
}
void appendTags(Cursor in, const Rules &table, Tags &tags) {
    while (in.more())
        tags.push_back(rule(table, in.number()));
}
std::vector<XY> points(Cursor in, Bounds origin, int step, Bounds *bbox = nullptr) {
    int x = origin.left & -step, y = origin.top & -step;
    std::vector<XY> result;
    result.reserve(std::min<quint64>(8192, in.remaining() / 3));
    while (in.more()) {
        x = relative(x, in.delta(), step);
        y = relative(y, in.delta(), step);
        result.push_back({x, y});
        if (bbox)
            bbox->include({x, y});
    }
    return result;
}
using Strings = std::vector<QString>;
Strings readStrings(Cursor in) {
    Strings values;
    while (int f = in.field()) {
        if (f == 1)
            values.push_back(QString::fromUtf8(in.text()));
        else
            in.skip();
    }
    return values;
}
void names(Cursor in, const Rules &table, const Strings &strings, QString &name, QString &ref,
           QString *ele = nullptr, QString *download = nullptr) {
    while (in.more()) {
        auto &key = rule(table, in.number())->key;
        size_t n = in.number();
        if (n >= strings.size())
            malformed();
        if (key == "name:fr" || (key == "name" && name.isEmpty()))
            name = strings[n];
        if (key == "ref")
            ref = strings[n];
        if (download && key == "download_name")
            *download = strings[n];
        if (ele && key == "ele")
            *ele = strings[n];
    }
}
using Restrictions = std::unordered_multimap<int, Restriction>;
quint64 idAt(const std::vector<quint64> &ids, int idx) {
    if (size_t(idx) >= ids.size())
        malformed();
    return ids[idx];
}
void restriction(Cursor in, const std::vector<quint64> &ids, Restrictions &result) {
    int from = 0, to = 0, via = -1, type = 0;
    while (int f = in.field()) {
        switch (f) {
        case 1:
            type = in.number();
            break;
        case 2:
            from = in.number();
            break;
        case 3:
            to = in.number();
            break;
        case 4:
            via = in.number();
            break;
        default:
            in.skip();
        }
    }
    result.emplace(from, Restriction{idAt(ids, to), via < 0 ? 0 : idAt(ids, via), type});
}

QString searchable(const QString &s) {
    static const QRegularExpression accent("[\\p{M}]");
    return s.normalized(QString::NormalizationForm_D)
        .toCaseFolded()
        .remove(accent)
        .replace('-', ' ')
        .replace(QChar(0x2019), '\'')
        .simplified();
}
} // namespace

Obf::Obf(const QString &path) : file(path) {
    QFileInfo info(path);
    fileName = info.fileName();
    directory = info.absolutePath();
    region = mapTitle(fileName);
    if (!file.open(QFile::ReadOnly))
        throw Error(file.errorString());
    size = file.size();
    if (size < 5)
        malformed();
    auto data = file.map(0, size);
    if (!data)
        throw Error("Lecture de la carte impossible.");
#ifdef Q_OS_LINUX
    // Le parcours des index saute les blocs de données. Éviter la lecture anticipée
    // de toutes les cartes départementales au premier démarrage.
    madvise(data, size, MADV_RANDOM);
#endif
    end = data + size;
    int version = 0, confirm = 0;
    Cursor in{data, end};
    while (int f = in.field()) {
        switch (f) {
        case 1:
            version = in.number();
            break;
        case 18:
            date = qint64(in.var());
            break;
        case 6:
        case 9:
            tables.push_back(std::make_unique<Rules>());
            index(in.child(), *this, *tables.back(), f == 9);
            break;
        case 7:
            addresses(in.child(), *this);
            break;
        case 8: {
            auto part = in.child();
            poi.emplace_back(part.p, part.end);
            break;
        }
        case 32:
            confirm = in.number();
            break;
        default:
            in.skip();
        }
    }
    if (version != 2 || confirm != version)
        throw Error("Version OBF incompatible ou fichier tronqué.");
    for (auto &block : roads) {
        coverage.include({block.box.left, block.box.top});
        coverage.include({block.box.right, block.box.bottom});
    }
    if (!coverage.valid() && !levels.empty())
        coverage = levels.front().box;
#ifdef Q_OS_LINUX
    // Les index sont copiés. Ne conserver en mémoire résidente que les pages
    // de géométrie effectivement consultées par la suite.
    madvise(data, size, MADV_DONTNEED);
#endif
}

namespace {
// L'index de noms associe les préfixes à des blocs géographiques. Filtrer
// ensuite sur le nom complet, sans charger tous les POI d'un département.
void prefixes(Cursor table, QString prefix, const QString &word, std::vector<quint64> &hits, int depth = 0) {
    if (depth > 32)
        malformed();
    QString key;
    bool match = false;
    while (int f = table.field()) {
        if (f == 3) {
            key = prefix + QString::fromUtf8(table.text());
            QString normalized = searchable(key);
            match = normalized.startsWith(word) || word.startsWith(normalized);
        } else if (f == 4) {
            quint64 pos = table.big();
            if (match)
                hits.push_back(pos);
        } else if (f == 5 && match) {
            prefixes(table.child(), key, word, hits, depth + 1);
        } else
            table.skip();
    }
}
void readPoiNames(Cursor in, const QString &word, QSet<quint64> &positions) {
    while (int f = in.field()) {
        if (f != 3) {
            in.skip();
            continue;
        }
        auto table = in.child();
        std::vector<quint64> entries;
        prefixes(table, {}, word, entries);
        for (auto off : entries) {
            auto entry = Cursor{offset(table.p, in.end, off), in.end}.bytes();
            while (int k = entry.field()) {
                if (k != 3) {
                    entry.skip();
                    continue;
                }
                auto atom = entry.bytes();
                while (int t = atom.field()) {
                    if (t == 14)
                        positions.insert(atom.big());
                    else
                        atom.skip();
                }
            }
        }
        break;
    }
}
void readTextKeys(Cursor list, std::vector<QByteArray> &keys) {
    while (int f = list.field()) {
        if (f != 4) {
            list.skip();
            continue;
        }
        Cursor sub = list.child();
        QByteArray key;
        while (int field = sub.field()) {
            if (field == 1)
                key = sub.text();
            else
                sub.skip();
        }
        keys.push_back(std::move(key));
    }
}
using Categories = std::vector<std::vector<QByteArray>>;
void readCategories(Cursor list, Categories &categories) {
    auto &sub = categories.emplace_back();
    while (int f = list.field()) {
        if (f == 3)
            sub.push_back(list.text());
        else
            list.skip();
    }
}
QString categoryLabel(const QByteArray &v) {
    static const QHash<QByteArray, QString> names{{"peak", "sommet"},
                                                  {"mountain_pass", "col"},
                                                  {"saddle", "col"},
                                                  {"water", "eau"},
                                                  {"lake", "lac"},
                                                  {"viewpoint", "belvédère"},
                                                  {"castle", "château"},
                                                  {"ruins", "ruines"},
                                                  {"alpine_hut", "refuge"},
                                                  {"shelter", "abri"},
                                                  {"bus_stop", "arrêt"},
                                                  {"station", "gare"},
                                                  {"parking", "parking"},
                                                  {"fuel", "station-service"},
                                                  {"restaurant", "restaurant"},
                                                  {"cafe", "café"},
                                                  {"camp_site", "camping"},
                                                  {"hotel", "hôtel"},
                                                  {"drinking_water", "eau potable"},
                                                  {"natural_water", "eau"},
                                                  {"tourism_information", "information"},
                                                  {"place_of_worship", "lieu de culte"}};
    return names.value(v);
}
void readPoiTile(Cursor tile, const Categories &categories, const std::vector<QByteArray> &keys,
                 const QString &query, const QString &region, const std::function<void(Place)> &sink) {
    int z = 0, x = 0, y = 0;
    while (int t = tile.field()) {
        if (t == 1)
            z = tile.number();
        else if (t == 2)
            x = tile.number();
        else if (t == 3)
            y = tile.number();
        else if (t == 5) {
            if (z > 24 || x >= (1 << z) || y >= (1 << z))
                malformed();
            auto point = tile.child();
            XY location{x << (31 - z), y << (31 - z)};
            QString name;
            int precision = 0, category = -1;
            std::vector<int> attributes;
            size_t index = 0;
            while (int f = point.field()) {
                if (f == 2)
                    location.x = relative(location.x, point.delta(), 128);
                else if (f == 3)
                    location.y = relative(location.y, point.delta(), 128);
                else if (f == 4 && category < 0)
                    category = point.number();
                else if (f == 6)
                    name = QString::fromUtf8(point.text());
                else if (f == 14) {
                    int id = point.number();
                    attributes.push_back((id >> 1) & (id & 1 ? 0x7fff : 31));
                } else if (f == 15 && index < attributes.size()) {
                    auto key = size_t(attributes[index++]);
                    if (key < keys.size() &&
                        (keys[key] == "name:fr" || (keys[key] == "name" && name.isEmpty())))
                        name = QString::fromUtf8(point.text());
                    else
                        point.skip();
                } else if (f == 16)
                    precision = point.number();
                else
                    point.skip();
            }
            if (name.isEmpty() || !searchable(name).contains(query))
                continue;
            location.x += ((precision & 2) >> 1) * 64 + ((precision & 8) >> 3) * 32;
            location.y += (precision & 1) * 64 + ((precision & 4) >> 2) * 32;
            QByteArray kind;
            size_t group = category & 127, sub = quint32(category) >> 7;
            if (group < categories.size() && sub < categories[group].size())
                kind = categories[group][sub];
            int rank =
                (kind == "peak" || kind == "saddle" || kind == "mountain_pass" || kind == "natural_water")
                    ? 3
                    : 7;
            QString description = categoryLabel(kind);
            sink({name, description.isEmpty() ? region : description + " · " + region, location, rank});
        } else
            tile.skip();
    }
}
} // namespace
void Obf::landmarks(const QString &query, const std::function<void(Place)> &sink) const {
    QString word;
    static const QRegularExpression separators("[^a-z0-9]+");
    for (auto &token : query.split(separators, Qt::SkipEmptyParts))
        if (token.size() > word.size())
            word = token;
    if (word.size() < 3)
        return;
    for (auto [base, limit] : poi) {
        Cursor in{base, limit};
        QSet<quint64> positions;
        std::vector<QByteArray> keys;
        Categories categories;
        while (int f = in.field()) {
            if (f == 3)
                readCategories(in.child(), categories);
            else if (f == 4)
                readPoiNames(in.child(), word, positions);
            else if (f == 5)
                readTextKeys(in.child(), keys);
            else if (f == 9)
                break;
            else
                in.skip();
        }
        for (auto off : positions) {
            Cursor raw{offset(base, limit, off), limit};
            auto tile = raw.take(raw.big());
            readPoiTile(tile, categories, keys, query, region, sink);
        }
    }
}

void Obf::streets(const Place &place, QString query, const std::function<void(Place)> &sink) const {
    static const QRegularExpression address(R"(^(\d+\w*)\s+(.+)$)");
    auto match = address.match(query);
    QString number = match.captured(1);
    if (!number.isEmpty())
        query = match.captured(2);
    if (!place.streets)
        return;
    Cursor in = Cursor{place.streets, end}.bytes();
    while (int f = in.field()) {
        if (f != 12) {
            in.skip();
            continue;
        }
        Cursor street = in.child(), full = street;
        Place s{{}, place.name, {place.xy.x & ~127, place.xy.y & ~127}, 0};
        while (int tag = street.field()) {
            if (tag == 1)
                s.name = QString::fromUtf8(street.text());
            else if (tag == 3)
                s.xy.x = relative(s.xy.x, street.delta(), 128);
            else if (tag == 4)
                s.xy.y = relative(s.xy.y, street.delta(), 128);
            else
                street.skip();
        }
        if (s.name.isEmpty() || !searchable(s.name).contains(query))
            continue;
        if (number.isEmpty()) {
            sink(s);
            continue;
        }
        while (int id = full.field()) {
            if (id != 12) {
                full.skip();
                continue;
            }
            Cursor house = full.child();
            XY location = s.xy;
            QString value;
            while (int tag = house.field()) {
                if (tag == 1)
                    value = QString::fromUtf8(house.text());
                else if (tag == 7)
                    location.x = relative(s.xy.x, house.delta(), 128);
                else if (tag == 8)
                    location.y = relative(s.xy.y, house.delta(), 128);
                else
                    house.skip();
            }
            if (value.compare(number, Qt::CaseInsensitive) == 0)
                sink({value + " " + s.name, s.region, location, 0});
        }
    }
}

void Obf::features(const Block &b, Bounds view, const FeatureSink &sink) {
    Cursor data = Cursor{b.data, b.end}.bytes();
    quint64 base = 0;
    Strings strings;
    // Les chaînes se trouvent après les objets. Un premier passage ne lit que les longueurs.
    for (Cursor in = data; int f = in.field();) {
        if (f == 10)
            base = in.var();
        else if (f == 15)
            strings = readStrings(in.child());
        else
            in.skip();
    }
    while (int f = data.field()) {
        if (f != 12) {
            data.skip();
            continue;
        }
        Cursor in = data.child();
        Feature item;
        Bounds box;
        while (int t = in.field()) {
            switch (t) {
            case 1:
            case 2:
                item.area = (t == 2);
                item.line = points(in.bytes(), b.box, 32, &box);
                if (!view.intersects(box))
                    in.p = in.end;
                break;
            case 4:
                item.holes.push_back(points(in.bytes(), b.box, 32));
                break;
            case 6:
            case 7:
                appendTags(in.bytes(), *b.rules, item.tags);
                break;
            case 10:
                names(in.bytes(), *b.rules, strings, item.name, item.ref, &item.elevation,
                      &item.downloadName);
                break;
            case 12:
                item.id = base + in.delta();
                break;
            default:
                in.skip();
            }
        }
        if (!item.line.empty() && box.intersects(view) && !item.tags.empty())
            sink(std::move(item));
    }
}

void Obf::ways(const Block &b, const std::function<void(Road &&)> &sink) {
    Cursor data = Cursor{b.data, b.end}.bytes();
    std::vector<quint64> ids;
    Restrictions restrictions;
    Strings strings;
    for (Cursor in = data; int f = in.field();) {
        if (f == 5) {
            quint64 id = 0;
            Cursor list = in.child();
            while (int field = list.field()) {
                if (field == 1) {
                    id += list.delta();
                    ids.push_back(id);
                } else
                    list.skip();
            }
        } else if (f == 7)
            restriction(in.child(), ids, restrictions);
        else if (f == 8)
            strings = readStrings(in.child());
        else
            in.skip();
    }
    while (int f = data.field()) {
        if (f != 6) {
            data.skip();
            continue;
        }
        Cursor in = data.child();
        Road road;
        int idx = 0;
        while (int t = in.field()) {
            switch (t) {
            case 1:
                road.line = points(in.bytes(), b.box, 16);
                break;
            case 4: {
                Cursor list = in.bytes();
                while (list.more()) {
                    int n = list.number();
                    PointTags node{n, {}};
                    appendTags(list.bytes(), *b.rules, node.tags);
                    road.nodes.push_back(std::move(node));
                }
                break;
            }
            case 7:
                appendTags(in.bytes(), *b.rules, road.tags);
                break;
            case 12:
                idx = in.number();
                break;
            case 14:
                names(in.bytes(), *b.rules, strings, road.name, road.ref);
                break;
            default:
                in.skip();
            }
        }
        if (road.line.size() < 2)
            continue;
        for (auto &pt : road.nodes)
            if (size_t(pt.index) >= road.line.size())
                malformed();
        road.id = idAt(ids, idx);
        auto [first, lastIt] = restrictions.equal_range(idx);
        for (; first != lastIt; ++first)
            road.restrictions.push_back(first->second);
        sink(std::move(road));
    }
}

QStringList Atlas::defaultFiles(const QString &directory) {
    QDir dir(directory.isEmpty() ? QDir::homePath() + "/.OffRoad/maps" : directory);
    QStringList paths;
    auto files = dir.entryList({"*.obf"}, QDir::Files, QDir::Name);
    for (auto &name : files) {
        if (name.startsWith("World_basemap_mini") &&
            (files.contains("World_basemap.obf") || files.contains("World_basemap_2.obf")))
            continue;
        if (name.endsWith("_2.obf") && files.contains(name.chopped(6) + ".obf"))
            continue;
        paths << dir.absoluteFilePath(name);
    }
    return paths;
}
Atlas::Atlas(const QStringList &paths) {
    for (const auto &path : paths) {
        try {
            files.push_back(std::make_shared<const Obf>(path));
        } catch (const Error &e) {
            warnings << QFileInfo(path).fileName() + " — " + QString::fromUtf8(e.what());
        }
    }
}
int Atlas::routable() const {
    return int(std::count_if(files.begin(), files.end(), [](auto &m) { return !m->roads.empty(); }));
}
std::vector<Place> Atlas::find(const QString &query, XY near, int limit) const {
    const QStringList words = searchable(query).split(',', Qt::SkipEmptyParts);
    if (words.isEmpty() || limit <= 0)
        return {};
    QString city = words.last().trimmed();
    QString street = words.size() > 1 ? words.first().trimmed() : QString();
    struct Match {
        const Obf *source;
        Place place;
        double score;
    };
    std::vector<Match> matches;
    QSet<QString> seen;
    auto add = [&](const Obf *file, const Place &p, const QString &name) {
        QString s = searchable(p.name);
        int pos = s.indexOf(name);
        if (pos < 0)
            return;
        QString key = s + ":" + QString::number(p.xy.x / 8192) + ":" + QString::number(p.xy.y / 8192);
        if (seen.contains(key))
            return;
        seen.insert(key);
        double value = (s == name ? 0 : pos == 0 ? 1 : 2) * 1e7 + p.rank * 100000. + distance(p.xy, near);
        matches.push_back({file, p, value});
    };
    auto sort = [&] {
        std::sort(matches.begin(), matches.end(), [](auto &a, auto &b) { return a.score < b.score; });
    };
    for (auto &m : files)
        for (auto &p : m->places) {
            if (p.rank == 5 && street.isEmpty())
                continue;
            add(m.get(), p, city);
        }
    if (street.isEmpty() && city.size() >= 3) {
        for (auto &m : files)
            m->landmarks(city, [&](Place p) { add(m.get(), p, city); });
    }
    sort();
    if (!street.isEmpty()) {
        std::vector<Match> towns;
        towns.swap(matches);
        seen.clear();
        for (size_t i = 0; i < std::min<size_t>(towns.size(), 6); ++i) {
            const auto &m = towns[i];
            m.source->streets(m.place, street, [&](Place p) { add(m.source, p, QString()); });
        }
        sort();
    }
    std::vector<Place> result;
    for (auto &m : matches) {
        if (std::any_of(result.begin(), result.end(), [&](const Place &p) {
                return p.name == m.place.name && distance(p.xy, m.place.xy) < 820;
            }))
            continue;
        result.push_back(m.place);
        if (!m.source->basemap && !m.source->levels.empty())
            result.back().sourceFile = m.source->fileName;
        if (int(result.size()) >= limit)
            break;
    }
    return result;
}
} // namespace offroad
