// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "history.h"
#include "tracepaint.h"
#include "trackrouting.h"

namespace offroad {
struct Project {
    EditHistory history;
    std::optional<EditorProposal> preview;
    QHash<QString, TrailRules> profiles;
    std::vector<WayExclusion> exclusions;
    QStringList sources;
    Geo center;
    double zoom = 14., graphFraction = .19;
    TraceColor coloring = TraceColor::Normal;
    bool editing = false, showHistory = false, compare = false, portion = false;
    bool vertices = true, marks = true;
};
bool isProject(const QString &path);
void saveProject(const QString &path, Project project, const Stop &cancel = {});
Project readProject(const QString &path, const Stop &cancel = {});
} // namespace offroad
