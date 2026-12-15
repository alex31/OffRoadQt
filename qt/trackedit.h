// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "track.h"

namespace offroad {
struct TracePart {
    int first, last;
    bool operator==(const TracePart &) const = default;
    int count() const { return last - first + 1; }
    double length(const Track &t) const { return t.points[last].metres - t.points[first].metres; }
};
using Ranges = std::vector<TracePart>;
enum class SelectionOp { Replace, Add, Subtract };
Ranges selectRanges(const Track &track, Ranges prior, Ranges added, SelectionOp operation);
Ranges pointsInBox(const Track &track, const Bounds &bounds);
Ranges complement(const Track &track, const Ranges &ranges);
bool withinRanges(const Ranges &ranges, int index);
std::vector<TracePart> traceParts(const Track &t);
TracePart partAt(const Track &t, int index);
struct TraceSection {
    int first, last, part;
    QString mode;
};
std::vector<TraceSection> traceSections(const Track &t);
std::vector<int> routePassages(const Track &track);
TracePart passageBounds(const Track &track, int passage, std::optional<TracePart> bounds = {});
std::vector<int> traceControls(const Track &t);
std::vector<int> visitOrder(const Track &track, std::vector<int> indices, const Stop &cancel = {});

struct GpsFilter {
    double spacing = 0;
    std::optional<double> minHeight, maxHeight, minKmh, maxKmh, maxHdop;
    bool keepEnds = true;
    bool keepNamed = true;
};

struct TraceCommand {
    enum Type {
        InsertBefore,
        InsertAfter,
        Move,
        Remove,
        Reorder,
        TrimBefore,
        TrimAfter,
        SplitBefore,
        SplitAfter,
        Join,
        Reverse,
        ReversePart,
        RemovePart,
        ReorderPart,
        NewPart,
        Append,
        SetStart,
        CloseLoop,
        Filter,
        FillAltitude,
        Rename,
        AddMark,
        MoveMark,
        ChangeMark,
        RemoveMark,
        ReplacePart,
        InsertPartBefore,
        InsertPartAfter,
        Extract,
        ReorderRange,
        RemoveSection,
        GroupMarks,
        SortMarks,
        ClearMarks,
        PointDetails,
        ExtractRanges,
        RemoveRanges,
        LeaveGaps,
        PasteBefore,
        PasteAfter,
        ReplaceRanges,
        PasteParts,
        TerrainHeight,
        CollapseDetour,
        ImposePassage,
        ReleasePassage
    };
    Type type;
    int point = 0;
    int target = -1;
    std::vector<Geo> positions;
    QStringList names;
    std::vector<int> order;
    QString name, description, activity;
    TrackMark mark;
    std::optional<QString> group;
    GpsFilter filter;
    std::shared_ptr<const Track> other;
    std::vector<double> heights;
    std::vector<int> terrainSteps;
    Ranges ranges;
    bool clipboardOnly = false;
    explicit TraceCommand(Type t, int at = 0, int to = -1) : type(t), point(at), target(to) {}
};

struct TrackChange {
    Track track;
    std::vector<int> oldToNew;
    int selected = -1;
    int affected = 0;
};

TrackChange editTrack(const Track &base, const TraceCommand &action, const Stop &cancel = {});
Track directTrack(const std::vector<Geo> &points, const QString &name = "Nouvelle trace");
Track simplifiedTrack(const Track &track);
Track retainTrackDetails(const Track &source, Track recalculated);
} // namespace offroad
