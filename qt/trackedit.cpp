// SPDX-License-Identifier: GPL-3.0-or-later
#include "trackedit.h"
#include "gpxdom.h"
#include <QDateTime>
#include <QSet>
#include <numeric>

namespace offroad {
std::vector<TracePart> traceParts(const Track &track) {
    std::vector<TracePart> parts;
    for (int i = 0; i < int(track.points.size()); ++i) {
        if (!i || track.points[i].newPart)
            parts.push_back({i, i});
        else
            parts.back().last = i;
    }
    return parts;
}
TracePart partAt(const Track &track, int index) {
    if (index < 0 || index >= int(track.points.size()))
        throw Error("Sélectionnez un point de la trace.");
    TracePart part{index, index};
    while (part.first && !track.points[part.first].newPart)
        --part.first;
    while (part.last + 1 < int(track.points.size()) && !track.points[part.last + 1].newPart)
        ++part.last;
    return part;
}
std::vector<TraceSection> traceSections(const Track &track) {
    std::vector<TraceSection> out;
    size_t s = 0;
    int part = -1;
    for (auto bounds : traceParts(track)) {
        ++part;
        if (bounds.count() == 1)
            out.push_back({bounds.first, bounds.last, part, {}});
        for (int i = bounds.first; i < bounds.last; ++i) {
            while (s < track.sections.size() && track.sections[s].to <= i)
                ++s;
            QString mode;
            if (s < track.sections.size() && track.sections[s].from <= i) {
                const auto &edge = track.sections[s];
                if (!edge.straight && !view(edge.tags).has("highway", "unmatched"))
                    mode = edge.mode.isEmpty() ? track.mode : edge.mode;
            } else if (!out.empty() && out.back().part == part &&
                       track.points[i].geo == track.points[i + 1].geo) {
                // Deux exemplaires d'un point d'étape ne créent pas un
                // intervalle hors réseau entre deux modes de déplacement.
                continue;
            }
            if (out.empty() || out.back().mode != mode || out.back().part != part)
                out.push_back({i, i + 1, part, mode});
            else
                out.back().last = i + 1;
        }
    }
    return out;
}
std::vector<int> routePassages(const Track &t) {
    std::vector<int> result;
    size_t pos = 0;
    for (int i = 1; i + 1 < int(t.points.size()); ++i) {
        while (pos < t.stops.size() && t.stops[pos] < i)
            ++pos;
        const auto &p = t.points[i];
        if (p.newPart || t.points[i + 1].newPart || p.passage < 0)
            continue;
        if (p.passage > 0 || (pos < t.stops.size() && t.stops[pos] == i)) {
            if (!result.empty() && result.back() == i - 1 && p.geo == t.points[i - 1].geo)
                result.back() = i;
            else
                result.push_back(i);
        }
    }
    return result;
}

TracePart passageBounds(const Track &track, int passage, std::optional<TracePart> bounds) {
    auto part = partAt(track, passage);
    auto fixed = routePassages(track);
    if (!std::binary_search(fixed.begin(), fixed.end(), passage))
        throw Error("Sélectionnez un passage intérieur au tronçon.");
    if (bounds) {
        if (bounds->first < part.first || bounds->last > part.last || passage <= bounds->first ||
            passage >= bounds->last)
            throw Error("Ce passage doit être entre A et B. Déplacez une borne ou appuyez sur Échap.");
        part = *bounds;
    } else {
        // Une traction libre mémorise ses deux raccords. Ils restent
        // indépendants du zoom, même dans un GPX sans route indexée.
        for (int i = passage - 1; i > part.first; --i)
            if (track.points[i].routeJoin) {
                part.first = i;
                break;
            }
        for (int i = passage + 1; i < part.last; ++i)
            if (track.points[i].routeJoin) {
                part.last = i;
                break;
            }
    }
    for (int i : fixed) {
        if (i < passage)
            part.first = std::max(i, part.first);
        if (i > passage) {
            part.last = std::min(i, part.last);
            break;
        }
    }
    return part;
}

std::vector<int> traceControls(const Track &t) {
    auto ids = routePassages(t);
    for (auto part : traceParts(t)) {
        ids.push_back(part.first);
        ids.push_back(part.last);
    }
    for (const auto &section : traceSections(t)) {
        ids.push_back(section.first);
        ids.push_back(section.last);
    }
    for (int id : t.annotations.keys())
        ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    std::vector<int> controls;
    for (int id : ids) {
        if (!controls.empty() && id == controls.back() + 1 && !t.points[id].newPart &&
            t.points[id].geo == t.points[controls.back()].geo)
            controls.back() = id;
        else
            controls.push_back(id);
    }
    return controls;
}

std::vector<int> visitOrder(const Track &track, std::vector<int> ids, const Stop &cancel) {
    // Garder les extrémités, comparer l'ordre initial et celui proposé par
    // le plus proche voisin, puis raccourcir les détours par échanges 2-opt.
    auto cost = [&](int a, int b) { return distance(track.points.at(a).geo, track.points.at(b).geo); };
    auto total = [&](auto &path) {
        double d = 0;
        for (size_t i = 1; i < path.size(); ++i)
            d += cost(path[i - 1], path[i]);
        return d;
    };
    if (ids.size() < 4)
        return ids;
    auto candidates = ids;
    for (size_t i = 1; i + 2 < ids.size(); ++i) {
        if (cancel && cancel())
            throw Error("Tri annulé.");
        size_t closest = i;
        double best = cost(candidates[i - 1], candidates[i]);
        for (size_t j = i + 1; j < std::min(i + 512, ids.size() - 1); ++j) {
            double d = cost(candidates[i - 1], candidates[j]);
            if (d < best) {
                best = d;
                closest = j;
            }
        }
        std::swap(candidates[closest], candidates[i]);
    }
    if (total(candidates) < total(ids))
        ids = std::move(candidates);
    for (int pass = 0; pass < 8; ++pass) {
        bool improved = false;
        for (size_t i = 1; i + 2 < ids.size(); ++i) {
            if (cancel && cancel())
                throw Error("Tri annulé.");
            for (size_t j = i + 1; j < std::min(i + 96, ids.size() - 1); ++j) {
                if (cost(ids[i - 1], ids[j]) + cost(ids[i], ids[j + 1]) + .01 <
                    cost(ids[i - 1], ids[i]) + cost(ids[j], ids[j + 1])) {
                    std::reverse(ids.begin() + i, ids.begin() + j + 1);
                    improved = true;
                }
            }
        }
        if (!improved)
            break;
    }
    return ids;
}

namespace {
using namespace gpxdom;
void check(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Édition annulée.");
}
QDomElement put(QDomElement parent, const QString &name, const QString &prefix, QStringList before = {}) {
    auto element = parent.ownerDocument().createElement(prefix + name);
    for (auto at = parent.firstChildElement(); !at.isNull(); at = at.nextSiblingElement())
        if (before.contains(at.tagName().section(':', -1))) {
            parent.insertBefore(element, at);
            return element;
        }
    parent.appendChild(element);
    return element;
}
void field(QDomElement parent, const QString &name, const QString &value, const QString &prefix,
           QStringList before = {}) {
    auto el = child(parent, name);
    if (value.isEmpty()) {
        if (!el.isNull())
            parent.removeChild(el);
        return;
    }
    if (el.isNull())
        el = put(parent, name, prefix, before);
    setContent(el, value);
}
void setPosition(QDomElement pt, Geo geo) {
    require(geo.valid(), "Coordonnées invalides.");
    pt.setAttribute("lat", QString::number(geo.lat, 'f', 7));
    pt.setAttribute("lon", QString::number(geo.lon, 'f', 7));
}
// Une extension peut utiliser un préfixe déclaré sur le trk, voire sur
// l'ancien trkseg. Lors d'une jonction, ce parent peut ne plus exister.
QDomElement transplant(const QDomElement &source, const QDomElement &root) {
    auto copy = source.cloneNode(true).toElement();
    QSet<QString> seen;
    for (auto parent = source.parentNode().toElement(); !parent.isNull();
         parent = parent.parentNode().toElement()) {
        auto attrs = parent.attributes();
        for (int i = 0; i < attrs.size(); ++i) {
            auto a = attrs.item(i).toAttr();
            if (!a.name().startsWith("xmlns:") || seen.contains(a.name()))
                continue;
            seen.insert(a.name());
            if (!copy.hasAttribute(a.name()) && root.attribute(a.name()) != a.value())
                copy.setAttribute(a.name(), a.value());
        }
    }
    return copy;
}
void bounds(QDomElement root) {
    auto box = child(child(root, u"metadata"), u"bounds");
    if (box.isNull())
        box = child(root, u"bounds");
    if (box.isNull())
        return;
    double minlat = 90, maxlat = -90, minlon = 180, maxlon = -180;
    auto visit = [&](const QDomElement &pt) {
        double lat = pt.attribute("lat").toDouble(), lon = pt.attribute("lon").toDouble();
        minlat = std::min(minlat, lat);
        maxlat = std::max(maxlat, lat);
        minlon = std::min(minlon, lon);
        maxlon = std::max(maxlon, lon);
    };
    for (auto pt : children(root, u"wpt"))
        visit(pt);
    for (auto r : children(root, u"rte"))
        for (auto pt : children(r, u"rtept"))
            visit(pt);
    for (auto trk : children(root, u"trk"))
        for (auto part : children(trk, u"trkseg"))
            for (auto pt : children(part, u"trkpt"))
                visit(pt);
    if (minlat <= maxlat) {
        box.setAttribute("minlat", QString::number(minlat, 'f', 7));
        box.setAttribute("minlon", QString::number(minlon, 'f', 7));
        box.setAttribute("maxlat", QString::number(maxlat, 'f', 7));
        box.setAttribute("maxlon", QString::number(maxlon, 'f', 7));
    }
}
Track readBack(QDomDocument &xml) {
    auto header = xml.firstChild();
    if (header.isProcessingInstruction() && header.nodeName() == "xml")
        header.setNodeValue("version=\"1.0\" encoding=\"UTF-8\"");
    return importGpx(xml.toByteArray(-1));
}
void updateMark(QDomElement root, const TraceCommand &cmd) {
    auto list = children(root, u"wpt");
    auto prefix = prefixOf(root);
    QDomElement pt;
    if (cmd.type == TraceCommand::AddMark)
        pt = put(root, "wpt", prefix, {"rte", "trk", "extensions"});
    else {
        require(cmd.point >= 0 && cmd.point < int(list.size()), "Repère introuvable.");
        pt = list[cmd.point];
        if (cmd.type == TraceCommand::RemoveMark) {
            root.removeChild(pt);
            return;
        }
    }
    setPosition(pt, cmd.mark.point);
    if (cmd.type == TraceCommand::MoveMark)
        return;
    const auto &m = cmd.mark;
    field(pt, "name", m.name, prefix,
          {"cmt", "desc", "src", "link", "sym", "type", "fix", "sat", "hdop", "vdop", "pdop", "ageofdgpsdata",
           "dgpsid", "extensions"});
    field(pt, "cmt", m.comment, prefix,
          {"desc", "src", "link", "sym", "type", "fix", "sat", "hdop", "vdop", "pdop", "ageofdgpsdata",
           "dgpsid", "extensions"});
    field(pt, "desc", m.description, prefix,
          {"src", "link", "sym", "type", "fix", "sat", "hdop", "vdop", "pdop", "ageofdgpsdata", "dgpsid",
           "extensions"});
    field(pt, "type", m.category, prefix,
          {"fix", "sat", "hdop", "vdop", "pdop", "ageofdgpsdata", "dgpsid", "extensions"});
    if (!m.color.isEmpty() || !m.icon.isEmpty() || !m.address.isEmpty() || !m.shape.isEmpty() || m.hidden ||
        !child(pt, u"extensions").isNull()) {
        auto ns = declare(root, "osmand", osmandNs);
        auto ext = ensure(pt, "extensions", prefix);
        field(ext, "color", m.color, ns);
        field(ext, "icon", m.icon, ns);
        field(ext, "address", m.address, ns);
        field(ext, "background", m.shape, ns);
        field(ext, "hidden", m.hidden ? "true" : "", ns);
    }
}
void renameTrack(QDomElement root, const TraceCommand &cmd) {
    const auto name = cmd.name.trimmed();
    require(!name.isEmpty(), "Indiquez un nom de parcours.");
    auto prefix = prefixOf(root);
    auto meta = child(root, u"metadata");
    if (meta.isNull())
        meta = put(root, "metadata", prefix, {"wpt", "rte", "trk", "extensions"});
    field(meta, "name", name, prefix,
          {"desc", "author", "copyright", "link", "time", "keywords", "bounds", "extensions"});
    field(meta, "desc", cmd.description, prefix,
          {"author", "copyright", "link", "time", "keywords", "bounds", "extensions"});
    if (!cmd.activity.isEmpty() || !child(meta, u"extensions").isNull())
        field(ensure(meta, "extensions", prefix), "activity", cmd.activity,
              declare(root, "osmand", osmandNs));
    auto tracks = children(root, u"trk");
    if (!tracks.empty()) {
        field(tracks.front(), "name", name, prefix,
              {"cmt", "desc", "src", "link", "number", "type", "extensions", "trkseg"});
        field(tracks.front(), "desc", cmd.description, prefix,
              {"src", "link", "number", "type", "extensions", "trkseg"});
    }
}
int updateGroup(QDomElement root, const Track &base, const TraceCommand &cmd) {
    auto points = children(root, u"wpt");
    require(points.size() == base.marks.size(), "Les repères ne correspondent plus au GPX.");
    std::vector<int> selected;
    for (int i = 0; i < int(points.size()); ++i)
        if (!cmd.group || base.marks[i].category == *cmd.group)
            selected.push_back(i);
    require(!selected.empty(), "Ce groupe ne contient aucun repère.");
    if (cmd.type == TraceCommand::SortMarks) {
        auto ordered = selected;
        std::stable_sort(ordered.begin(), ordered.end(), [&](int a, int b) {
            const auto &left = base.marks[a], &right = base.marks[b];
            if (cmd.target >= 2) {
                auto x = QDateTime::fromString(left.time, Qt::ISODateWithMs);
                auto y = QDateTime::fromString(right.time, Qt::ISODateWithMs);
                if (x.isValid() != y.isValid())
                    return x.isValid();
                return cmd.target == 2 ? x > y : x < y;
            }
            auto compare = QString::localeAwareCompare(left.name.toCaseFolded(), right.name.toCaseFolded());
            return cmd.target == 1 ? compare > 0 : compare < 0;
        });
        for (size_t j = 0; j < selected.size(); ++j)
            root.replaceChild(points[ordered[j]].cloneNode(true), points[selected[j]]);
    } else {
        auto ns = declare(root, "osmand", osmandNs);
        for (int i : selected) {
            auto elem = points[i];
            if (cmd.type == TraceCommand::ClearMarks) {
                root.removeChild(elem);
                continue;
            }
            field(elem, "type", cmd.mark.category, prefixOf(elem),
                  {"fix", "sat", "hdop", "vdop", "pdop", "ageofdgpsdata", "dgpsid", "extensions"});
            auto props = ensure(elem, "extensions", prefixOf(elem));
            if (cmd.target == 1) {
                field(props, "color", cmd.mark.color, ns);
                field(props, "icon", cmd.mark.icon, ns);
                field(props, "background", cmd.mark.shape, ns);
            }
        }
        auto groups = child(child(root, u"extensions"), u"points_groups");
        for (auto g : children(groups, u"group")) {
            if (cmd.group && g.attribute("name") != *cmd.group)
                continue;
            if (cmd.type == TraceCommand::ClearMarks)
                groups.removeChild(g);
            else {
                g.setAttribute("name", cmd.mark.category);
                if (cmd.target == 1) {
                    g.setAttribute("color", cmd.mark.color);
                    g.setAttribute("icon", cmd.mark.icon);
                    g.setAttribute("background", cmd.mark.shape);
                }
            }
        }
    }
    return int(selected.size());
}
bool inRange(double value, std::optional<double> low, std::optional<double> high) {
    return !std::isfinite(value) || ((!low || value >= *low) && (!high || value <= *high));
}

struct SourcePart {
    const Track *track;
    TracePart span;
    QDomElement group, segment, route;
    std::vector<QDomElement> rules, records;
    int firstSection = 0;
    bool indexed = false;
};
struct Vertex {
    int part, original;
    Geo geo;
    QDomElement point, guide;
    int section = -1;
    bool moved = false;
};
struct Path {
    int source = -1;
    std::vector<int> ids;
};

// Chaque sommet conserve son identité et son XML. Le nouvel ordre des
// sommets suffit à savoir précisément quelles arêtes ont été remplacées.
class Editor {
    const Track &base;
    const Stop &cancel;
    QDomDocument xml;
    QDomElement root;
    QString prefix, ns, local;
    std::vector<SourcePart> sources;
    std::vector<Vertex> vertices;
    std::vector<Path> paths;
    std::vector<QDomElement> freeRoutes;
    std::vector<QDomElement> additionalMarks;
    // Au prolongement, le sommet de raccord appartient aux deux sources.
    // Utiliser son indice dans chaque sens tout en gardant son XML original.
    QMap<int, int> incoming, outgoing;
    int selected = -1, affected = 0;
    QMap<int, QString> reviews;
    void read(const Track &t);
    int insert(Geo geo, QString name = {});
    void filter(const GpsFilter &settings, int part, int begin, int end, const Ranges &ranges);
    void modifyRanges(const TraceCommand &cmd);
    void modify(const TraceCommand &cmd);
    bool junction(int a, int b) const;
    void writeSections(const Path &path, QDomElement section, int global);
    QDomElement writeRoute(const Path &path);
    TrackChange write();
    int pathOf(int v) const;

  public:
    Editor(const Track &track, const Stop &stop) : base(track), cancel(stop) {
        if (base.empty()) {
            xml = document(
                "<gpx version='1.1' creator='OffRoad Qt' xmlns='http://www.topografix.com/GPX/1/1'/>");
            root = xml.documentElement();
            setContent(ensure(ensure(root, "metadata", ""), "name", ""),
                       base.name.isEmpty() ? "Nouvelle trace" : base.name);
        } else {
            xml = document(gpx(base, GpxPrecision::Editing));
            root = xml.documentElement();
        }
        prefix = prefixOf(root);
    }
    TrackChange apply(const TraceCommand &cmd);
};

void Editor::read(const Track &t) {
    const bool own = &t == &base;
    if (t.empty())
        return;
    QDomDocument ext;
    if (!own)
        ext = document(gpx(t, GpxPrecision::Editing));
    auto input = own ? root : ext.documentElement();
    auto copy = [&](QDomElement e) {
        if (own)
            return e;
        auto out = xml.importNode(e, true).toElement();
        // Conserver les déclarations de préfixes des extensions du GPX ajouté.
        auto attrs = input.attributes();
        for (int i = 0; i < attrs.size(); ++i) {
            auto a = attrs.item(i).toAttr();
            if (a.name().startsWith("xmlns:") && !out.hasAttribute(a.name()))
                out.setAttribute(a.name(), a.value());
        }
        return out;
    };
    if (!own)
        for (auto mark : children(input, u"wpt"))
            additionalMarks.push_back(copy(mark));
    auto routes = children(input, u"rte");
    int ord = 0, start = 0, section = 0;
    auto add = [&](QDomElement group, QDomElement seg, QDomElement rte, bool air) {
        auto nodes = children(seg, air ? u"rtept" : u"trkpt");
        if (nodes.empty())
            return;
        int n = int(nodes.size());
        require(start + n <= int(t.points.size()));
        int origin = int(sources.size());
        auto &src =
            sources.emplace_back(SourcePart{&t, {start, start + n - 1}, group, seg, rte, {}, {}, section});
        auto &path = paths.emplace_back(Path{origin, {}});
        path.ids.reserve(n);
        int startId = int(vertices.size());
        for (int j = 0; j < n; ++j) {
            if (!(j % 2048))
                check(cancel);
            auto pt = nodes[j];
            if (air) {
                pt = pt.cloneNode(true).toElement();
                pt.setTagName(prefix + "trkpt");
                auto attrs = child(pt, u"extensions");
                for (auto name : {u"trkpt_idx", u"offset", u"profile", u"turn"})
                    attrs.removeChild(child(attrs, name));
            }
            path.ids.push_back(int(vertices.size()));
            vertices.push_back({origin, start + j, t.points[start + j].geo, pt, {}});
        }
        if (!rte.isNull()) {
            bool linked = false;
            for (auto guide : children(rte, u"rtept")) {
                auto props = child(guide, u"extensions");
                auto idx = child(props, u"trkpt_idx");
                if (!idx.isNull())
                    src.indexed = true;
                else
                    idx = child(props, u"offset");
                if (idx.isNull())
                    continue;
                bool ok = false;
                int at = idx.text().toInt(&ok);
                require(ok && at >= 0 && at < n, "Indice d’étape GPX invalide.");
                vertices[startId + at].guide = guide;
                linked = true;
            }
            if (!linked) {
                if (!children(rte, u"rtept").empty())
                    freeRoutes.push_back(rte);
                src.route = {};
            }
        }
        auto props = child(seg, u"extensions");
        src.rules = children(child(props, u"types"), u"type");
        src.records = children(child(props, u"route"), u"segment");
        for (size_t j = 0; j < src.records.size(); ++j, ++section) {
            require(section < int(t.sections.size()));
            const auto &s = t.sections[section];
            require(s.from >= start && s.to < start + n);
            for (int i = s.from; i < s.to; ++i)
                vertices[startId + i - start].section = section;
        }
        start += n;
    };
    if (t.airLine) {
        auto group = xml.createElement(prefix + "trk");
        for (auto route : routes)
            add(group, copy(route), {}, true);
    } else {
        for (auto trk : children(input, u"trk")) {
            trk = copy(trk);
            for (auto seg : children(trk, u"trkseg")) {
                add(trk, seg, ord < int(routes.size()) ? copy(routes[ord]) : QDomElement{}, false);
                ++ord;
            }
        }
        for (; ord < int(routes.size()); ++ord)
            freeRoutes.push_back(copy(routes[ord]));
    }
    require(start == int(t.points.size()) && section == int(t.sections.size()),
            "Le fichier ne correspond plus aux points de la trace.");
}

int Editor::pathOf(int v) const {
    for (int i = 0; i < int(paths.size()); ++i) {
        auto &p = paths[i].ids;
        if (!p.empty() && p.front() <= v && v <= p.back())
            return i;
    }
    throw Error("Point hors trace.");
}
int Editor::insert(Geo geo, QString name) {
    auto pt = xml.createElement(prefix + "trkpt");
    setPosition(pt, geo);
    if (!name.isEmpty())
        field(pt, "name", name, prefix);
    vertices.push_back({-1, -1, geo, pt, {}});
    return int(vertices.size()) - 1;
}
void Editor::filter(const GpsFilter &settings, int part, int begin, int end, const Ranges &ranges) {
    require(settings.spacing >= 0 && (!settings.maxHdop || *settings.maxHdop >= 0),
            "Seuil de filtre incorrect.");
    auto interval = [](const auto &min, const auto &max) { return !min || !max || *min <= *max; };
    require(interval(settings.minHeight, settings.maxHeight) && interval(settings.minKmh, settings.maxKmh),
            "La borne basse du filtre dépasse la borne haute.");
    for (int k = 0; k < int(paths.size()); ++k) {
        if (part >= 0 && part != k)
            continue;
        auto &ids = paths[k].ids;
        if (ids.size() < 2)
            continue;
        std::vector<int> kept;
        for (int id : ids) {
            if (!(id % 1024))
                check(cancel);
            auto &pt = vertices[id];
            bool outside = end >= 0 && (id < begin || id > end);
            bool edge = end < 0 ? id == ids.front() || id == ids.back() : id == begin || id == end;
            if (!ranges.empty()) {
                outside = !withinRanges(ranges, id);
                edge = edge || !withinRanges(ranges, id - 1) || !withinRanges(ranges, id + 1);
            }
            if (outside || (settings.keepEnds && edge) ||
                (settings.keepNamed && (base.annotations.contains(id) || !pt.guide.isNull()))) {
                kept.push_back(id);
                continue;
            }
            auto elevation = base.points[id].height;
            auto hdop = base.points[id].hdop;
            auto speed = recordedKmh(base, id);
            if (!inRange(hdop, {}, settings.maxHdop) ||
                !inRange(elevation, settings.minHeight, settings.maxHeight) ||
                !inRange(speed, settings.minKmh, settings.maxKmh))
                continue;
            if (!kept.empty() && distance(pt.geo, vertices[kept.back()].geo) < settings.spacing)
                continue;
            kept.push_back(id);
        }
        require(kept.size() >= 2,
                "Le filtre supprimerait presque tout un tronçon. Assouplissez les critères.");
        affected += int(ids.size() - kept.size());
        ids = std::move(kept);
    }
}

void Editor::modifyRanges(const TraceCommand &cmd) {
    using C = TraceCommand;
    // Un seul passage dans chaque trkseg d'origine. On travaille toujours
    // avec les indices antérieurs à la première insertion ou suppression.
    auto ranges = selectRanges(base, {}, cmd.ranges, SelectionOp::Replace);
    if (cmd.clipboardOnly) {
        for (auto mark : children(root, u"wpt"))
            root.removeChild(mark);
        freeRoutes.clear();
    }
    const bool pasting = cmd.type == C::PasteParts || cmd.type == C::PasteAfter ||
                         cmd.type == C::PasteBefore || cmd.type == C::ReplaceRanges;
    std::vector<Path> clips;
    if (pasting) {
        require(cmd.other && !cmd.other->empty(), "Copiez d’abord des points GPX.");
        size_t count = paths.size(), extras = freeRoutes.size();
        read(*cmd.other);
        additionalMarks.clear();
        freeRoutes.resize(extras);
        require(paths.size() > count, "Le presse-papiers ne contient aucun tronçon.");
        if (cmd.type == C::PasteParts) {
            selected = paths[count].ids.front();
            return;
        }
        for (size_t i = count; i < paths.size(); ++i)
            clips.push_back(std::move(paths[i]));
        paths.resize(count);
        require(clips.size() == 1 || clips.size() == ranges.size() || ranges.size() == 1,
                "Choisissez une destination unique ou autant de plages que de tronçons copiés.");
        if (clips.size() == 1 && ranges.size() > 1) {
            auto copies = ranges.size();
            require(copies <= 1000000 / cmd.other->points.size() &&
                        (cmd.other->original.isEmpty() ||
                         copies <= 32 * 1024 * 1024 / size_t(cmd.other->original.size())),
                    "Le collage répété dépasserait la taille d’un GPX. Réduisez la sélection.");
        }
    }
    require(!ranges.empty(), "Aucun point sélectionné.");
    for (auto r : ranges)
        affected += r.count();
    if (cmd.type == C::LeaveGaps)
        ranges = complement(base, ranges);
    std::vector<Path> output;
    size_t cursor = 0;
    for (const auto &src : paths) {
        check(cancel);
        auto &ids = src.ids;
        int pos = ids.front();
        auto take = [&](int a, int b, Path &to) {
            if (a <= b)
                to.ids.insert(to.ids.end(), ids.begin() + (a - ids.front()),
                              ids.begin() + (b - ids.front() + 1));
        };
        bool separate = cmd.type == C::ExtractRanges || cmd.type == C::LeaveGaps;
        Path current{src.source, {}};
        while (cursor < ranges.size() && ranges[cursor].first <= ids.back()) {
            auto r = ranges[cursor];
            require(r.first >= pos && r.last <= ids.back());
            if (separate) {
                auto &part = output.emplace_back(Path{src.source, {}});
                take(r.first, r.last, part);
            } else {
                bool insertAfter = cmd.type == C::PasteAfter;
                take(pos, insertAfter ? r.last : r.first - 1, current);
                if (pasting) {
                    size_t first = clips.size() == 1 || ranges.size() == 1 ? 0 : cursor;
                    size_t limit = ranges.size() == 1 ? clips.size() : first + 1;
                    for (size_t part = first; part < limit; ++part) {
                        auto &clip = clips[part];
                        if (part > first) {
                            output.push_back(std::move(current));
                            current = Path{clip.source, {}};
                        }
                        current.ids.insert(current.ids.end(), clip.ids.begin(), clip.ids.end());
                        selected = clip.ids.back();
                    }
                }
            }
            pos = cmd.type == C::PasteBefore ? r.first : r.last + 1;
            ++cursor;
        }
        if (!separate) {
            take(pos, ids.back(), current);
            if (!current.ids.empty())
                output.push_back(std::move(current));
        }
    }
    require(!output.empty(),
            "Vous avez sélectionné tout le parcours. Utilisez Outils → Effacer le parcours.");
    paths = std::move(output);
    if (selected < 0) {
        selected = paths.front().ids.front();
        if (cmd.type == C::RemoveRanges || cmd.type == C::LeaveGaps) {
            for (const auto &p : paths)
                if (p.ids.back() >= cmd.ranges.front().first) {
                    selected = *std::lower_bound(p.ids.begin(), p.ids.end(), cmd.ranges.front().first);
                    break;
                }
        }
    }
}

void Editor::modify(const TraceCommand &cmd) {
    using C = TraceCommand;
    int index = cmd.point;
    if (cmd.type == C::ExtractRanges || cmd.type == C::RemoveRanges || cmd.type == C::LeaveGaps ||
        cmd.type == C::PasteBefore || cmd.type == C::PasteAfter || cmd.type == C::PasteParts ||
        cmd.type == C::ReplaceRanges) {
        modifyRanges(cmd);
        return;
    }
    if (cmd.type == C::Filter) {
        int part = index < 0 ? -1 : pathOf(index);
        if (cmd.target >= 0)
            require(part >= 0 && cmd.target > index && pathOf(cmd.target) == part,
                    "La plage à filtrer doit rester sur un seul tronçon.");
        filter(cmd.filter, part, index, cmd.target, selectRanges(base, {}, cmd.ranges, SelectionOp::Replace));
        return;
    }
    if (cmd.type == C::NewPart) {
        require(!cmd.positions.empty(), "Placez au moins un point pour ce tronçon.");
        Path part;
        for (auto g : cmd.positions)
            part.ids.push_back(insert(g, cmd.names.value(part.ids.size())));
        selected = part.ids.back();
        paths.push_back(std::move(part));
        return;
    }
    if (cmd.type == C::Append || cmd.type == C::ReplacePart || cmd.type == C::InsertPartBefore ||
        cmd.type == C::InsertPartAfter) {
        require(cmd.other && !cmd.other->empty(), "Sélectionnez un GPX contenant une trace.");
        int n = int(paths.size());
        read(*cmd.other);
        require(int(paths.size()) > n);
        selected = paths[n].ids.front();
        if (cmd.type == C::Append)
            return;
        require(int(paths.size()) == n + 1 && index >= 0 && index < int(base.points.size()));
        auto replacement = std::move(paths.back());
        paths.pop_back();
        auto &path = paths[pathOf(index)];
        auto &ids = path.ids;
        if (cmd.type == C::ReplacePart) {
            ids = std::move(replacement.ids);
        } else {
            auto pos = std::find(ids.begin(), ids.end(), index);
            bool before = cmd.type == C::InsertPartBefore;
            auto &extra = replacement.ids;
            int join = before ? extra.back() : extra.front();
            require(distance(vertices[index].geo, vertices[join].geo) < .01,
                    "Le raccord du tronçon ne correspond pas à la trace.");
            // Conserver les mesures du point de raccord placé par l'utilisateur.
            (before ? incoming : outgoing)[index] = join;
            if (before)
                ids.insert(pos, extra.begin(), extra.end() - 1);
            else
                ids.insert(pos + 1, extra.begin() + 1, extra.end());
            selected = before ? extra.front() : extra.back();
        }
        return;
    }
    require(!paths.empty(), "Ouvrez une trace ou dessinez un tronçon.");
    if (cmd.type == C::Reverse) {
        std::reverse(paths.begin(), paths.end());
        for (auto &path : paths)
            std::reverse(path.ids.begin(), path.ids.end());
        selected = paths.front().ids.front();
        return;
    }
    int k = pathOf(index);
    auto &ids = paths[k].ids;
    int at = index - ids.front();
    selected = index;
    switch (cmd.type) {
    case C::PointDetails: {
        auto &v = vertices.at(index);
        auto &pt = v.point;
        auto before = QStringList{"cmt", "desc", "src",  "link", "sym",           "type",   "fix",
                                  "sat", "hdop", "vdop", "pdop", "ageofdgpsdata", "dgpsid", "extensions"};
        if (!cmd.name.isNull()) {
            field(pt, "name", cmd.name, prefix, before);
            if (!v.guide.isNull())
                field(v.guide, "name", cmd.name, prefix, before);
        }
        if (!cmd.heights.empty()) {
            auto extras = child(pt, u"extensions");
            if (!extras.isNull())
                extras.removeChild(child(extras, u"rgeAlti"));
            double height = cmd.heights.front();
            if (!std::isfinite(height))
                pt.removeChild(child(pt, u"ele"));
            else {
                require(height > -12000 && height < 10000, "Altitude hors limites.");
                auto elevation = child(pt, u"ele");
                if (elevation.isNull()) {
                    elevation = xml.createElement(prefix + "ele");
                    pt.insertBefore(elevation, pt.firstChild());
                }
                setContent(elevation, QString::number(height, 'g', 15));
            }
        }
        break;
    }
    case C::Extract:
        require(cmd.target >= index && cmd.target <= ids.back(), "Plage de points incorrecte.");
        paths = {Path{paths[k].source, {ids.begin() + at, ids.begin() + (cmd.target - ids.front() + 1)}}};
        break;
    case C::ReorderRange: {
        auto order = cmd.order;
        if (order.empty()) {
            require(cmd.target > index && cmd.target <= ids.back(), "Plage de points incorrecte.");
            order =
                visitOrder(base, {ids.begin() + at, ids.begin() + (cmd.target - ids.front() + 1)}, cancel);
        }
        require(size_t(at) + order.size() <= ids.size() && !order.empty());
        auto sorted = order;
        std::sort(sorted.begin(), sorted.end());
        require(std::equal(sorted.begin(), sorted.end(), ids.begin() + at), "Ordre des points invalide.");
        if (std::equal(order.begin(), order.end(), ids.begin() + at))
            throw Error("Aucun ordre plus court trouvé. La trace est conservée.");
        std::copy(order.begin(), order.end(), ids.begin() + at);
        break;
    }
    case C::RemoveSection: {
        require(cmd.target >= index && cmd.target <= ids.back() && (cmd.target > index || ids.size() == 1));
        int right = cmd.target - ids.front();
        int count = int(ids.size());
        if (at >= 1 && count - right >= 2) {
            Path remainder{paths[k].source, {ids.begin() + right, ids.end()}};
            ids.resize(at + 1);
            paths.insert(paths.begin() + k + 1, std::move(remainder));
        } else if (at >= 1)
            ids.resize(at + 1);
        else if (count - right >= 2) {
            ids.erase(ids.begin(), ids.begin() + right);
            selected = ids.front();
        } else {
            require(paths.size() > 1, "La suppression viderait toute la trace. Utilisez Effacer.");
            paths.erase(paths.begin() + k);
            selected = paths.front().ids.front();
        }
        break;
    }
    case C::InsertBefore:
    case C::InsertAfter: {
        require(!cmd.positions.empty(), "Choisissez une position.");
        std::vector<int> added;
        for (auto g : cmd.positions)
            added.push_back(insert(g, cmd.names.value(added.size())));
        ids.insert(ids.begin() + at + (cmd.type == C::InsertAfter), added.begin(), added.end());
        selected = added.back();
        break;
    }
    case C::Move: {
        require(cmd.positions.size() == 1, "Choisissez la nouvelle position.");
        auto move = [&](int i) {
            auto &p = vertices[i];
            p.geo = cmd.positions.front();
            p.moved = true;
            setPosition(p.point, p.geo);
        };
        // Le même passage OsmAnd peut être présent à la fin de la première
        // étape puis au début de la suivante. Ne pas créer un saut entre eux.
        if (at && junction(index - 1, index))
            move(index - 1);
        if (at + 1 < int(ids.size()) && junction(index, index + 1))
            move(index + 1);
        move(index);
        break;
    }
    case C::Remove: {
        int begin = at, end = at + 1;
        if (at && junction(index - 1, index))
            --begin;
        if (end < int(ids.size()) && junction(index, index + 1))
            ++end;
        if (cmd.target >= index) {
            require(cmd.target <= ids.back());
            end = cmd.target - ids.front() + 1;
            if (end < int(ids.size()) && junction(ids[end - 1], ids[end]))
                ++end;
        }
        require(int(ids.size()) > end - begin, "Utilisez Supprimer le tronçon pour retirer tous ses points.");
        ids.erase(ids.begin() + begin, ids.begin() + end);
        selected = ids[std::min(begin, int(ids.size()) - 1)];
        affected = end - begin;
        break;
    }
    case C::Reorder: {
        require(cmd.target >= ids.front() && cmd.target <= ids.back(),
                "Les deux points doivent être dans le même tronçon.");
        int dest = cmd.target - ids.front();
        ids.erase(ids.begin() + at);
        ids.insert(ids.begin() + dest, index);
        break;
    }
    case C::TrimBefore:
        ids.erase(ids.begin(), ids.begin() + at);
        paths.erase(paths.begin(), paths.begin() + k);
        break;
    case C::TrimAfter:
        ids.resize(at + 1);
        paths.resize(k + 1);
        break;
    case C::SplitBefore:
    case C::SplitAfter: {
        int cut = at + (cmd.type == C::SplitAfter);
        require(cut >= 1 && cut < int(ids.size()) &&
                    (cmd.type == C::SplitAfter ? cut + 2 <= int(ids.size()) : cut >= 2),
                "La coupure doit conserver au moins deux points du côté séparé.");
        Path tail{paths[k].source, {ids.begin() + cut, ids.end()}};
        ids.resize(cut);
        paths.insert(paths.begin() + k + 1, std::move(tail));
        break;
    }
    case C::CollapseDetour: {
        require(cmd.target > index && cmd.target <= ids.back() &&
                    distance(vertices[index].geo, vertices[cmd.target].geo) < .02,
                "Le début et la fin du détour ne se rejoignent pas.");
        require(index != ids.front() || cmd.target != ids.back(),
                "La sélection couvre tout le circuit. Choisissez une portion.");
        // Les deux positions sont les mêmes. Conserver la première, puis
        // reprendre la voie de sortie d’origine sans ajouter de segment fictif.
        outgoing[index] = cmd.target;
        affected = cmd.target - index;
        ids.erase(ids.begin() + at + 1, ids.begin() + at + 1 + affected);
        break;
    }
    case C::Join: {
        require(k + 1 < int(paths.size()), "Ce tronçon n’a pas de suivant.");
        auto &next = paths[k + 1].ids;
        ids.insert(ids.end(), next.begin(), next.end());
        paths.erase(paths.begin() + k + 1);
        break;
    }
    case C::ReversePart:
        std::reverse(ids.begin(), ids.end());
        break;
    case C::ReorderPart: {
        require(cmd.target >= 0 && cmd.target < int(paths.size()), "Tronçon introuvable.");
        auto moved = std::move(paths[k]);
        paths.erase(paths.begin() + k);
        paths.insert(paths.begin() + cmd.target, std::move(moved));
        break;
    }
    case C::RemovePart:
        require(paths.size() > 1, "Il ne reste qu’un tronçon. Utilisez Effacer le parcours.");
        paths.erase(paths.begin() + k);
        selected = paths[std::min(k, int(paths.size()) - 1)].ids.front();
        break;
    case C::CloseLoop: {
        auto &a = vertices[ids.front()];
        require(distance(a.geo, vertices[ids.back()].geo) > .5, "La boucle est déjà fermée.");
        selected = insert(a.geo);
        auto h = base.points[ids.front()].height;
        if (std::isfinite(h))
            field(vertices[selected].point, "ele", QString::number(h, 'g', 15), prefix);
        ids.push_back(selected);
        break;
    }
    case C::SetStart: {
        require(distance(vertices[ids.front()].geo, vertices[ids.back()].geo) < 2.,
                "Le changement du départ nécessite une boucle fermée.");
        require(at > 0 && at + 1 < int(ids.size()), "Le départ est déjà ici.");
        std::rotate(ids.begin(), ids.begin() + at, ids.end());
        int close = insert(vertices[index].geo);
        auto h = base.points[index].height;
        if (std::isfinite(h))
            field(vertices[close].point, "ele", QString::number(h, 'g', 15), prefix);
        ids.push_back(close);
        break;
    }
    default:
        throw Error("Opération non reconnue.");
    }
}

bool Editor::junction(int a, int b) const {
    if (std::abs(a - b) != 1)
        return false;
    const auto &u = vertices[std::min(a, b)], &v = vertices[std::max(a, b)];
    return u.part >= 0 && u.part == v.part && u.section < 0 && u.geo == v.geo &&
           !child(child(v.guide, u"extensions"), u"trkpt_idx").isNull();
}

QDomElement Editor::writeRoute(const Path &path) {
    auto route = xml.createElement(prefix + "rte");
    if (path.source >= 0 && !sources[path.source].route.isNull()) {
        route = sources[path.source].route.cloneNode(true).toElement();
        for (auto item : children(route, u"rtept"))
            route.removeChild(item);
    }
    auto &ids = path.ids;
    bool indexed = false;
    for (int id : ids)
        if (vertices[id].part >= 0 && sources[vertices[id].part].indexed)
            indexed = true;
    for (int i = 0; i < int(ids.size()); ++i) {
        auto &v = vertices[ids[i]];
        auto guide = v.guide;
        bool end = i == 0 || i + 1 == int(ids.size());
        bool across = i > 1 && !end && junction(ids[i - 1], ids[i]);
        if (across && ids[i] < ids[i - 1])
            guide = vertices[ids[i - 1]].guide;
        bool offset = !child(child(guide, u"extensions"), u"offset").isNull();
        if (!end && !across && !offset)
            continue;
        if (!indexed && !offset)
            continue;
        auto point = guide.isNull() ? xml.createElement(prefix + "rtept") : transplant(guide, root);
        setPosition(point, v.geo);
        auto ext = ensure(point, "extensions", prefix);
        auto key = indexed ? "trkpt_idx" : "offset";
        field(ext, key, QString::number(i), ns);
        if (indexed) {
            auto mode = v.part < 0 ? base.mode : sources[v.part].track->mode;
            if (v.section >= 0 && !sources[v.part].track->sections[v.section].mode.isEmpty())
                mode = sources[v.part].track->sections[v.section].mode;
            if (!mode.isEmpty())
                field(ext, "profile", mobileProfile(mode), ns);
        }
        if (i == 0 || v.moved || (i > 0 && ids[i - 1] + 1 != ids[i]))
            for (auto name : {u"turn", u"turn-angle", u"turn-type", u"turn-lanes"})
                ext.removeChild(child(ext, name));
        route.appendChild(point);
    }
    return route;
}

void Editor::writeSections(const Path &path, QDomElement section, int global) {
    auto &ids = path.ids;
    bool routed = false;
    for (int id : ids) {
        int src = vertices[id].part;
        if (src >= 0 && !sources[src].records.empty()) {
            routed = true;
            break;
        }
    }
    auto ext = child(section, u"extensions");
    if (!ext.isNull()) {
        ext.removeChild(child(ext, u"route"));
        ext.removeChild(child(ext, u"types"));
    }
    if (!routed)
        return;
    ext = ensure(section, "extensions", prefix);
    auto legs = ensure(ext, "route", ns);
    auto types = ensure(ext, "types", ns);
    QMap<int, std::vector<int>> dictionaries;
    int next = 0, unmatched = -1;
    auto dictionary = [&](int part) -> const std::vector<int> & {
        auto &map = dictionaries[part];
        if (map.empty()) {
            for (auto rule : sources[part].rules) {
                auto copy = transplant(rule, root);
                copy.setTagName(prefix + "type");
                types.appendChild(copy);
                map.push_back(next++);
            }
        }
        return map;
    };
    auto edge = [&](int i) {
        int a = outgoing.value(ids[i], ids[i]), b = incoming.value(ids[i + 1], ids[i + 1]);
        const auto &u = vertices[a], &v = vertices[b];
        if (i > 0 && i + 2 < int(ids.size()) && junction(a, b))
            return -2;
        if (std::abs(a - b) != 1 || u.part != v.part || u.moved || v.moved)
            return -1;
        auto &p = vertices[std::min(a, b)];
        return p.section < 0 ? -1 : std::min(a, b) - p.original + p.section;
    };
    int last = int(ids.size()) - 1;
    for (int i = 0; i < last;) {
        if (!(i % 512))
            check(cancel);
        auto kind = edge(i);
        if (kind == -2) {
            ++i;
            continue;
        }
        int end = i + 1;
        while (end < last && edge(end) == kind)
            ++end;
        int a = outgoing.value(ids[i], ids[i]), b = incoming.value(ids[end], ids[end]);
        if (kind < 0) {
            if (unmatched < 0) {
                unmatched = next++;
                auto rule = put(types, "type", prefix);
                rule.setAttribute("t", "highway");
                rule.setAttribute("v", "unmatched");
            }
            auto rec = put(legs, "segment", prefix);
            rec.setAttribute("startTrkptIdx", i);
            rec.setAttribute("length", end - i + 1);
            rec.setAttribute("id", 0);
            rec.setAttribute(local + "profile", "default");
            rec.setAttribute("types", unmatched);
        } else {
            const auto &v = vertices[std::min(a, b)];
            const auto &src = sources[v.part];
            const auto &s = src.track->sections.at(v.section);
            auto element = transplant(src.records.at(v.section - src.firstSection), root);
            element.setTagName(prefix + "segment");
            trimSegment(element, *src.track, s, v.original, v.original + end - i, i);
            const auto &map = dictionary(v.part);
            for (auto key : {"types", "names", "pointTypes", "pointNames"})
                if (element.hasAttribute(key))
                    element.setAttribute(key, renumber(element.attribute(key), map));
            if (a > b) {
                for (auto key : {"pointTypes", "pointNames"}) {
                    if (!element.hasAttribute(key))
                        continue;
                    auto items = element.attribute(key).split(';');
                    while (items.size() < end - i + 1)
                        items.append(QString());
                    std::reverse(items.begin(), items.end());
                    element.setAttribute(key, items.join(';'));
                }
                element.setAttribute("length", end - i + 1);
            }
            if (a > b || i == 0 || vertices[a].original != s.from || ids[i - 1] + 1 != a || edge(i - 1) < 0)
                removeTurn(element);
            const auto mode = s.mode.isEmpty() ? src.track->mode : s.mode;
            if (s.straight)
                element.setAttribute(local + "profile", "default");
            else if (!mode.isEmpty())
                element.setAttribute(local + "profile", mode);
            if (!s.review.isEmpty())
                reviews[global + i] = s.review;
            legs.appendChild(element);
        }
        i = end;
    }
}

TrackChange Editor::write() {
    TrackChange out;
    out.oldToNew.assign(base.points.size(), -1);
    auto previous = children(root, u"trk");
    for (auto group : previous)
        root.removeChild(group);
    for (auto rte : children(root, u"rte"))
        root.removeChild(rte);
    auto end = child(root, u"extensions");
    auto append = [&](QDomElement el) {
        if (end.isNull())
            root.appendChild(el);
        else
            root.insertBefore(el, end);
    };
    for (auto mark : additionalMarks)
        append(mark);
    std::vector<QDomElement> groups, routes;
    QDomElement lastGroup;
    std::vector<Geo> coords;
    std::vector<int> breaks;
    for (auto &path : paths) {
        check(cancel);
        auto &ids = path.ids;
        require(!ids.empty(), "Un tronçon doit contenir un point.");
        const SourcePart *src = path.source < 0 ? nullptr : &sources[path.source];
        auto oldGroup = src ? src->group : QDomElement{};
        if (groups.empty() || (src && oldGroup != lastGroup)) {
            auto group =
                oldGroup.isNull() ? xml.createElement(prefix + "trk") : oldGroup.cloneNode(false).toElement();
            for (auto el = oldGroup.firstChild(); !el.isNull(); el = el.nextSibling())
                if (!el.isElement() || !isTag(el.toElement(), u"trkseg"))
                    group.appendChild(el.cloneNode(true));
            groups.push_back(group);
            lastGroup = oldGroup;
        }
        auto seg = src && !src->track->airLine ? src->segment.cloneNode(false).toElement()
                                               : xml.createElement(prefix + "trkseg");
        int begin = int(coords.size());
        breaks.push_back(begin);
        double length = 0;
        for (int id : ids) {
            if (!(coords.size() % 2048))
                check(cancel);
            auto &pt = vertices[id];
            if (pt.part >= 0 && sources[pt.part].track == &base)
                out.oldToNew[pt.original] = int(coords.size());
            if (id == selected)
                out.selected = int(coords.size());
            if (int(coords.size()) > begin)
                length += distance(coords.back(), pt.geo);
            coords.push_back(pt.geo);
            seg.appendChild(pt.part == path.source ? pt.point.cloneNode(true) : transplant(pt.point, root));
        }
        // Deux points OsmAnd superposés à une étape portent parfois des
        // informations différentes. Ils restent une seule plage à la copie.
        require(ids.size() == 1 || (src && length == 0.) || length >= .1,
                "Le tronçon obtenu est trop court.");
        if (src && !src->track->airLine) {
            for (auto el = src->segment.firstChildElement(); !el.isNull(); el = el.nextSiblingElement())
                if (!isTag(el, u"trkpt"))
                    seg.appendChild(el.cloneNode(true));
        }
        writeSections(path, seg, begin);
        groups.back().appendChild(seg);
        routes.push_back(writeRoute(path));
    }
    while (!routes.empty() && children(routes.back(), u"rtept").empty())
        routes.pop_back();
    for (auto route : routes)
        append(route);
    for (auto route : freeRoutes)
        append(route);
    for (auto group : groups)
        append(group);
    // Garder les groupes et tronçons vides du GPX d'origine.
    for (const auto &old : previous) {
        auto parts = children(old, u"trkseg");
        if (parts.empty())
            append(old);
        else if (std::any_of(parts.begin(), parts.end(),
                             [](auto p) { return children(p, u"trkpt").empty(); })) {
            auto unedited = old.cloneNode(true).toElement();
            for (auto seg : children(unedited, u"trkseg"))
                if (!children(seg, u"trkpt").empty())
                    unedited.removeChild(seg);
            if (!children(unedited, u"trkseg").empty())
                append(unedited);
        }
    }
    bounds(root);
    check(cancel);
    out.track = readBack(xml);
    out.track.geometryEdited = true;
    auto &track = out.track;
    require(coords.size() == track.points.size(), "La relecture du GPX n’a pas retrouvé tous les points.");
    for (size_t i = 0; i < coords.size(); ++i) {
        require(distance(track.points[i].geo, coords[i]) < .02, "Une coordonnée a changé à la relecture.");
        require(track.points[i].newPart ==
                    (i != 0 && std::binary_search(breaks.begin(), breaks.end(), int(i))),
                "La relecture du GPX a trouvé une coupure inattendue.");
    }
    for (auto &s : track.sections) {
        s.review = reviews.value(s.from);
        if (!s.review.isEmpty() && !track.reviewClasses.contains(s.review))
            track.reviewClasses << s.review;
    }
    if (!base.offsets.empty()) {
        track.offsets.resize(track.stops.size());
        for (size_t i = 0; i < base.offsets.size() && i < base.stops.size(); ++i) {
            int mapped = out.oldToNew.at(base.stops[i]);
            auto where = std::find(track.stops.begin(), track.stops.end(), mapped);
            if (where != track.stops.end())
                track.offsets[where - track.stops.begin()] = base.offsets[i];
        }
    }
    out.affected = affected;
    return out;
}

TrackChange Editor::apply(const TraceCommand &cmd) {
    check(cancel);
    using C = TraceCommand;
    if (cmd.type == C::Rename || cmd.type == C::AddMark || cmd.type == C::ChangeMark ||
        cmd.type == C::MoveMark || cmd.type == C::RemoveMark || cmd.type == C::FillAltitude ||
        cmd.type == C::TerrainHeight || cmd.type == C::ClearMarks || cmd.type == C::SortMarks ||
        cmd.type == C::GroupMarks || cmd.type == C::ImposePassage || cmd.type == C::ReleasePassage) {
        require(!base.empty(), "Ouvrez une trace.");
        TrackChange out;
        if (cmd.type == C::ImposePassage || cmd.type == C::ReleasePassage) {
            const int pos = cmd.point;
            auto part = partAt(base, pos);
            require(pos > part.first && pos < part.last, "Les extrémités d’un tronçon restent des raccords.");
            require(!base.airLine, "Ouvrez une trace avec des points GPS.");
            // Un trkpt imposé ne doit pas introduire de doublon ou de
            // changement de profil dans les données de guidage OsmAnd.
            local = declare(root, "offroad", profileNs);
            int i = 0;
            for (auto trk : children(root, u"trk"))
                for (auto seg : children(trk, u"trkseg"))
                    for (auto pt : children(seg, u"trkpt")) {
                        if (i++ != pos)
                            continue;
                        auto ext = ensure(pt, "extensions", prefixOf(pt));
                        auto tag = ext.firstChildElement(local + "passage");
                        if (tag.isNull()) {
                            tag = xml.createElement(local + "passage");
                            ext.appendChild(tag);
                        }
                        setContent(tag, cmd.type == C::ImposePassage ? "fixed" : "free");
                        ++out.affected;
                    }
            require(out.affected == 1);
            out.selected = pos;
        } else if (cmd.type == C::Rename)
            renameTrack(root, cmd);
        else if (cmd.type == C::GroupMarks || cmd.type == C::SortMarks || cmd.type == C::ClearMarks) {
            out.affected = updateGroup(root, base, cmd);
            bounds(root);
        } else if (cmd.type == C::FillAltitude || cmd.type == C::TerrainHeight) {
            require(cmd.heights.size() == base.points.size());
            size_t i = 0;
            auto groups = children(root, base.airLine ? u"rte" : u"trk");
            for (auto group : groups)
                for (auto seg : base.airLine ? std::vector<QDomElement>{group} : children(group, u"trkseg")) {
                    auto pts = children(seg, base.airLine ? u"rtept" : u"trkpt");
                    if (pts.empty())
                        continue;
                    for (auto pt : pts) {
                        double h = cmd.heights.at(i);
                        if (std::isfinite(h) && (cmd.ranges.empty() || withinRanges(cmd.ranges, int(i))) &&
                            (!std::isfinite(base.points.at(i).height) ||
                             (cmd.type == C::TerrainHeight && std::abs(h - base.points[i].height) > .05))) {
                            auto alt = child(pt, u"ele");
                            if (alt.isNull()) {
                                alt = xml.createElement(prefix + "ele");
                                pt.insertBefore(alt, pt.firstChild());
                            }
                            setContent(alt, QString::number(h, 'f', 1));
                            if (i < cmd.terrainSteps.size() && cmd.terrainSteps[i]) {
                                if (local.isEmpty())
                                    local = declare(root, "offroad", profileNs);
                                field(ensure(pt, "extensions", prefix), "rgeAlti",
                                      QString::number(cmd.terrainSteps[i]), local);
                            }
                            ++out.affected;
                        }
                        ++i;
                    }
                }
            require(i == base.points.size());
            require(out.affected > 0, "Aucune altitude à modifier. Vérifiez la couverture du relief.");
        } else {
            updateMark(root, cmd);
            bounds(root);
        }
        out.track = readBack(xml);
        out.track.geometryEdited = base.geometryEdited;
        require(out.track.points.size() == base.points.size() &&
                out.track.sections.size() == base.sections.size());
        out.track.offsets = base.offsets;
        out.track.reviewClasses = base.reviewClasses;
        for (size_t i = 0; i < base.sections.size(); ++i)
            out.track.sections[i].review = base.sections[i].review;
        out.oldToNew.resize(base.points.size());
        std::iota(out.oldToNew.begin(), out.oldToNew.end(), 0);
        return out;
    }
    ns = declare(root, "osmand", osmandNs);
    local = declare(root, "offroad", profileNs);
    read(base);
    modify(cmd);
    return write();
}
} // namespace

TrackChange editTrack(const Track &base, const TraceCommand &action, const Stop &cancel) {
    return Editor(base, cancel).apply(action);
}
Track directTrack(const std::vector<Geo> &points, const QString &name) {
    Track base;
    base.name = name;
    TraceCommand cmd{TraceCommand::NewPart};
    cmd.positions = points;
    return editTrack(base, cmd).track;
}
Track simplifiedTrack(const Track &track) {
    using namespace gpxdom;
    auto xml = document(gpx(track, GpxPrecision::Editing));
    auto root = xml.documentElement();
    if (track.airLine) {
        auto group = put(root, "trk", prefixOf(root), {"extensions"});
        field(group, "name", track.name, prefixOf(root));
        for (auto route : children(root, u"rte")) {
            auto seg = put(group, "trkseg", prefixOf(root));
            for (auto pt : children(route, u"rtept")) {
                pt.setTagName(prefixOf(root) + "trkpt");
                auto attrs = child(pt, u"extensions");
                for (auto name : {u"trkpt_idx", u"offset", u"profile", u"turn"})
                    attrs.removeChild(child(attrs, name));
                seg.appendChild(pt);
            }
        }
    }
    for (auto route : children(root, u"rte"))
        root.removeChild(route);
    for (auto group : children(root, u"trk"))
        for (auto seg : children(group, u"trkseg")) {
            auto ext = child(seg, u"extensions");
            for (auto name : {u"route", u"types"})
                ext.removeChild(child(ext, name));
            if (!ext.isNull() && ext.firstChildElement().isNull())
                seg.removeChild(ext);
        }
    root.setAttribute("creator", "OffRoad Qt");
    auto out = readBack(xml);
    require(out.points.size() == track.points.size() && out.sections.empty() && out.marks == track.marks);
    return out;
}

Track retainTrackDetails(const Track &source, Track recalculated) {
    using namespace gpxdom;
    if (source.original.isEmpty() && source.marks.empty() && source.description.isEmpty())
        return recalculated;
    auto old = document(gpx(source, GpxPrecision::Editing));
    auto xml = document(gpx(recalculated, GpxPrecision::Editing));
    auto root = xml.documentElement();
    auto previous = old.documentElement();
    auto import = [&](QDomElement el) { return xml.importNode(transplant(el, root), true).toElement(); };
    auto before = child(root, u"rte");
    for (auto waypoint : children(previous, u"wpt"))
        root.insertBefore(import(waypoint), before);
    auto metadata = child(root, u"metadata");
    auto name = child(metadata, u"name");
    setContent(name, source.name);
    auto track = child(root, u"trk");
    setContent(child(track, u"name"), source.name);
    auto oldInfo = child(previous, u"metadata");
    for (auto el = oldInfo.firstChildElement(); !el.isNull(); el = el.nextSiblingElement()) {
        if (isTag(el, u"name") || isTag(el, u"copyright") || isTag(el, u"keywords") ||
            isTag(el, u"extensions"))
            continue;
        if (isTag(el, u"desc") || isTag(el, u"author"))
            metadata.insertBefore(import(el), child(metadata, u"copyright"));
        else
            metadata.insertBefore(import(el), child(metadata, u"extensions"));
    }
    if (!source.description.isEmpty() && child(metadata, u"desc").isNull())
        field(metadata, "desc", source.description, "",
              {"author", "copyright", "link", "time", "keywords", "bounds", "extensions"});
    auto oldExt = child(oldInfo, u"extensions");
    for (auto el = oldExt.firstChildElement(); !el.isNull(); el = el.nextSiblingElement())
        if (!isTag(el, u"activity"))
            ensure(metadata, "extensions", "").appendChild(import(el));
    auto extensions = child(previous, u"extensions");
    for (auto el = extensions.firstChildElement(); !el.isNull(); el = el.nextSiblingElement())
        if (isTag(el, u"points_groups"))
            ensure(root, "extensions", "").appendChild(import(el));
    bounds(root);
    auto out = readBack(xml);
    require(out.marks == source.marks && out.points.size() == recalculated.points.size() &&
                out.sections.size() == recalculated.sections.size(),
            "Impossible de conserver les repères du parcours.");
    out.offsets = std::move(recalculated.offsets);
    return out;
}
} // namespace offroad
