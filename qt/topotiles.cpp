// SPDX-License-Identifier: GPL-3.0-or-later
#include "topotiles.h"
#include "mapwidget.h"
#include "worldnetwork.h"
#include <QBuffer>
#include <QDateTime>
#include <QEvent>
#include <QImageReader>
#include <QNetworkReply>
#include <QWindow>

namespace offroad {
namespace {
constexpr int maxBytes = 2 * 1024 * 1024;
void abortReply(QNetworkReply *reply) {
    reply->abort();
    reply->deleteLater();
}
} // namespace

TopoTiles::TopoTiles(MapWidget &owner, QNetworkAccessManager *transport)
    : QObject(&owner), map(owner), network(transport) {
    settle.setSingleShot(true);
    repaint.setSingleShot(true);
    connect(&repaint, &QTimer::timeout, &map, &MapWidget::updateDisplay);
    connect(&settle, &QTimer::timeout, this, &TopoTiles::updateRequests);
    connect(&map, &MapWidget::rendered, this, &TopoTiles::viewChanged);
    map.installEventFilter(this);
    if (map.window() != &map)
        map.window()->installEventFilter(this);
}
TopoTiles::~TopoTiles() {
    stop();
}
bool TopoTiles::eventFilter(QObject *, QEvent *event) {
    switch (event->type()) {
    case QEvent::Show:
    case QEvent::WindowStateChange:
    case QEvent::WindowActivate:
    case QEvent::Expose:
        viewChanged();
        break;
    default:
        break;
    }
    return false;
}
bool TopoTiles::exposed() const {
    auto *w = map.window();
    return map.isVisible() && !w->isMinimized() && w->windowHandle() && w->windowHandle()->isExposed();
}
void TopoTiles::viewChanged() {
    if (!key.isEmpty())
        settle.start(180);
}
void TopoTiles::start(QString personalKey) {
    stop();
    key = std::move(personalKey);
    status = "Tracestrack · connexion…";
    viewChanged();
}
void TopoTiles::stop() {
    key.clear();
    status.clear();
    settle.stop();
    repaint.stop();
    validated = false;
    failures = 0;
    missing.clear();
    auto pending = active;
    active.clear();
    for (auto *reply : pending)
        abortReply(reply);
}
void TopoTiles::clear() {
    stop();
    images.clear();
    resumeAfter = 0;
}
void TopoTiles::fail(QString reason, bool rejected) {
    if (rejected)
        clear();
    else
        stop();
    emit failed(reason, rejected);
}
QString TopoTiles::path(const VisibleTile &tile, bool highDpi) {
    // Au-delà du zoom 12 le service publie les libellés locaux dans
    // le style global. Les tuiles @2x gardent la même emprise géographique.
    return QString("/%1/%2/%3/%4%5.png")
        .arg(tile.z <= 12 ? "topo_fr" : "topo_")
        .arg(tile.z)
        .arg(tile.x)
        .arg(tile.y)
        .arg(highDpi ? "@2x" : "");
}
QString TopoTiles::tileId(const VisibleTile &tile) const {
    return path(tile, map.devicePixelRatioF() > 1.);
}

void TopoTiles::updateRequests() {
    if (key.isEmpty() || !exposed())
        return;
    if (!map.ready() || map.gestureInProgress()) {
        settle.start(180);
        return;
    }
    auto tiles = visibleTiles(map.view(), limit);
    QSet<QString> wanted;
    for (const auto &tile : tiles)
        wanted.insert(tileId(tile));
    for (auto &id : active.keys())
        if (!wanted.contains(id))
            abortReply(active.take(id));
    missing.intersect(wanted);

    int loaded = 0;
    for (const auto &tile : tiles) {
        auto id = tileId(tile);
        if (images.contains(id)) {
            ++loaded;
            continue;
        }
        // Tester une seule tuile avant d'engager les autres requêtes.
        if (active.size() >= (validated ? 4 : 1) || active.contains(id) || missing.contains(id))
            continue;
        if (QDateTime::currentMSecsSinceEpoch() < resumeAfter) {
            fail("Limite Tracestrack atteinte. Réessayez plus tard.");
            return;
        }
        if (!network)
            network = new QNetworkAccessManager(this);
        QUrl url("https://tile.tracestrack.com");
        url.setPath(id);
        url.setQuery("key=" + QString::fromLatin1(QUrl::toPercentEncoding(key)), QUrl::StrictMode);
        QNetworkRequest req(url);
        req.setTransferTimeout(15000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        req.setRawHeader("User-Agent", worldAgent());
        req.setRawHeader("Accept", "image/png");
        auto *reply = network->get(req);
        active.insert(id, reply);
        connect(reply, &QNetworkReply::readyRead, reply, [reply] {
            if (reply->bytesAvailable() > maxBytes)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, id] { finished(reply, id); });
    }
    auto old = status;
    if (!active.empty())
        status = QString("Tracestrack · %1 / %2 tuiles").arg(loaded).arg(tiles.size());
    else if (!missing.empty())
        status = "Tracestrack incomplet · fond OSM local dans les zones manquantes";
    else
        status.clear();
    if (old != status && !repaint.isActive())
        repaint.start(25);
}

void TopoTiles::finished(QNetworkReply *reply, const QString &id) {
    reply->deleteLater();
    if (active.value(id) != reply)
        return;
    active.remove(id);
    int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // L'URL comporte la clé. Ne pas afficher ni journaliser la réponse brute.
    if (http == 401 || http == 403) {
        fail("Accès Tracestrack refusé. Vérifiez la clé dans Fond.", true);
        return;
    }
    if (http == 429) {
        auto seconds = reply->rawHeader("Retry-After").toLongLong();
        resumeAfter = QDateTime::currentMSecsSinceEpoch() +
                      1000 * std::clamp<qint64>(seconds > 0 ? seconds : 60, 1, 86400);
        fail("Limite Tracestrack atteinte. Vérifiez le quota ou réessayez plus tard.");
        return;
    }
    if (http >= 300 && http < 400) {
        fail("Redirection Tracestrack refusée.");
        return;
    }
    QImage image;
    if (http == 200 && reply->error() == QNetworkReply::NoError && reply->bytesAvailable() <= maxBytes &&
        reply->peek(8) == QByteArray::fromHex("89504e470d0a1a0a")) {
        QBuffer buffer;
        buffer.setData(reply->readAll());
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "PNG");
        auto size = reader.size();
        if (size == QSize(256, 256) || size == QSize(512, 512))
            image = reader.read();
    }
    if (image.isNull()) {
        missing.insert(id);
        if (!validated || ++failures >= 3) {
            fail(http == 200 ? "Tuile Tracestrack illisible."
                             : "Tracestrack indisponible. Vérifiez la connexion.");
            return;
        }
    } else {
        validated = true;
        failures = 0;
        images.insert(id, new QImage(image.convertToFormat(QImage::Format_RGB32)));
        if (!repaint.isActive())
            repaint.start(25);
    }
    if (!settle.isActive())
        updateRequests();
}

bool TopoTiles::paint(QPainter &out, const MapImage &frame) const {
    if (key.isEmpty() || images.isEmpty())
        return false;
    const auto &v = map.view();
    QRegion cover;
    out.save();
    out.setRenderHint(QPainter::Antialiasing, false);
    out.setRenderHint(QPainter::SmoothPixmapTransform);
    for (const auto &tile : visibleTiles(v, limit)) {
        const auto bounds = tile.rect(v);
        auto source = tile;
        auto *img = images.object(tileId(source));
        // Agrandir uniquement les images déjà en mémoire pendant un zoom.
        while (!img && source.z > 2 && source.z > tile.z - 2) {
            source = {source.z - 1, source.x / 2, source.y / 2};
            img = images.object(tileId(source));
        }
        if (!img)
            continue;
        int n = 1 << (tile.z - source.z);
        double side = img->width() / double(n);
        out.drawImage(bounds, *img, QRectF((tile.x % n) * side, (tile.y % n) * side, side, side));
        cover += bounds.toRect();
    }
    if (!cover.isEmpty() && !frame.trailOverlay.isNull() && frame.view.backgroundId == v.backgroundId) {
        out.setClipRegion(cover, Qt::IntersectClip);
        auto half = frame.view.middle() * std::exp2(v.zoom - frame.view.zoom);
        auto center = v.screen(frame.view.center);
        out.drawImage(QRectF(center - half, center + half), frame.trailOverlay);
    }
    out.restore();
    return !cover.isEmpty();
}
} // namespace offroad
