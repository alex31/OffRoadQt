// SPDX-License-Identifier: GPL-3.0-or-later
#include "portion.h"
#include <QDomDocument>
#include <QSet>

namespace offroad {
namespace {
QString gapDescription(double gap) {
    return std::isfinite(gap) ? QString("à %1 m").arg(qCeil(gap)) : "à plus de 1 km";
}
} // namespace
DistantJoin::DistantJoin(double a, double b)
    : Error(QString("Repère %1 %2 du réseau · limite %3 m. Déplacez cette borne sur un chemin du profil.")
                .arg(a >= b ? 1 : 2)
                .arg(gapDescription(std::max(a, b)))
                .arg(maxJoinGap)),
      first(a), last(b) {}

QString DistantJoin::automaticMessage() const {
    return QString("Raccord %1 la prise %2 du réseau · max. %3 m. Ctrl+E pour choisir les bornes.")
        .arg(first >= last ? "avant" : "après", gapDescription(std::max(first, last)))
        .arg(maxJoinGap);
}
Point tracePoint(const Track &t, double at) {
    if (t.empty() || !(at >= 0 && at <= double(t.points.size() - 1)))
        throw Error("Point hors de la trace.");
    int i = int(at);
    const auto &a = t.points[i];
    if (at == i)
        return a;
    const auto &b = t.points[i + 1];
    if (b.newPart)
        throw Error("Les deux tronçons sont séparés.");
    double f = at - i;
    Geo geo{std::lerp(a.geo.lat, b.geo.lat, f), a.geo.lon + std::remainder(b.geo.lon - a.geo.lon, 360.) * f};
    geo.lon = std::remainder(geo.lon, 360.);
    return {geo, std::lerp(a.height, b.height, f), std::lerp(a.metres, b.metres, f)};
}

std::optional<double> nearestPoint(const Track &t, Geo g, double radius, double after,
                                   const std::vector<XY> *projected) {
    auto p = project(g);
    double best = radius;
    std::optional<double> hit;
    XY previous;
    auto bounds = Bounds::around(p, radius * 1.02);
    for (size_t i = 0; i < t.points.size(); ++i) {
        XY current = projected ? (*projected)[i] : project(t.points[i].geo);
        if (!i || t.points[i].newPart)
            previous = current;
        if (std::min(previous.x, current.x) > bounds.right || std::max(previous.x, current.x) < bounds.left ||
            std::min(previous.y, current.y) > bounds.bottom || std::max(previous.y, current.y) < bounds.top) {
            previous = current;
            continue;
        }
        double f = 1;
        if (i && !t.points[i].newPart)
            f = fraction(p, previous, current);
        XY nearest = f == 1 ? current : interpolate(previous, current, f);
        double metres = distance(p, nearest);
        if (metres <= best) {
            double at = double(i) - 1 + f;
            // Une poignée placée sur un sommet doit conserver son point XML,
            // y compris à faible zoom et au niveau d'une étape dédoublée.
            double margin = std::min(5., radius * .2);
            if (i && f < .5 && distance(previous, nearest) < margin)
                at = double(i - 1);
            else if (f >= .5 && distance(current, nearest) < margin)
                at = double(i);
            if (!hit || metres < best || (*hit <= after && at > after)) {
                best = metres;
                hit = at;
            }
        }
        previous = current;
    }
    return hit;
}

Portion distanceRange(const Track &t, double from, double to) {
    if (t.empty() || !(from >= 0 && to > from && to <= t.length() + .01))
        throw Error("Indiquez deux distances croissantes comprises dans la trace.");
    auto at = [&](double metres, bool start) {
        auto it = std::lower_bound(t.points.begin(), t.points.end(), metres,
                                   [](const Point &p, double x) { return p.metres < x; });
        if (it == t.points.end())
            return double(t.points.size() - 1);
        if (it->metres == metres || it == t.points.begin()) {
            if (start)
                while (it + 1 != t.points.end() && (it + 1)->metres == metres)
                    ++it;
            return double(it - t.points.begin());
        }
        auto prev = it - 1;
        return double(prev - t.points.begin()) + (metres - prev->metres) / (it->metres - prev->metres);
    };
    return checkedPortion(t, {at(from, true), at(to, false), {}});
}

Portion checkedPortion(const Track &t, Portion s) {
    if (t.airLine)
        throw Error("Ouvrez une trace GPX contenant une piste.");
    if (s.via.size() > 126)
        throw Error("La portion accepte au maximum 126 passages.");
    if (s.finish < s.start)
        std::swap(s.start, s.finish);
    auto a = tracePoint(t, s.start), b = tracePoint(t, s.finish);
    for (int i = int(s.start) + 1; i <= int(s.finish); ++i)
        if (t.points[i].newPart)
            throw Error("Les deux repères doivent appartenir au même tronçon de trace.");
    if (b.metres - a.metres < 1.)
        throw Error("Choisissez deux repères distincts sur la trace.");
    // Les étapes intermédiaires OsmAnd sont communes à deux tronçons. Garder
    // les deux occurrences lorsqu'une borne coïncide avec cette étape.
    for (int i : t.stops)
        if (i > 0 && i + 1 < int(t.points.size()) && t.points[i - 1].geo == t.points[i].geo) {
            if (s.start == i - 1)
                s.start = i;
            if (s.finish == i)
                s.finish = i - 1;
        }
    return s;
}

namespace {
void require(bool ok, const QString &message = "Structure du GPX incompatible avec cette modification.") {
    if (!ok)
        throw Error(message);
}
constexpr auto profileNs = "urn:offroad:qt:1";
constexpr auto osmandNs = "https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx";

QDomDocument document(const QByteArray &bytes) {
    QDomDocument result;
    // Le lecteur d'entrée refuse déjà les DTD. Conserver les préfixes des
    // extensions et l'arbre d'origine, y compris les wpt et les autres traces.
    require(bool(result.setContent(bytes)));
    return result;
}
QString prefixOf(const QDomElement &parent) {
    auto name = parent.tagName();
    return name.left(name.lastIndexOf(':') + 1);
}
bool isTag(const QDomElement &e, QStringView name) {
    return e.tagName().section(':', -1) == name;
}
std::vector<QDomElement> children(const QDomElement &e, QStringView name) {
    std::vector<QDomElement> result;
    for (auto el = e.firstChildElement(); !el.isNull(); el = el.nextSiblingElement())
        if (isTag(el, name))
            result.push_back(el);
    return result;
}
QDomElement child(const QDomElement &e, QStringView name) {
    for (auto el = e.firstChildElement(); !el.isNull(); el = el.nextSiblingElement())
        if (isTag(el, name))
            return el;
    return {};
}
QDomElement ensure(QDomElement parent, const QString &name, const QString &prefix) {
    auto existing = child(parent, name);
    if (!existing.isNull())
        return existing;
    auto node = parent.ownerDocument().createElement(prefix + name);
    parent.appendChild(node);
    return node;
}
QString declare(QDomElement root, QString key, QString uri) {
    while (root.hasAttribute("xmlns:" + key) && root.attribute("xmlns:" + key) != uri)
        key += "_";
    root.setAttribute("xmlns:" + key, uri);
    return key + ":";
}
void setContent(QDomElement node, QString value) {
    while (!node.firstChild().isNull())
        node.removeChild(node.firstChild());
    node.appendChild(node.ownerDocument().createTextNode(value));
}

struct Splice {
    int part = 0; // numéro de trkseg, y compris ceux vides
    int base = 0; // début du trkseg dans le tableau de points
    int oldSize = 0;
    double a = 0, b = 0;    // positions locales des deux bornes dans l'ancien trkseg
    int begin = 0, end = 0; // positions entières dans le nouveau trkseg
    int delta = 0;
    QDomElement section, route;
    bool indexed = false;
};
Splice locate(QDomElement root, const Portion &range) {
    Splice s;
    auto routes = children(root, u"rte");
    for (auto trk : children(root, u"trk")) {
        for (auto seg : children(trk, u"trkseg")) {
            int n = int(children(seg, u"trkpt").size());
            if (n >= 2 && range.start < s.base + n) {
                require(range.finish < s.base + n);
                s.section = seg;
                s.oldSize = n;
                s.a = range.start - s.base;
                s.b = range.finish - s.base;
                s.begin = int(std::ceil(s.a));
                if (s.part < int(routes.size()))
                    s.route = routes[s.part];
                for (auto r : children(s.route, u"rtept")) {
                    if (!child(child(r, u"extensions"), u"trkpt_idx").isNull())
                        s.indexed = true;
                }
                return s;
            }
            if (n >= 2)
                s.base += n;
            ++s.part;
        }
    }
    throw Error("Tronçon GPX introuvable.");
}

void joinEnds(Track &patch, const Point &first, const Point &last) {
    // Une borne choisie sur la trace reste fixe. Au-delà de 30 m, rejeter
    // la proposition au lieu de créer une traversée fictive.
    double left = distance(first.geo, patch.points.front().geo);
    double right = distance(last.geo, patch.points.back().geo);
    if (left > maxJoinGap || right > maxJoinGap)
        throw DistantJoin(left, right);
    auto connection = [](int start) {
        Segment s;
        s.from = start;
        s.to = start + 1;
        s.tags = {{"highway", "unmatched"}};
        s.turn = "OFFR";
        return s;
    };
    if (left <= 1.)
        patch.points.front() = first;
    else {
        patch.points.insert(patch.points.begin(), first);
        for (auto &s : patch.sections) {
            ++s.from;
            ++s.to;
        }
        for (auto &i : patch.stops)
            ++i;
        patch.stops.front() = 0;
        patch.sections.insert(patch.sections.begin(), connection(0));
    }
    if (right <= 1.)
        patch.points.back() = last;
    else {
        patch.sections.push_back(connection(int(patch.points.size()) - 1));
        patch.stops.back() = int(patch.points.size());
        patch.points.push_back(last);
    }
    patch.points.front().newPart = false;
    patch.points.front().metres = 0;
}

// Sans index de route, l'importeur mobile attend le recouvrement d'un point
// pour chaque paire de segments, y compris aux passages intermédiaires.
void shareViaPoints(Track &patch) {
    if (patch.stops.size() <= 2)
        return;
    for (int i = int(patch.stops.size()) - 2; i > 0; --i) {
        int n = patch.stops[i];
        require(n > 0 && n < int(patch.points.size()) && patch.points[n].geo == patch.points[n - 1].geo);
        patch.points.erase(patch.points.begin() + n);
        for (auto &s : patch.sections) {
            if (s.from >= n)
                --s.from;
            if (s.to >= n)
                --s.to;
        }
        for (size_t k = i; k < patch.stops.size(); ++k)
            --patch.stops[k];
    }
}
void replacePoints(Splice &s, const Track &patch) {
    auto list = children(s.section, u"trkpt");
    auto doc = s.section.ownerDocument();
    auto prefix = prefixOf(s.section);
    s.end = s.begin + int(patch.points.size()) - 1;
    s.delta = s.end - int(std::floor(s.b));
    // Conserver les sommets choisis eux-mêmes s'ils existent déjà. Ne fabriquer
    // ni date, ni capteur, ni mesure GPS sur la nouvelle géométrie.
    auto left = list.at(int(s.a));
    for (int i = int(s.a) + 1; i < int(std::ceil(s.b)); ++i)
        s.section.removeChild(list.at(i));
    int start = s.a == std::floor(s.a) ? 1 : 0;
    int limit = int(patch.points.size()) - (s.b == std::floor(s.b) ? 1 : 0);
    for (int i = start; i < limit; ++i) {
        auto &pt = patch.points[i];
        auto node = doc.createElement(prefix + "trkpt");
        node.setAttribute("lat", QString::number(pt.geo.lat, 'f', 7));
        node.setAttribute("lon", QString::number(pt.geo.lon, 'f', 7));
        if (std::isfinite(pt.height))
            setContent(ensure(node, "ele", prefix), QString::number(pt.height, 'f', 1));
        if (!s.indexed &&
            std::find(patch.stops.begin() + 1, patch.stops.end() - 1, i) != patch.stops.end() - 1)
            setContent(ensure(node, "name", prefix), "Passage");
        s.section.insertAfter(node, left);
        left = node;
    }
}

void adjustRoute(const Splice &s, const Track &patch, const QString &ns) {
    if (s.route.isNull())
        return;
    auto rte = s.route;
    QDomElement before;
    auto prefix = prefixOf(rte);
    for (auto r : children(rte, u"rtept")) {
        auto ext = child(r, u"extensions");
        auto field = child(ext, u"trkpt_idx");
        if (field.isNull())
            field = child(ext, u"offset");
        if (field.isNull())
            continue; // Les points sans lien explicite sont libres.
        bool ok;
        int idx = field.text().toInt(&ok);
        require(ok && idx >= 0 && idx < s.oldSize);
        if (s.indexed && s.a == 0 && s.b == s.oldSize - 1)
            setContent(ensure(ext, "profile", ns), mobileProfile(patch.mode));
        if (idx > s.a && idx < s.b)
            rte.removeChild(r);
        else if (idx >= s.b) {
            if (before.isNull())
                before = r;
            setContent(field, QString::number(idx + s.delta));
        }
    }
    if (!s.indexed)
        return;
    auto doc = rte.ownerDocument();
    for (size_t i = 1; i + 1 < patch.stops.size(); ++i) {
        int ix = patch.stops[i];
        auto p = patch.points[ix].geo;
        auto r = doc.createElement(prefix + "rtept");
        r.setAttribute("lat", QString::number(p.lat, 'f', 7));
        r.setAttribute("lon", QString::number(p.lon, 'f', 7));
        auto ext = ensure(r, "extensions", prefix);
        setContent(ensure(ext, "profile", ns), mobileProfile(patch.mode));
        setContent(ensure(ext, "trkpt_idx", ns), QString::number(ix + s.begin));
        if (!before.isNull())
            rte.insertBefore(r, before);
        else
            rte.appendChild(r);
    }
}

void removeTurn(QDomElement el) {
    for (auto key : {"turnType", "turnAngle", "turnLanes", "skipTurn"})
        el.removeAttribute(key);
}
void trimSegment(QDomElement el, const Track &t, const Segment &s, double from, double to, int newFrom) {
    int first = int(std::floor(from)), last = int(std::ceil(to));
    require(s.from <= first && last <= s.to && first < last);
    el.setAttribute("startTrkptIdx", newFrom);
    if (from == s.from && to == s.to)
        return;
    if (from > s.from)
        removeTurn(el);
    int sign = el.attribute("length").startsWith('-') ? -1 : 1;
    el.setAttribute("length", sign * (last - first + 1));
    if (el.hasAttribute("segmentTime")) {
        double old = t.points[s.to].metres - t.points[s.from].metres;
        double length = tracePoint(t, to).metres - tracePoint(t, from).metres;
        el.setAttribute("segmentTime", QString::number(old > 0 ? s.seconds * length / old : 0., 'f', 2));
    }
    for (auto key : {"pointTypes", "pointNames"}) {
        if (!el.hasAttribute(key))
            continue;
        auto tags = el.attribute(key).split(';');
        QStringList cut;
        for (int i = first; i <= last; ++i)
            cut << ((i < from || i > to) ? QString() : tags.value(i - s.from));
        while (!cut.empty() && cut.last().isEmpty())
            cut.removeLast();
        if (cut.empty())
            el.removeAttribute(key);
        else
            el.setAttribute(key, cut.join(';'));
    }
}

QString renumber(QString text, const std::vector<int> &ids) {
    auto points = text.split(';');
    for (auto &point : points) {
        if (point.isEmpty())
            continue;
        auto values = point.split(',');
        for (auto &v : values) {
            bool ok;
            int id = v.toInt(&ok);
            require(ok && id >= 0 && id < int(ids.size()));
            v = QString::number(ids[id]);
        }
        point = values.join(',');
    }
    return points.join(';');
}

// Conserver le dictionnaire, les instructions et les extensions des voies
// d'origine. Le détour apporte son propre dictionnaire, à remapper une fois.
void replaceSections(const Splice &s, const Track &base, const Track &patch, const QString &ns,
                     const QString &local) {
    auto doc = s.section.ownerDocument();
    auto ext = ensure(s.section, "extensions", prefixOf(s.section));
    auto routeNode = ensure(ext, "route", ns);
    auto dict = ensure(ext, "types", ns);
    auto original = children(routeNode, u"segment");
    auto types = children(dict, u"type");
    auto tagPrefix = types.empty() ? prefixOf(s.section) : prefixOf(types.front());
    auto segPrefix = original.empty() ? prefixOf(s.section) : prefixOf(original.front());
    QHash<QPair<QString, QString>, int> table;
    int count = 0;
    for (auto el : types)
        table.insert({el.attribute("t"), el.attribute("v")}, count++);
    auto rule = [&](QString tag, QString value) {
        auto key = qMakePair(tag, value);
        if (!table.contains(key)) {
            auto el = doc.createElement(tagPrefix + "type");
            el.setAttribute("t", tag);
            el.setAttribute("v", value);
            table.insert(key, count++);
            dict.appendChild(el);
        }
        return table.value(key);
    };
    auto additions = document(gpx(patch));
    auto patchExt = child(child(child(additions.documentElement(), u"trk"), u"trkseg"), u"extensions");
    std::vector<int> ids;
    for (auto e : children(child(patchExt, u"types"), u"type"))
        ids.push_back(rule(e.attribute("t"), e.attribute("v")));
    std::vector<QDomElement> left, right;
    int idx = 0;
    for (const auto &old : base.sections) {
        if (old.from < s.base || old.from >= s.base + s.oldSize)
            continue;
        require(idx < int(original.size()) && old.to < s.base + s.oldSize);
        auto node = original[idx++];
        int from = old.from - s.base, to = old.to - s.base;
        if (from < s.a) {
            auto el = node.cloneNode(true).toElement();
            trimSegment(el, base, old, old.from, s.base + std::min(s.a, double(to)), from);
            left.push_back(el);
        }
        if (to > s.b) {
            auto el = node.cloneNode(true).toElement();
            int pos = std::max(from, int(s.b)) + s.delta;
            trimSegment(el, base, old, s.base + std::max(s.b, double(from)), old.to, pos);
            if (pos == s.end)
                removeTurn(el);
            right.push_back(el);
        }
        routeNode.removeChild(node);
    }
    require(idx == int(original.size()));
    auto unmatched = [&](int from, int to) {
        if (from >= to)
            return;
        auto node = doc.createElement(segPrefix + "segment");
        node.setAttribute("id", 0);
        node.setAttribute("length", to - from + 1);
        node.setAttribute("startTrkptIdx", from);
        node.setAttribute("types", rule("highway", "unmatched"));
        routeNode.appendChild(node);
    };
    if (left.empty())
        unmatched(0, s.begin);
    for (auto el : left)
        routeNode.appendChild(el);
    for (auto el : children(child(patchExt, u"route"), u"segment")) {
        auto node = doc.importNode(el, true).toElement();
        node.setTagName(segPrefix + "segment");
        int idx = node.attribute("startTrkptIdx").toInt();
        node.setAttribute("startTrkptIdx", idx + s.begin);
        node.setAttribute(local + "profile", patch.mode);
        if (idx == 0 && s.begin > 0 && node.attribute("turnType") == "C")
            removeTurn(node);
        for (auto key : {"types", "names", "pointTypes", "pointNames"})
            if (node.hasAttribute(key))
                node.setAttribute(key, renumber(node.attribute(key), ids));
        routeNode.appendChild(node);
    }
    if (right.empty())
        unmatched(s.end, s.oldSize + s.delta - 1);
    for (auto el : right)
        routeNode.appendChild(el);
}

void updateBounds(QDomElement root, const Track &patch) {
    // Une enveloppe existante peut s'agrandir, même si d'autres pistes et des
    // points libres extérieurs figurent dans le même document.
    auto box = child(child(root, u"metadata"), u"bounds");
    if (box.isNull())
        box = child(root, u"bounds");
    if (box.isNull())
        return;
    for (auto key : {"minlat", "minlon", "maxlat", "maxlon"}) {
        bool ok;
        auto value = box.attribute(key).toDouble(&ok);
        if (!ok)
            continue;
        auto limit = value;
        for (auto &p : patch.points) {
            double coord = QByteArrayView(key).endsWith("lat") ? p.geo.lat : p.geo.lon;
            limit = QByteArrayView(key).startsWith("min") ? std::min(limit, coord) : std::max(limit, coord);
        }
        if (value != limit)
            box.setAttribute(key, QString::number(limit, 'f', 7));
    }
}
Track combine(QDomDocument &xml, Splice &s, const Track &t, Track &patch, const Stop &cancel) {
    patch.summarize(false);
    auto root = xml.documentElement();
    QString ns = declare(root, "osmand", osmandNs), local = declare(root, "offroad", profileNs);
    replacePoints(s, patch);
    adjustRoute(s, patch, ns);
    replaceSections(s, t, patch, ns, local);
    updateBounds(root, patch);
    if (s.a == 0 && s.b == s.oldSize - 1 && s.oldSize == int(t.points.size())) {
        auto keywords = child(child(root, u"metadata"), u"keywords");
        if (keywords.text() == "offroad-vtt" || keywords.text() == "offroad-enduro")
            setContent(keywords,
                       patch.mode == "vtt" || patch.mode == "enduro" ? "offroad-" + patch.mode : QString());
    }
    if (cancel && cancel())
        throw Error("Calcul annulé.");
    auto first = xml.firstChild();
    if (first.isProcessingInstruction() && first.nodeName() == "xml")
        first.setNodeValue("version=\"1.0\" encoding=\"UTF-8\"");
    QByteArray bytes = xml.toByteArray(-1);
    auto result = importGpx(bytes);
    require(int(result.points.size()) == int(t.points.size()) + s.delta);
    for (int i = 0; i < int(t.points.size()); ++i)
        if (i <= s.base + s.a || i >= s.base + s.b) {
            auto &old = t.points[i];
            auto &pt = result.points.at(i + (i >= s.base + s.b ? s.delta : 0));
            require(pt.geo == old.geo && pt.newPart == old.newPart,
                    "Échec du contrôle des points conservés.");
        }
    // OsmAnd reconstitue aussi les indices à partir des longueurs seules.
    // Les étapes intermédiaires sont les seuls points sans recouvrement.
    int next = s.base;
    auto elements = children(child(child(s.section, u"extensions"), u"route"), u"segment");
    size_t index = 0;
    bool refreshTurns = false;
    QSet<int> stops;
    for (int i : result.stops)
        if (i > s.base && i < s.base + s.oldSize + s.delta - 1)
            stops.insert(i);
    for (auto &r : result.sections)
        if (r.from >= s.base && r.from < s.base + s.oldSize + s.delta) {
            require(r.from == next, "Raccord incohérent dans les segments du GPX. Déplacez une borne.");
            auto el = elements.at(index++);
            // La direction d'arrivée change aux deux raccords. Ne pas conserver
            // d'anciennes flèches ni inventer de manœuvre sur un morceau non routé.
            if ((r.from == s.base + s.begin || r.from == s.base + s.end) && index >= 2) {
                size_t k = size_t(&r - result.sections.data());
                const auto &prior = result.sections[k - 1];
                if (prior.to == r.from && !view(r.tags).has("highway", "unmatched") &&
                    !view(prior.tags).has("highway", "unmatched")) {
                    result.updateTurn(k);
                    removeTurn(el);
                    if (!r.turn.isEmpty()) {
                        el.setAttribute("turnType", r.turn);
                        el.setAttribute("turnAngle", QString::number(r.angle, 'f', 2));
                    }
                    refreshTurns = true;
                }
            }
            next = r.to + (stops.contains(r.to + 1) ? 1 : 0);
        }
    require(next == s.base + s.oldSize + s.delta - 1,
            "La portion recalculée ne couvre pas toute la trace attendue.");
    if (refreshTurns)
        return importGpx(xml.toByteArray(-1));
    return result;
}
} // namespace

Track calculateDetour(const Atlas &maps, const Track &t, Portion selection, Options options,
                      const Stop &cancel, RoutingSession *session) {
    auto s = checkedPortion(t, std::move(selection));
    auto first = tracePoint(t, s.start), last = tracePoint(t, s.finish);
    std::vector<Geo> stops;
    stops.reserve(s.via.size() + 2);
    stops.push_back(first.geo);
    stops.insert(stops.end(), s.via.begin(), s.via.end());
    stops.push_back(last.geo);
    if (distance(first.geo, last.geo) < 1 && s.via.empty())
        throw Error("Pour refaire une boucle, ajoutez au moins un passage sur la carte.");
    auto replacement = session ? session->calculate(stops, cancel) : route(maps, stops, options, cancel);
    joinEnds(replacement, first, last);
    if (cancel && cancel())
        throw Error("Calcul annulé.");
    replacement.summarize(false);
    return replacement;
}

Replacement spliceDetour(const Track &t, Portion selection, Track replacement, const Stop &cancel) {
    auto s = checkedPortion(t, std::move(selection));
    require(replacement.points.size() >= 2 && replacement.stops.size() == s.via.size() + 2 &&
                replacement.points.front().geo == tracePoint(t, s.start).geo &&
                replacement.points.back().geo == tracePoint(t, s.finish).geo,
            "Le détour ne correspond plus à la portion sélectionnée.");
    if (cancel && cancel())
        throw Error("Calcul annulé.");
    auto xml = document(gpx(t, GpxPrecision::Editing));
    auto splice = locate(xml.documentElement(), s);
    // Garder le détour routé intact pour pouvoir le réappliquer dans l'historique.
    // Les points intermédiaires ne sont fusionnés que dans la copie destinée au XML.
    Track encoded;
    if (!splice.indexed && replacement.stops.size() > 2) {
        encoded = replacement;
        shareViaPoints(encoded);
    }
    auto &patch = encoded.empty() ? replacement : encoded;
    auto updated = combine(xml, splice, t, patch, cancel);
    // Les alertes liées au geste ne sont pas des balises GPX. Conserver
    // celles des tronçons qui subsistent, y compris si un tronçon est coupé
    // en deux. Une retouche indépendante ne doit pas masquer une alerte.
    if (!t.reviewClasses.empty() || !patch.reviewClasses.empty()) {
        QHash<int, QString> reviews;
        for (const auto &section : t.sections) {
            if (section.review.isEmpty())
                continue;
            if (section.from < s.start)
                reviews.insert(section.from, section.review);
            if (section.to > s.finish)
                reviews.insert(std::max(section.from, int(s.finish)) + splice.delta, section.review);
        }
        for (const auto &section : patch.sections)
            if (!section.review.isEmpty())
                reviews.insert(splice.base + splice.begin + section.from, section.review);
        for (auto &section : updated.sections) {
            section.review = reviews.value(section.from);
            if (!section.review.isEmpty() && !updated.reviewClasses.contains(section.review))
                updated.reviewClasses << section.review;
        }
    }
    // Conserver les écarts entre les repères choisis et les points projetés
    // d'un trajet créé dans la fenêtre, même après l'insertion d'un passage.
    if (t.offsets.size() == t.stops.size()) {
        updated.offsets.resize(updated.stops.size());
        for (size_t i = 0; i < t.stops.size(); ++i) {
            int p = t.stops[i];
            if (p > s.start && p < s.finish)
                continue;
            if (p >= s.finish)
                p += splice.delta;
            auto at = std::find(updated.stops.begin(), updated.stops.end(), p);
            if (at != updated.stops.end())
                updated.offsets[at - updated.stops.begin()] = t.offsets[i];
        }
    }
    return {std::move(updated), std::move(replacement), splice.delta};
}

Replacement reroute(const Atlas &maps, const Track &t, Portion selection, Options options,
                    const Stop &cancel) {
    auto replacement = calculateDetour(maps, t, selection, options, cancel);
    return spliceDetour(t, std::move(selection), std::move(replacement), cancel);
}
} // namespace offroad
