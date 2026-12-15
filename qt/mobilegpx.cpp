// SPDX-License-Identifier: GPL-3.0-or-later
#include "gpxdom.h"
#include <QSet>

namespace offroad {
namespace {
using namespace gpxdom;
QString routeType(const Track &t, const Segment &s) {
    if (s.straight)
        return "default";
    auto value = mobileProfile(s.mode.isEmpty() ? t.mode : s.mode);
    return value.isEmpty() ? "default" : value;
}
} // namespace

QByteArray mobileGpx(const Track &t) {
    auto bytes = gpx(t);
    if (!t.geometryEdited || t.sections.empty() || t.airLine)
        return bytes;
    // L'éditeur d'OsmAnd découpe le parcours selon les rtept. Les deux
    // étapes encadrant un changement de profil ont chacune leur extrémité.
    // N'ajouter les points de jonction qu'à l'export, sans perturber les
    // mesures, les numéros de sélection ou les commandes de l'historique.
    auto xml = document(bytes);
    auto root = xml.documentElement();
    auto routes = children(root, u"rte");
    auto tracks = children(root, u"trk");
    auto ns = declare(root, "osmand", osmandNs);
    auto prefix = prefixOf(root);
    int ordinal = 0, base = 0;
    size_t section = 0;
    bool changed = false;
    for (auto group : tracks)
        for (auto part : children(group, u"trkseg")) {
            int position = ordinal++;
            auto vertices = children(part, u"trkpt");
            int count = int(vertices.size());
            if (count < 2) {
                base += count;
                continue;
            }
            int offset = base;
            base += count;
            auto legs = children(child(child(part, u"extensions"), u"route"), u"segment");
            if (legs.empty())
                continue;
            require(section + legs.size() <= t.sections.size());
            QMap<int, QString> modes;
            QSet<int> doubles;
            for (size_t j = 0; j < legs.size(); ++j) {
                const auto &s = t.sections.at(section + j);
                int i = s.from - offset;
                auto mode = routeType(t, s);
                require(i >= 0 && s.to < offset + count);
                if (!j || mode != routeType(t, t.sections[section + j - 1])) {
                    modes[i] = mode;
                    if (j && i > 0 && s.from == t.sections[section + j - 1].to)
                        doubles.insert(i);
                }
                if (j && s.from == t.sections[section + j - 1].to + 1)
                    modes[i] = mode;
            }
            size_t first = section;
            section += legs.size();
            bool mixed = modes.size() > 1;
            if (!mixed && position < int(routes.size()) && !t.sections[first].straight)
                continue;
            if (!modes.contains(0))
                continue;
            bool indexed = false;
            QMap<int, QDomElement> existing;
            std::vector<std::pair<int, QDomElement>> offsets;
            if (position < int(routes.size())) {
                for (auto guide : children(routes[position], u"rtept")) {
                    auto ext = child(guide, u"extensions");
                    auto index = child(ext, u"trkpt_idx");
                    if (!index.isNull()) {
                        existing[index.text().toInt()] = guide;
                        indexed = true;
                    } else if (auto field = child(ext, u"offset"); !field.isNull())
                        offsets.emplace_back(field.text().toInt(), field);
                }
            }
            if (doubles.empty() && indexed) {
                bool correct = true;
                for (auto it = modes.cbegin(); it != modes.cend(); ++it) {
                    auto ext = child(existing.value(it.key()), u"extensions");
                    if (child(ext, u"profile").text() != it.value()) {
                        correct = false;
                        break;
                    }
                }
                if (correct)
                    continue;
            }
            while (int(routes.size()) <= position) {
                auto r = xml.createElement(prefix + "rte");
                root.insertBefore(r, tracks.front());
                routes.push_back(r);
            }
            auto route = routes[position];
            modes[count - 1] = routeType(t, t.sections[section - 1]);
            std::vector<int> shift(count);
            int delta = 0;
            for (int i = 0; i < count; ++i) {
                if (doubles.contains(i) && !existing.contains(i)) {
                    auto vertex = xml.createElement(prefix + "trkpt");
                    for (auto key : {"lat", "lon"})
                        vertex.setAttribute(key, vertices[i].attribute(key));
                    auto h = child(vertices[i], u"ele");
                    if (!h.isNull())
                        vertex.appendChild(h.cloneNode(true));
                    part.insertBefore(vertex, vertices[i]);
                    ++delta;
                }
                shift[i] = delta;
            }
            for (size_t j = 0; j < legs.size(); ++j) {
                int from = t.sections[first + j].from - offset;
                legs[j].setAttribute("startTrkptIdx", from + shift.at(from));
            }
            for (auto &[idx, field] : offsets)
                setContent(field, QString::number(idx + shift.at(idx)));
            for (auto it = existing.cbegin(); it != existing.cend(); ++it) {
                route.removeChild(it.value());
                if (!modes.contains(it.key()))
                    modes[it.key()] = std::prev(modes.upperBound(it.key())).value();
            }
            for (auto it = modes.cbegin(); it != modes.cend(); ++it) {
                int index = it.key();
                auto pt = existing.value(index);
                if (pt.isNull()) {
                    pt = xml.createElement(prefix + "rtept");
                    for (auto key : {"lat", "lon"})
                        pt.setAttribute(key, vertices.at(index).attribute(key));
                    auto name = child(vertices[index], u"name");
                    if (!name.isNull())
                        pt.appendChild(name.cloneNode(true));
                }
                auto ext = ensure(pt, "extensions", prefix);
                setContent(ensure(ext, "profile", ns), it.value());
                setContent(ensure(ext, "trkpt_idx", ns), QString::number(index + shift.at(index)));
                route.appendChild(pt);
            }
            changed = true;
        }
    if (!changed)
        return bytes;
    auto out = xml.toByteArray(-1);
    auto check = importGpx(out);
    require(check.sections.size() == t.sections.size() && check.marks == t.marks &&
                std::abs(check.length() - t.length()) < .01,
            "Profil ou géométrie incohérents à l’export.");
    for (size_t i = 0; i < t.sections.size(); ++i) {
        const auto &src = t.sections[i], &dst = check.sections[i];
        require(t.points[src.from].geo == check.points[dst.from].geo &&
                    t.points[src.to].geo == check.points[dst.to].geo,
                "Décalage des points du guidage à l’export.");
    }
    return out;
}
} // namespace offroad
