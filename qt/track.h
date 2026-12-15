// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "profile.h"
#include <QMap>
#include <optional>

namespace offroad {
struct Point {
    Geo geo;
    double height = missing, metres = 0;
    bool newPart = false;
    qint64 timeMs = -1;
    double speed = missing, hdop = missing;
    quint8 terrainStep = 0;
    // 0 suit le GPX, 1 impose le passage, -1 libère une étape OsmAnd
    // sans défaire la jonction ou changer la géométrie d'origine.
    qint8 passage = 0;
    bool routeJoin = false;
};
enum class Surface { Unknown, Paved, Dirt };
struct Segment {
    int from = 0, to = 0;
    quint64 id = 0;
    double seconds = 0, angle = 0;
    QString turn, name, ref, mode;
    QString review; // catégorie imposée pour ce segment, dans la session
    bool straight = false;
    Rules tags;
    QMap<int, Rules> points;
};
struct Cue {
    int point = 0;
    QString turn, text, detail;
    bool warning = false;
};
struct TrackMark {
    Geo point;
    QString name, description, category, color, icon, comment, address, shape, time;
    bool hidden = false;
    bool operator==(const TrackMark &) const = default;
};
struct Track {
    QString name, mode, description, activity;
    std::vector<TrackMark> marks;
    // Pour un détour calculé seulement : indices des relevés GPS recopiés
    // depuis le tronçon source, relatifs à la première borne.
    QMap<int, int> originalSamples;
    std::vector<Point> points;
    std::vector<Segment> sections;
    std::vector<int> stops;
    std::vector<double> offsets;
    std::vector<Cue> cues;
    QMap<int, QString> annotations, importedTurns;
    QByteArray original;
    double up = 0, down = 0, withAltitude = 0, seconds = 0;
    double paved = 0, dirt = 0, tracks = 0, trails = 0, uncertain = 0;
    double privateMetres = 0;
    bool privatePoint = false;
    QStringList reviewClasses;
    bool hasPrivateAccess() const { return privateMetres > 0 || privatePoint; }
    QString privateWarning() const;
    int fords = 0;
    bool airLine = false, mixedProfiles = false, partialRouting = false;
    bool geometryEdited = false;
    bool empty() const { return points.empty(); }
    double length() const { return points.empty() ? 0 : points.back().metres; }
    void summarize(bool createTurns);
    void updateTurn(size_t section);
    QString warning() const;
};
Tags view(const Rules &tags);
Surface surface(const Tags &tags);
QString surfaceLabel(const Tags &tags);
QString sign(const QString &turn);
double recordedKmh(const Track &track, int point);
QString activityFor(const QString &mode);
bool isGpxFile(const QString &path);
enum class GpxPrecision { Export, Editing };
QByteArray gpx(const Track &track, GpxPrecision precision = GpxPrecision::Export);
QByteArray mobileGpx(const Track &track);
Track importGpx(const QByteArray &data);
inline constexpr double maxJoinGap = 30.;
// Un échec localisé permet à l'adaptation d'abandonner un point de
// guidage facultatif sans jamais relâcher les règles de circulation.
struct RouteFailure : Error {
    size_t index;
    bool incoming;
    RouteFailure(size_t at, bool leg, const QString &msg) : Error(msg), index(at), incoming(leg) {}
};
using RouteBias = std::function<double(XY)>;
struct DragRouting {
    size_t via;
    double pickRadius;
    double tolerance;
};
struct DistantJoin : Error {
    double first, last;
    DistantJoin(double first, double last);
    QString automaticMessage() const;
};
// Un seul calcul à la fois pour un glissement donné. Les fichiers restent
// mappés tant que cette session ou son dernier calcul existe.
class RoutingSession {
    struct Data;
    Maps maps;
    Options options;
    std::unique_ptr<Data> data;
    std::optional<DragRouting> drag;

  public:
    RoutingSession(Maps files, Options settings, std::optional<DragRouting> gesture = {});
    ~RoutingSession();
    // Réserver cette session à des circuits fermés sur le même réseau.
    void prepareLoop(Bounds area, Geo start, double span, const Stop &cancel = {});
    Track calculate(const std::vector<Geo> &stops, const Stop &cancel = {}, RouteBias bias = {});
    double joinGap(Geo candidate, Geo neighbour, bool first, const Stop &cancel);
    // Projections de remplacement pour l'adaptation complète seulement.
    std::vector<Geo> projections(Geo at, const Stop &cancel);
};
Track route(const Atlas &atlas, const std::vector<Geo> &stops, const Options &options,
            const Stop &cancel = {});
} // namespace offroad
