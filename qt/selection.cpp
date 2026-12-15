// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "style.h"
#include "terrain.h"
#include "tracepanel.h"
#include "trackrouting.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QListView>
#include <QMimeData>
#include <QTabBar>

namespace offroad {
namespace {
using C = TraceCommand;
constexpr auto mime = "application/gpx+xml";
constexpr auto nativeMime = "application/x-offroad-gpx";
QByteArray clipboardGpx() {
    const auto *data = QApplication::clipboard()->mimeData();
    if (!data)
        return {};
    if (data->hasFormat(nativeMime))
        return data->data(nativeMime);
    if (data->hasFormat(mime))
        return data->data(mime);
    if (data->hasText() && !data->hasUrls()) {
        auto text = data->text().trimmed();
        if (text.startsWith('<'))
            return text.toUtf8();
    }
    return {};
}
} // namespace
Ranges TracePanel::selectedRanges() const {
    if (!trip || vacant || tabs->currentIndex() == Marks)
        return {};
    return ranges.empty() ? Ranges{selectedRange()} : ranges;
}
void TracePanel::combineRanges(Ranges extra, SelectionOp op) {
    if (!trip || mode != Select || w.live)
        return;
    const auto before = selectedRanges();
    auto next = selectRanges(*trip, before, extra, op);
    int target = extra.empty() ? -1 : extra.front().first;
    setRanges(std::move(next), target);
    w.map->setFocus();
    if (vacant)
        message("Aucun point du GPX dans la sélection.");
    else {
        int count = 0;
        for (auto s : ranges)
            count += s.count();
        w.map->flash(QString("%1 plage%2 · %3 point%4")
                         .arg(ranges.size())
                         .arg(ranges.size() == 1 ? "" : "s")
                         .arg(count)
                         .arg(count == 1 ? "" : "s"));
    }
}
void TracePanel::setRanges(Ranges chosen, int focus) {
    if (!trip || mode != Select)
        return;
    QSignalBlocker guard(tabs);
    tabs->setCurrentIndex(Points);
    anchorMode->setChecked(false);
    cancelRemoval();
    passage = -1;
    picked = !chosen.empty();
    ranges = std::move(chosen);
    vacant = ranges.empty();
    anchor = -1;
    if (!vacant) {
        auto it = std::find_if(ranges.begin(), ranges.end(),
                               [&](TracePart s) { return s.first <= focus && s.last >= focus; });
        const auto &r = it == ranges.end() ? ranges.front() : *it;
        point = r.last;
        if (multiple() || r.first != r.last)
            anchor = r.first;
    }
    sync();
}
void TracePanel::rangeCommand(C::Type type) {
    auto chosen = selectedRanges();
    if (chosen.empty() || mode != Select)
        return;
    C cmd(type);
    cmd.ranges = std::move(chosen);
    perform(std::move(cmd), true);
}
void TracePanel::exportSelection() {
    if (!trip || mode != Select || vacant)
        return;
    auto chosen = selectedRanges();
    if (chosen.empty())
        return;
    if (chosen.size() == 1) {
        auto s = chosen.front();
        if (s.first == s.last && ranges.empty())
            s = parts[partIndex()];
        exportRange(s.first, s.last);
        return;
    }
    auto base = trip;
    C cmd(C::ExtractRanges);
    cmd.ranges = std::move(chosen);
    runJob(
        "Extraire les plages", [base, cmd](const Stop &cancel) { return editTrack(*base, cmd, cancel); },
        [this](TrackChange result) { w.exportFile(false, &result.track); });
}
void TracePanel::copy(bool cut) {
    if (!active() || mode != Select || w.live || w.working)
        return;
    auto chosen = selectedRanges();
    if (chosen.empty())
        return;
    auto base = trip;
    C cmd(C::ExtractRanges);
    cmd.ranges = chosen;
    cmd.clipboardOnly = true;
    auto bytes = std::make_shared<QByteArray>();
    runJob(
        "Copier la sélection",
        [cmd, base, bytes](const Stop &stop) {
            auto result = editTrack(*base, cmd, stop);
            *bytes = mobileGpx(result.track);
            return result;
        },
        [this, cut, base, chosen, bytes](TrackChange result) {
            if (trip != base)
                return;
            auto *data = new QMimeData;
            data->setData(mime, *bytes);
            data->setData(nativeMime, gpx(result.track, GpxPrecision::Editing));
            data->setText(QString::fromUtf8(*bytes));
            QApplication::clipboard()->setMimeData(data);
            if (cut) {
                if (result.track.points.size() == trip->points.size()) {
                    message("Tout le parcours a été copié. Utilisez Effacer le parcours pour le vider.");
                    return;
                }
                rangeCommand(chosen.size() > 1 ? C::LeaveGaps : C::RemoveRanges);
            } else
                message(
                    QString("%1 · %2 · Ctrl+V pour coller")
                        .arg(result.track.points.size() == 1
                                 ? "1 point copié"
                                 : QString("%1 points copiés").arg(result.track.points.size()),
                             chosen.size() == 1 ? "1 tronçon" : QString("%1 tronçons").arg(chosen.size())));
        });
}
void TracePanel::paste(std::optional<C::Type> type) {
    if (!active() || w.working || w.live || (mode != Select && !(mode == Draw && !trip && pending.empty())))
        return;
    try {
        auto bytes = clipboardGpx();
        if (bytes.isEmpty())
            throw Error("Copiez d’abord une portion de trace avec Ctrl+C.");
        auto clip = std::make_shared<const Track>(importGpx(bytes));
        if (!trip) {
            w.openTrack(*clip);
            w.map->flash("Trace ouverte depuis le presse-papiers");
            return;
        }
        auto chosen = selectedRanges();
        bool replace =
            multiple() || anchor >= 0 || tabs->currentIndex() == Parts || tabs->currentIndex() == Sections;
        auto operation = type.value_or(
            replace ? C::ReplaceRanges
                    : (chosen.empty() || traceParts(*clip).size() > 1 ? C::PasteParts : C::PasteAfter));
        if (operation != C::PasteParts && chosen.empty())
            throw Error("Sélectionnez une destination.");
        C cmd(operation);
        cmd.ranges = std::move(chosen);
        cmd.other = std::move(clip);
        perform(std::move(cmd), true);
    } catch (const std::exception &e) {
        message(QString::fromUtf8(e.what()));
    }
}
void TracePanel::pasteMenu(QMenu *menu) {
    if (mode != Select)
        return;
    auto chosen = selectedRanges();
    if (!chosen.empty()) {
        menu->addAction("Copier la sélection    Ctrl+C", this, [this] { copy(); })
            ->setObjectName("copyRanges");
        menu->addAction("Couper la sélection    Ctrl+X", this, [this] { copy(true); })
            ->setObjectName("cutRanges");
        menu->addSeparator();
        auto add = [&](QString label, C::Type kind, QString name) {
            menu->addAction(label, this, [this, kind] { paste(kind); })->setObjectName(name);
        };
        add(multiple() ? "Ajouter avant chaque plage" : "Coller avant", C::PasteBefore, "pasteBefore");
        add(multiple() ? "Ajouter après chaque plage" : "Coller après", C::PasteAfter, "pasteAfter");
        add(multiple() ? "Remplacer chaque plage" : "Remplacer la sélection", C::ReplaceRanges,
            "pasteInstead");
    }
    menu->addAction("Coller en tronçons séparés    Ctrl+Maj+V", this, [this] { paste(C::PasteParts); })
        ->setObjectName("pasteParts");
    if (!chosen.empty()) {
        menu->addSeparator();
        menu->addAction("Retirer sans relier    Maj+Suppr", this, [this] { rangeCommand(C::LeaveGaps); })
            ->setObjectName("leaveGaps");
        if (multiple())
            menu->addAction("Retirer et relier les voisins en ligne droite", this,
                            [this] { rangeCommand(C::RemoveRanges); });
    }
}
void TracePanel::fillHeights(bool terrainOnly, bool replace, Ranges selected) {
    if (!trip || mode != Select)
        return;
    auto cmd = std::make_shared<C>(replace ? C::TerrainHeight : C::FillAltitude);
    if (!terrainOnly) {
        auto &h = w.chart->profile();
        cmd->heights = h.heights;
        cmd->terrainSteps.assign(h.terrainStep.begin(), h.terrainStep.end());
        if (anchor >= 0 || !ranges.empty() || tabs->currentIndex() == Parts ||
            tabs->currentIndex() == Sections)
            cmd->ranges = selectedRanges();
        perform(std::move(*cmd), true);
        return;
    }
    cmd->ranges = std::move(selected);
    auto before = trip;
    runJob(
        "Lecture du relief IGN",
        [cmd, before, dir = w.chart->terrainPath(), replace](const Stop &cancel) {
            TerrainSampler sampler(dir);
            cmd->heights.assign(before->points.size(), missing);
            cmd->terrainSteps.resize(before->points.size());
            for (int i = 0; i < int(before->points.size()); ++i) {
                if (i % 256 == 0 && cancel())
                    throw Error("Calcul annulé.");
                if (!cmd->ranges.empty() && !withinRanges(cmd->ranges, i))
                    continue;
                const auto &p = before->points[i];
                if (!replace && std::isfinite(p.height))
                    continue;
                auto sample = sampler.sample(p.geo);
                cmd->heights[i] = sample.height;
                cmd->terrainSteps[i] = sample.step;
            }
            return editTrack(*before, *cmd, cancel);
        },
        [this, before, cmd](TrackChange updated) {
            if (before != trip)
                return;
            auto detail = (updated.affected == 1 ? QString("1 altitude modifiée")
                                                 : QString("%1 altitudes modifiées").arg(updated.affected)) +
                          " · coordonnées conservées. F9 pour voir le relief.";
            stage(std::move(updated), "Relief IGN", detail, true, {}, cmd);
        });
}
void TracePanel::shorten() {
    auto r = selectedRanges();
    if (r.empty() || mode != Select)
        return;
    if (r.size() == 1 && r.front().first == r.front().last) {
        message("Glissez sur le profil ou faites Maj+clic pour choisir les deux extrémités à conserver.");
        return;
    }
    auto name = profile->currentData().toString();
    if (name.isEmpty()) {
        message("Choisissez un profil pour raccourcir · F6 VTT, F7 Moto ou Maj+F3 Rando.");
        return;
    }
    routeMany(name, false, true);
}
void TracePanel::routeMany(QString name, bool attach, bool shortest, double tolerance, bool preserve,
                           std::optional<Options> settings) {
    if (!trip || mode != Select)
        return;
    auto chosen = selectedRanges();
    SectionOptions o;
    o.profile = settings.value_or(optionsFor(name));
    o.direct = name.isEmpty();
    o.attach = attach;
    o.tolerance = tolerance;
    o.keepStops = preserve;
    const auto base = trip;
    auto answer = std::make_shared<RouteChange>();
    QString title = shortest ? "Raccourcir · " : attach ? "Rattacher · " : "Recalculer · ";
    title += o.direct ? "Ligne droite" : modeLabel(name);
    runJob(
        title,
        [answer, base, chosen, maps = w.maps, o, shortest](const Stop &cancel) {
            *answer = routeRanges(maps, *base, chosen, o, shortest, cancel);
            return std::move(answer->change);
        },
        [this, base, title, answer, shortest, attach](TrackChange result) {
            if (base != trip)
                return;
            auto gain = base->length() - result.track.length();
            QString detail =
                QString("%1 · %2 %3")
                    .arg(answer->changed == 1 ? "1 plage" : QString("%1 plages").arg(answer->changed))
                    .arg(gain >= 0 ? "gain" : "ajout", km(std::abs(gain)));
            if (answer->unchanged)
                detail += answer->unchanged == 1 ? " · 1 inchangée"
                                                 : QString(" · %1 inchangées").arg(answer->unchanged);
            if (attach)
                detail += QString(" · %1 hors réseau").arg(km(answer->unmatched));
            if (shortest)
                detail += " · étapes intérieures retirées";
            std::optional<TraceEdit> patch;
            if (answer->detour)
                patch = TraceEdit{answer->part, answer->detour, answer->shift};
            stage(std::move(result), title, detail, true, std::move(patch), answer->action);
        });
}
} // namespace offroad
