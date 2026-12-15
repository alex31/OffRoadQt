// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "osmpreview.h"

namespace offroad {
// La liste des tuiles vient de la vue réelle. Elle ne contient ni la marge
// de la texture OpenGL, ni les autres niveaux préparés par le moteur local.
class TopoTiles final : public QObject {
    Q_OBJECT
    MapWidget &map;
    QNetworkAccessManager *network;
    QTimer settle, repaint;
    QCache<QString, QImage> images{192};
    QHash<QString, QNetworkReply *> active;
    QSet<QString> missing;
    QString key, status;
    bool validated = false;
    int failures = 0;
    qint64 resumeAfter = 0;
    void updateRequests();
    void finished(QNetworkReply *reply, const QString &id);
    void fail(QString reason, bool rejected = false);
    bool exposed() const;
    bool eventFilter(QObject *, QEvent *event) override;
    QString tileId(const VisibleTile &tile) const;

  public:
    explicit TopoTiles(MapWidget &map, QNetworkAccessManager *transport = nullptr);
    ~TopoTiles() override;
    void start(QString personalKey);
    void stop();
    void clear();
    void viewChanged();
    bool paint(QPainter &out, const MapImage &frame) const;
    QString message() const { return status; }
    static constexpr int limit = 160;
    static QString path(const VisibleTile &tile, bool highDpi);
  signals:
    void failed(const QString &reason, bool rejected);
};
} // namespace offroad
