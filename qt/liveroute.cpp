// SPDX-License-Identifier: GPL-3.0-or-later
#include "liveroute.h"
#include "trackedit.h"
#include <QtConcurrentRun>

namespace offroad {
namespace {
Portion localSpan(const Track &t, double at, double radius, int marker) {
    auto pivot = tracePoint(t, at);
    int left = int(at), right = int(std::ceil(at));
    // Rester sur le même trkseg et à l'intérieur des étapes qui entourent
    // le point saisi, même quand deux étapes ont la même position.
    while (left > 0 && !t.points[left].newPart && pivot.metres - t.points[left].metres < radius)
        --left;
    while (right + 1 < int(t.points.size()) && !t.points[right + 1].newPart &&
           t.points[right].metres - pivot.metres < radius)
        ++right;
    for (int i : routePassages(t)) {
        if (i == marker)
            continue;
        if (i < at)
            left = std::max(left, i);
        if (i > at)
            right = std::min(right, i);
    }
    return checkedPortion(t, {double(left), double(right), {}});
}

// Chercher à l'intérieur de la portion initiale uniquement. Sonder la distance
// au réseau dans le cache du geste sans lancer un calcul A* à chaque essai.
std::optional<double> closerJoin(const Track &track, const DragSection &section, bool first,
                                 RoutingSession &session, const Stop &cancel) {
    const auto &part = section.part;
    const auto neighbour = first ? part.via.front() : part.via.back();
    const double edge = first ? part.start : part.finish;
    const double grip = *section.grip;
    double origin = tracePoint(track, edge).metres;
    double pivot = tracePoint(track, grip).metres;
    double length = std::abs(pivot - origin);
    auto begin = track.points.begin() + int(std::min(edge, grip));
    auto end = track.points.begin() + int(std::ceil(std::max(edge, grip))) + 1;
    // Garder les sommets du GPX lorsqu'ils sont proches. Sur une trace
    // clairsemée, une borne peut aussi tomber entre deux points.
    double step = std::clamp(length / 64., 3., 25.);
    step = std::max(step, length / 160.);
    double score = std::numeric_limits<double>::infinity();
    double previous = edge;
    std::optional<double> best;
    for (double shift = step; shift < length; shift += step) {
        if (cancel && cancel())
            throw Error("Calcul annulé.");
        double target = origin + (first ? shift : -shift);
        auto it = std::lower_bound(begin, end, target, [](const Point &p, double d) { return p.metres < d; });
        if (it == end || it == begin)
            continue;
        double at = it - track.points.begin();
        const auto &prev = *(it - 1);
        if (target - prev.metres <= step * .5 && target - prev.metres < it->metres - target)
            --at;
        else if (it->metres - target > step * .5)
            at -= (it->metres - target) / (it->metres - prev.metres);
        if (at == previous || at <= std::min(edge, grip) || at >= std::max(edge, grip))
            continue;
        previous = at;
        auto candidate = tracePoint(track, at);
        if (std::abs(candidate.metres - pivot) < 1.)
            continue;
        double gap = session.joinGap(candidate.geo, neighbour, first, cancel);
        if (gap <= maxJoinGap && gap + shift * .02 < score) {
            best = at;
            score = gap + shift * .02;
            if (gap <= 3.)
                break;
        }
        if (shift * .02 >= score)
            break;
    }
    return best;
}

bool adjustJoins(const Track &track, DragSection &section, const DistantJoin &gaps, RoutingSession &session,
                 const Stop &cancel) {
    if (!section.grip)
        return false;
    for (auto [first, gap] : {std::pair{true, gaps.first}, std::pair{false, gaps.last}}) {
        if (gap <= maxJoinGap)
            continue;
        auto replacement = closerJoin(track, section, first, session, cancel);
        if (!replacement)
            return false;
        (first ? section.part.start : section.part.finish) = *replacement;
    }
    section.part = checkedPortion(track, section.part);
    return true;
}
} // namespace
DragSection dragSection(const Track &t, TraceHit hit, double mpp, const Options &options,
                        const std::optional<Portion> &selection, const Journey &preview) {
    DragSection s;
    s.tolerance = std::clamp(12. * mpp, 30., 130.);
    s.pickRadius = std::clamp(7. * mpp, 2., 30.);
    if (selection && selection->complete()) {
        s.part = checkedPortion(t, *selection);
        if (hit.onProposal && preview) {
            for (size_t i = 1; i + 1 < preview->stops.size(); ++i)
                if (preview->stops[i] < hit.at)
                    ++s.index;
        } else {
            // Les passages déjà imposés gardent leur ordre.
            for (auto p : s.part.via) {
                auto projected = nearestPoint(t, p, std::numeric_limits<double>::infinity(), s.part.start);
                if (projected && *projected < hit.at)
                    ++s.index;
                else
                    break;
            }
        }
        s.index = std::min(s.index, s.part.via.size());
    } else {
        const auto mode = mobileProfile(options.mode);
        bool motor = mode != "bicycle" && mode != "pedestrian";
        const double radius = std::clamp(110 * mpp, motor ? 1100. : 600., motor ? 4500. : 2800.);
        s.part = localSpan(t, hit.at, radius, hit.marker);
        s.grip = hit.at;
    }
    if (s.part.via.size() >= 126)
        throw Error("Limite de 126 passages atteinte.");
    s.part.via.insert(s.part.via.begin() + s.index, Geo{});
    return s;
}

LiveRoute::LiveRoute(Maps files, Journey source, DragSection area, Options o, QObject *parent)
    : QObject(parent), atlas(std::move(files)), base(std::move(source)), section(std::move(area)),
      accepted(section.part), profile(std::move(o)) {
    router = std::make_shared<RoutingSession>(
        atlas, profile, DragRouting{section.index + 1, section.pickRadius, section.tolerance});
    tick.setSingleShot(true);
    tick.setTimerType(Qt::PreciseTimer);
    connect(&tick, &QTimer::timeout, this, &LiveRoute::pump);
    connect(&watcher, &QFutureWatcher<Answer>::finished, this, &LiveRoute::receive);
}

LiveRoute::~LiveRoute() {
    cancel();
}

void LiveRoute::cancel() {
    *aborted = true;
    tick.stop();
    pending.reset();
}

void LiveRoute::move(Geo cursor, bool release) {
    if (*aborted || dropped)
        return;
    dropped = release;
    // Un calcul en cours et une seule destination en attente. Un mouvement
    // continu ne doit pas repousser indéfiniment le prochain calcul.
    if (!sinceStart.isValid() || cursor != running)
        pending = cursor;
    else
        pending.reset();
    if (busy)
        *newer = bool(pending);
    pump();
}

void LiveRoute::pump() {
    if (*aborted || busy || finalizing)
        return;
    if (pending) {
        if (sinceStart.isValid() && !dropped) {
            auto wait = 32 - sinceStart.elapsed();
            if (wait > 0) {
                if (!tick.isActive())
                    tick.start(int(wait));
                return;
            }
        }
        tick.stop();
        running = *pending;
        pending.reset();
        busy = true;
        auto input = section;
        input.part.via[input.index] = running;
        sinceStart.start();
        newer = std::make_shared<std::atomic_bool>(false);
        watcher.setFuture(
            QtConcurrent::run([files = atlas, source = base, input, o = profile, flag = aborted,
                               session = router, stale = newer, clock = sinceStart]() mutable -> Answer {
                bool superseded = false;
                auto canceled = [&] {
                    // Seule une recherche devenue obsolète peut être interrompue.
                    // La position finale n'a jamais de limite de temps.
                    superseded = stale->load() && clock.elapsed() > 150;
                    return flag->load() || superseded;
                };
                try {
                    auto calculate = [&] {
                        auto t = calculateDetour(*files, *source, input.part, o, canceled, session.get());
                        return std::make_shared<const Track>(std::move(t));
                    };
                    try {
                        return {calculate(), {}};
                    } catch (const DistantJoin &gaps) {
                        if (!adjustJoins(*source, input, gaps, *session, canceled))
                            throw;
                        return {calculate(), {}, 0, false, input.part};
                    }
                } catch (const DistantJoin &e) {
                    if (superseded)
                        return {{}, {}, 0, true};
                    return {{}, input.grip ? e.automaticMessage() : QString::fromUtf8(e.what())};
                } catch (const std::exception &e) {
                    if (superseded)
                        return {{}, {}, 0, true};
                    return {{}, QString::fromUtf8(e.what())};
                }
            }));
        return;
    }
    if (!dropped)
        return;
    tick.stop();
    if (!valid) {
        emit finished();
        return;
    }
    // Fusionner exactement le dernier tracé validé. Le XML de la trace
    // d'origine n'est touché qu'une fois, après le relâchement.
    finalizing = true;
    emit updated();
    watcher.setFuture(
        QtConcurrent::run([source = base, part = accepted, patch = valid, flag = aborted]() -> Answer {
            try {
                auto r = spliceDetour(*source, part, *patch, [flag] { return flag->load(); });
                return {std::make_shared<const Track>(std::move(r.updated)), {}, r.shift};
            } catch (const std::exception &e) {
                return {{}, QString::fromUtf8(e.what())};
            }
        }));
}

void LiveRoute::receive() {
    if (*aborted)
        return;
    busy = false;
    auto answer = watcher.result();
    if (finalizing) {
        merged = std::move(answer.track);
        delta = answer.shift;
        if (!merged)
            message = answer.error;
        emit finished();
        return;
    }
    if (answer.superseded) {
        if (!pending)
            pending = running;
        pump();
        return;
    }
    if (answer.track) {
        valid = std::move(answer.track);
        // La géométrie et les deux bornes constituent un seul résultat. Le
        // mouvement suivant repart de l'intervalle initial, sans dérive.
        adapted = answer.adjusted.has_value();
        accepted = adapted ? std::move(*answer.adjusted) : section.part;
        accepted.via[section.index] = running;
    }
    message = answer.error;
    if (!dropped)
        emit updated();
    pump();
}
} // namespace offroad
