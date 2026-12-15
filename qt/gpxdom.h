// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"
#include <QDomDocument>

namespace offroad::gpxdom {
inline constexpr auto garminNs = "http://www.garmin.com/xmlschemas/GpxExtensions/v3";
inline constexpr auto profileNs = "urn:offroad:qt:1";
inline constexpr auto osmandNs = "https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx";

void require(bool ok, const QString &message = "Structure du GPX incompatible avec cette modification.");
QDomDocument document(const QByteArray &bytes);
QString prefixOf(const QDomElement &parent);
bool isTag(const QDomElement &e, QStringView name);
std::vector<QDomElement> children(const QDomElement &e, QStringView name);
QDomElement child(const QDomElement &e, QStringView name);
QDomElement ensure(QDomElement parent, const QString &name, const QString &prefix);
QString declare(QDomElement root, QString key, QString uri);
void setContent(QDomElement node, QString value);
void removeTurn(QDomElement el);
void trimSegment(QDomElement el, const Track &t, const Segment &s, double from, double to, int newFrom);
QString renumber(QString text, const std::vector<int> &ids);
} // namespace offroad::gpxdom
