// SPDX-License-Identifier: GPL-3.0-or-later
#include "gpxdom.h"
#include "portion.h"

namespace offroad::gpxdom {
void require(bool ok, const QString &message) {
    if (!ok)
        throw Error(message);
}
QDomDocument document(const QByteArray &bytes) {
    QDomDocument result;
    // Le lecteur d'entrée refuse déjà les DTD. Conserver les préfixes des
    // extensions et l'arbre d'origine, y compris les wpt et les autres traces.
    require(bool(result.setContent(bytes)));
    // Certains anciens exports Wikiloc emploient gpxx:TrackExtension
    // sans déclaration. Réparer la copie de travail, jamais le fichier lu.
    if (bytes.contains("<gpxx:") && !bytes.contains("xmlns:gpxx"))
        result.documentElement().setAttribute("xmlns:gpxx", garminNs);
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

} // namespace offroad::gpxdom
