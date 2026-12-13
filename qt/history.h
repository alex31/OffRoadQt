// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "liveroute.h"
#include <QSet>

namespace offroad {
struct Destination {
    Geo point;
    QString name;
    bool operator==(const Destination &) const = default;
};
struct Plan {
    std::vector<Destination> points;
    bool loop = false, arrivalFirst = false;
    Options options;
    std::vector<Geo> coordinates(bool close = false) const;
    bool operator==(const Plan &) const = default;
};
struct Calculation {
    Journey track;
    QString error;
    Journey detour = {};
    int shift = 0;
};
struct Snapshot {
    Plan plan;
    Journey track;
    QStringList notes;
    QString source;
    bool retained = false, detached = false, modified = false;
    int scroll = 0;
};

Plan tracePlan(const Track &track);
Snapshot afterDetour(const Snapshot &before, const Portion &portion, Journey updated, int shift,
                     const Options &options);

struct DraftState {
    Portion selection;
    Options options;
    Calculation proposal;
};
struct Draft {
    DraftState state;
    std::vector<DraftState> previous, next;
};

// Les bornes sont exprimées dans la trace juste avant l'opération. Le décalage
// est celui de la fusion GPX (il inclut les éventuels doublons aux étapes).
struct TraceEdit {
    Portion part;
    Journey detour;
    int shift;
};
// L'identifiant d'une étape est indépendant de sa position dans le plan.
using WaypointId = std::pair<int, int>; // modification créatrice, rang créé
struct WaypointEdit {
    enum Operation { Add, Move, Remove } operation;
    WaypointId target;
    Destination value;
};
struct HistoryEntry {
    enum Kind { Initial, Local, Waypoint, PlanChange, CalculationResult, Clear, Settings, Notes };
    Kind kind = Initial;
    int id = 0;
    QString title, detail;
    std::vector<int> parents;
    Snapshot state;
    std::optional<TraceEdit> patch;
    bool derivedTrack = false;
    std::vector<WaypointId> waypoints;
    std::optional<WaypointEdit> waypoint;
    QMap<int, QString> noteChanges;
    std::shared_ptr<Draft> draft;
};

// Un historique par parcours ouvert. Les commandes de suppression sont
// réversibles, sans recréer les parcours supprimés dans la liste active.
class EditHistory {
    struct Line {
        std::vector<HistoryEntry> steps;
        int cursor = 0;
    };
    struct Switch {
        Line other;
        int at;
    };
    struct Document {
        QString name;
        Line line;
        std::vector<Switch> removed, restored;
        int serial = 0;
    };
    std::vector<Document> documents;
    qsizetype cacheLimit;
    int active = 0;
    Document &doc() { return documents.at(active); }
    const Document &doc() const { return documents.at(active); }
    void append(HistoryEntry entry);
    void compact();

  public:
    explicit EditHistory(qsizetype cacheBytes = 128 * 1024 * 1024);
    void open(Snapshot state, const QString &name);
    int document() const { return active; }
    QStringList names() const;
    void selectDocument(int index, const Stop &cancel = {});
    int cursor() const { return doc().line.cursor; }
    const std::vector<HistoryEntry> &entries() const { return doc().line.steps; }
    HistoryEntry &current() { return doc().line.steps.at(cursor()); }
    const HistoryEntry &current() const { return entries().at(cursor()); }
    void sync(Snapshot state);
    void record(Snapshot state, HistoryEntry::Kind kind, const QString &title, QString detail = {});
    void recordDetour(Snapshot state, TraceEdit edit, bool dragged);
    bool canMove(bool back) const;
    bool isRemoval(bool back) const;
    bool needsReplayForMove(bool back) const;
    bool needsReplayForJump(int row, bool document) const;
    void move(bool back, const Stop &cancel = {});
    void jump(int row, const Stop &cancel = {});
    QSet<int> affected(int row) const;
    std::optional<Portion> visiblePart(int row) const;
    QStringList otherUnsaved() const;
    void erase(int row, const Stop &cancel = {});
};
} // namespace offroad
