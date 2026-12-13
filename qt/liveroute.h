// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "portion.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QTimer>
#include <atomic>

namespace offroad {
using Journey = std::shared_ptr<const Track>;

// Position de la prise sur la ligne (éventuellement sur une proposition verte).
struct TraceHit {
    double at = 0;
    bool onProposal = false;
    int marker = -1;
};

// Une sélection explicite est fixe. Pour une prise libre, une borne hors
// réseau peut être rapprochée du point saisi pour la proposition en cours.
struct DragSection {
    Portion part;
    size_t index = 0;
    double tolerance = 0;
    double pickRadius = 0;
    std::optional<double> grip;
};
DragSection dragSection(const Track &track, TraceHit hit, double metresPerPixel, const Options &options,
                        const std::optional<Portion> &selection = {}, const Journey &preview = {});

class LiveRoute final : public QObject {
    Q_OBJECT
  public:
    LiveRoute(Maps maps, Journey base, DragSection section, Options options, QObject *parent);
    ~LiveRoute() override;
    void move(Geo cursor, bool release);
    void cancel();

    const Journey &original() const { return base; }
    const Journey &preview() const { return valid; }
    const Journey &result() const { return merged; }
    const Options &options() const { return profile; }
    const Portion &portion() const { return accepted; }
    size_t viaIndex() const { return section.index; }
    bool released() const { return dropped; }
    bool usesException() const { return valid && !valid->reviewClasses.isEmpty(); }
    bool adjusted() const { return adapted; }
    int shift() const { return delta; }
    const QString &error() const { return message; }

  signals:
    void updated();
    void finished();

  private:
    struct Answer {
        Journey track;
        QString error;
        int shift = 0;
        bool superseded = false;
        std::optional<Portion> adjusted{};
    };
    void pump();
    void receive();

    Maps atlas;
    Journey base, valid, merged;
    DragSection section;
    Portion accepted;
    Options profile;
    std::shared_ptr<RoutingSession> router;
    QFutureWatcher<Answer> watcher;
    QTimer tick;
    QElapsedTimer sinceStart;
    std::shared_ptr<std::atomic_bool> aborted = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> newer;
    std::optional<Geo> pending;
    Geo running;
    QString message;
    bool busy = false, dropped = false, finalizing = false, adapted = false;
    int delta = 0;
};
} // namespace offroad
