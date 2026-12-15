// SPDX-License-Identifier: GPL-3.0-or-later
#include "history.h"
#include <algorithm>
#include <map>

namespace offroad {
namespace {
// Les jonctions techniques du GPX peuvent rester nécessaires au guidage
// mobile alors que l’utilisateur a libéré leur contrainte de parcours.
std::vector<int> planIndices(const Track &t) {
    if (t.airLine || t.points.size() < 2)
        return t.stops;
    auto ids = routePassages(t);
    ids.insert(ids.begin(), 0);
    ids.push_back(int(t.points.size()) - 1);
    return ids;
}
} // namespace
Plan tracePlan(const Track &track) {
    Plan plan;
    if (modes.contains(track.mode))
        plan.options.mode = track.mode;
    if (auto ids = planIndices(track); ids.size() <= 128) {
        for (auto i : ids)
            plan.points.push_back({track.points.at(i).geo, track.annotations.value(i)});
        if (plan.points.size() > 2 && distance(plan.points.front().point, plan.points.back().point) < 2) {
            plan.loop = true;
            plan.points.pop_back();
        }
    }
    return plan;
}

namespace {
void applyNotes(Snapshot &s, const QMap<int, QString> &changes) {
    if (changes.empty() || !s.track)
        return;
    s.notes.resize(s.track->cues.size());
    for (int i = 0; i < s.notes.size(); ++i) {
        auto it = changes.constFind(s.track->cues[i].point);
        if (it != changes.cend())
            s.notes[i] = it.value();
    }
}
} // namespace

Snapshot afterDetour(const Snapshot &before, const Portion &part, Journey updated, int shift,
                     const Options &options) {
    Snapshot out;
    out.track = std::move(updated);
    out.source = before.source;
    out.retained = out.modified = true;
    out.plan = tracePlan(*out.track);
    out.plan.options = options;
    const auto &old = *before.track;
    auto mapped = [&](int n) {
        if (n <= part.start)
            return n;
        return n >= part.finish ? n + shift : -1;
    };
    QMap<int, QString> saved;
    for (int i = 0; i < before.notes.size() && i < int(old.cues.size()); ++i) {
        int n = mapped(old.cues[i].point);
        if (n >= 0 && !before.notes[i].isEmpty())
            saved[n] = before.notes[i];
    }
    applyNotes(out, saved);
    if (!before.detached) {
        QMap<int, Destination> fixed;
        auto oldIndices = planIndices(old), newIndices = planIndices(*out.track);
        for (size_t i = 0; i < before.plan.points.size() && i < oldIndices.size(); ++i) {
            int n = mapped(oldIndices[i]);
            if (n >= 0)
                fixed[n] = before.plan.points[i];
        }
        for (size_t i = 0; i < out.plan.points.size(); ++i) {
            auto it = fixed.constFind(newIndices[i]);
            if (it != fixed.cend())
                out.plan.points[i] = it.value();
        }
    }
    return out;
}

Snapshot afterTraceChange(const Snapshot &old, Journey track, const std::vector<int> &mapping) {
    auto &trip = old.track;
    Snapshot next;
    next.track = track;
    next.plan = tracePlan(*track);
    next.plan.options = old.plan.options;
    next.retained = next.modified = true;
    next.source = old.source;
    auto mapped = [&](int i) { return i >= 0 && i < int(mapping.size()) ? mapping[i] : -1; };
    if (trip) {
        auto &t = *track;
        QMap<int, QString> saved;
        for (int i = 0; i < old.notes.size() && i < int(trip->cues.size()); ++i) {
            int n = mapped(trip->cues[i].point);
            if (n >= 0 && !old.notes[i].isEmpty())
                saved[n] = old.notes[i];
        }
        if (!saved.empty()) {
            next.notes.resize(t.cues.size());
            for (int i = 0; i < next.notes.size(); ++i)
                next.notes[i] = saved.value(t.cues[i].point);
        }
        auto previous = planIndices(*trip), current = planIndices(t);
        for (size_t i = 0; i < previous.size() && i < old.plan.points.size(); ++i) {
            int n = mapped(previous[i]);
            if (n < 0 || trip->points[previous[i]].geo != t.points[n].geo)
                continue;
            auto where = std::find(current.begin(), current.end(), n);
            if (size_t(where - current.begin()) < next.plan.points.size())
                next.plan.points[where - current.begin()] = old.plan.points[i];
        }
    }
    return next;
}

namespace {
using Entries = std::vector<HistoryEntry>;

// Les dépendances portent sur les arêtes du GPX, pas sur les coordonnées
// géographiques. Deux passages au même carrefour peuvent être indépendants.
// Une borne fractionnaire scinde une arête, qui appartient alors à la retouche.
struct Edges {
    int begin, end; // intervalle semi-ouvert
    bool touches(Edges other) const { return begin < other.end && end > other.begin; }
    void move(int delta) {
        begin += delta;
        end += delta;
    }
};
Edges inputOf(const TraceEdit &edit) {
    return {int(std::floor(edit.part.start)), int(std::ceil(edit.part.finish))};
}
Edges outputOf(const TraceEdit &edit) {
    auto range = inputOf(edit);
    range.end += edit.shift;
    return range;
}

bool global(const HistoryEntry &e) {
    return e.kind == HistoryEntry::Structure || e.kind == HistoryEntry::PlanChange ||
           e.kind == HistoryEntry::CalculationResult || e.kind == HistoryEntry::Clear;
}
bool freeMark(TraceCommand::Type type) {
    using C = TraceCommand;
    return type == C::AddMark || type == C::ChangeMark || type == C::MoveMark || type == C::RemoveMark;
}

void assignMarks(HistoryEntry &step, const HistoryEntry *previous) {
    auto count = step.state.track ? step.state.track->marks.size() : 0;
    step.markIds = previous ? previous->markIds : std::vector<WaypointId>{};
    if (step.kind == HistoryEntry::Mark && step.action) {
        if (step.markTarget) {
            auto where = std::find(step.markIds.begin(), step.markIds.end(), *step.markTarget);
            if (where == step.markIds.end())
                throw Error("Le repère à modifier est introuvable.");
            if (step.action->type == TraceCommand::RemoveMark)
                step.markIds.erase(where);
            else
                *where = {step.id, 0};
        }
    } else if (count != step.markIds.size() ||
               (step.action && (step.action->type == TraceCommand::SortMarks ||
                                step.action->type == TraceCommand::GroupMarks)))
        step.markIds.clear();
    while (step.markIds.size() < count)
        step.markIds.emplace_back(step.id, int(step.markIds.size()));
}

// Une modification isolée d'une étape peut être rejouée. Une inversion,
// le changement de rôle du départ ou de l'arrivée et une boucle concernent
// en revanche le plan entier.
std::optional<WaypointEdit> pointChange(const HistoryEntry &previous, const Plan &after) {
    const auto &before = previous.state.plan;
    const auto &a = before.points, &b = after.points;
    if (before.loop != after.loop || before.arrivalFirst != after.arrivalFirst || a.size() < 2 ||
        b.size() < 2 || previous.waypoints.size() != a.size())
        return {};
    if (b.size() == a.size() + 1) {
        int i = int(a.size()) - (before.loop ? 0 : 1);
        auto copy = b;
        copy.erase(copy.begin() + i);
        if (copy == a)
            return WaypointEdit{WaypointEdit::Add, {}, b[i]};
    } else if (a.size() == b.size() + 1) {
        for (size_t i = 1; i < a.size() - (before.loop ? 0 : 1); ++i) {
            auto copy = a;
            copy.erase(copy.begin() + i);
            if (copy == b) {
                if (a[i] == a[i - 1] || (i + 1 < a.size() && a[i] == a[i + 1]))
                    return {};
                return WaypointEdit{WaypointEdit::Remove, previous.waypoints[i], a[i]};
            }
        }
    } else if (a.size() == b.size()) {
        std::optional<WaypointEdit> result;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i] != b[i]) {
                if (result)
                    return {};
                result = WaypointEdit{WaypointEdit::Move, previous.waypoints[i], b[i]};
            }
        return result;
    }
    return {};
}

void applyPoint(HistoryEntry &step, const HistoryEntry &previous) {
    auto plan = previous.state.plan;
    step.waypoints = previous.waypoints;
    const auto &operation = *step.waypoint;
    auto &keys = step.waypoints;
    if (operation.operation == WaypointEdit::Add) {
        if (plan.points.size() >= 128 || plan.points.size() < 2)
            throw Error("Le nombre d’étapes est incompatible avec cette suppression.");
        int i = int(plan.points.size()) - (plan.loop ? 0 : 1);
        keys.insert(keys.begin() + i, WaypointId{step.id, 0});
        plan.points.insert(plan.points.begin() + i, operation.value);
    } else {
        auto where = std::find(keys.begin(), keys.end(), operation.target);
        if (where == keys.end())
            throw Error("Une étape nécessaire à la modification a disparu.");
        int i = where - keys.begin();
        if (operation.operation == WaypointEdit::Remove) {
            keys.erase(where);
            plan.points.erase(plan.points.begin() + i);
        } else {
            *where = {step.id, 0};
            plan.points[i] = operation.value;
        }
    }
    if (previous.state.retained && previous.state.track) {
        step.state = previous.state;
        step.state.detached = true;
    } else
        step.state = {};
    step.state.plan = std::move(plan);
}

void assignWaypoints(HistoryEntry &step, const HistoryEntry *previous) {
    auto count = step.state.plan.points.size();
    assignMarks(step, previous);
    if (previous && (step.kind == HistoryEntry::Notes || step.kind == HistoryEntry::Settings ||
                     step.kind == HistoryEntry::Mark)) {
        step.waypoints = previous->waypoints;
        return;
    }
    if (previous && step.waypoint) {
        applyPoint(step, *previous);
        return;
    }
    std::map<int, WaypointId> retained;
    if (step.patch && previous && !previous->state.detached && previous->state.track) {
        const auto stops = planIndices(*previous->state.track);
        const auto &edit = *step.patch;
        for (size_t i = 0; i < stops.size() && i < previous->waypoints.size(); ++i) {
            if (stops[i] <= edit.part.start)
                retained[stops[i]] = previous->waypoints[i];
            else if (stops[i] >= edit.part.finish)
                retained[stops[i] + edit.shift] = previous->waypoints[i];
        }
    }
    step.waypoints.clear();
    int created = 0;
    auto current = step.patch && step.state.track ? planIndices(*step.state.track) : std::vector<int>{};
    for (size_t i = 0; i < count; ++i) {
        if (i < current.size()) {
            auto it = retained.find(current[i]);
            if (it != retained.end()) {
                step.waypoints.push_back(it->second);
                continue;
            }
        }
        step.waypoints.emplace_back(step.id, created++);
    }
}

// Remonter de la géométrie courante à celle de chaque retouche antérieure.
// Une retouche qui traverse deux branches conserve ses deux dépendances.
std::vector<int> dependencies(const Entries &entries, const HistoryEntry &change) {
    if (change.kind == HistoryEntry::Clear)
        return {};
    if (change.kind == HistoryEntry::Mark) {
        if (change.markTarget && change.markTarget->first > 0)
            return {change.markTarget->first};
        for (int i = int(entries.size()) - 1; i > 0; --i) {
            const auto &step = entries[i];
            if (step.kind == HistoryEntry::CalculationResult ||
                (step.kind == HistoryEntry::Structure && !entries[i - 1].state.track &&
                 !entries[i - 1].derivedTrack))
                return {step.id};
        }
        return {};
    }
    std::vector<int> parents;
    QSet<int> covered;
    Edges range = change.patch ? inputOf(*change.patch) : Edges{};
    auto notes = change.noteChanges.keys();
    for (auto it = entries.rbegin(); it != entries.rend() && it->id != 0; ++it) {
        const auto &old = *it;
        bool required = global(change) || global(old);
        if (old.kind == HistoryEntry::Mark && change.kind == HistoryEntry::Structure && change.action &&
            change.action->type != TraceCommand::GroupMarks &&
            change.action->type != TraceCommand::SortMarks && change.action->type != TraceCommand::ClearMarks)
            required = false;
        if (change.waypoint && change.waypoint->target.first == old.id)
            required = true;
        if (change.patch && old.waypoint && entries.back().state.detached)
            required = true;
        if (old.patch) {
            auto produced = outputOf(*old.patch);
            if (change.patch) {
                if (range.begin >= produced.end)
                    range.move(-old.patch->shift);
                else if (range.touches(produced)) {
                    required = true;
                    range.begin = std::min(range.begin, produced.begin);
                    range.end = std::max(range.end, produced.end) - old.patch->shift;
                }
            }
            for (int &n : notes) {
                if (n < 0)
                    continue;
                if (n > produced.begin && n < produced.end) {
                    required = true;
                    n = -1;
                } else if (n >= produced.end)
                    n -= old.patch->shift;
            }
        }
        if (old.kind == HistoryEntry::Notes)
            for (int n : notes)
                if (old.noteChanges.contains(n))
                    required = true;
        if (required) {
            if (!covered.contains(old.id))
                parents.push_back(old.id);
            for (int id : old.parents)
                covered.insert(id);
        }
        if (global(old))
            break;
    }
    return parents;
}

QString spanLabel(const Track &track, const TraceEdit &edit) {
    if (edit.command) {
        int i = int(edit.part.start) + edit.command->point;
        return QString("Nº %1 · %2").arg(i + 1).arg(km(track.points.at(i).metres));
    }
    auto from = tracePoint(track, edit.part.start).metres;
    auto to = tracePoint(track, edit.part.finish).metres;
    auto delta = edit.detour->length() - (to - from);
    return QString("km %1 – %2  ·  %3%4")
        .arg(decimal(from / 1000., 2), decimal(to / 1000., 2), delta >= 0 ? "+" : "−", km(std::abs(delta)));
}

// Annuler la translation des indices produite par une retouche supprimée.
// Les opérations qui recouvrent ses arêtes sont déjà dans la cascade.
void unshift(Entries &entries, int removed, const QSet<int> &discarded) {
    const auto &deleted = *entries[removed].patch;
    Edges range = outputOf(deleted);
    for (int i = removed + 1; i < int(entries.size()); ++i) {
        auto &e = entries[i];
        if (discarded.contains(e.id))
            continue;
        if (global(e))
            break;
        if (e.patch) {
            Edges input = inputOf(*e.patch);
            if (input.touches(range))
                throw Error("Les portions restantes ne peuvent pas être séparées.");
            if (input.begin >= range.end) {
                e.patch->part.start -= deleted.shift;
                e.patch->part.finish -= deleted.shift;
            } else
                range.move(e.patch->shift);
        } else if (!e.noteChanges.empty()) {
            QMap<int, QString> remapped;
            for (auto it = e.noteChanges.cbegin(); it != e.noteChanges.cend(); ++it)
                remapped.insert(it.key() >= range.end ? it.key() - deleted.shift : it.key(), it.value());
            e.noteChanges = std::move(remapped);
        }
    }
}

void checkCanceled(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Modification de l’historique annulée.");
}

Journey merge(const Track &base, const TraceEdit &edit, const Stop &cancel,
              std::vector<int> *mapping = nullptr) {
    checkCanceled(cancel);
    if (edit.command) {
        TraceCommand cmd = *edit.command;
        cmd.point += int(edit.part.start);
        if (cmd.target >= 0)
            cmd.target += int(edit.part.start);
        auto result = editTrack(base, cmd, cancel);
        if (int(result.track.points.size()) - int(base.points.size()) != edit.shift)
            throw Error("Le nombre de points du tronçon a changé.");
        if (mapping)
            *mapping = std::move(result.oldToNew);
        return std::make_shared<const Track>(std::move(result.track));
    }
    const auto range = checkedPortion(base, edit.part);
    auto patch = *edit.detour;
    // La translation d'un indice fractionnaire peut modifier le dernier
    // bit de l'interpolation. Ne jamais rechercher une autre branche par proximité.
    auto anchor = [&](Point &point, double at) {
        auto fixed = tracePoint(base, at);
        if (distance(point.geo, fixed.geo) > .001)
            throw Error("Les raccords de cette modification ne correspondent plus à la trace.");
        point.geo = fixed.geo;
    };
    anchor(patch.points.front(), range.start);
    anchor(patch.points.back(), range.finish);
    auto replacement = spliceDetour(base, range, std::move(patch), cancel);
    if (replacement.shift != edit.shift)
        throw Error("La structure des tronçons a changé. La trace reste intacte.");
    return std::make_shared<const Track>(std::move(replacement.updated));
}

void describeTrack(HistoryEntry &step, const HistoryEntry &previous) {
    step.derivedTrack =
        step.patch || (previous.derivedTrack && step.state.track && previous.state.track == step.state.track);
}

void replay(HistoryEntry &step, const HistoryEntry &previous, const Stop &cancel) {
    const auto &before = previous.state;
    if (!before.track && (step.patch || step.kind == HistoryEntry::Notes))
        throw Error("La trace nécessaire à cette modification n’est plus disponible.");
    if (step.patch) {
        const auto &edit = *step.patch;
        std::vector<int> mapping;
        auto track = merge(*before.track, edit, cancel, &mapping);
        step.detail = spanLabel(*before.track, edit);
        step.state = edit.command ? afterTraceChange(before, std::move(track), mapping)
                                  : afterDetour(before, edit.part, std::move(track), edit.shift,
                                                step.state.plan.options);
    } else if (step.action && before.track) {
        auto cmd = *step.action;
        if (step.markTarget) {
            auto where = std::find(previous.markIds.begin(), previous.markIds.end(), *step.markTarget);
            if (where == previous.markIds.end())
                throw Error("Le repère à reprendre n’existe plus.");
            cmd.point = int(where - previous.markIds.begin());
        }
        auto result = editTrack(*before.track, cmd, cancel);
        step.state =
            afterTraceChange(before, std::make_shared<const Track>(std::move(result.track)), result.oldToNew);
    } else if (global(step)) {
        throw Error("Cette opération modifie le parcours complet. La trace reste intacte.");
    } else if (!step.waypoint) {
        const auto settings = step.state.plan.options;
        step.state = before;
        if (step.kind == HistoryEntry::Settings)
            step.state.plan.options = settings;
        if (step.kind == HistoryEntry::Notes)
            applyNotes(step.state, step.noteChanges);
    }
    assignWaypoints(step, &previous);
    describeTrack(step, previous);
    step.draft.reset();
    step.cursor.reset();
}

// Une ancienne géométrie peut être libérée sans perdre la commande. Le
// détour exact suffit à la restaurer, même sans les cartes ayant servi au calcul.
void ensure(Entries &entries, int row, const Stop &cancel) {
    int i = row;
    while (i > 0 && entries[i].derivedTrack && !entries[i].state.track)
        --i;
    if (i == row)
        return;
    auto track = entries[i].state.track;
    if (!track)
        throw Error("La trace d’origine est introuvable.");
    // Les géométries intermédiaires sont temporaires. Revenir loin en arrière
    // ne doit pas remettre simultanément toutes les versions en mémoire.
    for (++i; i <= row; ++i)
        if (auto &patch = entries[i].patch)
            track = merge(*track, *patch, cancel);
    checkCanceled(cancel);
    entries[row].state.track = std::move(track);
}
qsizetype footprint(const Track &t) {
    return t.original.size() + qsizetype(t.points.size() * sizeof(Point) +
                                         t.sections.size() * sizeof(Segment) + t.cues.size() * sizeof(Cue));
}
} // namespace

EditHistory::EditHistory(qsizetype cacheBytes) : cacheLimit(cacheBytes) {
    open({}, "Nouveau parcours");
}
void EditHistory::open(Snapshot state, const QString &name) {
    ++version;
    Document next;
    next.name = name;
    HistoryEntry root;
    root.title = state.track ? "Trace d’origine" : "Plan initial";
    root.detail = state.track ? km(state.track->length()) : name;
    root.state = std::move(state);
    assignWaypoints(root, nullptr);
    next.line.steps.push_back(std::move(root));
    if (!documents.empty() && entries().size() == 1 && !current().state.track &&
        current().state.plan.points.empty() && !canMove(true) &&
        (!current().cursor || current().cursor->pending.empty()))
        doc() = std::move(next);
    else {
        documents.push_back(std::move(next));
        active = int(documents.size()) - 1;
    }
    compact();
}
void EditHistory::setDisplay(int index, DocumentView view) {
    auto &state = documents.at(index).display;
    if (state != view) {
        state = view;
        ++version;
    }
}
void EditHistory::renameDocument(int index, QString name) {
    if (name.trimmed().isEmpty())
        throw Error("Indiquez un nom de parcours.");
    documents.at(index).name = name.trimmed();
    ++version;
}
Journey EditHistory::documentTrack(int index, const Stop &stop) {
    auto &line = documents.at(index).line;
    ensure(line.steps, line.cursor, stop);
    return line.steps.at(line.cursor).state.track;
}
bool EditHistory::modifiedDocument(int index) const {
    const auto &line = documents.at(index).line;
    return line.steps.at(line.cursor).state.modified;
}
void EditHistory::duplicate(QString name) {
    Document copy = doc();
    doc().display.visible = true;
    copy.name = std::move(name);
    copy.display = {true, true, 0};
    documents.push_back(std::move(copy));
    active = documentCount() - 1;
    ++version;
}
void EditHistory::closeDocument(int index) {
    if (index == active || index < 0 || index >= documentCount())
        throw Error("Activez un autre parcours avant de retirer celui-ci.");
    documents.erase(documents.begin() + index);
    if (active > index)
        --active;
    ++version;
}
QStringList EditHistory::names() const {
    QStringList names;
    for (const auto &document : documents)
        names << document.name;
    return names;
}
void EditHistory::selectDocument(int index, const Stop &cancel) {
    if (index < 0 || index >= int(documents.size()))
        return;
    auto &line = documents[index].line;
    ensure(line.steps, line.cursor, cancel);
    active = index;
    compact();
}

void EditHistory::sync(Snapshot state) {
    current().state = std::move(state);
}
void EditHistory::compact() {
    // Réserver la mémoire aux dernières géométries plutôt que de supprimer
    // les premières modifications d'une longue session.
    QSet<const Track *> kept;
    auto left = cacheLimit;
    auto visit = [&](Line &line, bool active) {
        int count = int(line.steps.size());
        for (int i = 0; i < count; ++i) {
            int index = (line.cursor - i + count) % count;
            auto &e = line.steps[index];
            const auto *track = e.state.track.get();
            if (!track || !e.derivedTrack || kept.contains(track))
                continue;
            auto bytes = footprint(*track);
            if ((active && index == line.cursor) || e.draft || bytes <= left) {
                kept.insert(track);
                left -= bytes;
            } else
                e.state.track.reset();
        }
    };
    visit(doc().line, true);
    auto suspended = [&](Document &d) {
        for (auto *stack : {&d.removed, &d.restored})
            for (auto i = stack->rbegin(); i != stack->rend(); ++i)
                visit(i->other, false);
    };
    suspended(doc());
    for (auto &other : documents)
        if (&other != &doc()) {
            visit(other.line, other.display.visible);
            suspended(other);
        }
}

void EditHistory::append(HistoryEntry entry) {
    ++version;
    auto &d = doc();
    auto &line = d.line;
    line.steps.resize(line.cursor + 1);
    d.restored.clear();
    while (!d.removed.empty() && d.removed.back().at > line.cursor)
        d.removed.pop_back();
    entry.id = ++d.serial;
    assignWaypoints(entry, &line.steps.back());
    describeTrack(entry, line.steps.back());
    entry.parents = dependencies(line.steps, entry);
    line.steps.push_back(std::move(entry));
    ++line.cursor;
    compact();
}

void EditHistory::record(Snapshot state, HistoryEntry::Kind kind, const QString &title, QString detail) {
    HistoryEntry step;
    step.title = title;
    step.detail = std::move(detail);
    step.kind = kind;
    if (kind == HistoryEntry::PlanChange) {
        step.waypoint = pointChange(current(), state.plan);
        if (step.waypoint) {
            step.kind = HistoryEntry::Waypoint;
            step.detail = step.waypoint->value.point.text();
        }
    }
    if (kind == HistoryEntry::Notes) {
        const auto &old = current().state.notes;
        for (int i = 0; i < int(state.track->cues.size()); ++i)
            if (old.value(i) != state.notes.value(i))
                step.noteChanges[state.track->cues[i].point] = state.notes.value(i);
        if (step.noteChanges.empty())
            return;
    }
    step.state = std::move(state);
    append(std::move(step));
}
void EditHistory::recordDetour(Snapshot state, TraceEdit edit, bool dragged) {
    HistoryEntry step;
    step.kind = HistoryEntry::Local;
    step.title = (dragged ? "Glissement · " : "Portion · ") + modeLabel(state.plan.options.mode);
    step.detail = spanLabel(*current().state.track, edit);
    step.patch = std::move(edit);
    step.state = std::move(state);
    append(std::move(step));
}
void EditHistory::recordChange(Snapshot state, const QString &title, QString detail,
                               std::shared_ptr<const TraceCommand> command, std::optional<TraceEdit> patch) {
    using C = TraceCommand;
    HistoryEntry entry;
    entry.kind = HistoryEntry::Structure;
    entry.state = std::move(state);
    entry.title = title;
    entry.detail = std::move(detail);
    const auto &initial = current().state.track;
    if (command && initial) {
        auto &cmd = *command;
        if (freeMark(cmd.type)) {
            entry.kind = HistoryEntry::Mark;
            if (cmd.type != C::AddMark)
                entry.markTarget = current().markIds.at(cmd.point);
            entry.action = command;
        } else if (cmd.type == C::InsertBefore || cmd.type == C::InsertAfter || cmd.type == C::Move ||
                   cmd.type == C::PointDetails || cmd.type == C::ImposePassage ||
                   cmd.type == C::ReleasePassage || cmd.type == C::Reorder || cmd.type == C::Remove ||
                   (cmd.type == C::Filter && cmd.target >= 0)) {
            auto part = partAt(*initial, cmd.point);
            int begin = std::min(cmd.point, cmd.target < 0 ? cmd.point : cmd.target);
            int end = std::max(cmd.point, cmd.target);
            auto twin = [&](int i) {
                return i > part.first && initial->points[i].geo == initial->points[i - 1].geo;
            };
            if (twin(begin))
                --begin;
            if (end < part.last && twin(end + 1))
                ++end;
            begin = std::max(part.first, begin - 1);
            end = std::min(part.last, end + 1);
            int shift = int(entry.state.track->points.size()) - int(initial->points.size());
            if (end - begin + shift <= 0) {
                begin = std::max(part.first, begin - 1);
                end = std::min(part.last, end + 1);
            }
            auto relative = std::make_shared<C>(cmd);
            relative->point -= begin;
            if (relative->target >= 0)
                relative->target -= begin;
            patch = TraceEdit{{double(begin), double(end), {}}, {}, shift, relative};
        } else
            entry.action = command;
    }
    if (patch) {
        entry.kind = HistoryEntry::Local;
        entry.patch = std::move(patch);
        entry.detail = spanLabel(*initial, *entry.patch);
    }
    append(std::move(entry));
}
bool EditHistory::isRemoval(bool back) const {
    const auto &stack = back ? doc().removed : doc().restored;
    return !stack.empty() && stack.back().at == cursor();
}
bool EditHistory::canMove(bool back) const {
    return isRemoval(back) || (back ? cursor() > 0 : cursor() + 1 < int(entries().size()));
}
bool EditHistory::needsReplayForMove(bool back) const {
    if (!isRemoval(back))
        return needsReplayForJump(cursor() + (back ? -1 : 1), false);
    auto &line = (back ? doc().removed : doc().restored).back().other;
    auto &entry = line.steps[line.cursor];
    return entry.derivedTrack && !entry.state.track;
}
bool EditHistory::needsReplayForJump(int row, bool document) const {
    if (row < 0 || row >= int(document ? documents.size() : entries().size()))
        return false;
    auto &line = document ? documents[row].line : doc().line;
    auto &entry = line.steps[document ? line.cursor : row];
    return entry.derivedTrack && !entry.state.track;
}
void EditHistory::move(bool back, const Stop &cancel) {
    if (!canMove(back))
        return;
    if (isRemoval(back)) {
        ++version;
        auto &from = back ? doc().removed : doc().restored;
        auto &to = back ? doc().restored : doc().removed;
        auto &other = from.back().other;
        ensure(other.steps, other.cursor, cancel);
        to.push_back({std::move(doc().line), other.cursor});
        doc().line = std::move(other);
        from.pop_back();
        compact();
    } else
        jump(cursor() + (back ? -1 : 1), cancel);
}
void EditHistory::jump(int row, const Stop &cancel) {
    if (row < 0 || row >= int(entries().size()))
        return;
    ensure(doc().line.steps, row, cancel);
    if (doc().line.cursor != row)
        ++version;
    doc().line.cursor = row;
    compact();
}
QSet<int> EditHistory::affected(int row) const {
    QSet<int> result;
    if (row <= 0 || row > cursor())
        return result;
    result.insert(entries()[row].id);
    for (int i = row + 1; i < int(entries().size()); ++i) {
        auto &step = entries()[i];
        for (auto parent : step.parents)
            if (result.contains(parent)) {
                result.insert(step.id);
                break;
            }
    }
    return result;
}
std::optional<Portion> EditHistory::visiblePart(int row) const {
    if (row <= 0 || row > cursor() || !entries()[row].patch || !current().state.track)
        return {};
    const auto &edit = *entries()[row].patch;
    int from = int(std::ceil(edit.part.start)), to = int(std::floor(edit.part.finish)) + edit.shift;
    for (int i = row + 1; i <= cursor(); ++i) {
        const auto &step = entries()[i];
        if (step.kind == HistoryEntry::Structure || step.kind == HistoryEntry::CalculationResult ||
            step.kind == HistoryEntry::Clear)
            return {};
        if (!step.patch)
            continue;
        const auto &later = *step.patch;
        if (from >= later.part.finish)
            from += later.shift;
        else if (from > later.part.start)
            from = int(std::ceil(later.part.start));
        if (to >= later.part.finish)
            to += later.shift;
        else if (to > later.part.start)
            to = int(std::floor(later.part.finish)) + later.shift;
    }
    if (from < 0 || to <= from || to >= int(current().state.track->points.size()))
        return {};
    return Portion{double(from), double(to), {}};
}
QStringList EditHistory::otherUnsaved() const {
    QStringList result;
    for (int i = 0; i < int(documents.size()); ++i) {
        auto &d = documents[i];
        if (i != active && d.line.steps[d.line.cursor].state.modified)
            result << d.name;
    }
    return result;
}

void EditHistory::erase(int row, const Stop &cancel) {
    const auto removed = affected(row);
    if (removed.empty())
        return;
    // Construire une nouvelle ligne à part. Toute erreur de relecture ou
    // de fusion laisse à la fois la trace visible et l'historique inchangés.
    auto next = doc().line;
    auto &steps = next.steps;
    ensure(steps, row - 1, cancel);
    for (int i = int(steps.size()) - 1; i >= row; --i) {
        if (!removed.contains(steps[i].id))
            continue;
        if (steps[i].patch)
            unshift(steps, i, removed);
        if (i <= next.cursor)
            --next.cursor;
        steps.erase(steps.begin() + i);
    }
    qsizetype available = cacheLimit;
    for (int i = row; i < int(steps.size()); ++i) {
        if (steps[i].kind == HistoryEntry::Clear)
            break;
        replay(steps[i], steps[i - 1], cancel);
        auto &previous = steps[i - 1];
        if (previous.derivedTrack && previous.state.track && i - 1 != next.cursor && !previous.draft) {
            available -= footprint(*previous.state.track);
            if (available < 0)
                previous.state.track.reset();
        }
    }
    ensure(steps, next.cursor, cancel);
    checkCanceled(cancel);
    ++version;
    doc().removed.push_back({std::move(doc().line), next.cursor});
    doc().line = std::move(next);
    doc().restored.clear();
    compact();
}
} // namespace offroad
