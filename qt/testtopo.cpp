// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemenu.h"
#include "planner.h"
#include "style.h"
#include "topotiles.h"
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDialog>
#include <QDirIterator>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace offroad;
namespace {
const QByteArray token = "fictive-1+2&x=?#!";
const Geo place{42.926, 1.605};
const auto maps = std::make_shared<const Atlas>(QStringList{});
const QColor colour("#ac3167");
class Tiles final : public QNetworkAccessManager {
    QTcpServer server;
    QByteArray png;

  public:
    int code = 200, received = 0, inflight = 0, maxActive = 0, delay = 5;
    bool valid = true, invalidImage = false;
    QStringList paths;
    explicit Tiles() {
        if (!server.listen(QHostAddress::LocalHost))
            throw Error(server.errorString());
        QImage tile(512, 512, QImage::Format_RGB32);
        tile.fill(colour);
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        tile.save(&buffer, "PNG");
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (server.hasPendingConnections()) {
                auto *c = server.nextPendingConnection();
                connect(c, &QTcpSocket::disconnected, c, &QObject::deleteLater);
                connect(c, &QTcpSocket::readyRead, c, [this, c] {
                    if (!c->peek(65536).contains("\r\n\r\n"))
                        return;
                    c->readAll();
                    ++received;
                    auto data = invalidImage || code != 200 ? token : png;
                    auto reply = "HTTP/1.1 " + QByteArray::number(code) +
                                 " Test\r\nConnection: close\r\nContent-Type: image/png\r\nContent-Length: " +
                                 QByteArray::number(data.size()) + "\r\n";
                    if (code == 302)
                        reply += "Location: /forbidden\r\n";
                    reply += "\r\n" + data;
                    QTimer::singleShot(delay, c, [c, reply] {
                        c->write(reply);
                        c->disconnectFromHost();
                    });
                });
            }
        });
    }

  protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *payload) override {
        const auto uri = request.url();
        valid &= op == GetOperation && uri.host() == "tile.tracestrack.com" && uri.scheme() == "https" &&
                 !uri.hasFragment() &&
                 QUrlQuery(uri).queryItems(QUrl::FullyDecoded) ==
                     QList<QPair<QString, QString>>{{"key", QString::fromLatin1(token)}} &&
                 request.rawHeader("User-Agent").startsWith("OffRoadQt/") &&
                 !request.hasRawHeader("Referer") &&
                 request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() ==
                     QNetworkRequest::ManualRedirectPolicy &&
                 !request.attribute(QNetworkRequest::CacheSaveControlAttribute).toBool();
        paths << uri.path();
        // L'application construit l'URL de production. Aucune requête ne sort du poste.
        auto local = request;
        local.setUrl(QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort()) + uri.path()));
        auto *reply = QNetworkAccessManager::createRequest(op, local, payload);
        maxActive = std::max(maxActive, ++inflight);
        connect(reply, &QNetworkReply::finished, this, [this] { --inflight; });
        return reply;
    }
};
MapChoice topo(BaseMapMenu &menu) {
    for (auto &c : menu.choices())
        if (c.type == MapChoice::Topographic)
            return c;
    throw Error("Entrée topographique absente.");
}
void ready(MapWidget &map, Maps atlas = maps) {
    map.resize(1100, 760);
    map.setMaps(atlas);
    map.locate(place, 15.25);
    map.show();
    map.activateWindow();
    QTRY_VERIFY_WITH_TIMEOUT(map.isActiveWindow() && map.ready(), 10000);
}
bool tilesReady(const MapWidget &map) {
    auto *tiles = map.findChild<TopoTiles *>();
    return tiles && tiles->message().isEmpty();
}
QColor sample(MapWidget &map) {
    return map.grab(QRect(200, 265, 1, 1)).toImage().pixelColor(0, 0);
}
} // namespace

class TopoTests : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
  private slots:
    void initTestCase() {
        QVERIFY(tmp.isValid());
        qputenv("XDG_CACHE_HOME", tmp.filePath("cache").toLocal8Bit());
        qputenv("XDG_DATA_HOME", tmp.filePath("data").toLocal8Bit());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.filePath("cfg"));
        QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
        applyStyle();
    }
    void init() {
        qputenv("OFFROAD_TRACESTRACK_KEY", token);
        QFile::remove(tmp.filePath("data/OffRoadQt/fonds.json"));
    }
    void tileGrid() {
        QCOMPARE(TopoTiles::path({12, 18, 526}, false), QString("/topo_fr/12/18/526.png"));
        QCOMPARE(TopoTiles::path({15, 16918, 14127}, true), QString("/topo_/15/16918/14127@2x.png"));
        for (auto center : {place, Geo{85.05, 179.99}, Geo{-85., -179.99}, Geo{0., 0.}}) {
            for (auto zoom : {3., 11.25, 15., 16.8, 19.}) {
                View v{project(center), zoom, {3840, 2160}};
                auto ts = visibleTiles(v, TopoTiles::limit);
                QVERIFY(!ts.empty());
                QVERIFY(ts.size() <= TopoTiles::limit);
                bool centerCovered = false;
                for (auto &tile : ts) {
                    QVERIFY(tile.x >= 0 && tile.x < (1 << tile.z));
                    QVERIFY(tile.y >= 0 && tile.y < (1 << tile.z));
                    QVERIFY(tile.rect(v).intersects(QRectF(QPointF(), v.size)));
                    centerCovered |= tile.rect(v).contains(v.middle());
                }
                QVERIFY2(centerCovered, qPrintable(center.text() + " z=" + QString::number(zoom)));
            }
        }
    }
    void switching() {
        Tiles api;
        MapWidget map;
        BaseMapMenu menu(map, false, &api);
        ready(map);
        menu.setTarget({"Un lieu", "", place, 15, "AD", true}, {});
        const auto center = map.view().center;
        const double zoom = map.view().zoom;
        auto src = std::make_shared<const Track>(directTrack({{42.925, 1.60}, {42.927, 1.61}}));
        map.setTrack(src);
        map.toggleTraceOpacity();
        auto raw = gpx(*src);
        QTest::qWait(300);
        QCOMPARE(api.received, 0);
        menu.select(topo(menu));
        QVERIFY(map.isTopographic());
        QTRY_COMPARE_WITH_TIMEOUT(sample(map), colour, 7000);
        QTRY_VERIFY_WITH_TIMEOUT(tilesReady(map) && api.inflight == 0, 7000);
        QVERIFY(api.valid);
        QVERIFY(api.maxActive <= 4);
        const auto total = api.received;
        QCOMPARE(total, visibleTiles(map.view(), TopoTiles::limit).size());
        QVERIFY(total > 1);
        QVERIFY(map.lastImage().subdued);
        map.toggleTraceOpacity();
        QVERIFY(!map.lastImage().subdued);
        map.toggleTraceOpacity();
        QTest::qWait(250);
        QCOMPARE(api.received, total);
        menu.previous();
        QTRY_VERIFY(map.ready() && !map.isTopographic());
        QVERIFY(sample(map) != colour);
        menu.previous();
        QTRY_VERIFY(map.ready() && map.isTopographic());
        QTRY_COMPARE(sample(map), colour);
        QTest::qWait(450);
        QCOMPARE(api.received, total);
        auto other = place;
        other.lon += 1.;
        map.locate(other, 15.25);
        QTRY_VERIFY(map.ready() && api.received > total && tilesReady(map));
        map.locate(place, zoom);
        QTRY_VERIFY(map.ready() && tilesReady(map));
        QCOMPARE(map.view().center, center);
        QCOMPARE(map.view().zoom, zoom);
        QVERIFY(map.traceDimmed());
        QCOMPARE(gpx(*src), raw);
        QVERIFY(api.valid);
    }
    void menuAndPrivacy() {
        qunsetenv("OFFROAD_TRACESTRACK_KEY");
        Tiles api;
        MapWidget map;
        BaseMapMenu menu(map, true, &api);
        ready(map);
        auto *list = map.findChild<TopoTiles *>();
        QVERIFY(list);
        menu.showMenu();
        auto *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(popup);
        auto *standard = popup->findChild<QAction *>("baseOsm");
        auto *online = popup->findChild<QAction *>("baseTopo");
        QVERIFY(standard && online && standard->isChecked() && !online->isChecked());
        QCOMPARE(popup->actions().indexOf(online), popup->actions().indexOf(standard) + 1);
        popup->close();
        bool formOk = false;
        QTimer::singleShot(40, &map, [&] {
            auto *d = map.findChild<QDialog *>("topoConfig");
            if (!d)
                return;
            auto *field = d->findChild<QLineEdit *>("topoKey");
            auto *apply = d->findChild<QPushButton *>("topoApply");
            formOk = field && field->echoMode() == QLineEdit::Password && field->text().isEmpty() && apply &&
                     !apply->isEnabled();
            if (field)
                field->setText(QString::fromLatin1(token));
            if (formOk && apply->isEnabled())
                apply->click();
            else
                d->reject();
        });
        menu.select(topo(menu));
        QVERIFY(formOk);
        QTRY_VERIFY(map.isTopographic() && api.received > 0 && tilesReady(map));
        menu.previous();
        QVERIFY(!map.isTopographic());
        QSettings(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner").sync();
        QDirIterator it(tmp.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile file(it.next());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            QVERIFY(!file.readAll().contains("fictive-1"));
        }
        // F12 doit réutiliser les tuiles en mémoire sans consommer d’autre crédit.
        auto n = api.received;
        menu.previous();
        QTRY_VERIFY(map.isTopographic() && map.ready() && tilesReady(map));
        QCOMPARE(api.received, n);
        {
            MapWidget second;
            BaseMapMenu restored(second, true, &api);
            ready(second);
            QTest::qWait(320);
            QVERIFY(!second.isTopographic());
            QCOMPARE(api.received, n);
        }
        menu.showMenu();
        popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        auto *config = popup ? popup->findChild<QAction *>("topoSettings") : nullptr;
        QVERIFY(config);
        QTimer::singleShot(40, &map, [&] {
            auto *d = map.findChild<QDialog *>("topoConfig");
            if (!d)
                return;
            auto *forget = d->findChild<QPushButton *>("topoForget");
            if (forget && forget->isVisible())
                forget->click();
            else
                d->reject();
        });
        popup->setActiveAction(config);
        QTest::keyPress(popup, Qt::Key_Return);
        QTest::keyRelease(&map, Qt::Key_Return);
        QVERIFY(!map.isTopographic());
        QCOMPARE(api.received, n);
    }
    void failure_data() {
        QTest::addColumn<int>("code");
        QTest::addColumn<bool>("reject");
        QTest::newRow("non authentifié") << 401 << true;
        QTest::newRow("clé refusée") << 403 << true;
        QTest::newRow("quota") << 429 << false;
        QTest::newRow("aucune donnée") << 404 << false;
        QTest::newRow("indisponibilité") << 502 << false;
        QTest::newRow("redirection") << 302 << false;
        QTest::newRow("image invalide") << 200 << false;
    }
    void failure() {
        QFETCH(int, code);
        QFETCH(bool, reject);
        Tiles api;
        api.code = code;
        api.invalidImage = true;
        MapWidget map;
        BaseMapMenu menu(map, false, &api);
        ready(map);
        auto *tiles = map.findChild<TopoTiles *>();
        QSignalSpy spy(tiles, &TopoTiles::failed);
        menu.select(topo(menu));
        QTRY_COMPARE(spy.size(), 1);
        auto message = spy.first().at(0).toString();
        QVERIFY(!message.isEmpty() && !message.contains("fictive-1"));
        QCOMPARE(spy.first().at(1).toBool(), reject);
        QCOMPARE(api.received, 1);
        QTRY_VERIFY(map.ready() && !map.isTopographic() && !map.baseMap());
        QVERIFY(api.valid);
        if (code == 429) {
            menu.previous();
            QTRY_COMPARE(spy.size(), 2);
            QCOMPARE(api.received, 1);
        }
    }
    void cancel() {
        Tiles api;
        api.delay = 740;
        MapWidget map;
        BaseMapMenu menu(map, false, &api);
        ready(map);
        menu.select(topo(menu));
        QTRY_COMPARE(api.received, 1);
        menu.previous();
        QTRY_VERIFY(!map.isTopographic() && map.ready());
        QTest::qWait(850);
        QCOMPARE(api.received, 1);
        QCOMPARE(api.inflight, 0);
        QVERIFY(sample(map) != colour);
        QVERIFY(!map.isTopographic());
    }
    void noKey() {
        qunsetenv("OFFROAD_TRACESTRACK_KEY");
        Planner w(maps, false);
        w.resize(1600, 1200);
        w.show();
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow() && w.canvas()->ready());
        auto *m = w.canvas();
        auto src = directTrack({{42.925, 1.60}, {42.927, 1.61}, {42.928, 1.62}});
        w.openTrack(src);
        QTRY_VERIFY(m->ready());
        auto original = w.current();
        auto cursor = w.historyState().cursor();
        auto start = m->view();
        bool found = false, asked = false;
        QTimer::singleShot(100, &w, [&] {
            auto *dialog = QApplication::activeModalWidget();
            if (!dialog)
                return;
            auto *items = dialog->findChild<QListWidget *>("placeMaps");
            if (!items || items->count() < 2) {
                dialog->close();
                return;
            }
            found = items->item(1)->text().contains("Tracestrack");
            QTimer::singleShot(100, &w, [&] {
                auto *config = w.findChild<QDialog *>("topoConfig");
                if (config) {
                    asked = true;
                    config->reject();
                }
            });
            items->setCurrentRow(1);
            QTest::keyClick(items, Qt::Key_Return);
            if (dialog->isVisible())
                dialog->close();
        });
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier);
        QTRY_VERIFY(found && asked);
        QCOMPARE(w.current(), original);
        QCOMPARE(w.historyState().cursor(), cursor);
        QCOMPARE(m->view().center, start.center);
        QCOMPARE(m->view().zoom, start.zoom);
        QVERIFY(!m->isTopographic());
    }
    void trails() {
        auto atlas = std::make_shared<const Atlas>(Atlas::defaultFiles());
        if (!installedRegion(*atlas, "France_occitania_ariege_europe"))
            QSKIP("Ariège absente.");
        for (auto scale : {TrailScale::Tracks, TrailScale::Mtb, TrailScale::Smoothness, TrailScale::Hiking}) {
            View view{project(place), 16., {845, 655}};
            view.dpr = 1.45;
            view.scale = scale;
            auto combined = render(*atlas, view, {}, {}, true);
            auto plain = render(*atlas, view);
            QVERIFY(!combined.trailOverlay.isNull());
            QCOMPARE(combined.image, plain.image);
            QVERIFY(!combined.trails.empty());
            QCOMPARE(combined.trails.size(), plain.trails.size());
            QImage transparent(combined.image.size(), QImage::Format_ARGB32_Premultiplied);
            transparent.setDevicePixelRatio(view.dpr);
            transparent.fill(Qt::transparent);
            Backdrop backdrop;
            backdrop.image = transparent;
            auto control = render(*atlas, view, {}, backdrop);
            QCOMPARE(combined.trailOverlay, control.image);
            QVERIFY(combined.trailOverlay != transparent);
            const auto normal = combined.trailOverlay;
            combined.setSubdued(true);
            control.setSubdued(true);
            plain.setSubdued(true);
            QCOMPARE(combined.trailOverlay, control.image);
            QCOMPARE(combined.image, plain.image);
            QVERIFY(combined.trailOverlay != normal);
            combined.setSubdued(false);
            QCOMPARE(combined.trailOverlay, normal);
            // Sans les textes, les accès et les repères, même un croisement
            // ne doit jamais dépasser l’alpha demandé.
            view.overview = true;
            auto isolated = render(*atlas, view, {}, backdrop);
            auto maxAlpha = [](const QImage &im) {
                int max = 0;
                for (int y = 0; y < im.height(); ++y) {
                    auto *row = reinterpret_cast<const QRgb *>(im.constScanLine(y));
                    for (int x = 0; x < im.width(); ++x)
                        max = std::max(max, qAlpha(row[x]));
                }
                return max;
            };
            QVERIFY(std::abs(maxAlpha(isolated.image) - 204) <= 1);
            isolated.setSubdued(true);
            QVERIFY(std::abs(maxAlpha(isolated.image) - 128) <= 1);
            view.overview = false;
            view.trails = false;
            auto without = render(*atlas, view, {}, {}, true);
            QVERIFY(without.trails.empty());
            QCOMPARE(without.trailOverlay, render(*atlas, view, {}, backdrop).image);
        }
    }
};
QTEST_MAIN(TopoTests)
#include "testtopo.moc"
