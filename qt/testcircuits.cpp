// SPDX-License-Identifier: GPL-3.0-or-later
#include "adaptation.h"
#include "circuit.h"
#include "planner.h"
#include "style.h"
#include <QFile>
#include <QLabel>
#include <QProcess>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <set>

using namespace offroad;
namespace {
const Geo centre{43.6045, 1.444}, nord{43.613, 1.447}, sud{43.5963, 1.436}, est{43.600, 1.457};
const std::vector<Geo> eight{centre, nord, centre, sud};

// Contrôle indépendant sur les coordonnées du GPX exporté. Deux points
// identiques à la jonction d'étapes ne constituent pas une voie parcourue.
void checkCircuit(const Track &t) {
    QVERIFY(!t.points.empty());
    QVERIFY(t.points.front().geo == t.points.back().geo);
    QVERIFY(!t.partialRouting);
    QVERIFY(!t.hasPrivateAccess());
    QVERIFY(!t.sections.empty());
    std::set<std::pair<quint64, quint64>> seen;
    for (size_t i = 1; i < t.points.size(); ++i) {
        QVERIFY(!t.points[i].newPart);
        auto u = project(t.points[i - 1].geo).key(), v = project(t.points[i].geo).key();
        if (u != v)
            QVERIFY2(seen.emplace(std::min(u, v), std::max(u, v)).second,
                     qPrintable(QString("Tronçon repris au relevé %1").arg(i + 1)));
    }
    QVERIFY(seen.size() >= 3);
}
Track read(const QString &name) {
    QFile f(name);
    if (!f.open(QIODevice::ReadOnly))
        throw Error(f.errorString());
    return importGpx(f.readAll());
}
} // namespace

class CircuitTests : public QObject {
    Q_OBJECT
    Maps maps;
    bool available(QString part) const {
        return std::any_of(maps->files.begin(), maps->files.end(),
                           [&](const auto &f) { return f->fileName.contains("occitania_" + part + "_"); });
    }
  private slots:
    void initTestCase() {
        applyStyle();
        maps = std::make_shared<const Atlas>(Atlas::defaultFiles());
    }
    void topology() {
        XY c = project(centre);
        auto p = [c](int x, int y) { return XY{c.x + x * 1000, c.y + y * 1000}; };
        auto a = p(-4, 0), b = p(-2, -3), d = p(2, -3), e = p(4, 0), f = p(2, 3), g = p(-2, 3);
        auto tip = p(10, 0), remote = p(16, 0), oneWay = p(8, 5);
        std::vector<std::pair<XY, XY>> links{{c, a},
                                             {a, b},
                                             {b, c},
                                             {c, d},
                                             {d, e},
                                             {e, c},
                                             {c, f},
                                             {f, g},
                                             {g, c},
                                             // Ni une impasse répétée deux fois, ni un pont vers un autre
                                             // cycle, ni un triangle à sens interdit ne forment un pétale.
                                             {e, tip},
                                             {tip, e},
                                             {e, tip},
                                             {tip, e},
                                             {tip, remote},
                                             {remote, tip},
                                             {remote, p(16, -2)},
                                             {p(16, -2), p(19, -2)},
                                             {p(19, -2), remote},
                                             {f, oneWay},
                                             {oneWay, p(8, 7)},
                                             {f, p(8, 7)}};
        CircuitCore core(links, c, 60., {});
        for (auto q : {c, a, b, d, e, f, g})
            QVERIFY(core.contains(q));
        for (auto q : {tip, remote, oneWay, p(8, 7)})
            QVERIFY(!core.contains(q));
        auto hubs = core.junctions(a, 3);
        QCOMPARE(hubs.size(), size_t(1));
        QVERIFY(hubs.front() == c);
        QVERIFY(core.junctions(c, 4).empty());
        auto walk = [](std::initializer_list<XY> points) {
            Track t;
            for (auto p : points)
                t.points.push_back({unproject(p)});
            return t;
        };
        QVERIFY(isCircuit(walk({c, a, b, c, c, d, e, c, f, g, c})));
        QVERIFY(!isCircuit(walk({c, a, b, c, d, e, c, d, e, c})));
        QVERIFY(!isCircuit(walk({c, a, b, c, d, c})));
        QVERIFY(!isCircuit(walk({c, a, b, d})));
        auto split = walk({c, a, b, c});
        split.points[1].newPart = true;
        QVERIFY(!isCircuit(split));
        QVERIFY_EXCEPTION_THROWN(CircuitCore(links, c, 60., [] { return true; }), Error);
        QVERIFY_EXCEPTION_THROWN(CircuitCore({{c, a}, {a, c}, {a, b}, {b, a}}, c, 10., {}), Error);
        QVERIFY_EXCEPTION_THROWN(CircuitCore({}, c, 10., {}), Error);
    }
    void parallelWays() {
        const auto origin = project(centre);
        const auto u = metresPerUnit(origin.y);
        auto p = [&](int east, int north) {
            return XY{origin.x + qRound(east / u), origin.y - qRound(north / u)};
        };
        Counterflow cost(origin);
        cost.store(p(0, 0), p(200, 0));
        QVERIFY(cost.penalty(p(120, 8), p(70, 8)) > 0.);
        QCOMPARE(cost.penalty(p(70, 8), p(120, 8)), 0.);
        QCOMPARE(cost.penalty(p(100, -30), p(100, 30)), 0.);
        QCOMPARE(cost.penalty(p(120, 35), p(70, 35)), 0.);
    }
    void plan_data() {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<int>("petals");
        QTest::newRow("moto-deux-points") << QString("enduro") << 1;
        QTest::newRow("moto-huit") << QString("enduro") << 2;
        QTest::newRow("vtt-trefle") << QString("vtt") << 3;
        QTest::newRow("moto-trefle") << QString("enduro") << 3;
        QTest::newRow("rando-huit") << QString("rando") << 2;
    }
    void plan() {
        if (!available("haute-garonne"))
            QSKIP("Haute-Garonne absente");
        QFETCH(QString, mode);
        QFETCH(int, petals);
        auto points = eight;
        if (petals == 1)
            points.resize(2);
        if (petals == 3)
            points.insert(points.end(), {centre, est});
        if (petals == 3 && mode == "enduro") {
            const Geo hub{43.6471197, 1.4391875};
            points = {hub, {43.6513429, 1.4473564}, hub, {43.6374934, 1.4441748},
                      hub, {43.6465419, 1.4291613}};
        }
        Options o{mode};
        auto result = routeLoop(maps, points, o);
        checkCircuit(result);
        auto exported = importGpx(mobileGpx(result));
        checkCircuit(exported);
        QCOMPARE(result.stops.size(), points.size() + 1);
        QCOMPARE(result.offsets.size(), result.stops.size());
        for (size_t i = 0; i < points.size(); ++i) {
            auto g = result.points.at(result.stops.at(i)).geo;
            QVERIFY(distance(g, points[i]) < 1000.1);
            if (i % 2 == 0)
                QVERIFY(g == result.points.front().geo);
        }
        if (petals == 3 && mode == "enduro") {
            for (auto shift : result.offsets)
                QVERIFY(shift < 1.);
        }
        QCOMPARE(result.mode, mode);
        QCOMPARE(routePassages(exported).size(), points.size() - 1);
    }
    void impossibleOrCancelled() {
        auto missing = std::make_shared<const Atlas>(QStringList{});
        QVERIFY_EXCEPTION_THROWN(routeLoop(missing, eight, {}), Error);
        if (!available("haute-garonne"))
            QSKIP("Haute-Garonne absente");
        QVERIFY_EXCEPTION_THROWN(routeLoop(maps, {centre}, {}), Error);
        QVERIFY_EXCEPTION_THROWN(routeLoop(maps, {centre, centre}, {}), Error);
        QVERIFY_EXCEPTION_THROWN(routeLoop(maps, eight, {}, [] { return true; }), Error);
        // Une demande classique A-B-A sans mode Boucle reste possible.
        auto ordinary = route(*maps, {centre, nord, centre}, Options{"rando"});
        QCOMPARE(ordinary.stops.size(), size_t(3));
    }
    void keyboard() {
        if (!available("haute-garonne"))
            QSKIP("Haute-Garonne absente");
        Planner w(maps, false);
        w.resize(1600, 1200);
        w.show();
        Plan plan;
        plan.options.mode = "enduro";
        for (auto g : eight)
            plan.points.push_back({g, {}});
        w.setPlan(plan);
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::keyClick(&w, Qt::Key_L, Qt::ControlModifier);
        QVERIFY(w.draft().loop);
        QTest::keyClick(&w, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 20000);
        QVERIFY2(w.current(), qPrintable(w.lastError()));
        checkCircuit(*w.current());
        QCOMPARE(w.current()->stops.size(), size_t(5));
        QCOMPARE(w.draft().points.size(), size_t(4));
        QTest::keyClick(&w, Qt::Key_L, Qt::ControlModifier);
        QVERIFY(!w.draft().loop);
        QVERIFY(!w.current());
    }
    void noCircuitKeepsOriginal() {
        if (!maps->routable())
            QSKIP("Cartes absentes");
        // Zone sans OBF de routage dans un atlas limité à l'Occitanie.
        QStringList local;
        for (const auto &file : Atlas::defaultFiles())
            if (file.contains("occitania_"))
                local.push_back(file);
        if (local.empty())
            QSKIP("Occitanie absente");
        auto isolated = std::make_shared<const Atlas>(local);
        Planner w(isolated, false);
        w.resize(1600, 1200);
        w.show();
        auto track = directTrack({{49., 0.}, {49., .03}, {49.03, .04}, {49., 0.}});
        auto before = gpx(track);
        w.openTrack(track);
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        auto pos = w.historyState().cursor();
        QTest::keyClick(&w, Qt::Key_R, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(w.historyState().cursor(), pos);
        QCOMPARE(gpx(*w.current()), before);
        auto hint = w.findChild<QLabel *>("traceHint");
        QVERIFY(hint && hint->text().contains("conservée"));
        QVERIFY(!w.findChild<QSlider *>("shapeSlider")->isVisible());
    }
    void cli() {
        if (!available("haute-garonne"))
            QSKIP("Haute-Garonne absente");
        QTemporaryDir tmp;
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("XDG_CONFIG_HOME", tmp.path());
        child.setProcessEnvironment(env);
        auto file = tmp.filePath("sortie.gpx");
        auto program = QCoreApplication::applicationDirPath() + "/offroad-qt";
        child.start(program, {"-p", "moto", "--boucle", "--gpx", file, centre.text(6), nord.text(6)});
        QVERIFY(child.waitForFinished(20000));
        QVERIFY2(child.exitCode() == 0, child.readAllStandardError().constData());
        auto exported = read(file);
        checkCircuit(exported);
        QCOMPARE(exported.stops.size(), size_t(3));
    }
    void whole() {
        if (!available("ariege"))
            QSKIP("Ariège absente");
        auto track = read(TEST_ROOT "/demonstration/qt/boucle-foix.gpx");
        const auto initial = gpx(track);
        Options o{"enduro"};
        for (auto i : {4, 5, 6, 7})
            o.paths.set(TrailScale::Tracks, i, TrailUse::Excluded);
        auto avoid = nearestWay(*maps, track.points.at(140).geo, 50.);
        QVERIFY(avoid);
        o.avoidedWays.insert(avoid->id);
        auto a = adaptTrack(maps, track, o);
        QVERIFY(!a.choices.empty());
        for (auto &choice : a.choices) {
            auto &t = *choice.track;
            checkCircuit(t);
            checkCircuit(importGpx(mobileGpx(t)));
            QCOMPARE(routePassages(t).size(), routePassages(track).size());
            for (auto i : routePassages(track))
                QVERIFY(choice.oldToNew.at(i) >= 0);
            QVERIFY(t.length() > .5 * track.length());
            for (auto &s : t.sections) {
                QVERIFY(!o.avoidedWays.contains(s.id));
                QCOMPARE(o.paths.use(view(s.tags)), TrailUse::General);
            }
        }
        QCOMPARE(gpx(track), initial);
    }
    void imported() {
        const auto path = qEnvironmentVariable("OFFROAD_TEST_BOUCLE");
        if (path.isEmpty()) {
            if (!available("ariege"))
                QSKIP("Ariège absente");
        }
        auto t = path.isEmpty() ? simplifiedTrack(read(TEST_ROOT "/demonstration/qt/boucle-foix.gpx"))
                                : read(path);
        if (path.isEmpty()) {
            // GPS arrêté à quelques mètres du départ.
            t.points.back().geo.lon += .00005;
            t.summarize(false);
        }
        auto original = gpx(t);
        Options o{"enduro"};
        QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
        if (!path.isEmpty())
            o.paths = TrailRules::load(prefs.value("chemins/enduro").toStringList());
        auto candidates = adaptTrack(maps, t, o);
        QVERIFY(!candidates.choices.empty());
        for (auto &variant : candidates.choices) {
            checkCircuit(*variant.track);
            checkCircuit(importGpx(mobileGpx(*variant.track)));
            QVERIFY(variant.startOffset <= 1000.05);
            QVERIFY(variant.endOffset <= 1000.05);
            QCOMPARE(variant.track->marks, t.marks);
        }
        QCOMPARE(gpx(t), original);
    }
};
QTEST_MAIN(CircuitTests)
#include "testcircuits.moc"
