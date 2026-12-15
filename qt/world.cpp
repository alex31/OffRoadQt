// SPDX-License-Identifier: GPL-3.0-or-later
#include "world.h"
#include "regions.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <zlib.h>

namespace offroad {
QUrl photonQuery(const QUrl &server, const QString &query) {
    auto url = server;
    QUrlQuery q;
    q.addQueryItem("q", QString::fromLatin1(QUrl::toPercentEncoding(query.simplified())));
    q.addQueryItem("lang", "fr");
    q.addQueryItem("limit", "8");
    url.setQuery(q);
    return url;
}

std::vector<SearchPlace> photonPlaces(const QByteArray &response) {
    auto doc = QJsonDocument::fromJson(response);
    auto items = doc.object().value("features");
    if (!items.isArray())
        throw Error("Réponse du moteur de recherche OSM illisible.");
    std::vector<SearchPlace> places;
    for (auto raw : items.toArray()) {
        auto feature = raw.toObject();
        auto geo = feature["geometry"].toObject();
        auto coords = geo["coordinates"].toArray();
        if (geo["type"].toString() != "Point" || coords.size() < 2 || !coords[0].isDouble() ||
            !coords[1].isDouble())
            continue;
        Geo point{coords[1].toDouble(), coords[0].toDouble()};
        if (!point.valid())
            continue;
        auto props = feature["properties"].toObject();
        auto value = [&](const char *key) {
            return props.value(QLatin1String(key)).toString().simplified().left(160);
        };
        auto name = value("name");
        auto street = value("street");
        auto number = value("housenumber");
        if (!number.isEmpty() && !street.isEmpty())
            street = number + " " + street;
        if (name.isEmpty() || name == value("street"))
            name = street;
        if (name.isEmpty())
            name = value("city");
        if (name.isEmpty())
            continue;
        QStringList info;
        auto append = [&](QString text) {
            if (!text.isEmpty() && text.compare(name, Qt::CaseInsensitive) != 0 &&
                !info.contains(text, Qt::CaseInsensitive))
                info << text;
        };
        const auto type = value("type");
        if (type == "country")
            append("Pays");
        if (type == "city")
            append("Ville");
        append(street);
        append(value("city"));
        append(value("state"));
        append(value("country"));
        if (std::any_of(places.begin(), places.end(), [&](const SearchPlace &other) {
                return other.name.compare(name, Qt::CaseInsensitive) == 0 &&
                       distance(other.point, point) < 200.;
            }))
            continue;
        int zoom = type == "house" || type == "street" || type == "locality" ? 16
                   : type == "city"                                          ? 13
                   : type == "country" || type == "state"                    ? 11
                                                                             : 14;
        auto extent = props.value("extent").toArray();
        if (extent.size() == 4 && (type == "country" || type == "state" || type == "city")) {
            auto span = std::max(std::abs(extent[0].toDouble() - extent[2].toDouble()),
                                 std::abs(extent[1].toDouble() - extent[3].toDouble()));
            if (span < .09)
                zoom = 14;
            else if (span < .24)
                zoom = 13;
        }
        places.push_back({name, info.join(" · "), point, zoom, value("countrycode").toUpper(), true});
        if (places.size() >= 8)
            break;
    }
    return places;
}

bool regionalMapName(const QString &name) {
    // Composant de nom unique. Ne jamais interpréter un chemin provenant
    // du catalogue ou d'une archive importée.
    static const QRegularExpression allowed(
        R"(\A(?:Antarctica|[A-Z][a-z0-9_-]{0,88}_(?:europe|africa|asia|australia-oceania|northamerica|centralamerica|southamerica))\z)");
    return allowed.match(name).hasMatch();
}

namespace {
QByteArray uncompressed(const QByteArray &data) {
    constexpr int limit = 16 * 1024 * 1024;
    if (data.size() > limit)
        throw Error("Catalogue OsmAnd trop volumineux.");
    if (!data.startsWith("\x1f\x8b"))
        return data;
    z_stream stream{};
    if (inflateInit2(&stream, MAX_WBITS + 16) != Z_OK)
        throw Error("Décompression du catalogue impossible.");
    struct Guard {
        z_stream *s;
        ~Guard() { inflateEnd(s); }
    } guard{&stream};
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    stream.avail_in = uInt(data.size());
    QByteArray result(limit, Qt::Uninitialized);
    stream.next_out = reinterpret_cast<Bytef *>(result.data());
    stream.avail_out = limit;
    if (inflate(&stream, Z_FINISH) != Z_STREAM_END || stream.avail_in)
        throw Error("Catalogue OsmAnd incomplet.");
    result.resize(stream.total_out);
    return result;
}
QHash<QString, MapRegion> standardMaps(const QByteArray &raw) {
    QXmlStreamReader xml(uncompressed(raw));
    QHash<QString, MapRegion> result;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isDTD())
            throw Error("Déclaration XML inattendue dans le catalogue.");
        if (!xml.isStartElement() || xml.name() != u"region")
            continue;
        auto a = xml.attributes();
        auto file = a.value("name").toString();
        if (a.value("type") != u"map" || !file.endsWith("_2.obf.zip"))
            continue;
        auto key = file.chopped(10);
        if (!regionalMapName(key))
            continue;
        auto packed = a.value("containerSize").toLongLong(), unpacked = a.value("contentSize").toLongLong();
        if (packed > 0 && unpacked > 0)
            result.insert(key.toLower(), {key, mapTitle(key), packed, unpacked});
    }
    if (xml.hasError() || result.isEmpty())
        throw Error("Catalogue des cartes OsmAnd non reconnu.");
    return result;
}
} // namespace

RegionIndex RegionIndex::read(const QString &borders, const QByteArray &indexes, const Stop &stop) {
    const auto files = standardMaps(indexes);
    RegionIndex result;
    Obf source(borders);
    QHash<QString, size_t> byName;
    for (const auto &level : source.levels) {
        for (auto &block : level.blocks) {
            if (stop && stop())
                throw Error("Recherche de la région annulée.");
            Obf::features(block, level.box, [&](Feature &&f) {
                auto id = f.downloadName.toLower();
                auto file = files.constFind(id);
                if (file == files.cend() || f.line.size() < 3)
                    return;
                // Une île ou une enclave a une entrée de frontière distincte.
                // Les régions récapitulatives ne sont pas des cartes standard.
                bool primary = f.tags.has("region_map", "yes");
                if (!primary && !f.tags.has("osmand_region", "boundary"))
                    return;
                if (!byName.contains(id)) {
                    byName.insert(id, result.entries.size());
                    result.entries.push_back({file.value(), {}, 0.});
                }
                auto &e = result.entries[byName.value(id)];
                if (primary && !f.name.isEmpty())
                    e.region.label = f.name;
                auto add = [&](const std::vector<XY> &points) {
                    if (points.size() < 3)
                        return;
                    QPolygonF ring;
                    ring.reserve(points.size());
                    for (auto p : points)
                        ring.append(p.point());
                    auto box = ring.boundingRect();
                    e.area += box.width() * box.height();
                    e.polygons.push_back({box, std::move(ring)});
                };
                add(f.line);
                for (auto &hole : f.holes)
                    add(hole);
            });
        }
    }
    if (result.entries.empty())
        throw Error("Aucune région cartographique reconnue.");
    std::sort(result.entries.begin(), result.entries.end(), [](auto &a, auto &b) {
        return a.area == b.area ? a.region.name < b.region.name : a.area < b.area;
    });
    return result;
}

std::vector<MapRegion> RegionIndex::at(Geo point) const {
    const auto p = project(point).point();
    std::vector<MapRegion> matches;
    for (auto &e : entries) {
        bool inside = false;
        for (auto &poly : e.polygons)
            if (poly.box.contains(p) && poly.ring.containsPoint(p, Qt::OddEvenFill))
                inside = !inside;
        if (inside)
            matches.push_back(e.region);
    }
    return matches;
}

bool installedRegion(const Atlas &atlas, const QString &name) {
    return std::any_of(atlas.files.begin(), atlas.files.end(), [&](auto &f) {
        return !f->basemap && !f->levels.empty() &&
               baseName(f->fileName).compare(name, Qt::CaseInsensitive) == 0;
    });
}

QString coveringMap(const Atlas &atlas, Geo point) {
    const auto xy = project(point);
    for (auto &f : atlas.files) {
        if (f->basemap || f->levels.empty())
            continue;
        // Les boîtes des blocs OBF débordent parfois très loin du
        // département. Vérifier la présence d'une voie au lieu choisi.
        const auto box = Bounds::around(xy, 200.);
        if (!f->coverage.intersects(box))
            continue;
        for (auto &block : f->roads) {
            if (!block.box.intersects(box))
                continue;
            bool found = false;
            Obf::ways(block, [&](Road &&road) {
                if (found)
                    return;
                for (size_t i = 1; i < road.line.size(); ++i) {
                    auto a = road.line[i - 1], b = road.line[i];
                    if (distance(xy, interpolate(a, b, fraction(xy, a, b))) <= 200.) {
                        found = true;
                        break;
                    }
                }
            });
            if (found)
                return baseName(f->fileName);
        }
    }
    return {};
}

bool ignArea(const QString &country, const QString &region) {
    if (!country.isEmpty()) {
        static const QSet<QString> areas{"FR", "GP", "MQ", "GF", "RE", "MF", "BL"};
        return areas.contains(country.toUpper());
    }
    return region.startsWith("France_") || region.startsWith("Guadeloupe_") ||
           region.startsWith("Martinique_") || region.startsWith("Reunion_") ||
           region.startsWith("French-guiana_");
}
} // namespace offroad
