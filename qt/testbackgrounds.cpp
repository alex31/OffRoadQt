// SPDX-License-Identifier: GPL-3.0-or-later
#include "basemenu.h"
#include "bayo.h"
#include "bayoarchive.h"
#include "ignviewer.h"
#include "planner.h"
#include "style.h"
#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <QtEndian>
#include <cstring>

using namespace offroad;
namespace {
void put(QByteArray &data, qsizetype offset, quint32 value) {
    qToLittleEndian(value, data.data() + offset);
}
// Quatre carrés de couleur, 400 pixels sur 10 km. Aucun fond IGN ou
// fichier Garmin n'est inclus dans les sources ni requis pour les tests.
QByteArray sheet() {
    constexpr int start = bayo::headerSize;
    constexpr int block = bayo::blockHeader;
    QByteArray data(start + block + 16 + 4 * 40000, '\0');
    data.replace(0, 4, "BAYO");
    put(data, 8, 1);
    put(data, 12, 10);
    put(data, 44, start);
    data.replace(192, 8, "F054_090");
    put(data, start, data.size() - start);
    put(data, start + 12, 10);
    put(data, start + 16, 200);
    put(data, start + 20, 200);
    put(data, start + 24, 4);
    for (int i = 0; i < 4; ++i) {
        put(data, start + block + i * 4, 40000);
        const int offset = start + 28 + 3 * (i + 1);
        data[offset] = char(20 + i);
        data[offset + 1] = char(110 + i);
        data[offset + 2] = char(190 + i);
        std::memset(data.data() + start + block + 16 + 40000 * i, i + 1, 40000);
    }
    return data;
}
QByteArray iso() {
    constexpr int sector = 2048;
    QByteArray data(1300 * sector, '\0');
    int pvd = 16 * sector;
    data.replace(pvd, 6, QByteArray("\1CD001", 6));
    put(data, pvd + 80, 1300);
    qToBigEndian<quint32>(1300, data.data() + pvd + 84);
    qToLittleEndian<quint16>(sector, data.data() + pvd + 128);
    auto entry = [&](int pos, QByteArray name, int start, int length, bool dir) {
        data[pos] = char(34 + name.size());
        put(data, pos + 2, start);
        put(data, pos + 10, length);
        data[pos + 25] = dir ? 2 : 0;
        data[pos + 32] = char(name.size());
        data.replace(pos + 33, name.size(), name);
    };
    entry(pvd + 156, QByteArray(1, '\0'), 20, sector, true);
    entry(20 * sector, "TEST_CD", 21, sector, true);
    entry(21 * sector, "CARTES", 22, sector, true);
    auto tile = sheet();
    entry(22 * sector, "909_549F.BYO;1", 25, tile.size(), false);
    data.replace(25 * sector, tile.size(), tile);
    QRandomGenerator gen(1065);
    for (int i = 130 * sector; i + 4 < data.size(); i += 4)
        put(data, i, gen.generate());
    return data;
}
void save(const QString &name, const QByteArray &data) {
    QFile f(name);
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(data) != data.size())
        throw Error(f.errorString());
}
QByteArray read(const QString &file) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        throw Error(f.errorString());
    return f.readAll();
}
auto empty = std::make_shared<const Atlas>(QStringList{});
} // namespace

class BackgroundTests : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    QString input, disc;
  private slots:
    void initTestCase() {
        QVERIFY(tmp.isValid());
        qputenv("XDG_DATA_HOME", tmp.filePath("data").toLocal8Bit());
        qputenv("XDG_CACHE_HOME", tmp.filePath("cache").toLocal8Bit());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.filePath("config"));
        applyStyle();
        input = tmp.filePath("quadrants.byo");
        disc = tmp.filePath("couleurs.iso");
        save(input, sheet());
        save(disc, iso());
    }
    void projection_data() {
        QTest::addColumn<double>("lat");
        QTest::addColumn<double>("lon");
        QTest::addColumn<double>("east");
        QTest::addColumn<double>("north");
        QTest::addColumn<bool>("island");
        // Valeurs indépendantes vérifiées avec PROJ / cs2cs.
        QTest::newRow("Foix") << 42.963 << 1.606 << 540269.55 << 1773616.90 << false;
        QTest::newRow("Toulouse") << 43.61 << 1.449 << 528247.74 << 1845749.26 << false;
        QTest::newRow("Paris") << 48.8566 << 2.3522 << 601152.30 << 2428695.90 << false;
        QTest::newRow("Ajaccio") << 41.919 << 8.737 << 530666.94 << 178427.46 << true;
        QTest::newRow("Bastia") << 42.704 << 9.449 << 582287.38 << 269988.79 << true;
    }
    void projection() {
        QFETCH(double, lat);
        QFETCH(double, lon);
        QFETCH(double, east);
        QFETCH(double, north);
        QFETCH(bool, island);
        auto zone = island ? bayo::Zone::Corsica : bayo::Zone::Mainland;
        auto point = bayo::lambert({lat, lon}, zone);
        QVERIFY(std::abs(point.x() - east) < .05);
        QVERIFY(std::abs(point.y() - north) < .05);
        QVERIFY(distance(bayo::fromLambert(point, zone), {lat, lon}) < .01);
    }
    void cartoRaster() {
        const auto data = sheet();
        auto info = bayo::readSheet(data, data.size());
        QCOMPARE(info.name, "F054_090");
        auto &level = info.best(4);
        QCOMPARE(level.factor, 10);
        auto grid = bayo::readGrid(level, QByteArrayView(data).sliced(level.offset));
        QCOMPARE(grid.side, 2);
        for (int i = 0; i < 4; ++i) {
            auto bytes = QByteArrayView(data).sliced(grid.starts[i], 40000);
            auto img = bayo::decode(grid, bytes);
            QCOMPARE(img.pixel(0, 0), qRgb(190 + i, 110 + i, 20 + i));
            QVERIFY_EXCEPTION_THROWN(bayo::decode(grid, bytes.first(39999)), Error);
        }
        auto bad = data;
        put(bad, 44, 0);
        QVERIFY_EXCEPTION_THROWN(bayo::readSheet(bad, bad.size()), Error);
        put(bad, level.offset + bayo::blockHeader, 2000000);
        QVERIFY_EXCEPTION_THROWN(bayo::readGrid(level, QByteArrayView(bad).sliced(level.offset)), Error);
    }
    void runs() {
        bayo::Grid g;
        g.tile = QSize(8, 3);
        g.compressed = true;
        for (int i = 0; i < 256; ++i)
            g.palette << qRgb(i, i, i);
        // Une ligne brute, trois groupes de longueurs 2/3/3 codées sur 3
        // bits, puis huit pixels identiques codés sur 4 bits. Ordre bas-haut.
        QByteArray data = QByteArray::fromHex("00000102030405060708 40032900a0 0506070809 8001708017");
        auto image = bayo::decode(g, data);
        QCOMPARE(image.pixelIndex(2, 0), 23);
        for (int x = 0; x < 8; ++x) {
            QCOMPARE(image.pixelIndex(x, 2), x + 1);
            QCOMPARE(image.pixelIndex(x, 1), x < 2 ? 5 : x < 5 ? x + 4 : 9);
        }
        data[12] = char(0xff);
        QVERIFY_EXCEPTION_THROWN(bayo::decode(g, data), Error);
    }
    void archives() {
        bayo::Disc image(disc);
        auto entries = image.directory();
        QCOMPARE(entries.size(), size_t(1));
        auto source = entries.at("909_549F.BYO");
        QCOMPARE(image.readAt(source.offset, source.size), sheet());
        const auto bzip = QStandardPaths::findExecutable("bzip2");
        if (bzip.isEmpty())
            QSKIP("bzip2 absent pour le test de génération de l’archive");
        QProcess proc;
        proc.start(bzip, {"-9c", disc});
        QVERIFY(proc.waitForFinished(30000));
        QCOMPARE(proc.exitCode(), 0);
        auto packed = proc.readAllStandardOutput();
        auto file = tmp.filePath("essai.ISO.bz2");
        save(file, packed);
        const auto cache = tmp.filePath("controle");
        bayo::Disc compressed(file, cache);
        QVERIFY(!compressed.indexed());
        QCOMPARE(compressed.directory().size(), size_t(1));
        QVERIFY_EXCEPTION_THROWN(compressed.index([] { return true; }), Error);
        QVERIFY(!compressed.indexed());
        compressed.index();
        QCOMPARE(compressed.size(), image.size());
        bayo::Disc restored(file, cache);
        QVERIFY(restored.indexed());
        for (int i = 0; i < 20; ++i) {
            qint64 at = (image.size() - 110001) * i / 19;
            QCOMPARE(restored.readAt(at, 110001), image.readAt(at, 110001));
        }
        QVERIFY_EXCEPTION_THROWN(restored.readAt(restored.size() - 1, 2), Error);
        auto damaged = tmp.filePath("tronque.iso.bz2");
        save(damaged, packed.first(packed.size() - 10));
        bayo::Disc incomplete(damaged, cache);
        QVERIFY_EXCEPTION_THROWN(incomplete.index(), Error);
        packed[packed.size() / 2] ^= char(1);
        auto mismatch = tmp.filePath("incomplet.iso.bz2");
        save(mismatch, packed);
        bayo::Disc partial(mismatch, cache);
        partial.index();
        QVERIFY(partial.partial());
        QVERIFY(!partial.readable({0, partial.size()}));
        QCOMPARE(partial.readAt(0, 16384), image.readAt(0, 16384));
        QCOMPARE(partial.readAt(partial.size() - 521, 521), image.readAt(image.size() - 521, 521));
        bayo::Disc next(mismatch, cache);
        QVERIFY(next.partial());
        QCOMPARE(next.size(), image.size());
        QVERIFY_EXCEPTION_THROWN(next.readAt(partial.size() / 2, 1), Error);
    }
    void orientation() {
        auto by = openLocalMap(input);
        auto cd = openLocalMap(disc);
        const auto center = bayo::fromLambertII({545000, 1775000});
        for (double dpr : {1., 1.45, 2.}) {
            View v{project(center), 15.2, {800, 600}, dpr};
            auto image = renderLocalMap(*empty, v, by);
            QVERIFY2(image.error.isEmpty(), qPrintable(image.error));
            QVERIFY2(image.backgroundObjects > 0, qPrintable(image.backgroundNote));
            QCOMPARE(image.image, renderLocalMap(*empty, v, cd).image);
            auto p = [&](int x, int y) { return image.image.pixel(qRound(dpr * x), qRound(dpr * y)); };
            QCOMPARE(p(220, 210), qRgb(192, 112, 22));
            QCOMPARE(p(580, 210), qRgb(193, 113, 23));
            QCOMPARE(p(220, 410), qRgb(190, 110, 20));
            QCOMPARE(p(580, 410), qRgb(191, 111, 21));
        }
        View out{project({51., 5.}), 15., {600, 420}};
        auto map = renderLocalMap(*empty, out, cd);
        QCOMPARE(map.image, render(*empty, out).image);
        QVERIFY(map.credit.isEmpty());
        QVERIFY(!map.backgroundNote.isEmpty());
        QVERIFY(renderLocalMap(*empty, out, cd, [] { return true; }).image.isNull());
    }
    void noImage() {
        auto bad = tmp.filePath("invalide.img");
        save(bad, QByteArray(4096, 0));
        QVERIFY_EXCEPTION_THROWN(openLocalMap(bad), Error);
        QVERIFY_EXCEPTION_THROWN(openLocalMap(tmp.filePath("inconnu.byo")), Error);
        auto badIso = tmp.filePath("invalide.iso");
        save(badIso, QByteArray(64000, 0));
        QVERIFY_EXCEPTION_THROWN(openLocalMap(badIso), Error);
    }
    void officialLinks() {
        for (bool detail : {true, false})
            for (bool embed : {true, false}) {
                auto u = ignLink({42.963, 1.606}, 19, detail, embed);
                QCOMPARE(u.scheme(), "https");
                QCOMPARE(u.host(), "cartes.gouv.fr");
                QCOMPARE(u.path().endsWith("/embed"), embed);
                QUrlQuery q(u);
                QCOMPARE(q.queryItems().size(), 4);
                QCOMPARE(q.queryItemValue("c"), "1.606000,42.963000");
                QCOMPARE(q.queryItemValue("z"), detail ? "16" : "14");
                QVERIFY(q.queryItemValue("l").startsWith(detail ? "GEOGRAPHICALGRIDSYSTEMS.MAPS.SCAN25TOUR$"
                                                                : "SCAN100_PYR-JPEG_WLD_WM_WMTS_3D$"));
                QCOMPARE(q.queryItemValue(embed ? "permalinkShare" : "permalink"), "yes");
            }
    }

    void switchWhileEditing() {
        auto base = openLocalMap(disc);
        auto alt = openLocalMap(input);
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        w.activateWindow();
        const auto src = importGpx(read(TEST_ROOT "/demonstration/qt/boucle-foix.gpx"));
        w.openTrack(src);
        MapWidget *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(w.isActiveWindow() && m->ready(), 12000);
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 12000);
        auto *a = w.findChild<QSpinBox *>("deskFirst"), *b = w.findChild<QSpinBox *>("deskLast");
        QVERIFY(a && b);
        a->setValue(410);
        b->setValue(697);
        m->locate(bayo::fromLambertII({545000, 1775000}), 15.);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 12000);
        auto initial = m->view();
        auto track = w.current();
        auto cursor = w.historyState().cursor();
        auto verify = [&] {
            QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 12000);
            QCOMPARE(m->view().zoom, initial.zoom);
            QCOMPARE(m->view().center, initial.center);
            QCOMPARE(w.current(), track);
            QCOMPARE(w.historyState().cursor(), cursor);
            QCOMPARE(a->value(), 410);
            QCOMPARE(b->value(), 697);
        };
        w.useBaseMap(base);
        verify();
        QCOMPARE(m->baseMap(), base);
        QVERIFY(m->lastImage().backgroundObjects > 0);
        const auto screenshot = m->lastImage().image;
        QTest::keyClick(m, Qt::Key_F12);
        verify();
        QVERIFY(!m->baseMap());
        QVERIFY(m->lastImage().image != screenshot);
        QTest::keyClick(m, Qt::Key_F12);
        verify();
        QCOMPARE(m->lastImage().image, screenshot);
        m->setBaseMap(alt);
        m->setBaseMap({});
        m->setBaseMap(base);
        verify();
        QCOMPARE(m->lastImage().view.backgroundId, base->serial);
        QCOMPARE(m->lastImage().image, screenshot);
        QCOMPARE(gpx(src), gpx(*w.current()));
        auto *menu = w.findChild<QPushButton *>("mapBackground");
        QVERIFY(menu && menu->isVisible());
        QVERIFY(!menu->geometry().intersects(m->findChild<QPushButton *>("trails")->geometry()));
    }
    void localLibrary() {
        const auto active = openLocalMap(input);
        BaseMapMenu::registerFiles({active, active});
        const QString path = tmp.filePath("data/OffRoadQt/fonds.json");
        QVERIFY(QFile::exists(path));
        QCOMPARE(read(path).count(input.toUtf8()), 1);
        {
            Planner w(empty, true);
            w.resize(1600, 1200);
            w.show();
            w.activateWindow();
            auto *m = w.canvas();
            m->locate(bayo::fromLambertII({545000, 1775000}), 15.);
            QTRY_VERIFY_WITH_TIMEOUT(w.isActiveWindow() && m->ready(), 12000);
            QVERIFY(!m->baseMap());
            QTest::keyClick(m, Qt::Key_F12);
            QTRY_VERIFY_WITH_TIMEOUT(m->baseMap() && m->ready(), 12000);
            QCOMPARE(m->baseMap()->path, input);
            QVERIFY(w.close());
        }
        {
            Planner w(empty, true);
            w.resize(1600, 1200);
            w.show();
            w.activateWindow();
            auto *m = w.canvas();
            QTRY_VERIFY_WITH_TIMEOUT(m->baseMap() && m->ready(), 12000);
            QCOMPARE(m->baseMap()->path, input);
            QTest::mouseClick(m->baseButton(), Qt::LeftButton);
            QTRY_VERIFY(QApplication::activePopupWidget());
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu && menu->findChild<QAction *>("baseIgn"));
            auto *osm = menu->findChild<QAction *>("baseOsm");
            QVERIFY(osm);
            menu->setActiveAction(osm);
            QTest::keyPress(menu, Qt::Key_Return);
            QTest::keyRelease(m, Qt::Key_Return);
            QTRY_VERIFY_WITH_TIMEOUT(!m->baseMap() && m->ready(), 12000);
            QVERIFY(w.close());
        }
    }
    void osmTrailsOnBackground() {
        auto maps = std::make_shared<const Atlas>(Atlas::defaultFiles());
        if (!maps->routable())
            QSKIP("Aucun OBF régional");
        View v{project({42.926, 1.605}), 16., {845, 655}};
        auto ordinary = render(*maps, v);
        if (ordinary.trails.empty())
            QSKIP("Carte d’Ariège absente");
        Backdrop local;
        local.credit = "Test";
        local.image = QImage(v.size, QImage::Format_ARGB32_Premultiplied);
        local.image.fill(Qt::white);
        auto combined = render(*maps, v, {}, local);
        QCOMPARE(combined.trails.size(), ordinary.trails.size());
        for (size_t i = 0; i < ordinary.trails.size(); ++i) {
            auto &a = ordinary.trails.at(i), &b = combined.trails.at(i);
            QCOMPARE(a.path, b.path);
            QCOMPARE(a.grades.levels, b.grades.levels);
            QCOMPARE(a.privateAccess, b.privateAccess);
        }
        QVERIFY(combined.image != ordinary.image);
        QVERIFY(combined.image != local.image);
        v.trails = false;
        auto hidden = render(*maps, v, {}, local);
        QVERIFY(hidden.trails.empty());
        QVERIFY(hidden.image != combined.image);
    }
    void partialBackgroundOpacity() {
        auto maps = std::make_shared<const Atlas>(Atlas::defaultFiles());
        if (!installedRegion(*maps, "France_occitania_ariege_europe"))
            QSKIP("Ariège absente");
        View v{project({42.91319, 1.58041}), 16.75, {780, 530}};
        v.overview = true; // Isoler les traits des noms de lieux.
        auto osm = render(*maps, v);
        Backdrop local;
        local.image = QImage(v.size, QImage::Format_ARGB32_Premultiplied);
        local.image.fill(Qt::white);
        auto all = render(*maps, v, {}, local);
        const int half = v.size.width() / 2;
        local.partial = true;
        local.image.fill(Qt::transparent);
        {
            QPainter p(&local.image);
            p.fillRect(0, 0, half, v.size.height(), Qt::white);
        }
        auto partial = render(*maps, v, {}, local);
        QVERIFY(!partial.alternateImage.isNull());
        for (bool dim : {false, true}) {
            osm.setSubdued(dim);
            all.setSubdued(dim);
            partial.setSubdued(dim);
            QCOMPARE(partial.image.copy(0, 0, half, v.size.height()),
                     all.image.copy(0, 0, half, v.size.height()));
            QCOMPARE(partial.image.copy(half, 0, half, v.size.height()),
                     osm.image.copy(half, 0, half, v.size.height()));
        }
    }
    void routeAcrossBackgrounds() {
        auto maps = std::make_shared<const Atlas>(Atlas::defaultFiles());
        if (std::none_of(maps->files.begin(), maps->files.end(),
                         [](auto &m) { return m->fileName.contains("occitania_ariege_"); }))
            QSKIP("Ariège absente");
        const auto src = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        const auto reference = gpx(src);
        Planner w(maps, false);
        w.resize(1600, 1200);
        w.show();
        w.activateWindow();
        w.openTrack(src);
        auto *m = w.canvas();
        auto wait = [&] {
            w.activateWindow();
            QTRY_VERIFY_WITH_TIMEOUT(m->ready() && !w.calculating() && w.isActiveWindow(), 20000);
        };
        wait();
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        wait();
        QTest::keyClick(m, Qt::Key_F6);
        auto *a = w.findChild<QSpinBox *>("deskFirst"), *b = w.findChild<QSpinBox *>("deskLast");
        QVERIFY(a && b);
        a->setValue(116);
        b->setValue(216);
        m->locate(src.points[195].geo, 15);
        wait();
        QList<LocalMapPtr> backgrounds;
        backgrounds.append(LocalMapPtr{});
        backgrounds.append(openLocalMap(input));
        for (auto path :
             qEnvironmentVariable("OFFROAD_TEST_FONDS").split(QDir::listSeparator(), Qt::SkipEmptyParts))
            backgrounds.append(openLocalMap(path));
        QByteArray applied;
        auto initial = m->view();
        auto baseline = w.historyState().cursor();
        for (auto &base : backgrounds) {
            w.useBaseMap(base);
            wait();
            QCOMPARE(m->view().center, initial.center);
            QCOMPARE(m->view().zoom, initial.zoom);
            QCOMPARE(a->value(), 116);
            QCOMPARE(b->value(), 216);
            auto from = m->view().screen(project(src.points[195].geo)).toPoint();
            auto to = m->view().screen(project({42.9442112, 1.6139656})).toPoint();
            QTest::mousePress(m, Qt::LeftButton, Qt::ControlModifier, from);
            QTest::mouseMove(m, to, 6);
            QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 8000);
            QTest::mouseRelease(m, Qt::LeftButton, Qt::ControlModifier, to);
            QTRY_VERIFY_WITH_TIMEOUT(!w.draggingTrace(), 12000);
            wait();
            QCOMPARE(w.historyState().cursor(), baseline + 1);
            auto bytes = gpx(*w.current());
            QVERIFY(bytes != reference);
            if (applied.isEmpty())
                applied = bytes;
            else
                QCOMPARE(bytes, applied);
            QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
            wait();
            QCOMPARE(gpx(*w.current()), reference);
            QCOMPARE(w.historyState().cursor(), baseline);
        }
    }
    void fallbackLevel() {
        // Une ligne corrompue sur la couche la plus fine ne doit pas
        // empêcher de consulter le niveau intact de la même feuille.
        auto first = sheet();
        auto second = sheet().mid(bayo::headerSize);
        put(first, 8, 2);
        put(first, 16, 20);
        put(first, 48, first.size());
        put(first, bayo::headerSize + 4, 1);
        second.resize(bayo::blockHeader + 4 + 40000);
        put(second, 0, second.size());
        put(second, 12, 20);
        put(second, 24, 1);
        put(second, bayo::blockHeader, 40000);
        std::memset(second.data() + bayo::blockHeader + 4, 4, 40000);
        auto name = tmp.filePath("niveau.byo");
        save(name, first + second);
        const auto center = bayo::fromLambertII({545000, 1775000});
        View v{project(center), 15., {750, 540}};
        auto screen = renderLocalMap(*empty, v, openLocalMap(name));
        QVERIFY(!screen.credit.isEmpty());
        QVERIFY(screen.backgroundNote.contains("endommagée"));
        QCOMPARE(screen.image.pixel(100, 100), qRgb(193, 113, 23));
    }
    void realData_data() {
        QTest::addColumn<QString>("file");
        QTest::newRow("dalle de contrôle") << input;
        auto files =
            qEnvironmentVariable("OFFROAD_TEST_FONDS").split(QDir::listSeparator(), Qt::SkipEmptyParts);
        for (int i = 0; i < files.size(); ++i)
            QTest::newRow(qPrintable(QString("fond local %1").arg(i + 1))) << files[i];
    }
    void realData() {
        QFETCH(QString, file);
        auto layer = openLocalMap(file);
        auto geo = file == input ? bayo::fromLambertII({545000, 1775000}) : Geo{42.963, 1.606};
        for (double zoom : {14., 15.6, 17.}) {
            View v{project(geo), zoom, {850, 695}, 1.45};
            auto frame = renderLocalMap(*empty, v, layer);
            QVERIFY2(frame.backgroundObjects > 0, qPrintable(frame.backgroundNote));
            QVERIFY(frame.error.isEmpty());
            QVERIFY(!frame.credit.isEmpty());
            QCOMPARE(frame.image.size(), v.size * v.dpr);
            QCOMPARE(frame.image.devicePixelRatio(), v.dpr);
        }
    }
};
QTEST_MAIN(BackgroundTests)
#include "testbackgrounds.moc"
