// SPDX-License-Identifier: GPL-3.0-or-later
#include "project.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QSaveFile>
#include <QtEndian>
#include <unordered_map>
#include <zlib.h>

namespace offroad {
namespace {
constexpr quint32 maxSize = 512u * 1024 * 1024;
constexpr int maxPoints = 2000000;
const QByteArray magic = "OffRoadQt-Project/1\n";
void require(bool ok) {
    if (!ok)
        throw Error("Projet incomplet, endommagé ou incompatible.");
}
void check(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Opération annulée.");
}
} // namespace
// Le fichier est autonome. Une même géométrie peut être référencée par
// la trace, plusieurs variantes, des brouillons et des piles de rétablissement.
// On écrit une seule fois son GPX de travail et les données de session associées.
class ProjectArchive {
    QDataStream stream;
    const bool reading;
    const Stop &cancel;
    std::unordered_map<const Track *, int> ids;
    std::vector<Journey> tracks;
    qsizetype items = 0;
    template <class... Ts> void fields(Ts &...value) { (io(value), ...); }
    template <class T> void scalar(T &v) {
        if (reading)
            stream >> v;
        else
            stream << v;
        require(stream.status() == QDataStream::Ok);
    }
    void io(int &v) { scalar(v); }
    void io(quint32 &v) { scalar(v); }
    void io(quint64 &v) { scalar(v); }
    void io(double &v) { scalar(v); }
    void io(bool &v) {
        quint8 b = reading ? 0 : quint8(v);
        scalar(b);
        require(b <= 1);
        v = b;
    }
    template <class E> void code(E &v, E max) {
        int n = reading ? 0 : static_cast<int>(v);
        io(n);
        require(n >= 0 && n <= static_cast<int>(max));
        v = E(n);
    }
    int count(qsizetype before, int limit) {
        require(before <= limit);
        int n = reading ? 0 : int(before);
        io(n);
        require(n >= 0 && n <= limit);
        items += n;
        require(items < 32000000);
        if (reading)
            require(n <= stream.device()->bytesAvailable());
        return n;
    }
    void blob(QByteArray &bytes, int limit) {
        if (!reading)
            require(bytes.size() <= limit);
        int n = reading ? 0 : (bytes.isNull() ? -1 : int(bytes.size()));
        io(n);
        if (n == -1) {
            bytes = {};
            return;
        }
        require(n >= 0 && n <= limit);
        if (reading) {
            require(n <= stream.device()->bytesAvailable());
            bytes = QByteArray(n, Qt::Uninitialized);
            require(stream.readRawData(bytes.data(), n) == n);
        } else
            require(stream.writeRawData(bytes.constData(), n) == n);
        require(stream.device()->pos() <= maxSize);
    }
    void io(QString &v) {
        auto raw = reading ? QByteArray() : v.toUtf8();
        blob(raw, 32 * 1024 * 1024);
        if (reading)
            v = raw.isNull() ? QString() : QString::fromUtf8(raw);
    }
    template <typename T> void io(std::vector<T> &v) {
        int n = count(v.size(), maxPoints);
        if (reading)
            v.clear();
        for (int i = 0; i < n; ++i) {
            if (!(i % 2048))
                check(cancel);
            if (reading)
                v.emplace_back();
            io(v[i]);
        }
    }
    void io(QStringList &v) {
        int n = count(v.size(), maxPoints);
        if (reading)
            v.resize(n);
        for (auto &s : v)
            io(s);
    }
    template <typename T> void io(std::optional<T> &v) {
        bool have = bool(v);
        io(have);
        if (!have) {
            v.reset();
            return;
        }
        if (reading)
            v.emplace();
        io(*v);
    }
    template <typename K, typename V> void io(QMap<K, V> &v) {
        int n = count(v.size(), maxPoints);
        if (reading) {
            v.clear();
            for (int i = 0; i < n; ++i) {
                K k{};
                V value{};
                fields(k, value);
                require(!v.contains(k));
                v.insert(k, std::move(value));
            }
        } else
            for (auto it = v.begin(); it != v.end(); ++it) {
                K key = it.key();
                fields(key, it.value());
            }
    }
    void io(Geo &v) {
        fields(v.lat, v.lon);
        require(v.valid());
    }
    void io(TracePart &r) {
        fields(r.first, r.last);
        require(r.first >= 0 && r.first <= r.last && r.last < maxPoints);
    }
    void io(TrailRules &v) {
        auto entries = v.save();
        io(entries);
        if (reading)
            v = TrailRules::load(entries);
    }
    void io(Options &v) {
        fields(v.mode, v.avoidFords, v.avoidFerries, v.avoidTolls, v.avoidMotorways, v.avoidStairs,
               v.avoidUnpaved, v.paths, v.shortest);
        require(modes.contains(v.mode));
        std::vector<quint64> avoid(v.avoidedWays.begin(), v.avoidedWays.end());
        io(avoid);
        if (reading)
            v.avoidedWays = QSet<quint64>(avoid.begin(), avoid.end());
    }
    void io(WayExclusion &e) {
        fields(e.id, e.name, e.point, e.line);
        require(e.id && e.line.size() > 1);
    }
    void io(Plan &v) {
        fields(v.points, v.loop, v.arrivalFirst, v.options);
        require(v.points.size() <= 128);
    }
    void io(Destination &v) { fields(v.point, v.name); }
    void io(Portion &v) {
        fields(v.start, v.finish, v.via);
        require(v.start >= -1 && v.finish >= -1 && v.start <= maxPoints && v.finish <= maxPoints &&
                v.via.size() <= 126);
    }
    void io(Journey &ptr) {
        int id = 0;
        bool first = false;
        if (!reading && ptr) {
            auto pair = ids.emplace(ptr.get(), int(ids.size()) + 1);
            id = pair.first->second;
            first = pair.second;
        }
        io(id);
        if (!id) {
            ptr.reset();
            return;
        }
        if (!reading && !first)
            return;
        if (reading) {
            require(id > 0 && id <= int(tracks.size()) + 1);
            if (id <= int(tracks.size())) {
                ptr = tracks[id - 1];
                return;
            }
        }
        check(cancel);
        Track restored;
        bool generated = false, changed = false;
        QByteArray bytes;
        QStringList review;
        QMap<int, int> samples;
        QStringList warnings;
        std::vector<double> offsets;
        QString mode;
        std::vector<int> stops;
        if (!reading) {
            bytes = gpx(*ptr, GpxPrecision::Editing);
            generated = ptr->original.isEmpty();
            changed = ptr->geometryEdited;
            mode = ptr->mode;
            offsets = ptr->offsets;
            samples = ptr->originalSamples;
            stops = ptr->stops;
            warnings = ptr->reviewClasses;
            for (auto &s : ptr->sections)
                review << s.review;
        }
        blob(bytes, 32 * 1024 * 1024);
        fields(generated, changed, mode, offsets, samples, stops, warnings, review);
        if (reading) {
            restored = importGpx(bytes);
            if (generated)
                restored.original.clear();
            restored.geometryEdited = changed;
            restored.mode = mode;
            require(size_t(review.size()) == restored.sections.size());
            require(offsets.empty() || offsets.size() == stops.size());
            int prev = -1;
            for (auto i : stops) {
                require(i >= 0 && i >= prev && size_t(i) < restored.points.size());
                prev = i;
            }
            for (auto v : offsets)
                require(std::isfinite(v) && v >= 0.);
            for (auto it = samples.begin(); it != samples.end(); ++it)
                require(it.key() >= 0 && size_t(it.key()) < restored.points.size() && it.value() >= 0 &&
                        it.value() < maxPoints);
            restored.offsets = std::move(offsets);
            restored.stops = std::move(stops);
            restored.reviewClasses = std::move(warnings);
            restored.originalSamples = std::move(samples);
            for (size_t i = 0; i < restored.sections.size(); ++i)
                restored.sections[i].review = review[i];
            ptr = std::make_shared<const Track>(std::move(restored));
            tracks.push_back(ptr);
        }
    }
    void io(Snapshot &s) {
        fields(s.plan, s.track, s.notes, s.source, s.retained, s.detached, s.modified, s.scroll);
    }
    void io(Calculation &c) {
        fields(c.track, c.error, c.detour, c.shift);
        require(std::abs(qint64(c.shift)) <= maxPoints);
    }
    void io(DraftState &d) { fields(d.selection, d.options, d.proposal); }
    void io(std::shared_ptr<Draft> &d) {
        bool have = bool(d);
        io(have);
        if (!have)
            return;
        if (reading)
            d = std::make_shared<Draft>();
        fields(d->state, d->previous, d->next);
    }
    void io(std::shared_ptr<const TraceCursor> &ptr) {
        bool have = bool(ptr);
        io(have);
        if (!have)
            return;
        auto v = reading ? TraceCursor{} : *ptr;
        fields(v.tab, v.point, v.anchor, v.mark, v.mode, v.profile, v.anchors, v.pending, v.undone, v.names,
               v.ranges, v.vacant);
        require(v.tab >= 0 && v.tab < 4 && v.mode >= 0 && v.mode <= 7 && v.profile >= 0 &&
                v.profile <= modes.size());
        if (reading)
            ptr = std::make_shared<const TraceCursor>(std::move(v));
    }
    void io(GpsFilter &v) {
        fields(v.spacing, v.minHeight, v.maxHeight, v.minKmh, v.maxKmh, v.maxHdop, v.keepEnds, v.keepNamed);
    }
    void io(TrackMark &m) {
        fields(m.point, m.name, m.description, m.category, m.color, m.icon, m.comment, m.address, m.shape,
               m.time, m.hidden);
    }
    void io(std::shared_ptr<const TraceCommand> &ptr) {
        bool have = bool(ptr);
        io(have);
        if (!have)
            return;
        auto v = reading ? TraceCommand(TraceCommand::Move) : *ptr;
        code(v.type, TraceCommand::ReleasePassage);
        fields(v.point, v.target, v.positions, v.names, v.order, v.name, v.description, v.activity, v.mark,
               v.group, v.filter, v.other, v.heights, v.terrainSteps, v.ranges, v.clipboardOnly);
        require(v.point >= -1 && v.point <= maxPoints && v.target >= -1 && v.target <= maxPoints);
        if (reading)
            ptr = std::make_shared<const TraceCommand>(std::move(v));
    }
    void io(TraceEdit &p) {
        fields(p.part, p.detour, p.shift, p.command);
        require(p.part.start >= 0 && p.part.finish >= p.part.start && bool(p.command) != bool(p.detour) &&
                std::abs(qint64(p.shift)) <= maxPoints);
    }
    void io(WaypointId &v) { fields(v.first, v.second); }
    void io(WaypointEdit &w) {
        code(w.operation, WaypointEdit::Remove);
        fields(w.target, w.value);
    }
    void io(HistoryEntry &e) {
        code(e.kind, HistoryEntry::Mark);
        fields(e.id, e.title, e.detail, e.parents, e.state, e.patch, e.derivedTrack, e.waypoints, e.waypoint,
               e.markIds, e.markTarget, e.action, e.noteChanges, e.draft, e.cursor);
        require(e.id >= 0 && e.id < 100000000 && (e.kind == HistoryEntry::Local) == bool(e.patch));
        if (e.state.track && e.cursor) {
            int n = int(e.state.track->points.size());
            const auto &c = *e.cursor;
            require(c.point >= 0 && c.point < n && c.anchor >= -1 && c.anchor < n);
            int last = -1;
            for (auto r : c.ranges) {
                require(r.first > last && r.last < n);
                last = r.last;
            }
        }
        if (e.draft) {
            require(e.state.track != nullptr);
            auto valid = [&](const DraftState &d) {
                require(d.selection.start < double(e.state.track->points.size()) &&
                        d.selection.finish < double(e.state.track->points.size()));
                if (d.proposal.track)
                    require(d.proposal.detour && d.selection.complete());
            };
            valid(e.draft->state);
            for (const auto &d : e.draft->previous)
                valid(d);
            for (const auto &d : e.draft->next)
                valid(d);
        }
    }
    void io(EditHistory::Line &line) {
        fields(line.cursor, line.steps);
        require(line.cursor >= 0 && line.cursor < int(line.steps.size()));
        QSet<int> seen;
        int previous = -1;
        for (auto &e : line.steps) {
            require(e.id > previous && (previous < 0 ? e.id == 0 && !e.derivedTrack : e.id != 0));
            for (int id : e.parents)
                require(id > 0 && seen.contains(id));
            previous = e.id;
            seen.insert(e.id);
        }
    }
    void io(EditorProposal &v) {
        fields(v.track, v.mapping, v.title, v.detail, v.selected, v.patch, v.command);
        require(v.track && v.selected >= -1 && v.selected < int(v.track->points.size()));
        for (int p : v.mapping)
            require(p >= -1 && p < int(v.track->points.size()));
    }
    void io(EditHistory::Switch &s) {
        fields(s.at, s.other);
        require(s.at >= 0 && s.at <= maxPoints);
    }
    void io(EditHistory::Document &d) {
        fields(d.name, d.line, d.removed, d.restored, d.serial, d.display.visible, d.display.variant,
               d.display.color);
        require(d.serial >= d.line.steps.back().id && d.serial < 100000000);
    }

  public:
    ProjectArchive(QByteArray &bytes, bool load, const Stop &stop)
        : stream(&bytes, load ? QIODevice::ReadOnly : QIODevice::WriteOnly), reading(load), cancel(stop) {
        stream.setVersion(QDataStream::Qt_6_4);
    }
    void transfer(Project &project) {
        auto &h = project.history;
        fields(h.active, h.documents);
        require(h.active >= 0 && h.active < int(h.documents.size()));
        QMap<QString, TrailRules> profiles;
        if (!reading)
            for (auto it = project.profiles.cbegin(); it != project.profiles.cend(); ++it)
                profiles.insert(it.key(), it.value());
        fields(profiles, project.exclusions, project.sources, project.center, project.zoom,
               project.graphFraction);
        code(project.coloring, TraceColor::Access);
        fields(project.editing, project.showHistory, project.compare, project.portion, project.vertices,
               project.marks, project.preview);
        require(project.zoom >= 0 && project.zoom <= 25 && project.graphFraction > 0 &&
                project.graphFraction < 1);
        require(stream.status() == QDataStream::Ok && stream.device()->pos() <= maxSize);
        if (reading) {
            require(stream.atEnd());
            for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
                require(modes.contains(it.key()));
                project.profiles.insert(it.key(), it.value());
            }
            h.selectDocument(h.active, cancel);
            if (project.preview) {
                require(project.editing && !project.portion);
                const auto &t = h.current().state.track;
                require(project.preview->mapping.size() == (t ? t->points.size() : 0));
            }
        }
        check(cancel);
    }
};

bool isProject(const QString &path) {
    return path.endsWith(".orqt", Qt::CaseInsensitive);
}
void saveProject(const QString &path, Project project, const Stop &cancel) {
    if (!isProject(path))
        throw Error("Le nom d’un projet doit se terminer par .orqt.");
    QByteArray bytes;
    ProjectArchive(bytes, false, cancel).transfer(project);
    auto packed = qCompress(bytes, 4);
    check(cancel);
    require(!packed.isEmpty() && packed.size() <= maxSize);
    auto header = magic + QCryptographicHash::hash(packed, QCryptographicHash::Sha256);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(header) != header.size() || f.write(packed) != packed.size())
        throw Error("Écriture du projet impossible. " + f.errorString());
    check(cancel);
    if (!f.commit())
        throw Error("Écriture du projet impossible. " + f.errorString());
}
Project readProject(const QString &path, const Stop &cancel) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw Error("Ouverture du projet impossible. " + file.errorString());
    require(file.size() <= maxSize + magic.size() + 32 && file.read(magic.size()) == magic);
    auto hash = file.read(32), packed = file.read(maxSize + 1);
    require(packed.size() > 4 && QCryptographicHash::hash(packed, QCryptographicHash::Sha256) == hash);
    uLongf n = qFromBigEndian<quint32>(packed.constData());
    require(n > 0 && n <= maxSize);
    check(cancel);
    QByteArray bytes(n, Qt::Uninitialized);
    require(uncompress(reinterpret_cast<Bytef *>(bytes.data()), &n,
                       reinterpret_cast<const Bytef *>(packed.constData() + 4), packed.size() - 4) == Z_OK &&
            n == static_cast<uLongf>(bytes.size()));
    Project result;
    ProjectArchive(bytes, true, cancel).transfer(result);
    return result;
}
} // namespace offroad
