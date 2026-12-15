// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemenu.h"
#include "maps.h"
#include "osmpreview.h"
#include "planner.h"
#include "style.h"
#include "worldnetwork.h"
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrentRun>
#include <QtEndian>
#include <zlib.h>

using namespace offroad;
namespace {
const Geo city{42.5, 1.5};
const QString region = "Andorra_europe";
const QByteArray reply = R"({"type":"FeatureCollection","features":[
{"properties":{"name":"Andorre-la-Vieille","country":"Andorre","countrycode":"AD","type":"city"},"geometry":{"type":"Point","coordinates":[1.5,42.5]}},
{"properties":{"country":"Japon","city":"Tokyo","street":"Rue témoin","housenumber":"15","type":"house","countrycode":"JP"},"geometry":{"type":"Point","coordinates":[139,35]}},
{"properties":{"name":"Hors projection"},"geometry":{"type":"Point","coordinates":[1,92]}},
{"properties":{"name":"Incomplet"},"geometry":{"type":"Point","coordinates":[1,null]}}]})";
const QByteArray indexes = R"(<osmand_regions>
<region type="map" name="Andorra_europe_2.obf.zip" containerSize="400" contentSize="850"/>
<region type="map" name="France_ile-de-france_europe_2.obf.zip" containerSize="800" contentSize="2000"/>
<region type="map" name="../incorrect_europe_2.obf.zip" containerSize="8" contentSize="4"/>
<road_region type="road_map" name="Italy_europe_2.road.obf.zip"/>
</osmand_regions>)";
QByteArray readFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw Error(f.errorString());
    return f.readAll();
}
void writeFile(const QString &path, const QByteArray &data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        throw Error(f.errorString());
}
QByteArray var(quint64 n) {
    QByteArray bytes;
    do {
        char b = char(n & 127);
        n >>= 7;
        bytes += char(b | (n ? 128 : 0));
    } while (n);
    return bytes;
}
QByteArray num(int n, quint64 v) {
    return var(n << 3) + var(v);
}
QByteArray data(int n, const QByteArray &v) {
    return var((n << 3) | 2) + var(v.size()) + v;
}
QByteArray diff(qint64 v) {
    return var(v < 0 ? -2 * v - 1 : 2 * v);
}
QByteArray tree(int tag) {
    // L'adresse de la table des objets est relative au début du bloc.
    return QByteArray(1, char((tag << 3) | 6)) + QByteArray::fromHex("00000006");
}
QByteArray polygon(Geo at, double radius, bool hole = false) {
    QByteArray line;
    int x = 0, y = 0;
    for (auto offset : std::array<QPoint, 5>{{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}}}) {
        auto p = project({at.lat + radius * offset.y(), at.lon + radius * offset.x()});
        line += diff((p.x >> 5) - x) + diff((p.y >> 5) - y);
        x = p.x >> 5;
        y = p.y >> 5;
    }
    return data(12, data(1, line) + data(7, var(hole ? 4 : 3)) + data(10, var(1) + var(0) + var(2) + var(1)));
}
QByteArray smallObf() {
    auto rule = [](QByteArray key, QByteArray val) { return data(4, data(3, key) + data(5, val)); };
    auto items = polygon(city, .12) + polygon({42.52, 1.55}, .01, true) + polygon({42.8, 1.7}, .03, true) +
                 data(15, data(1, "andorra_europe") + data(1, "Andorre"));
    auto level = num(1, 17) + num(2, 5) + num(3, 0) + num(4, last) + num(5, 0) + num(6, last) +
                 data(7, tree(5)) + data(15, items);
    auto map = data(2, "regions") + rule("download_name", {}) + rule("name:fr", {}) +
               rule("region_map", "yes") + rule("osmand_region", "boundary") + data(5, level);
    auto roads = data(1, "roads") + data(3, num(2, quint64(last) * 2) + num(4, quint64(last) * 2) + tree(5)) +
                 data(5, {});
    return num(1, 2) + data(6, map) + data(9, roads) + num(32, 2);
}
QByteArray zip() {
    auto raw = smallObf();
    QByteArray name = "Andorra_europe_2.obf";
    auto crc = crc32(0, reinterpret_cast<const Bytef *>(raw.constData()), raw.size());
    QByteArray local(30, 0), catalogue(46, 0), end(22, 0);
    qToLittleEndian<quint32>(0x04034b50, local.data());
    qToLittleEndian<quint16>(name.size(), local.data() + 26);
    qToLittleEndian<quint32>(0x02014b50, catalogue.data());
    qToLittleEndian<quint32>(crc, catalogue.data() + 16);
    qToLittleEndian<quint32>(raw.size(), catalogue.data() + 20);
    qToLittleEndian<quint32>(raw.size(), catalogue.data() + 24);
    qToLittleEndian<quint16>(name.size(), catalogue.data() + 28);
    qToLittleEndian<quint32>(0x06054b50, end.data());
    qToLittleEndian<quint16>(1, end.data() + 8);
    qToLittleEndian<quint16>(1, end.data() + 10);
    qToLittleEndian<quint32>(catalogue.size() + name.size(), end.data() + 12);
    qToLittleEndian<quint32>(local.size() + name.size() + raw.size(), end.data() + 16);
    return local + name + raw + catalogue + name + end;
}
class LocalServer : public QTcpServer {
  public:
    int searches = 0, polygons = 0, catalogues = 0, archives = 0, tiles = 0;
    bool identify = true, fail = false, hold = false;
    QByteArray query;
    QString root;
    QPointer<QTcpSocket> held;
    void resume() {
        auto body = zip();
        held->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                    QByteArray::number(body.size()) + "\r\n\r\n" + body);
        held->disconnectFromHost();
    }
    LocalServer() {
        if (!listen(QHostAddress::LocalHost))
            throw Error(errorString());
        root = "http://127.0.0.1:" + QString::number(serverPort()) + "/";
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *s = nextPendingConnection();
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                connect(s, &QTcpSocket::readyRead, s, [this, s] {
                    if (!s->peek(65536).contains("\r\n\r\n"))
                        return;
                    auto request = s->readAll();
                    identify &= request.contains("OffRoadQt/");
                    auto url = request.split(' ').at(1);
                    QByteArray body;
                    if (url.startsWith("/api/")) {
                        ++searches;
                        query = url;
                        body = reply;
                    } else if (url == "/regions.ocbf") {
                        ++polygons;
                        body = smallObf();
                    } else if (url == "/get_indexes") {
                        ++catalogues;
                        body = indexes;
                    } else if (url.startsWith("/download?")) {
                        ++archives;
                        if (hold) {
                            held = s;
                            return;
                        }
                        if (url.contains("Andorra_europe_2.obf.zip"))
                            body = zip();
                    } else if (url.startsWith("/tiles/")) {
                        ++tiles;
                        QImage image(QSize(256, 256), QImage::Format_RGB32);
                        image.fill(QColor("#ad3269"));
                        QBuffer buffer(&body);
                        buffer.open(QIODevice::WriteOnly);
                        image.save(&buffer, "PNG");
                    }
                    if (fail || body.isEmpty())
                        s->write("HTTP/1.1 503 Busy\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    else
                        s->write("HTTP/1.1 200 OK\r\nCache-Control: max-age=604800\r\nConnection: "
                                 "close\r\nContent-Length: " +
                                 QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    s->disconnectFromHost();
                });
            }
        });
    }
};
} // namespace

class WorldTests : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    Maps empty = std::make_shared<const Atlas>(QStringList{});
    std::unique_ptr<LocalServer> api;
    QString folder;
    void ready(Planner &w) {
        w.resize(1600, 1200);
        w.show();
        w.activateWindow();
        QTRY_VERIFY_WITH_TIMEOUT(w.isActiveWindow() && w.canvas()->ready(), 10000);
    }
    QLineEdit *start(Planner &w) {
        auto *input = w.findChild<QLineEdit *>("search");
        QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
        QTest::keyClicks(input, "Andorra la Vella");
        QTest::qWait(320);
        return input;
    }
  private slots:
    void initTestCase() {
        applyStyle();
        QVERIFY(tmp.isValid());
        qputenv("XDG_CACHE_HOME", tmp.filePath("cache").toLocal8Bit());
        qputenv("XDG_DATA_HOME", tmp.filePath("data").toLocal8Bit());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.filePath("cfg"));
        QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    }
    void init() {
        api = std::make_unique<LocalServer>();
        qputenv("OFFROAD_OSMAND_URL", api->root.toUtf8());
        qputenv("OFFROAD_PHOTON_URL", (api->root + "api/").toUtf8());
        qputenv("OFFROAD_OSM_TILES", (api->root + "tiles/").toUtf8());
        folder = tmp.filePath(QString::number(api->serverPort()));
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
        settings.setValue("directory", folder);
    }
    void formats() {
        auto places = photonPlaces(reply);
        QCOMPARE(places.size(), size_t(2));
        QCOMPARE(places.front().point, city);
        QCOMPARE(places.front().country, QString("AD"));
        QCOMPARE(places.back().name, QString("15 Rue témoin"));
        QVERIFY(places.back().region.contains("Japon"));
        QVERIFY_EXCEPTION_THROWN(photonPlaces("not json"), Error);
        auto smallCountry = photonPlaces(
            R"({"features":[{"properties":{"name":"Monaco","type":"country","extent":[7.4,43.75,7.44,43.71]},"geometry":{"type":"Point","coordinates":[7.427,43.732]}}]})");
        QCOMPARE(smallCountry.size(), size_t(1));
        QCOMPARE(smallCountry.front().zoom, 14);
        qputenv("OFFROAD_OSM_TILES", "off");
        QVERIFY(!OsmPreview::available());
        auto name = QString("São Tomé & C++ #1");
        auto url = photonQuery(QUrl(api->root), name);
        QCOMPARE(QUrlQuery(url).queryItemValue("q", QUrl::FullyDecoded), name);
        QVERIFY(!url.hasFragment());
        QVERIFY(!worldServiceUrl(QUrl("file:///une-carte")));
        QVERIFY(!worldServiceUrl(QUrl("http://serveur.example/")));
        QVERIFY(worldServiceUrl(QUrl("https://photon.komoot.io/api/")));
        for (auto id : {"Andorra_europe", "New-zealand_australia-oceania",
                        "Us_new-york_new-york-city_northamerica", "Antarctica"})
            QVERIFY2(regionalMapName(id), id);
        for (auto id : {"../secret", "Test_/World_europe", "Test_europe.obf", "France_europe?file=x",
                        "Test_europe\n", "/tmp/Another_europe"})
            QVERIFY_EXCEPTION_THROWN(downloadUrl(id), Error);
    }
    void polygonsAndIslands() {
        auto path = tmp.filePath("regions.ocbf");
        writeFile(path, smallObf());
        auto index = RegionIndex::read(path, indexes);
        QCOMPARE(index.size(), size_t(1));
        QCOMPARE(index.at(city).front().name, region);
        QVERIFY(index.at({42.52, 1.55}).empty());
        QCOMPARE(index.at({42.8, 1.7}).size(), size_t(1));
        QVERIFY(index.at({0., 0.}).empty());
        QVERIFY_EXCEPTION_THROWN(RegionIndex::read(path, "<xml>"), Error);
        QVERIFY_EXCEPTION_THROWN(RegionIndex::read(path, indexes, [] { return true; }), Error);
        QVERIFY(ignArea("FR", {}));
        QVERIFY(ignArea({}, "France_corse_europe"));
        QVERIFY(!ignArea("MC", "France_provence-alpes-cote-d-azur_alpes-maritimes_europe"));
        QVERIFY(!ignArea("AD", "Andorra_europe"));
    }
    void visibleOnly() {
        for (auto size : {QSize(1600, 1200), QSize(3840, 2160)}) {
            View view{project(city), 14.25, size};
            auto tiles = visibleTiles(view);
            QVERIFY(!tiles.empty());
            QVERIFY(tiles.size() <= 36);
            QSet<QString> keys;
            for (const auto &tile : tiles) {
                QVERIFY(tile.rect(view).intersects(QRectF(QPointF(), size)));
                QCOMPARE(tile.z, tiles.front().z);
                QVERIFY(!keys.contains(tile.key()));
                keys.insert(tile.key());
            }
        }
    }

    void worldwide() {
        Planner w(empty, false);
        ready(w);
        auto *input = start(w);
        auto *list = w.findChild<QListWidget *>("suggestions");
        auto *menu = w.findChild<BaseMapMenu *>();
        auto *loading = w.findChild<QFrame *>("regionDownload");
        QVERIFY(list->isVisible());
        QVERIFY(list->currentItem()->text().contains("dans le monde"));
        QCOMPARE(api->searches, 0);
        const auto cursor = w.historyState().cursor();
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_COMPARE(list->count(), 3);
        QCOMPARE(api->searches, 1);
        QCOMPARE(api->archives, 0);
        QVERIFY(api->query.contains("Andorra%20la%20Vella"));
        QVERIFY(list->currentItem()->text().startsWith("Andorre-la-Vieille"));
        QVERIFY(list->item(2)->text().contains("OpenStreetMap"));
        QTest::keyClick(input, Qt::Key_Down);
        QTest::keyClick(input, Qt::Key_Down);
        QCOMPARE(list->currentRow(), 1);
        QTest::keyClick(input, Qt::Key_Up);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(0)).center());
        QTRY_VERIFY(installedRegion(*w.canvas()->atlas(), region) ||
                    w.findChild<QPushButton *>("regionRetry")->isVisible());
        QVERIFY2(!loading->isVisible(), qPrintable(w.findChild<QLabel *>("regionStatus")->text()));
        QVERIFY(!list->isVisible());
        QVERIFY(installedRegion(*w.canvas()->atlas(), region));
        QCOMPARE(readFile(folder + "/" + region + ".obf"), smallObf());
        QVERIFY(distance(w.canvas()->view().center, project(city)) < 2.);
        QVERIFY(!w.current() && w.draft().points.empty());
        QCOMPARE(w.historyState().cursor(), cursor);
        QCOMPARE(menu->choices().size(), 2);
        QCOMPARE(menu->choices().at(1).type, MapChoice::Topographic);
        QVERIFY(menu->choices().front().text.contains("hors ligne"));
        QCOMPARE(api->polygons, 1);
        QCOMPARE(api->catalogues, 1);
        QCOMPARE(api->archives, 1);
        QVERIFY(api->identify);
        bool dialogOk = false;
        QTimer::singleShot(75, &w, [&] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                auto *items = dialog->findChild<QListWidget *>("placeMaps");
                dialogOk = items && items->count() == 2 && items->item(0)->text().contains("OSM Standard") &&
                           items->item(1)->text().contains("Tracestrack");
                dialog->close();
            }
        });
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier);
        QVERIFY(dialogOk);

        // Nouvelle sélection hors connexion, sans réécriture du fichier.
        api->fail = true;
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        start(w);
        QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE(list->count(), 3);
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(menu->choices().front().text.contains("hors ligne"));
        QVERIFY(!loading->isVisible());
        QCOMPARE(api->searches, 1);
        QCOMPARE(api->polygons, 1);
        QCOMPARE(api->catalogues, 1);
        QCOMPARE(api->archives, 1);
        QCOMPARE(w.canvas()->atlas()->files.size(), size_t(1));
    }
    void cancelAndRetry() {
        Planner w(empty, false);
        ready(w);
        auto *input = start(w);
        auto *list = w.findChild<QListWidget *>("suggestions");
        auto *check = w.findChild<QCheckBox *>("osmPreview");
        auto *menu = w.findChild<BaseMapMenu *>();
        auto *loading = w.findChild<QFrame *>("regionDownload");
        api->hold = true;
        w.findChild<QAction *>("searchWorld")->trigger();
        QTRY_COMPARE(list->count(), 3);
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_COMPARE(api->archives, 1);
        QTRY_VERIFY(loading->isVisible());
        QVERIFY(check->isChecked());
        auto sample = [&] { return w.canvas()->grab(QRect(100, 160, 1, 1)).toImage().pixelColor(0, 0); };
        QTRY_VERIFY_WITH_TIMEOUT(api->tiles > 0, 4000);
        QTRY_COMPARE(sample(), QColor("#ad3269"));
        QVERIFY(api->tiles <= 36);
        check->setChecked(false);
        QTRY_VERIFY(sample() != QColor("#ad3269"));
        QTest::mouseClick(w.findChild<QPushButton *>("regionCancel"), Qt::LeftButton);
        QVERIFY(!loading->isVisible());
        QTRY_VERIFY(QDir(folder).entryList(QDir::Hidden | QDir::Files | QDir::NoDotAndDotDot).empty());
        QVERIFY(w.canvas()->atlas()->files.empty());
        api->hold = false;
        auto options = menu->choices();
        QCOMPARE(options.size(), 3);
        QCOMPARE(options.back().type, MapChoice::Download);
        menu->select(options.back());
        QTRY_VERIFY(installedRegion(*w.canvas()->atlas(), region));
        QVERIFY(!loading->isVisible());
        QCOMPARE(api->archives, 2);
        QCOMPARE(api->polygons, 1);
        QCOMPARE(api->catalogues, 1);
        QVERIFY(installedRegion(*w.canvas()->atlas(), region));
    }
    void offlineAndCoordinates() {
        api->fail = true;
        Planner w(empty, false);
        ready(w);
        auto *input = start(w);
        auto *list = w.findChild<QListWidget *>("suggestions");
        QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_VERIFY(list->count() > 0 && list->item(0)->text().contains("indisponible"));
        QCOMPARE(api->archives, 0);
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(!list->isVisible());
        QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
        QTest::keyClicks(input, "42.5, 1.5");
        QTest::keyClick(input, Qt::Key_Return);
        auto *retry = w.findChild<QPushButton *>("regionRetry");
        QTRY_VERIFY(retry->isVisible());
        QVERIFY(!w.findChild<QCheckBox *>("osmPreview")->isChecked());
        QCOMPARE(api->searches, 1);
        QCOMPARE(api->tiles, 0);
        api->fail = false;
        QTest::mouseClick(retry, Qt::LeftButton);
        QTRY_VERIFY(installedRegion(*w.canvas()->atlas(), region));
        QCOMPARE(api->archives, 1);
        QCOMPARE(api->tiles, 0);
        QCOMPARE(api->searches, 1);
    }
    void staleResults() {
        Planner w(empty, false);
        ready(w);
        auto *input = start(w);
        auto *list = w.findChild<QListWidget *>("suggestions");
        QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClick(input, Qt::Key_X);
        QTest::qWait(400);
        QCOMPARE(list->count(), 1);
        QVERIFY(list->currentItem()->text().contains("dans le monde"));
        QVERIFY(w.canvas()->atlas()->files.empty());
        QCOMPARE(api->archives, 0);
    }
    void existingFile() {
        QVERIFY(QDir().mkpath(folder));
        auto path = folder + "/" + region + ".obf";
        writeFile(path, "à conserver");
        LoadRequest req{WorldSources::configured(), folder, folder + "/catalogue", city, empty, {}};
        auto job = QtConcurrent::run(regionalDownload, req);
        QTRY_VERIFY(job.isFinished());
        QVERIFY(!job.result().error.isEmpty());
        QCOMPARE(readFile(path), QByteArray("à conserver"));
        QCOMPARE(api->archives, 0);
        writeFile(path, smallObf());
        job = QtConcurrent::run(regionalDownload, req);
        QTRY_VERIFY(job.isFinished());
        QVERIFY(job.result().error.isEmpty());
        QVERIFY(job.result().added);
        QCOMPARE(api->archives, 0);
        QCOMPARE(api->catalogues, 1);
    }
    void libraryWhileDownloading() {
        auto explicitFolder = folder + "/autre dossier";
        Planner w(empty, false, false, explicitFolder);
        ready(w);
        w.openTrack(directTrack({{42.50, 1.51}, {42.52, 1.54}, {42.51, 1.51}}));
        auto original = gpx(*w.current());
        const int cursor = w.historyState().cursor();
        auto *input = start(w);
        api->hold = true;
        QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE(w.findChild<QListWidget *>("suggestions")->count(), 3);
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(!api->held.isNull());
        bool refreshed = false;
        QTimer::singleShot(50, &w, [&] {
            auto *dialog = QApplication::activeModalWidget();
            if (!dialog)
                return;
            auto *near = dialog->findChild<QListWidget *>("placeMaps");
            auto *maps = dialog->findChild<QListWidget *>("mapsList");
            if (near && maps && maps->count() && api->held) {
                auto *first = maps->item(0);
                first->setCheckState(Qt::Checked);
                auto name = first->text();
                api->resume();
                refreshed = QTest::qWaitFor(
                    [&] {
                        return near->count() && near->item(0)->text().contains("hors ligne") &&
                               maps->count() > 1 && maps->item(0)->toolTip() == region + ".obf" &&
                               maps->item(1)->text() == name && maps->item(1)->checkState() == Qt::Checked;
                    },
                    3500);
            }
            dialog->close();
        });
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier);
        QVERIFY(refreshed);
        QVERIFY(installedRegion(*w.canvas()->atlas(), region));
        QVERIFY(!QFileInfo::exists(folder + "/" + region + ".obf"));
        QCOMPARE(readFile(explicitFolder + "/" + region + ".obf"), smallObf());
        QVERIFY(w.current());
        QCOMPARE(gpx(*w.current()), original);
        QCOMPARE(w.historyState().cursor(), cursor);
    }
    void switchDocument() {
        Planner w(empty, false);
        ready(w);
        api->hold = true;
        auto *input = start(w);
        QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE(w.findChild<QListWidget *>("suggestions")->count(), 3);
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(!api->held.isNull());
        w.openTrack(directTrack({{43.64, 1.44}, {43.65, 1.43}}));
        QTRY_VERIFY(api->held.isNull());
        QVERIFY(!w.findChild<QFrame *>("regionDownload")->isVisible());
        QVERIFY(!w.findChild<BaseMapMenu *>()->hasTarget());
        QVERIFY(w.canvas()->atlas()->files.empty());
        QTRY_VERIFY(QDir(folder).entryList(QDir::Hidden | QDir::Files | QDir::NoDotAndDotDot).empty());
    }
    void catalogueExpired() {
        LoadRequest req{WorldSources::configured(), folder, folder + "/catalogue", city, empty, {}};
        auto job = QtConcurrent::run(regionalDownload, req);
        QTRY_VERIFY(job.isFinished());
        QVERIFY(job.result().error.isEmpty());
        req.maps = std::make_shared<const Atlas>(Atlas::defaultFiles(folder));
        QFile f(req.cache + "/regions.ocbf");
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(QDateTime::currentDateTimeUtc().addDays(-16), QFile::FileModificationTime));
        f.close();
        api->fail = true;
        job = QtConcurrent::run(regionalDownload, req);
        QTRY_VERIFY(job.isFinished());
        QVERIFY(job.result().error.isEmpty() && !job.result().added);
        QCOMPARE(api->polygons, 1);
        QCOMPARE(api->catalogues, 1);
        QCOMPARE(api->archives, 1);
    }
    void localStreets() {
        auto maps = std::make_shared<const Atlas>(Atlas::defaultFiles());
        if (!installedRegion(*maps, "France_occitania_haute-garonne_europe"))
            QSKIP("Haute-Garonne absente.");
        Planner w(maps, false);
        ready(w);
        auto *input = w.findChild<QLineEdit *>("search");
        auto *list = w.findChild<QListWidget *>("suggestions");
        QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
        QTest::keyClicks(input, "Capitole, Toulouse");
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(distance(unproject(w.canvas()->view().center), Geo{43.6045, 1.444}) < 250.);
        QVERIFY(!w.findChild<QFrame *>("regionDownload")->isVisible());
        QCOMPARE(api->polygons, 0);
        QCOMPARE(api->searches, 0);
        auto *menu = w.findChild<BaseMapMenu *>();
        auto choices = menu->choices();
        QCOMPARE(choices.front().text, QString("OSM Standard · Haute-Garonne · hors ligne"));
        QCOMPARE(choices.back().type, MapChoice::Scan100);
        if (!installedRegion(*maps, "Japan_kanto_tokyo_asia")) {
            QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
            QTest::keyClicks(input, "Tokyo");
            QTRY_VERIFY(list->isVisible());
            QVERIFY(list->currentItem()->text().contains("dans le monde"));
            QCOMPARE(api->searches, 0);
        }
    }
    void realCatalogue() {
        auto dir = qEnvironmentVariable("OFFROAD_TEST_WORLD");
        if (dir.isEmpty())
            QSKIP("Catalogue régional facultatif absent.");
        auto catalogue =
            RegionIndex::read(dir + "/catalogue/regions.ocbf", readFile(dir + "/catalogue/cartes.xml.gz"));
        QVERIFY(catalogue.size() > 950);
        const std::pair<Geo, QString> examples[] = {
            {{42.4979, 1.5032}, "Andorra_europe"},
            {{41.386, 2.17}, "Spain_catalunya_europe"},
            {{48.856, 2.35}, "France_ile-de-france_europe"},
            {{35.68, 139.76}, "Japan_kanto_tokyo_asia"},
            {{51.507, -.128}, "Gb_england_greater-london_europe"},
            {{40.713, -74.006}, "Us_new-york_new-york-city_northamerica"},
            {{45.501, -73.567}, "Canada_quebec_montreal_northamerica"},
            {{-33.87, 151.2}, "Australia-oceania_new-south-wales_australia-oceania"},
            {{41.92, 8.74}, "France_corse_europe"},
            {{43.73235, 7.42768}, "Monaco_europe"},
            {{-20.88, 55.45}, "Reunion_africa"},
            {{37.56, 126.98}, "South-korea_asia"},
            {{42.96, 1.6}, "France_occitania_ariege_europe"},
            {{43.61, 1.44}, "France_occitania_haute-garonne_europe"},
            {{-22.91, -43.17}, "Brazil_rio-de-janeiro_southamerica"},
            {{-1.29, 36.82}, "Kenya_africa"},
            {{21.3, -157.86}, "Us_hawaii_northamerica"}};
        for (auto &[p, name] : examples) {
            const auto areas = catalogue.at(p);
            QVERIFY2(!areas.empty(), qPrintable(name));
            QCOMPARE(areas.front().name, name);
        }
        Atlas atlas(Atlas::defaultFiles(dir + "/maps"));
        QVERIFY(installedRegion(atlas, region));
        QCOMPARE(coveringMap(atlas, {42.4979, 1.5032}), region);
        QVERIFY(coveringMap(atlas, {41.386, 2.17}).isEmpty());
    }
};
QTEST_MAIN(WorldTests)
#include "testworld.moc"
