// SPDX-License-Identifier: GPL-3.0-or-later
#include "osmpreview.h"
#include "mapwidget.h"
#include "worldnetwork.h"
#include <QBuffer>
#include <QImageReader>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QWindow>

namespace offroad {
QString VisibleTile::key() const {
    return QString("%1/%2/%3.png").arg(z).arg(x).arg(y);
}
QRectF VisibleTile::rect(const View &v) const {
    int step = 1 << (31 - z);
    auto top = v.screen({x * step, y * step});
    double side = pixels(v.zoom) * step;
    return {top, QSizeF(side, side)};
}
QList<VisibleTile> visibleTiles(const View &v, int limit) {
    if (v.size.isEmpty() || v.zoom < 3)
        return {};
    int z = std::min(19, int(std::floor(v.zoom)));
    // Seulement la zone visible à l'écran, sans marge ni autre zoom.
    // À haute résolution, préférer une vue d'ensemble à un grand lot.
    for (; z >= 2; --z) {
        auto b = v.bounds();
        auto shift = 31 - z;
        int left = b.left >> shift, right = b.right >> shift;
        int top = b.top >> shift, bottom = b.bottom >> shift;
        if ((right - left + 1) * (bottom - top + 1) > limit)
            continue;
        QList<VisibleTile> tiles;
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x) {
                VisibleTile tile{z, x, y};
                if (tile.rect(v).intersects(QRectF(QPointF(), v.size)))
                    tiles << tile;
            }
        auto distance = [&](auto &t) { return (t.rect(v).center() - v.middle()).manhattanLength(); };
        std::stable_sort(tiles.begin(), tiles.end(),
                         [&](auto a, auto b) { return distance(a) < distance(b); });
        return tiles;
    }
    return {};
}

namespace {
QUrl previewServer() {
    auto root = qEnvironmentVariable("OFFROAD_OSM_TILES", "https://tile.openstreetmap.org/");
    if (!root.endsWith('/'))
        root += '/';
    return QUrl(root);
}
} // namespace
bool OsmPreview::available() {
    return worldServiceUrl(previewServer());
}

OsmPreview::OsmPreview(MapWidget &owner) : QObject(&owner), map(owner), root(previewServer()) {
    auto *cache = new QNetworkDiskCache;
    cache->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) +
                             "/OffRoadQt/apercu-osm");
    cache->setMaximumCacheSize(128LL * 1024 * 1024);
    network.setCache(cache);
    settle.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, &OsmPreview::updateRequests);
    connect(&map, &MapWidget::rendered, this, [this] {
        if (enabled)
            settle.start(250);
    });
}
bool OsmPreview::showing() const {
    return enabled && !map.baseMap() && !map.isTopographic() && map.isVisible() &&
           map.view().bounds().contains(anchor);
}
void OsmPreview::enable(bool on) {
    if (enabled == on)
        return;
    enabled = on;
    if (on) {
        anchor = map.view().center;
        settle.start(500);
    } else
        cancel();
    map.updateDisplay();
}
void OsmPreview::cancel() {
    settle.stop();
    const auto pending = active;
    active.clear();
    for (auto *r : pending)
        r->abort();
    missing.clear();
}
void OsmPreview::updateRequests() {
    if (!showing() || !worldServiceUrl(root))
        return;
    if (map.window()->isMinimized() || !map.window()->windowHandle() ||
        !map.window()->windowHandle()->isExposed())
        return;
    if (!map.ready() || map.gestureInProgress()) {
        settle.start(220);
        return;
    }
    auto visible = visibleTiles(map.view());
    for (const auto &tile : visible) {
        if (active.size() >= 3)
            break;
        auto key = tile.key();
        if (images.contains(key) || active.contains(key) || missing.contains(key))
            continue;
        QNetworkRequest req(root.resolved(QUrl(key)));
        req.setRawHeader("User-Agent", worldAgent());
        req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        req.setTransferTimeout(12000);
        auto *reply = network.get(req);
        active.insert(key, reply);
        connect(reply, &QNetworkReply::readyRead, this, [reply] {
            if (reply->bytesAvailable() > 1024 * 1024)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, key, reply] {
            reply->deleteLater();
            if (active.value(key) != reply)
                return;
            active.remove(key);
            QImage image;
            if (reply->error() == QNetworkReply::NoError) {
                QBuffer buf;
                buf.setData(reply->readAll());
                buf.open(QIODevice::ReadOnly);
                QImageReader reader(&buf, "PNG");
                if (reader.size() == QSize(256, 256))
                    image = reader.read();
            }
            if (image.isNull()) {
                missing.insert(key);
                int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status == 403 || status == 429 || missing.size() >= 3) {
                    enable(false);
                    map.flash("Aperçu OSM indisponible. Le téléchargement de la carte est indépendant.");
                    return;
                }
            } else {
                images.insert(key, new QImage(std::move(image)));
                map.updateDisplay();
            }
            if (!settle.isActive())
                updateRequests();
        });
    }
}
void OsmPreview::paint(QPainter &p) const {
    if (!showing())
        return;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto &view = map.view();
    for (const auto &tile : visibleTiles(view))
        if (auto *img = images.object(tile.key())) {
            auto box = tile.rect(view);
            p.drawImage(box, *img);
        }
    p.restore();
}
} // namespace offroad
