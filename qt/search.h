// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "worldnetwork.h"
#include <QCache>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>

class QCheckBox;
class QFrame;
class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace offroad {
class Planner;

// La frappe ne quitte pas le poste. Une validation explicite déclenche
// la recherche mondiale. Une sélection déclenche le chargement régional.
class PlacePicker final : public QObject {
    Planner &w;
    WorldSources sources;
    std::vector<SearchPlace> matches;
    QCache<QString, std::vector<SearchPlace>> recent{64};
    QNetworkAccessManager network;
    QPointer<QNetworkReply> reply;
    QElapsedTimer lastQuery;
    QTimer delay;
    QString pending;
    QFrame *strip;
    QLabel *message;
    QProgressBar *bar;
    QCheckBox *preview;
    QPushButton *cancel, *retry;
    QFutureWatcher<MapLoad> *job = nullptr;
    SearchPlace target;
    std::vector<MapRegion> regions;
    QString installed, lastRequested;
    void show(bool online, QString info = {}, bool busy = false, bool worldFirst = false);
    void submit();
    void download(QString requested = {});
    void cancelDownload();
    void showProgress();
    void finish(const MapLoad &result);

  public:
    PlacePicker(Planner &planner, QVBoxLayout *layout);
    ~PlacePicker() override;
    void local(QString issue = {});
    void worldwide();
    void choose(int row);
    void cancelQuery();
    void reset();
    void locate(const SearchPlace &place);
};
} // namespace offroad
