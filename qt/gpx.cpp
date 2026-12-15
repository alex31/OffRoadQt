// SPDX-License-Identifier: GPL-3.0-or-later
#include "gpxdom.h"
#include "track.h"
#include <QDateTime>
#include <QLocale>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace offroad {
namespace {
constexpr int maxSize = 32 * 1024 * 1024;
void coordinate(QXmlStreamWriter &x, Geo g, int digits) {
    x.writeAttribute("lat", QString::number(g.lat, 'f', digits));
    x.writeAttribute("lon", QString::number(g.lon, 'f', digits));
}
struct Dictionary {
    Rules types;
    QHash<QPair<QByteArray, QByteArray>, int> indices;
    QString encode(const Rules &tags) {
        QStringList ids;
        for (auto &tag : tags) {
            auto k = qMakePair(tag.key, tag.value);
            if (!indices.contains(k)) {
                indices.insert(k, int(types.size()));
                types.push_back(tag);
            }
            ids << QString::number(indices.value(k));
        }
        return ids.join(',');
    }
};
void segments(QXmlStreamWriter &x, const Track &t) {
    Dictionary table;
    // OsmAnd associe le nom d'une voie à la règle vide de même clé.
    for (auto &s : t.sections) {
        table.encode(s.tags);
        for (auto &types : s.points)
            table.encode(types);
    }
    table.encode({{"name", {}}, {"ref", {}}});
    x.writeStartElement("extensions");
    x.writeStartElement("osmand:route");
    for (const auto &s : t.sections) {
        if (s.from < 0 || s.to >= int(t.points.size()) || s.to <= s.from)
            throw Error("Indice GPX invalide.");
        x.writeEmptyElement("segment");
        x.writeAttribute("id", QString::number(s.id));
        x.writeAttribute("length", QString::number(s.to - s.from + 1));
        x.writeAttribute("startTrkptIdx", QString::number(s.from));
        x.writeAttribute("segmentTime", QString::number(s.seconds, 'f', 2));
        if (s.seconds > 0)
            x.writeAttribute(
                "speed",
                QString::number((t.points[s.to].metres - t.points[s.from].metres) / s.seconds, 'f', 2));
        if (!s.turn.isEmpty()) {
            x.writeAttribute("turnType", s.turn);
            if (s.turn == "C" && std::find(t.stops.begin(), t.stops.end(), s.from) != t.stops.end())
                x.writeAttribute("skipTurn", "true");
            if (s.angle)
                x.writeAttribute("turnAngle", QString::number(s.angle, 'f', 2));
        }
        x.writeAttribute("types", table.encode(s.tags));
        if (!s.points.isEmpty()) {
            QStringList points;
            for (int i = 0; i <= s.points.lastKey(); ++i)
                points << table.encode(s.points.value(i));
            x.writeAttribute("pointTypes", points.join(';'));
        }
        Rules names;
        if (!s.name.isEmpty())
            names.push_back({"name", s.name.toUtf8()});
        if (!s.ref.isEmpty())
            names.push_back({"ref", s.ref.toUtf8()});
        if (!names.empty())
            x.writeAttribute("names", table.encode(names));
    }
    x.writeEndElement();
    x.writeStartElement("osmand:types");
    for (auto &tag : table.types) {
        x.writeEmptyElement("type");
        x.writeAttribute("t", QString::fromUtf8(tag.key));
        x.writeAttribute("v", QString::fromUtf8(tag.value));
    }
    x.writeEndElement();
    x.writeEndElement();
}
struct Entry {
    Point point;
    QString name, turn, profile;
    int index = -1;
    bool via = false;
};
int checkedInt(QStringView value) {
    bool ok = false;
    int n = value.toInt(&ok);
    if (!ok || n < 0 || n > maxSize)
        throw Error("Indice de trace GPX incorrect.");
    return n;
}
Entry readPoint(QXmlStreamReader &x, TrackMark *mark = nullptr) {
    Entry entry;
    auto &g = entry.point.geo;
    bool lat = false, lon = false;
    g.lat = x.attributes().value("lat").toDouble(&lat);
    g.lon = x.attributes().value("lon").toDouble(&lon);
    if (!lat || !lon || !g.valid())
        throw Error("Coordonnées GPX invalides.");
    auto reading = [&] {
        bool ok;
        auto value = x.readElementText().toDouble(&ok);
        return ok && std::isfinite(value) && value >= 0 ? value : missing;
    };
    while (x.readNextStartElement()) {
        if (mark && x.name() == u"name")
            mark->name = x.readElementText();
        else if (mark && x.name() == u"desc")
            mark->description = x.readElementText();
        else if (mark && x.name() == u"cmt")
            mark->comment = x.readElementText();
        else if (mark && x.name() == u"type")
            mark->category = x.readElementText();
        else if (mark && x.name() == u"time")
            mark->time = x.readElementText();
        else if (x.name() == u"time") {
            auto time = QDateTime::fromString(x.readElementText(), Qt::ISODateWithMs);
            if (time.isValid())
                entry.point.timeMs = time.toMSecsSinceEpoch();
        } else if (x.name() == u"speed")
            entry.point.speed = reading();
        else if (x.name() == u"hdop")
            entry.point.hdop = reading();
        else if (x.name() == u"ele") {
            bool ok;
            double v = x.readElementText().toDouble(&ok);
            if (ok && v > -12000 && v < 10000)
                entry.point.height = v;
        } else if (x.name() == u"name" || x.name() == u"desc") {
            auto value = x.readElementText().simplified();
            if (!value.isEmpty() && !entry.name.contains(value))
                entry.name += (entry.name.isEmpty() ? "" : " · ") + value;
        } else if (x.name() == u"extensions") {
            while (x.readNextStartElement()) {
                if (mark && x.name() == u"color")
                    mark->color = x.readElementText();
                else if (mark && x.name() == u"icon")
                    mark->icon = x.readElementText();
                else if (mark && x.name() == u"address")
                    mark->address = x.readElementText();
                else if (mark && x.name() == u"background")
                    mark->shape = x.readElementText();
                else if (mark && x.name() == u"hidden")
                    mark->hidden = x.readElementText() == "true";
                else if (mark)
                    x.skipCurrentElement();
                else if (x.name() == u"speed")
                    entry.point.speed = reading();
                else if (x.name() == u"passage" && x.namespaceUri() == u"urn:offroad:qt:1") {
                    const auto value = x.readElementText();
                    entry.point.passage = value == "fixed" ? 1 : value == "free" ? -1 : 0;
                } else if (x.name() == u"routeJoin" && x.namespaceUri() == u"urn:offroad:qt:1")
                    entry.point.routeJoin = x.readElementText() == "true";
                else if (x.name() == u"rgeAlti" && x.namespaceUri() == u"urn:offroad:qt:1") {
                    int step = x.readElementText().toInt();
                    if (step == 1 || step == 5)
                        entry.point.terrainStep = quint8(step);
                } else if (x.name() == u"profile")
                    entry.profile = x.readElementText();
                else if (x.name() == u"turn")
                    entry.turn = x.readElementText();
                else if (x.name() == u"trkpt_idx" || x.name() == u"offset") {
                    entry.via = x.name() == u"trkpt_idx";
                    entry.index = checkedInt(x.readElementText());
                } else
                    x.skipCurrentElement();
            }
        } else
            x.skipCurrentElement();
    }
    return entry;
}
struct Record {
    Segment section;
    int index = -1, length = 0;
    QString types, names, points;
};
struct Part {
    std::vector<Entry> points;
    std::vector<Record> records;
    Rules dictionary;
};
void extensions(QXmlStreamReader &x, Part &part) {
    while (x.readNextStartElement()) {
        if (x.name() == u"route") {
            while (x.readNextStartElement()) {
                if (x.name() == u"segment") {
                    auto a = x.attributes();
                    Record rec;
                    if (a.hasAttribute("startTrkptIdx"))
                        rec.index = checkedInt(a.value("startTrkptIdx"));
                    auto count = a.value("length");
                    rec.length = checkedInt(count.startsWith('-') ? count.mid(1) : count);
                    rec.types = a.value("types").toString();
                    rec.names = a.value("names").toString();
                    rec.points = a.value("pointTypes").toString();
                    rec.section.turn = a.value("turnType").toString();
                    auto profile = a.value(u"urn:offroad:qt:1", u"profile").toString();
                    if (modes.contains(profile))
                        rec.section.mode = profile;
                    rec.section.straight = profile == "default";
                    rec.section.angle = a.value("turnAngle").toDouble();
                    rec.section.seconds = a.value("segmentTime").toDouble();
                    if (!(rec.section.seconds >= 0 && rec.section.seconds < 1e8))
                        rec.section.seconds = 0;
                    rec.section.id = a.value("id").toULongLong();
                    part.records.push_back(std::move(rec));
                }
                x.skipCurrentElement();
            }
        } else if (x.name() == u"types") {
            while (x.readNextStartElement()) {
                if (x.name() == u"type")
                    part.dictionary.push_back(
                        {x.attributes().value("t").toUtf8(), x.attributes().value("v").toUtf8()});
                x.skipCurrentElement();
            }
        } else
            x.skipCurrentElement();
    }
}
Rules decode(const QString &ids, const Rules &dict) {
    Rules result;
    for (auto &s : ids.split(',', Qt::SkipEmptyParts)) {
        int n = checkedInt(s);
        if (n >= int(dict.size()))
            throw Error("Balise OsmAnd inconnue dans le GPX.");
        result.push_back(dict[n]);
    }
    return result;
}
void appendPart(Track &t, Part &part, const Part *route) {
    if (part.points.empty())
        return;
    int start = int(t.points.size());
    for (auto &entry : part.points) {
        int i = int(t.points.size());
        if (!entry.name.isEmpty())
            t.annotations[i] = entry.name;
        entry.point.newPart = i == start && start > 0;
        t.points.push_back(entry.point);
        if (t.airLine && i > 0 && i < int(start + part.points.size() - 1))
            t.stops.push_back(i);
    }
    QMap<int, QString> legProfiles;
    if (route)
        for (auto &e : route->points) {
            if (t.mode.isEmpty() && modes.contains(e.profile))
                t.mode = e.profile;
            if (e.index < 0)
                continue;
            if (size_t(e.index) >= part.points.size())
                throw Error("Étape en dehors de la trace.");
            int i = start + e.index;
            if (e.via && (modes.contains(e.profile) || e.profile == "default"))
                legProfiles.insert(i, e.profile);
            if (e.via && i > 0 && size_t(i) + 1 < t.points.size())
                t.stops.push_back(i);
            if (!e.name.isEmpty())
                t.annotations[i] = e.name;
            if (!e.turn.isEmpty())
                t.importedTurns[i] = e.turn;
        }
    int next = start;
    for (auto &r : part.records) {
        Segment &s = r.section;
        s.from = r.index == -1 ? next : start + r.index;
        s.to = s.from + r.length - 1;
        if (s.mode.isEmpty() && !s.straight) {
            auto where = legProfiles.upperBound(s.from);
            if (where != legProfiles.begin()) {
                --where;
                if (where.value() == "default")
                    s.straight = true;
                else
                    s.mode = where.value() == mobileProfile(t.mode) ? t.mode : where.value();
            }
        }
        if (r.length < 2 || s.to >= int(t.points.size()))
            throw Error("Un segment OsmAnd dépasse la trace GPX.");
        next = s.to;
        if (std::find(t.stops.begin(), t.stops.end(), s.to + 1) != t.stops.end())
            ++next;
        s.tags = decode(r.types, part.dictionary);
        for (auto &tag : decode(r.names, part.dictionary)) {
            if (tag.key == "ref")
                s.ref = QString::fromUtf8(tag.value);
            if (tag.key == "name:fr" || (tag.key == "name" && s.name.isEmpty()))
                s.name = QString::fromUtf8(tag.value);
        }
        if (!r.points.isEmpty()) {
            auto sets = r.points.split(';');
            for (int i = 0; i < std::min<int>(sets.size(), r.length); ++i)
                if (!sets[i].isEmpty())
                    s.points[i] = decode(sets[i], part.dictionary);
        }
        t.sections.push_back(std::move(s));
    }
}
} // namespace
bool isGpxFile(const QString &path) {
    // Une extension gpw n'est admise que si le lecteur reconnaît ensuite du XML GPX.
    return path.endsWith(".gpx", Qt::CaseInsensitive) || path.endsWith(".gpw", Qt::CaseInsensitive);
}
QByteArray gpx(const Track &t, GpxPrecision precision) {
    if (!t.original.isEmpty())
        return t.original;
    if (t.empty())
        throw Error("Aucun trajet à exporter.");
    // Une conversion de travail d'un calcul natif doit rétablir les coordonnées
    // et altitudes à l'identique. L'export habituel reste à sept décimales.
    int digits = precision == GpxPrecision::Editing ? int(QLocale::FloatingPointShortest) : 7;
    int elevationDigits = precision == GpxPrecision::Editing ? int(QLocale::FloatingPointShortest) : 1;
    QByteArray data;
    QXmlStreamWriter x(&data);
    x.setAutoFormatting(true);
    x.setAutoFormattingIndent(2);
    x.writeStartDocument();
    x.writeStartElement("gpx");
    x.writeDefaultNamespace("http://www.topografix.com/GPX/1/1");
    x.writeNamespace("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx", "osmand");
    bool local = std::any_of(t.points.begin(), t.points.end(),
                             [](auto &p) { return p.terrainStep || p.passage || p.routeJoin; });
    if (local)
        x.writeNamespace("urn:offroad:qt:1", "offroad");
    x.writeAttribute("version", "1.1");
    x.writeAttribute("creator", "OsmAndRouterV2");
    x.writeStartElement("metadata");
    x.writeTextElement("name", t.name);
    if (!t.description.isEmpty())
        x.writeTextElement("desc", t.description);
    x.writeStartElement("copyright");
    x.writeAttribute("author", "OpenStreetMap contributors");
    x.writeTextElement("license", "https://www.openstreetmap.org/copyright");
    x.writeEndElement();
    if (const auto key = offroadKeyword(t.mode); !key.isEmpty())
        x.writeTextElement("keywords", key);
    if (!t.activity.isEmpty()) {
        x.writeStartElement("extensions");
        x.writeTextElement("osmand:activity", t.activity);
        x.writeEndElement();
    }
    x.writeEndElement();
    x.writeStartElement("rte");
    for (int i : t.stops) {
        x.writeStartElement("rtept");
        coordinate(x, t.points.at(i).geo, digits);
        if (t.annotations.contains(i))
            x.writeTextElement("name", t.annotations.value(i));
        x.writeStartElement("extensions");
        x.writeTextElement("osmand:profile", mobileProfile(t.mode));
        x.writeTextElement("osmand:trkpt_idx", QString::number(i));
        x.writeEndElement();
        x.writeEndElement();
    }
    x.writeEndElement();
    x.writeStartElement("trk");
    x.writeTextElement("name", t.name);
    x.writeStartElement("trkseg");
    for (const auto &p : t.points) {
        x.writeStartElement("trkpt");
        coordinate(x, p.geo, digits);
        if (std::isfinite(p.height))
            x.writeTextElement("ele", QString::number(p.height, 'f', elevationDigits));
        int index = int(&p - t.points.data());
        if (t.annotations.contains(index))
            x.writeTextElement("name", t.annotations.value(index));
        if (p.terrainStep || p.passage || p.routeJoin) {
            x.writeStartElement("extensions");
            if (p.terrainStep)
                x.writeTextElement("offroad:rgeAlti", QString::number(p.terrainStep));
            if (p.passage)
                x.writeTextElement("offroad:passage", p.passage > 0 ? "fixed" : "free");
            if (p.routeJoin)
                x.writeTextElement("offroad:routeJoin", "true");
            x.writeEndElement();
        }
        x.writeEndElement();
    }
    segments(x, t);
    x.writeEndElement();
    x.writeEndElement();
    x.writeEndElement();
    x.writeEndDocument();
    if (x.hasError() || data.size() > maxSize)
        throw Error("Export impossible ou GPX de plus de 32 Mio.");
    return data;
}

Track importGpx(const QByteArray &data) {
    if (data.size() > maxSize)
        throw Error("Ce fichier GPX dépasse 32 Mio.");
    Track t;
    t.original = data;
    QXmlStreamReader x(data);
    if (data.contains("<gpxx:") && !data.contains("xmlns:gpxx"))
        x.addExtraNamespaceDeclaration({"gpxx", gpxdom::garminNs});
    while (!x.atEnd() && !x.isStartElement()) {
        if (x.readNext() == QXmlStreamReader::DTD)
            throw Error("Les déclarations DTD sont refusées.");
    }
    if (x.name() != u"gpx")
        throw Error("Le document doit être un fichier GPX.");
    std::vector<Part> parts, routes;
    while (x.readNextStartElement()) {
        if (x.name() == u"metadata") {
            while (x.readNextStartElement()) {
                if (x.name() == u"name")
                    t.name = x.readElementText().simplified();
                else if (x.name() == u"desc")
                    t.description = x.readElementText();
                else if (x.name() == u"extensions") {
                    while (x.readNextStartElement()) {
                        if (x.name() == u"activity")
                            t.activity = x.readElementText();
                        else
                            x.skipCurrentElement();
                    }
                } else if (x.name() == u"keywords") {
                    auto key = x.readElementText();
                    if (auto mode = profileForKeyword(key); !mode.isEmpty())
                        t.mode = mode;
                } else
                    x.skipCurrentElement();
            }
        } else if (x.name() == u"wpt") {
            auto &mark = t.marks.emplace_back();
            mark.point = readPoint(x, &mark).point.geo;
        } else if (x.name() == u"rte") {
            Part &r = routes.emplace_back();
            while (x.readNextStartElement()) {
                if (x.name() == u"rtept")
                    r.points.push_back(readPoint(x));
                else if (x.name() == u"name" && t.name.isEmpty())
                    t.name = x.readElementText().simplified();
                else
                    x.skipCurrentElement();
            }
        } else if (x.name() == u"trk") {
            while (x.readNextStartElement()) {
                if (x.name() == u"name") {
                    auto name = x.readElementText().simplified();
                    if (t.name.isEmpty() || parts.empty())
                        t.name = name;
                } else if (x.name() == u"desc" && t.description.isEmpty())
                    t.description = x.readElementText();
                else if (x.name() == u"trkseg") {
                    Part &part = parts.emplace_back();
                    while (x.readNextStartElement()) {
                        if (x.name() == u"trkpt")
                            part.points.push_back(readPoint(x));
                        else if (x.name() == u"extensions")
                            extensions(x, part);
                        else
                            x.skipCurrentElement();
                    }
                } else
                    x.skipCurrentElement();
            }
        } else
            x.skipCurrentElement();
    }
    while (!x.atEnd())
        x.readNext();
    if (x.hasError())
        throw Error("GPX illisible · " + x.errorString());
    t.airLine = parts.empty();
    if (t.airLine)
        parts.swap(routes);
    t.stops.push_back(0);
    for (size_t i = 0; i < parts.size(); ++i)
        appendPart(t, parts[i], i < routes.size() ? &routes[i] : nullptr);
    if (t.points.size() > 1)
        t.stops.push_back(int(t.points.size()) - 1);
    if (t.name.isEmpty())
        t.name = "Trace GPX";
    if (t.mode.isEmpty()) {
        for (auto &s : t.sections)
            if (!s.mode.isEmpty()) {
                t.mode = s.mode;
                break;
            }
    }
    t.summarize(false);
    return t;
}
} // namespace offroad
