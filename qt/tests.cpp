// SPDX-License-Identifier: GPL-3.0-or-later
#include "desktop.h"
#include "maps.h"
#include "planner.h"
#include "roadbook.h"
#include "style.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QMenu>
#include <QMimeData>
#include <QProcess>
#include <QScopeGuard>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

using namespace offroad;
namespace {
const std::vector<Geo> foix{{42.963, 1.606}, {42.918, 1.582}};
const std::vector<Geo> salagou{{43.6541, 3.333}, {43.6628, 3.379}};
const std::vector<Geo> toulouse{{43.6109, 1.4532}, {43.5939, 1.4447}, {43.5820, 1.4352}};
QByteArray read(QString fileName) {
    QFile f(fileName);
    if (!f.open(QFile::ReadOnly))
        throw Error(f.errorString());
    return f.readAll();
}
QString obf(QString name) {
    for (auto file : Atlas::defaultFiles())
        if (file.contains("France_occitania_" + name + "_europe"))
            return file;
    return {};
}
QPushButton *action(Planner &w, const QString &name) {
    auto *b = w.findChild<QPushButton *>(name);
    if (!b)
        throw Error("Bouton absent · " + name);
    return b;
}
void changeRules(Planner &w, bool fromMenu, bool save, const QStringList &actions) {
    auto *m = w.canvas();
    QMenu *menu = nullptr;
    QAction *open = nullptr;
    if (fromMenu) {
        QTest::mouseClick(action(w, "options"), Qt::LeftButton);
        menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu);
        open = menu->findChild<QAction *>("trailRulesAction");
        QVERIFY(open && open->isEnabled());
        QTest::qWait(35);
    } else if (!action(w, "legend")->isChecked())
        QTest::mouseClick(action(w, "legend"), Qt::LeftButton);
    bool ok = false;
    QTimer work;
    work.setSingleShot(true);
    QObject::connect(&work, &QTimer::timeout, &w, [&] {
        auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!d)
            return;
        auto guard = qScopeGuard([&] {
            if (d->isVisible())
                d->reject();
        });
        QCOMPARE(d->objectName(), QString("trailRules"));
        for (auto &name : actions) {
            auto *b = d->findChild<QAbstractButton *>(name);
            QVERIFY2(b && b->isVisible() && b->isEnabled(), qPrintable(name));
            QTest::mouseClick(b, Qt::LeftButton);
            if (name.startsWith("exception_") && b->isChecked()) {
                auto peer = d->findChild<QCheckBox *>("general_" + name.mid(10));
                QVERIFY(peer && !peer->isChecked());
            }
        }
        auto *end = d->findChild<QPushButton *>(save ? "applyTrailRules" : "cancelTrailRules");
        QVERIFY(end);
        QTest::mouseClick(end, Qt::LeftButton);
        ok = true;
    });
    work.start(65);
    if (fromMenu)
        QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(open).center());
    else
        QTest::mouseClick(action(w, "legendRules"), Qt::LeftButton);
    QVERIFY(ok);
    m->closeLegend();
    w.activateWindow();
    QTRY_VERIFY(w.isActiveWindow());
}
void wheelAt(MapWidget *map, QPoint pos, int angle, int pixels = 0) {
    QWheelEvent wheel(pos, map->mapToGlobal(pos), {0, pixels}, {0, angle}, Qt::NoButton, {},
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(map, &wheel);
    QVERIFY(wheel.isAccepted());
}
class FrameLog : public QObject {
    MapWidget *map;
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::Paint)
            views.push_back(map->view());
        return false;
    }

  public:
    std::vector<View> views;
    explicit FrameLog(MapWidget *m) : map(m) {
        map->findChild<QWidget *>("mapDisplay")->installEventFilter(this);
    }
};
} // namespace

class Checks : public QObject {
    Q_OBJECT
    Maps atlas;
  private slots:
    void initTestCase() {
        applyStyle();
        atlas = std::make_shared<const Atlas>(Atlas::defaultFiles());
        QVERIFY2(atlas->warnings.empty(), qPrintable(atlas->warnings.join("\n")));
        qInfo() << "Cartes routables" << atlas->routable();
    }
    void desktop() {
        QTemporaryDir tmp;
        auto dir = tmp.filePath("chemin avec espaces");
        auto launcher = installDesktop(dir, "/tmp/OffRoad Qt/offroad-qt");
        auto data = read(launcher);
        QVERIFY(data.contains("Exec=\"/tmp/OffRoad Qt/offroad-qt\" %f"));
        QCOMPARE(installDesktop(dir, "/tmp/OffRoad Qt/offroad-qt"), launcher);
        auto checker = QStandardPaths::findExecutable("desktop-file-validate");
        if (!checker.isEmpty())
            QCOMPARE(QProcess::execute(checker, {launcher}), 0);
        QFile f(launcher);
        QVERIFY(f.open(QFile::WriteOnly));
        f.write("personnel");
        f.close();
        QVERIFY_EXCEPTION_THROWN(installDesktop(dir, "/opt/offroad-qt"), Error);
        QCOMPARE(read(launcher), QByteArray("personnel"));
    }
    void openGLRequired() {
        QTemporaryDir tmp;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("QT_QPA_PLATFORM", "minimal");
        env.insert("XDG_CONFIG_HOME", tmp.path());
        QProcess child;
        child.setProcessEnvironment(env);
        auto program = QCoreApplication::applicationDirPath() + "/offroad-qt";
        child.start(program, QStringList{});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 1);
        QVERIFY(child.readAllStandardError().contains("OpenGL 3.2"));
        QVERIFY(!QFileInfo::exists(tmp.filePath("OffRoadQt/planner.ini")));
        // Les exports sans fenêtre doivent rester utilisables sur le terrain.
        child.start(program, {"--info", TEST_ROOT "/demonstration/vtt-ariege.gpx"});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitCode(), 0);
        QVERIFY(child.readAllStandardOutput().contains("\"distance\""));
    }
    void coordinates() {
        for (auto point : foix)
            QVERIFY(distance(unproject(project(point)), point) < .04);
        QCOMPARE(parseCoord("43,605 ; 1,44").value().text(3), QString("43.605, 1.440"));
        QVERIFY(!parseCoord("nan,0").has_value());
        QVERIFY(!parseCoord("5,181").has_value());
        QVERIFY(!parseCoord("123").has_value());
        QVERIFY(std::abs(distance(Geo{0, 179.99}, Geo{0, -179.99}) - 2224) < 1);
    }
    void options() {
        Profile bike(Options{"vtt"}), moto(Options{"enduro"}), pedestrian(Options{"pedestrian"}),
            car(Options{"car"});
        auto ok = [&](Profile &p, Rules tags) { return p.travel(view(tags)).allowed(); };
        Rules path{{"highway", "path"}, {"bicycle", "yes"}};
        QVERIFY(ok(bike, path));
        QVERIFY(!ok(moto, path));
        QVERIFY(!ok(moto, {{"highway", "path"}, {"motorcar", "yes"}}));
        QVERIFY(ok(moto, {{"highway", "path"}, {"motorcycle", "yes"}}));
        QVERIFY(!ok(car, path));
        QVERIFY(ok(pedestrian, path));
        Rules track{{"highway", "track"}, {"surface", "dirt"}};
        QVERIFY(ok(moto, track));
        for (auto tag : {"motorcycle", "motor_vehicle", "vehicle", "access"}) {
            auto restricted = track;
            restricted.push_back({tag, "private"});
            QVERIFY(!ok(moto, restricted));
        }
        QVERIFY(!ok(moto, {{"highway", "track"}, {"motorcycle", "no"}, {"bicycle", "yes"}}));
        QVERIFY(!ok(bike, {{"highway", "steps"}}));
        QVERIFY(!ok(bike, {{"highway", "track"}, {"bicycle", "no"}}));
        QVERIFY(!ok(bike, {{"highway", "track"}, {"access", "forestry"}}));
        auto wrongWay = Rules{{"highway", "residential"}, {"oneway", "yes"}, {"oneway:bicycle", "no"}};
        QCOMPARE(bike.travel(view(wrongWay)).direction, 0);
        QCOMPARE(moto.travel(view(wrongWay)).direction, 1);
        auto reverse = Rules{{"highway", "service"}, {"oneway", "-1"}};
        QCOMPARE(car.travel(view(reverse)).direction, -1);
        Profile avoid(Options{"vtt", true});
        QVERIFY(avoid.obstacle(view(Rules{{"ford", "yes"}})) < 0);
        QVERIFY(avoid.obstacle(view(Rules{{"highway", "ford"}})) < 0);
        QVERIFY(!ok(avoid, {{"highway", "track"}, {"ford", "yes"}}));
        for (auto &mode : modes)
            QVERIFY(acceptsResidential(mode));
    }
    void traceDirection() {
        QRectF area(0, 0, 320, 280);
        std::vector<QPolygonF> parts{{{10, 140}, {10, 140}, {310, 140}}, {{160, 10}, {160, 270}}};
        auto arrows = traceDirections(parts, area);
        bool inX = false, outX = false, inY = false, outY = false;
        for (auto &a : arrows) {
            auto pos = a.p1();
            if (QLineF(pos, area.center()).length() > 35)
                continue;
            QVERIFY(QLineF(pos, area.center()).length() >= 16);
            if (pos.x() == 160) {
                QVERIFY(a.dy() > 0);
                (pos.y() < 140 ? inY : outY) = true;
            } else {
                QCOMPARE(pos.y(), 140.);
                QVERIFY(a.dx() > 0);
                (pos.x() < 160 ? inX : outX) = true;
            }
        }
        QVERIFY(inX && outX && inY && outY);
        // Une boucle en huit croise sa propre trace.
        parts = {{{30, 20}, {290, 260}, {30, 260}, {290, 20}, {30, 20}}};
        arrows = traceDirections(parts, area);
        int middle = 0;
        for (auto &a : arrows)
            if (QLineF(a.p1(), area.center()).length() < 40) {
                QVERIFY(a.dx() > 0);
                ++middle;
            }
        QCOMPARE(middle, 4);
        parts = {{{20, 80}, {300, 80}, {20, 80}}};
        arrows = traceDirections(parts, area);
        QVERIFY(std::any_of(arrows.begin(), arrows.end(), [](auto a) { return a.dx() > 0; }));
        QVERIFY(std::any_of(arrows.begin(), arrows.end(), [](auto a) { return a.dx() < 0; }));
        // Départ et demi-tour hors champ, avec deux passages superposés.
        parts = {{{-990, 80}, {1010, 80}, {-990, 80}}};
        arrows = traceDirections(parts, area);
        QVERIFY(std::any_of(arrows.begin(), arrows.end(), [](auto a) { return a.dx() > 0; }));
        QVERIFY(std::any_of(arrows.begin(), arrows.end(), [](auto a) { return a.dx() < 0; }));
        // Pas de flèche à travers une coupure GPX ni sur un simple point.
        parts = {{{2, 10}, {40, 10}}, {{270, 10}, {312, 10}}, {{180, 240}}};
        arrows = traceDirections(parts, area);
        QCOMPARE(arrows.size(), size_t(2));
        for (auto &a : arrows)
            QVERIFY(a.x1() <= 40 || a.x1() >= 270);
        parts = {{{8000000, 150}, {-8000000, 150}}};
        arrows = traceDirections(parts, area);
        QVERIFY(arrows.size() >= 3 && arrows.size() <= 4);
        for (auto &a : arrows)
            QVERIFY(area.contains(a.p1()) && a.dx() < 0);
    }
    void trailClasses() {
        for (int i = 0; i < trailScaleCount; ++i) {
            auto scale = TrailScale(i);
            const auto &g = trailGroup(scale);
            QCOMPARE(trailScale(QString(g.key)), scale);
            for (int j = 0; j < int(g.levels.size()); ++j) {
                auto &c = g.levels[j];
                Rules tags{{"highway", "track"}};
                if (scale == TrailScale::Tracks && j >= 6)
                    tags.front().value = c.value;
                else if (j)
                    tags.push_back({g.key, c.value});
                QCOMPARE(trailLevel(view(tags), scale), j);
                auto pen = trailPen(scale, j, 2.7);
                QVERIFY(pen.color().isValid() && pen.widthF() > 0);
                TrailRules preferences;
                QCOMPARE(preferences.use(view(tags)), TrailUse::General);
                preferences.set(scale, j, TrailUse::Exception);
                QCOMPARE(preferences.use(view(tags)), TrailUse::Exception);
                QCOMPARE(preferences.forDrag().use(view(tags)), TrailUse::General);
                QCOMPARE(TrailRules::load(preferences.save()), preferences);
                preferences.set(scale, j, TrailUse::Excluded);
                QCOMPARE(preferences.forDrag().use(view(tags)), TrailUse::Excluded);
                QCOMPARE(TrailRules::load(preferences.save()), preferences);
            }
        }
        Rules mixed{
            {"highway", "track"}, {"tracktype", "grade4"}, {"mtb:scale", "4;3"}, {"smoothness", "bad"}};
        QCOMPARE(trailLevel(view(mixed), TrailScale::Mtb), 5);
        TrailRules rules;
        rules.set(TrailScale::Tracks, 4, TrailUse::Exception);
        rules.set(TrailScale::Mtb, 5, TrailUse::Excluded);
        QCOMPARE(rules.forDrag().use(view(mixed)), TrailUse::Excluded);
        rules.set(TrailScale::Mtb, 5, TrailUse::General);
        QCOMPARE(rules.use(view(mixed)), TrailUse::Exception);
        QCOMPARE(rules.forDrag().use(view(mixed)), TrailUse::General);
        mixed[0].value = "path";
        QCOMPARE(rules.use(view(mixed)), TrailUse::Exception);
        rules.set(TrailScale::Tracks, 6, TrailUse::Excluded);
        QCOMPARE(rules.forDrag().use(view(mixed)), TrailUse::Excluded);
        mixed[0].value = "track";
        mixed[1].value = "grade6";
        QCOMPARE(trailLevel(view(mixed), TrailScale::Tracks), 0);
        rules.set(TrailScale::Tracks, 0, TrailUse::Excluded);
        QCOMPARE(rules.use(view(mixed)), TrailUse::Excluded);
        mixed[0].value = "residential";
        QCOMPARE(rules.use(view(mixed)), TrailUse::General);
        QCOMPARE(TrailRules::load({"bad", "other/grade1/off", "tracktype/grade4/XYZ"}), TrailRules{});
    }
    void trailAccess() {
        for (auto mode : {"vtt", "enduro"}) {
            Options o{mode, true};
            o.paths.set(TrailScale::Tracks, 3, TrailUse::Exception);
            o.paths.set(TrailScale::Tracks, 4, TrailUse::Excluded);
            o.paths.set(TrailScale::Tracks, 6, TrailUse::Exception);
            Profile normal(o);
            o.paths = o.paths.forDrag();
            Profile dragged(o);
            Rules track{{"highway", "track"}, {"tracktype", "grade3"}};
            QVERIFY(!normal.travel(view(track)).allowed());
            QVERIFY(dragged.travel(view(track)).allowed());
            track[1].value = "grade4";
            QVERIFY(!dragged.travel(view(track)).allowed());
            track[1].value = "grade3";
            for (auto key : {"access", "vehicle", QString(mode) == "vtt" ? "bicycle" : "motorcycle"}) {
                auto denied = track;
                denied.push_back({key, "private"});
                QVERIFY(!dragged.travel(view(denied)).allowed());
            }
            track.push_back({"ford", "yes"});
            QVERIFY(!dragged.travel(view(track)).allowed());
            track.back() = {"oneway", "yes"};
            QCOMPARE(dragged.travel(view(track)).direction, 1);
            if (QString(mode) == "enduro")
                QVERIFY(!dragged.travel(view(Rules{{"highway", "path"}, {"bicycle", "yes"}})).allowed());
        }
    }
    void trailLegendMap() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(900, 600);
        w.show();
        auto *m = w.canvas();
        w.openTrack(importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx")));
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto *button = action(w, "legend");
        QVERIFY(!button->geometry().intersects(action(w, "trails")->geometry()));
        QVERIFY(!button->geometry().intersects(action(w, "editTrace")->geometry()));
        QTest::mouseClick(button, Qt::LeftButton);
        auto *legend = m->findChild<QWidget *>("trailLegend");
        QVERIFY(legend && legend->isVisible());
        QVERIFY(m->rect().contains(legend->geometry()));
        auto *selector = m->findChild<QComboBox *>("legendScale");
        QVERIFY(selector);
        auto &map = m->lastImage();
        QVERIFY(!map.trails.empty());
        auto sample = std::find_if(map.trails.begin(), map.trails.end(),
                                   [](auto &s) { return s.grades.levels[0] == 3; });
        QVERIFY(sample != map.trails.end());
        auto line = sample->path;
        bool tooltip = false;
        TrailRules rules;
        rules.set(TrailScale::Tracks, 3, TrailUse::Exception);
        for (int i = 1; i < line.size(); ++i)
            if (map.trailInfo((line[i - 1] + line[i]) * .5).contains("G3")) {
                QVERIFY(map.trailInfo((line[i - 1] + line[i]) * .5, rules).contains("Exception"));
                tooltip = true;
            }
        QVERIFY(tooltip);
        QImage first = map.image;
        auto initial = m->view();
        selector->setCurrentIndex(int(TrailScale::Mtb));
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QCOMPARE(map.view.scale, TrailScale::Mtb);
        QVERIFY(map.image != first);
        QCOMPARE(m->view().center, initial.center);
        QCOMPARE(m->view().zoom, initial.zoom);
        // Changer rapidement de lecture ne doit pas laisser de texture périmée.
        selector->setCurrentIndex(int(TrailScale::Hiking));
        selector->setCurrentIndex(int(TrailScale::Smoothness));
        selector->setCurrentIndex(int(TrailScale::Tracks));
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QCOMPARE(map.view.scale, TrailScale::Tracks);
        QCOMPARE(map.image, first);
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!legend->isVisible());
        QTest::keyClick(&w, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(legend->isVisible());
        QTest::mouseClick(action(w, "trails"), Qt::LeftButton);
        QVERIFY(!m->view().trails && !legend->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QVERIFY(map.trails.empty());
    }
    void trailRoute() {
        if (obf("ariege").isEmpty() || obf("herault").isEmpty())
            QSKIP("Cartes absentes");
        for (auto name : {"vtt-ariege", "enduro-herault"}) {
            auto t = importGpx(read(QString(TEST_ROOT "/demonstration/") + name + ".gpx"));
            const bool bike = t.mode == "vtt";
            Options options{t.mode};
            // Exclure les pistes de grade 5 en Ariège, de grade 3 dans l'Hérault.
            int grade = bike ? 5 : 3;
            options.paths.set(TrailScale::Tracks, grade, TrailUse::Exception);
            auto holds = [&](const Track &result) {
                return std::any_of(result.sections.begin(), result.sections.end(), [grade](auto &s) {
                    return trailLevel(view(s.tags), TrailScale::Tracks) == grade;
                });
            };
            std::vector<Geo> stops{t.points.front().geo, t.points.back().geo};
            auto normal = route(*atlas, stops, options);
            QVERIFY(!holds(normal));
            RoutingSession session(atlas, options);
            QVERIFY(!holds(session.calculate(stops)));
            QVERIFY(holds(route(*atlas, stops, Options{t.mode})));
            options.paths.set(TrailScale::Tracks, grade, TrailUse::Excluded);
            QCOMPARE(gpx(route(*atlas, stops, options)), gpx(normal));
        }
    }
    void earlyOptions() {
        Planner w(atlas, false);
        w.show();
        QTest::mouseClick(action(w, "options"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(QApplication::activePopupWidget(), 5000);
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu && menu->findChild<QAction *>("trailRulesAction"));
        QVERIFY(!w.canvas()->awaitingFirstFrame());
        QTest::qWait(70);
        menu->close();
        QTRY_VERIFY(!QApplication::activePopupWidget());
    }
    void trailPreferences() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto initial = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const auto guard =
            qScopeGuard([&] { QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, initial); });
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
        QSettings conf(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
        QVERIFY(conf.fileName().startsWith(tmp.path() + "/"));
        {
            Planner w(atlas, true);
            w.resize(900, 600);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
            auto original = w.draft();
            changeRules(w, true, false, {"exception_tracktype_grade5"});
            QCOMPARE(w.draft(), original);
            changeRules(w, true, true,
                        {"exception_tracktype_grade5", "general_tracktype_grade4", "scale_mtb:scale",
                         "exception_mtb:scale_3"});
            auto &o = w.draft().options;
            QCOMPARE(o.paths.get(TrailScale::Tracks, 5), TrailUse::Exception);
            QCOMPARE(o.paths.get(TrailScale::Tracks, 4), TrailUse::Excluded);
            QCOMPARE(o.paths.get(TrailScale::Mtb, 4), TrailUse::Exception);
            QTest::keyClick(&w, Qt::Key_F7);
            QCOMPARE(o.mode, QString("enduro"));
            QCOMPARE(o.paths, TrailRules{});
            changeRules(w, false, true, {"exception_tracktype_grade3"});
            QCOMPARE(o.paths.get(TrailScale::Tracks, 3), TrailUse::Exception);
            QTest::keyClick(&w, Qt::Key_F6);
            QCOMPARE(o.paths.get(TrailScale::Tracks, 5), TrailUse::Exception);
            QCOMPARE(o.paths.get(TrailScale::Tracks, 3), TrailUse::General);
            w.canvas()->setTrailScale(TrailScale::Mtb);
            QVERIFY(w.close());
        }
        {
            Planner w(atlas, true);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
            auto &o = w.draft().options;
            QCOMPARE(w.canvas()->view().scale, TrailScale::Mtb);
            QCOMPARE(o.paths.get(TrailScale::Tracks, 5), TrailUse::Exception);
            QCOMPARE(o.paths.get(TrailScale::Mtb, 4), TrailUse::Exception);
            changeRules(w, false, false, {"resetTrailRules"});
            QCOMPARE(o.paths.get(TrailScale::Tracks, 5), TrailUse::Exception);
            changeRules(w, false, true, {"resetTrailRules"});
            QCOMPARE(o.paths, TrailRules{});
            QTest::keyClick(&w, Qt::Key_F7);
            QCOMPARE(o.paths.get(TrailScale::Tracks, 3), TrailUse::Exception);
            QVERIFY(w.close());
        }
        conf.sync();
        QVERIFY(!conf.contains("chemins/vtt"));
        QVERIFY(conf.contains("chemins/enduro"));
    }

    void trailDragOnly() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        const auto original = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto base = importGpx(original);
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(base);
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto camera = m->view();
        auto origin = camera.screen(project(base.points[195].geo)).toPoint();
        auto goal = camera.screen(project({42.9442112, 1.6139656})).toPoint();
        auto section =
            dragSection(base, {195.}, metresPerUnit(camera.center.y) / pixels(camera.zoom), Options{});
        section.part.via[0] = unproject(camera.worldPoint(goal));
        auto hasUnknown = [](const Track &t) {
            return std::any_of(t.sections.begin(), t.sections.end(),
                               [](auto &s) { return trailLevel(view(s.tags), TrailScale::Tracks) == 0; });
        };
        w.previewRange(section.part, Options{});
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.preview() && hasUnknown(*w.preview()));
        changeRules(w, true, true, {"exception_tracktype_unknown"});
        QVERIFY(!w.preview());
        QCOMPARE(gpx(*w.current()), original);
        w.calculate();
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.preview(), qPrintable(w.lastError()));
        QVERIFY(!hasUnknown(*w.preview()));
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(!w.editing());
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QTest::mousePress(m, Qt::LeftButton, {}, origin);
        QTest::mouseMove(m, goal, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QVERIFY(hasUnknown(*w.preview()));
        auto live = w.findChild<LiveRoute *>();
        QVERIFY(live && live->usesException());
        QTest::mouseRelease(m, Qt::LeftButton, {}, goal);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.isWindowModified());
        QCOMPARE(w.draft().options.paths.get(TrailScale::Tracks, 0), TrailUse::Exception);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), original);
        w.previewRange(section.part, Options{});
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.preview() && !hasUnknown(*w.preview()));
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        changeRules(w, true, true, {"general_tracktype_path"});
        QCOMPARE(w.draft().options.paths.get(TrailScale::Tracks, 6), TrailUse::Excluded);
        // Le chemin sous la souris peut être imposé même s'il est décoché.
        // Ici il faut aussi retrouver ses raccords sur d'autres voies "path".
        QSignalSpy failure(&w, &Planner::failed);
        QTest::mousePress(m, Qt::LeftButton, {}, origin);
        QTest::mouseMove(m, goal, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QVERIFY(w.preview()->reviewClasses.contains("Sentier"));
        QVERIFY(distance(w.preview()->points[w.preview()->stops.at(1)].geo,
                         unproject(camera.worldPoint(goal))) < 5.);
        QTest::mouseRelease(m, Qt::LeftButton, {}, goal);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QCOMPARE(failure.size(), 0);
        QVERIFY(w.current()->warning().contains("Catégorie à vérifier"));
        QCOMPARE(w.draft().options.paths.get(TrailScale::Tracks, 6), TrailUse::Excluded);
        auto &current = *w.current();
        int delta = int(current.points.size()) - int(base.points.size());
        auto independent =
            reroute(*atlas, current, {300. + delta, 400. + delta, {base.points[440].geo}}, Options{});
        QCOMPARE(independent.updated.reviewClasses, current.reviewClasses);
        auto ordinary = reroute(*atlas, independent.updated, {0, 240. + delta, {}}, Options{});
        QVERIFY(ordinary.updated.reviewClasses.empty());
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), original);
    }
    void enduroException() {
        if (obf("herault").isEmpty())
            QSKIP("Hérault absent");
        auto t =
            std::make_shared<const Track>(importGpx(read(TEST_ROOT "/demonstration/enduro-herault.gpx")));
        Options o{"enduro"};
        o.paths.set(TrailScale::Tracks, 0, TrailUse::Exception);
        auto section = dragSection(*t, {243.}, 1.73, o);
        section.part.via.front() = t->points[250].geo;
        QVERIFY_EXCEPTION_THROWN(calculateDetour(*atlas, *t, section.part, o), Error);
        LiveRoute drag(atlas, t, section, o, nullptr);
        QSignalSpy done(&drag, &LiveRoute::finished);
        drag.move(section.part.via.front(), false);
        QTRY_VERIFY_WITH_TIMEOUT(drag.preview(), 5000);
        QVERIFY(drag.usesException());
        drag.move(section.part.via.front(), true);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QVERIFY2(drag.result(), qPrintable(drag.error()));
        QCOMPARE(drag.options(), o);
        QVERIFY_EXCEPTION_THROWN(calculateDetour(*atlas, *t, section.part, o), Error);
        o.paths.set(TrailScale::Tracks, 0, TrailUse::Excluded);
        // Le point mobile est sur une rue, le raccord de sortie sur une piste
        // exclue. Raccourcir la portion et préserver la suite du GPX.
        LiveRoute automatic(atlas, t, section, o, nullptr);
        QSignalSpy finished(&automatic, &LiveRoute::finished);
        automatic.move(section.part.via.front(), false);
        QTRY_VERIFY_WITH_TIMEOUT(automatic.preview(), 5000);
        QVERIFY(automatic.adjusted());
        auto shortened = automatic.portion();
        QCOMPARE(shortened.start, section.part.start);
        QVERIFY(shortened.finish > 243 && shortened.finish < section.part.finish);
        QVERIFY(!automatic.usesException());
        for (const auto &s : automatic.preview()->sections)
            QVERIFY(o.paths.use(view(s.tags)) != TrailUse::Excluded);
        // Pointer ensuite la piste elle-même permet de retrouver la borne
        // initiale. La dérogation ne doit pas rester dans le cache du geste.
        automatic.move(t->points[300].geo, false);
        QTRY_VERIFY_WITH_TIMEOUT(automatic.usesException(), 5000);
        QCOMPARE(automatic.portion().finish, section.part.finish);
        QVERIFY(!automatic.adjusted());
        automatic.move(section.part.via.front(), true);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY2(automatic.result(), qPrintable(automatic.error()));
        QCOMPARE(automatic.portion(), shortened);
        QVERIFY(!automatic.usesException());
        for (int i = int(std::ceil(shortened.finish)); i < int(t->points.size()); ++i)
            QCOMPARE(automatic.result()->points[i + automatic.shift()].geo, t->points[i].geo);

        Portion fixed{section.part.start, section.part.finish, {}};
        auto selected = dragSection(*t, {243.}, 1.73, o, fixed);
        LiveRoute manual(atlas, t, selected, o, nullptr);
        QSignalSpy refused(&manual, &LiveRoute::finished);
        manual.move(section.part.via.front(), true);
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 10000);
        QVERIFY(!manual.result());
        QVERIFY(manual.error().contains("Repère 2"));
        QVERIFY(manual.error().contains("30 m"));
        QCOMPARE(manual.portion().finish, fixed.finish);
        QVERIFY(!manual.adjusted());
    }
    void pointedProfiles() {
        for (auto mode : {"vtt", "enduro"}) {
            Options o{mode, true};
            o.paths.set(TrailScale::Tracks, 5, TrailUse::Excluded);
            Profile profile(o);
            Rules gravel{{"highway", "track"}, {"tracktype", "grade5"}, {"oneway", "yes"}};
            QVERIFY(!profile.travel(view(gravel)).allowed());
            QVERIFY(!profile.travel(view(gravel), RoutingUse::Drag).allowed());
            auto forced = profile.travel(view(gravel), RoutingUse::Pointed);
            QVERIFY(forced.allowed() && forced.review);
            QCOMPARE(forced.direction, 1);
            gravel.push_back({"access", "private"});
            QVERIFY(profile.travel(view(gravel), RoutingUse::Pointed).allowed());
            for (auto key : {"vehicle", QString(mode) == "enduro" ? "motor_vehicle" : "bicycle"}) {
                auto no = gravel;
                no.push_back({key, "no"});
                QVERIFY(!profile.travel(view(no), RoutingUse::Pointed).allowed());
                no.back().value = "private";
                QVERIFY(!profile.travel(view(no), RoutingUse::Pointed).allowed());
            }
            gravel.push_back({"ford", "yes"});
            QVERIFY(!profile.travel(view(gravel), RoutingUse::Pointed).allowed());
            gravel.pop_back();
            gravel.back().value = "no";
            QVERIFY(!profile.travel(view(gravel), RoutingUse::Pointed).allowed());
            Profile defaults(Options{mode});
            Rules gated{{"highway", "track"}, {"access", "private"}};
            QVERIFY(!defaults.travel(view(gated)).allowed());
            QVERIFY(defaults.travel(view(gated), RoutingUse::Drag).allowed());
            Rules gate{{"barrier", "gate"}, {"access", "private"}};
            QVERIFY(defaults.obstacle(view(gate)) < 0);
            QVERIFY(defaults.obstacle(view(gate), RoutingUse::Drag) >= 0);
            QVERIFY(!defaults.travel(view(gated)).allowed());
        }
        Rules hard{{"highway", "path"}, {"mtb:scale", "5"}};
        Profile bike(Options{"vtt"}), moto(Options{"enduro"});
        QVERIFY(!bike.travel(view(hard)).allowed());
        QVERIFY(!bike.travel(view(hard), RoutingUse::Drag).allowed());
        QVERIFY(bike.travel(view(hard), RoutingUse::Pointed).allowed());
        QVERIFY(!moto.travel(view(hard), RoutingUse::Pointed).allowed());
        hard.back() = {"sac_scale", "alpine_hiking"};
        QVERIFY(!bike.travel(view(hard)).allowed());
        QVERIFY(bike.travel(view(hard), RoutingUse::Pointed).allowed());
        hard.push_back({"bicycle", "no"});
        QVERIFY(!bike.travel(view(hard), RoutingUse::Pointed).allowed());
    }
    void privateRouting() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        // Voie de référence OSM 273582736. Les deux extrémités ont
        // aussi un raccord sur le réseau public, loin du point central.
        Geo a{42.9575925, 1.6409513}, via{42.9605919, 1.6423944}, b{42.9609118, 1.6466349};
        auto maps = std::make_shared<const Atlas>(QStringList{obf("ariege")});
        Options o{"vtt"};
        auto normal = route(*maps, {a, b}, o);
        QVERIFY(!normal.hasPrivateAccess());
        RoutingSession live(maps, o, DragRouting{1, 8., 30.});
        auto detour = live.calculate({a, via, b});
        QVERIFY(detour.hasPrivateAccess());
        QVERIFY(detour.privateMetres > 850. && detour.privateMetres < 900.);
        QVERIFY(detour.length() < normal.length());
        QVERIFY(detour.offsets[1] < 1.);
        QVERIFY(detour.warning().contains("Accès privé"));
        QVERIFY(std::any_of(detour.cues.begin(), detour.cues.end(), [](auto &c) { return c.warning; }));
        auto imported = importGpx(gpx(detour, GpxPrecision::Editing));
        QVERIFY(std::abs(imported.privateMetres - detour.privateMetres) < .1);
        auto publicAgain = reroute(*maps, imported, {0., double(imported.points.size() - 1), {}}, o);
        QVERIFY(!publicAgain.detour.hasPrivateAccess());
        QVERIFY(!publicAgain.updated.hasPrivateAccess());
        QVERIFY(std::abs(publicAgain.detour.length() - normal.length()) < 1.);
        RoutingSession ordinary(maps, o);
        auto projected = ordinary.calculate({a, via, b});
        QVERIFY(!projected.hasPrivateAccess());
        QVERIFY(projected.offsets.at(1) > 150);
        QCOMPARE(gpx(route(*maps, {a, b}, o)), gpx(normal));
        detour.sections[0].points[0].push_back({"access", "private"});
        detour.summarize(false);
        QVERIFY(detour.privatePoint);
        QVERIFY(importGpx(gpx(detour, GpxPrecision::Editing)).privatePoint);
    }
    void privateMap() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        const auto red = [](const QImage &im) {
            int n = 0;
            for (int y = 0; y < im.height(); ++y)
                for (int x = 0; x < im.width(); ++x) {
                    auto p = im.pixel(x, y);
                    n += qRed(p) > 160 && qGreen(p) < 100 && qBlue(p) < 110;
                }
            return n;
        };
        View v{project({42.9605919, 1.6423944}), 17., {450, 360}};
        auto map = render(*atlas, v);
        QVERIFY(map.error.isEmpty());
        QVERIFY(map.trailInfo(v.middle()).contains("Accès privé"));
        QVERIFY(red(map.image) > 500);
        v.trails = false;
        QVERIFY(red(render(*atlas, v).image) > 500);
        v.zoom = 11;
        auto t = RoutingSession(atlas, Options{"vtt"}, DragRouting{1, 8., 30.})
                     .calculate({{42.9575925, 1.6409513}, {42.9605919, 1.6423944}, {42.9609118, 1.6466349}});
        QImage canvas(v.size, QImage::Format_ARGB32_Premultiplied);
        canvas.fill(Qt::white);
        QPainter p(&canvas);
        trace(p, v, t);
        p.end();
        QVERIFY(red(canvas) > 50);
        auto brush = privateHatch().textureImage();
        QVERIFY(!brush.isNull() && brush.pixel(0, 0) != brush.pixel(4, 0));
        // Un parc privé est un contour fermé même lorsque son encodage
        // vectoriel utilise la géométrie d'une ligne, sans area=yes.
        View park{project({43.0418552, 1.9229105}), 16., {720, 540}};
        auto polygon = render(*atlas, park);
        QVERIFY2(polygon.error.isEmpty(), qPrintable(polygon.error));
        QVERIFY(red(polygon.image) > 10000);
    }
    void privateGesture() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Geo a{42.9575925, 1.6409513}, via{42.9605919, 1.6423944}, b{42.9609118, 1.6466349};
        auto t = route(*atlas, {a, b}, Options{"vtt"});
        auto bytes = gpx(t);
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(importGpx(bytes));
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        w.previewRange({0., double(t.points.size() - 1), {}}, Options{"vtt"});
        QTRY_VERIFY_WITH_TIMEOUT(w.preview() && !w.calculating(), 10000);
        QVERIFY(!w.preview()->hasPrivateAccess());
        auto where = m->view().screen(project(via)).toPoint();
        auto origin = m->view().screen(project(t.points[t.points.size() / 2].geo)).toPoint();
        QVERIFY(m->rect().contains(where) && m->rect().contains(origin));
        QTest::mousePress(m, Qt::LeftButton, {}, origin);
        QTest::mouseMove(m, where, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.draggingTrace() && w.preview(), 5000);
        QVERIFY(w.preview()->hasPrivateAccess());
        QCOMPARE(gpx(*w.current()), bytes);
        QTest::mouseRelease(m, Qt::LeftButton, {}, where);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.isWindowModified() && w.current()->hasPrivateAccess());
        auto *notice = w.findChild<QLabel *>("warning");
        QVERIFY(notice && notice->isVisible() && notice->text().contains("Accès privé"));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), bytes);
        QVERIFY(!w.current()->hasPrivateAccess());
    }
    void dragGapMessages() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto section = DragSection{Portion{0, 2, {{}}}, 0, 30., 7., 1.};
        auto original = std::make_shared<Track>();
        original->points = {{{0., 0.}}, {{0., .002}}, {{0., .004}}};
        original->summarize(false);
        LiveRoute noJoin(atlas, original, section, Options{}, nullptr);
        QSignalSpy failure(&noJoin, &LiveRoute::finished);
        noJoin.move(foix.front(), true);
        QTRY_COMPARE_WITH_TIMEOUT(failure.count(), 1, 5000);
        QVERIFY(!noJoin.result());
        QVERIFY(noJoin.error().contains("Raccord"));
        QVERIFY(noJoin.error().contains("Ctrl+E"));
        QVERIFY(!noJoin.error().contains("Pointeur"));
        auto point =
            std::make_shared<const Track>(importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx")));
        LiveRoute noCursor(atlas, point, dragSection(*point, {195.}, 1., Options{}), Options{}, nullptr);
        QSignalSpy rejected(&noCursor, &LiveRoute::finished);
        noCursor.move({0., 0.}, true);
        QTRY_COMPARE_WITH_TIMEOUT(rejected.count(), 1, 5000);
        QVERIFY(!noCursor.result());
        QVERIFY(noCursor.error().contains("pointeur"));
    }
    void invalidFiles() {
        QTemporaryDir tmp;
        auto name = tmp.filePath("truncated.obf");
        for (auto bad :
             {"0802", "0802367fffffff800202", "0802368000000000000005", "0802ffffffffffffffffffffff01"}) {
            QFile f(name);
            QVERIFY(f.open(QFile::WriteOnly));
            f.write(QByteArray::fromHex(bad));
            f.close();
            Atlas a({name});
            QCOMPARE(a.warnings.size(), 1);
            QVERIFY(a.files.empty());
        }
        Atlas none(QStringList{});
        QVERIFY_EXCEPTION_THROWN(route(none, foix, Options{}), Error);
        for (QByteArray bad : {"", "<gpx/>", "<html/>", "<!DOCTYPE gpx><gpx/>",
                               "<gpx><rte><rtept lat='nan' lon='1'/></rte></gpx>"}) {
            QVERIFY_EXCEPTION_THROWN(importGpx(bad), Error);
        }
        auto data = read(TEST_ROOT "/exemple.gpx");
        QCOMPARE(importGpx(data).cues.size(), size_t(6));
        QVERIFY_EXCEPTION_THROWN(importGpx(data.replace("startTrkptIdx=\"0\"", "startTrkptIdx=\"99\"")),
                                 Error);
    }
    void mapArchive() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QString name = "France_occitania_ariege_europe";
        QString file = obf("ariege");
        QVERIFY_EXCEPTION_THROWN(downloadUrl("../ariege"), Error);
        QCOMPARE(missingMaps(Atlas({})).size(), 14);
        if (file.isEmpty())
            QSKIP("Ariège absente");
        QVERIFY(!missingMaps(*atlas).contains(name));
        QCOMPARE(mapTitle(name + "_2.obf"), QString("Ariège"));
        QCOMPARE(downloadUrl(name).toString(),
                 QString("https://download.osmand.net/"
                         "download?standard=yes&file=France_occitania_ariege_europe_2.obf.zip"));
        auto zip = QStandardPaths::findExecutable("zip");
        if (zip.isEmpty())
            QSKIP("ZIP absent pour créer la donnée de test");
        auto archive = tmp.filePath("carte.zip");
        auto src = tmp.filePath(name + "_2.obf");
        auto out = tmp.filePath("dest");
        auto finalName = out + "/" + name + ".obf";
        QVERIFY(QFile::link(file, src));
        QCOMPARE(QProcess::execute(zip, {"-1", "-q", "-j", archive, src}), 0);
        QVERIFY_EXCEPTION_THROWN(installArchive(archive, out, name, [] { return true; }), Error);
        QVERIFY(!QFileInfo::exists(finalName));
        QVERIFY_EXCEPTION_THROWN(installArchive(archive, out, "France_occitania_gard_europe"), Error);
        installArchive(archive, out, name);
        QCOMPARE(read(finalName), read(file));
        QVERIFY_EXCEPTION_THROWN(installArchive(archive, out, name), Error);
        auto files = Atlas::defaultFiles(out);
        QCOMPARE(files.size(), 1);
        Atlas one(files);
        QCOMPARE(one.routable(), 1);
        auto test = route(one, foix, Options{"vtt", true});
        QVERIFY(test.fords == 0 && test.length() > 10000);
        QFile corrupt(archive);
        QVERIFY(corrupt.open(QFile::ReadWrite));
        QVERIFY(corrupt.seek(corrupt.size() / 2));
        QCOMPARE(corrupt.write("XXXXX"), 5);
        corrupt.close();
        QVERIFY_EXCEPTION_THROWN(installArchive(archive, tmp.filePath("crc"), name), Error);
        QVERIFY(!QFileInfo::exists(tmp.filePath("crc/" + name + ".obf")));
    }
    void inputAndScreens() {
        if (obf("herault").isEmpty())
            QSKIP("Hérault absent");
        Planner w(atlas, false);
        w.resize(900, 600);
        w.show();
        Plan d;
        d.options.mode = "enduro";
        for (auto g : salagou)
            d.points.push_back({g, {}});
        w.setPlan(d);
        w.calculate();
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.current());
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        auto *alert = w.findChild<QLabel *>("warning");
        auto *ways = w.findChild<QScrollArea *>("waypoints");
        QVERIFY(alert && alert->isVisible());
        QVERIFY(alert->height() >= alert->heightForWidth(alert->width()));
        QVERIFY(ways->geometry().bottom() < action(w, "loop")->geometry().top());
        auto *go = action(w, "calculate");
        QVERIFY(go->geometry().bottom() < alert->geometry().top());
        w.resize(1390, 870);
        QTRY_VERIFY(w.canvas()->ready());
        QTest::mouseClick(action(w, "reverse"), Qt::LeftButton);
        QVERIFY(!w.current());
        QCOMPARE(w.draft().points[0].point, salagou.back());
        w.calculate();
        QTest::mouseClick(action(w, "clear"), Qt::LeftButton);
        QTRY_VERIFY(!w.calculating());
        QVERIFY(!w.current());
    }
    void sevenModes() {
        if (obf("haute-garonne").isEmpty())
            QSKIP("Haute-Garonne absente");
        Planner w(atlas, false);
        w.resize(1160, 780);
        w.show();
        Plan d;
        for (auto g : toulouse)
            d.points.push_back({g, {}});
        w.setPlan(d);
        QTRY_VERIFY(w.canvas()->ready());
        for (int i = 0; i < 7; ++i) {
            QTest::keyClick(&w, Qt::Key(Qt::Key_F1 + i));
            QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 15000);
            QVERIFY2(w.current(), qPrintable(w.lastError()));
            QCOMPARE(w.current()->mode, modes[i]);
            QCOMPARE(importGpx(gpx(*w.current())).mode, modes[i]);
        }
    }
    void importExport() {
        auto original = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto trip = importGpx(original);
        QCOMPARE(gpx(trip), original);
        QCOMPARE(trip.fords, 3);
        QVERIFY(std::abs(trip.length() - 11574) < 3);
        QVERIFY(std::abs(trip.up - 971) < 2);
        QTemporaryDir tmp;
        auto path = tmp.filePath("essai.gpx");
        saveGpx(path, trip);
        QVERIFY_EXCEPTION_THROWN(saveGpx(path, trip), Error);
        QCOMPARE(read(path), original);
        auto pdf = tmp.filePath("essai.pdf");
        savePdf(pdf, trip, {"Annotation de test"});
        QVERIFY(read(pdf).startsWith("%PDF-"));
        QVERIFY_EXCEPTION_THROWN(savePdf(pdf, trip), Error);
        auto longNote = tmp.filePath("note_trop_longue.pdf");
        QVERIFY_EXCEPTION_THROWN(savePdf(longNote, trip, {QString(25000, 'a')}), Error);
        QVERIFY(!QFileInfo::exists(longNote));
        QCOMPARE(gpx(trip), original);
        auto separate =
            importGpx("<gpx><trk><trkseg><trkpt lat='0' lon='1'/><trkpt lat='0' lon='1.01'/></trkseg>"
                      "<trkseg><trkpt lat='40' lon='0'/><trkpt lat='40.01' lon='0'/></trkseg></trk></gpx>");
        QVERIFY(separate.points[2].newPart);
        QVERIFY(std::abs(separate.length() - 2224) < 1);
        QVERIFY(importGpx("<gpx><rte><rtept lat='1' lon='1'/><rtept lat='2' lon='2'/></rte></gpx>").airLine);
    }
    void search() {
        if (obf("haute-garonne").isEmpty())
            QSKIP("Haute-Garonne absente");
        auto p = project({43.6, 1.44});
        auto hits = atlas->find("Capitole, Toulouse", p);
        QVERIFY(!hits.empty());
        QVERIFY(distance(unproject(hits.front().xy), Geo{43.6045, 1.444}) < 250);
        auto house = atlas->find("10 rue de Metz, Toulouse", p);
        QVERIFY(!house.empty());
        QVERIFY(distance(unproject(house.front().xy), Geo{43.59983, 1.44178}) < 15);
        if (!obf("herault").isEmpty()) {
            auto lake = atlas->find("lac du salagou", p);
            QVERIFY(!lake.empty());
            QVERIFY(distance(unproject(lake.front().xy), Geo{43.65354, 3.37405}) < 500);
        }
        if (!obf("ariege").isEmpty()) {
            auto pass = atlas->find("col de port", p);
            QVERIFY(!pass.empty());
            QVERIFY(distance(unproject(pass.front().xy), Geo{42.89905, 1.45285}) < 50);
        }
        auto town = atlas->find("Saint Gaudens", p);
        QVERIFY(!town.empty());
        QVERIFY(distance(unproject(town.front().xy), Geo{43.11, .725}) < 1000);
        auto map = render(*atlas, {p, 14, {820, 590}});
        QVERIFY2(map.error.isEmpty(), qPrintable(map.error));
        QVERIFY(map.detailed);
        QVERIFY(map.objects > 1000);
    }
    void occitanie_data() {
        QTest::addColumn<QString>("department");
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("start");
        QTest::addColumn<QString>("end");
        QTest::addColumn<double>("reference");
        QTest::addColumn<QByteArray>("sha");
        for (auto &row : read(TEST_ROOT "/qt/occitanie.tsv").split('\n')) {
            if (row.isEmpty() || row.startsWith('#'))
                continue;
            auto col = row.split('\t');
            QCOMPARE(col.size(), 6);
            for (int i = 0; i < 2; ++i) {
                QString mode = i ? "enduro" : "vtt";
                QTest::newRow((col[0] + "-" + mode.toUtf8()).constData())
                    << QString::fromUtf8(col[0]) << mode << QString::fromUtf8(col[1])
                    << QString::fromUtf8(col[2]) << col[3 + i].toDouble() << col[5];
            }
        }
    }
    void occitanie() {
        QFETCH(QString, department);
        QFETCH(QString, mode);
        QFETCH(QString, start);
        QFETCH(QString, end);
        QFETCH(double, reference);
        QFETCH(QByteArray, sha);
        auto path = obf(department);
        if (path.isEmpty())
            QSKIP("OBF du département absent");
        QFile f(path);
        QVERIFY(f.open(QFile::ReadOnly));
        QCryptographicHash digest(QCryptographicHash::Sha256);
        QVERIFY(digest.addData(&f));
        bool sameMap = digest.result().toHex() == sha;
        if (!sameMap)
            qWarning() << "Carte différente de la référence de décembre 2026.";
        Atlas one({path});
        QCOMPARE(one.routable(), 1);
        auto trip = route(one, {parseCoord(start).value(), parseCoord(end).value()}, Options{mode});
        auto data = gpx(trip);
        auto copy = importGpx(data);
        qInfo().noquote() << "C++" << km(trip.length()) << "· référence" << km(1000 * reference) << "·"
                          << trip.points.size() << "points";
        // Les références Java sont arrondies à 10 mètres. Sur ces fichiers,
        // le plus grand écart mesuré est de 2 % dans l'Aude en enduro.
        if (sameMap)
            QVERIFY(std::abs(trip.length() - 1000 * reference) < reference * 25);
        QVERIFY(trip.length() > 0);
        QVERIFY(data.contains("OsmAndRouterV2"));
        QVERIFY(data.contains("<osmand:profile>" + mobileProfile(mode).toUtf8() + "</osmand:profile>"));
        QCOMPARE(copy.mode, mode);
        QCOMPARE(copy.points.size(), trip.points.size());
        QCOMPARE(copy.sections.size(), trip.sections.size());
        QCOMPARE(copy.stops, trip.stops);
        QCOMPARE(copy.fords, trip.fords);
        QVERIFY(std::abs(copy.length() - trip.length()) < 1.);
        QVERIFY(std::abs(copy.dirt - trip.dirt) < 1.);
        QVERIFY(std::abs(copy.uncertain - trip.uncertain) < 1.);
        QVERIFY(trip.withAltitude > 0);
        QVERIFY(trip.seconds > 0);
        Profile profile(Options{mode});
        int next = 0;
        for (auto &section : trip.sections) {
            QCOMPARE(section.from, next);
            next = section.to;
            auto tags = view(section.tags);
            QVERIFY(profile.travel(tags).allowed());
            for (auto &set : section.points)
                QVERIFY(profile.obstacle(view(set)) >= 0);
        }
        QCOMPARE(next, int(trip.points.size()) - 1);
        auto map = render(one, {project(trip.points.front().geo), 14, {460, 360}});
        QVERIFY(map.detailed && map.error.isEmpty() && map.objects > 0);
    }
    void references() {
        if (atlas->routable() < 13)
            QSKIP("Occitanie incomplète");
        for (auto &row : read(TEST_ROOT "/qt/occitanie.tsv").split('\n')) {
            if (row.isEmpty() || row.startsWith('#'))
                continue;
            auto col = row.split('\t');
            if (col[0] != "ariege" && col[0] != "herault" && col[0] != "haute-garonne")
                continue;
            QFile file(obf(QString::fromUtf8(col[0])));
            if (!file.open(QFile::ReadOnly))
                QSKIP("Carte de référence absente");
            QCryptographicHash hash(QCryptographicHash::Sha256);
            QVERIFY(hash.addData(&file));
            if (hash.result().toHex() != col[5])
                QSKIP("Cartes mises à jour depuis les traces de référence");
        }
        for (auto name : {"vtt-ariege", "vtt-ariege-sans-gues", "enduro-herault", "toulouse"}) {
            auto original = importGpx(read(QString(TEST_ROOT "/demonstration/") + name + ".gpx"));
            Options options{original.mode};
            options.avoidFords = QString(name).contains("sans-gues");
            auto t = route(*atlas,
                           options.mode == "car"   ? toulouse
                           : options.mode == "vtt" ? foix
                                                   : salagou,
                           options);
            // Le GPX Java sans gués contient deux fois le point final.
            auto line = [](const Track &trip) {
                std::vector<Geo> pts;
                for (auto &p : trip.points)
                    if (pts.empty() || pts.back() != p.geo)
                        pts.push_back(p.geo);
                return pts;
            };
            auto actual = line(t), expected = line(original);
            QCOMPARE(actual.size(), expected.size());
            double maximum = 0;
            for (size_t i = 0; i < actual.size(); ++i)
                maximum = std::max(maximum, distance(actual[i], expected[i]));
            qInfo() << name << "écart maximum par point (m)" << maximum;
            QVERIFY(maximum < .1);
            QCOMPARE(t.fords, original.fords);
            QVERIFY(std::abs(t.uncertain - original.uncertain) < 2);
            if (options.mode == "vtt")
                QVERIFY(std::abs(t.seconds - original.seconds) < 60);
        }
    }
    void multiLeg() {
        if (obf("haute-garonne").isEmpty())
            QSKIP("Haute-Garonne absente");
        auto trip = route(*atlas, toulouse, Options{"car"});
        auto joined = importGpx(gpx(trip));
        QCOMPARE(joined.stops.size(), size_t(3));
        QVERIFY(std::any_of(joined.sections.begin(), joined.sections.end(),
                            [](auto &s) { return s.turn == "RNDB1"; }));
        int via = joined.stops.at(1);
        QCOMPARE(joined.points[via].geo, joined.points[via - 1].geo);
        auto loop = toulouse;
        loop.push_back(loop.front());
        auto t = route(*atlas, loop, Options{});
        QCOMPARE(t.stops.size(), size_t(4));
        QCOMPARE(t.points.front().geo, t.points.back().geo);
        QVERIFY_EXCEPTION_THROWN(route(*atlas, {foix.front(), foix.front()}, Options{}), Error);
        QVERIFY_EXCEPTION_THROWN(route(*atlas, foix, Options{}, [] { return true; }), Error);
        std::vector<Geo> border{{43.6109, 1.4532}, {44.0134, 1.3415}};
        Atlas partial({obf("haute-garonne")});
        QVERIFY_EXCEPTION_THROWN(route(partial, border, Options{"car"}), Error);
        if (!obf("tarn-et-garonne").isEmpty()) {
            auto toMontauban = route(*atlas, border, Options{"car"});
            QVERIFY(toMontauban.length() > 51000 && toMontauban.length() < 55000);
        }
        auto longer = route(*atlas, {{43.6109, 1.4532}, {43.1106, .7254}}, Options{"car"});
        QVERIFY(std::abs(longer.length() - 96000) < 1000);
    }

  private:
    bool acceptsResidential(const QString &mode) {
        Profile p(Options{mode});
        return p.travel(view(Rules{{"highway", "residential"}})).allowed();
    }
  private slots:
    void animatedZoom() {
        MapWidget m;
        m.resize(800, 570);
        m.setMaps(atlas);
        m.locate(foix.front(), 14);
        m.show();
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        FrameLog log(&m);
        auto start = m.view();
        const auto key = m.lastImage().image.cacheKey();
        QPoint focus = start.middle().toPoint() + QPoint(-155, 91);
        auto fixed = start.worldPoint(focus);
        QSignalSpy rendered(&m, &MapWidget::rendered);
        wheelAt(&m, focus, 120);
        QCOMPARE(m.view().zoom, 14.);
        QVERIFY(!m.ready());
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 15.);
        QCOMPARE(rendered.size(), 1);
        QCOMPARE(m.lastImage().view.zoom, 15.);
        QCOMPARE(m.lastImage().view.center, m.view().center);
        double lastZoom = 14;
        int intermediate = 0;
        for (auto &v : log.views) {
            QVERIFY(v.zoom >= lastZoom && v.zoom <= 15.);
            QVERIFY(QLineF(v.screen(fixed), focus).length() < .1);
            if (v.zoom > lastZoom && v.zoom < 15)
                ++intermediate;
            lastZoom = v.zoom;
        }
        QVERIFY2(intermediate >= 2, "Le zoom doit présenter plusieurs vues intermédiaires");
        wheelAt(&m, focus, -120);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, start.zoom);
        QCOMPARE(m.view().center, start.center);
        QCOMPARE(m.lastImage().image.cacheKey(), key);
        QCOMPARE(m.lastImage().view.center, m.view().center);
        wheelAt(&m, focus, 120);
        QTRY_VERIFY_WITH_TIMEOUT(m.view().zoom > start.zoom, 2000);
        auto moving = m.view().zoom;
        wheelAt(&m, focus, -120);
        QVERIFY(m.view().zoom >= moving);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().center, start.center);
        QCOMPARE(m.view().zoom, start.zoom);
        QCOMPARE(m.lastImage().image.cacheKey(), key);
    }
    void rapidZoom() {
        MapWidget m;
        m.resize(760, 530);
        m.setMaps(atlas);
        m.locate(foix.front(), 14);
        m.show();
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        const QPoint anchor(234, 117);
        const auto fixed = m.view().worldPoint(anchor);
        QSignalSpy rendered(&m, &MapWidget::rendered);
        for (int i = 0; i < 12; ++i)
            wheelAt(&m, anchor, 30);
        wheelAt(&m, anchor, -120);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 16.);
        QCOMPARE(rendered.size(), 1);
        QVERIFY(QLineF(m.view().screen(fixed), anchor).length() < .1);
        wheelAt(&m, anchor, -120);
        QTRY_VERIFY_WITH_TIMEOUT(m.view().zoom < 16, 2000);
        const QPoint next(492, 310);
        const auto pivot = m.view().worldPoint(next);
        wheelAt(&m, next, 0, -45);
        m.setTrails(false);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 14.5);
        QVERIFY(QLineF(m.view().screen(pivot), next).length() < .1);
        QCOMPARE(m.lastImage().view.zoom, 14.5);
        QCOMPARE(m.lastImage().view.center, m.view().center);
        QVERIFY(!m.lastImage().view.trails);
        auto center = m.view().center;
        QTest::mouseClick(m.findChild<QPushButton *>("zoomIn"), Qt::LeftButton);
        QTest::keyClick(&m, Qt::Key_Plus);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 16.5);
        QCOMPARE(m.view().center, center);
        QTest::keyClick(&m, Qt::Key_Minus);
        QTest::mouseClick(m.findChild<QPushButton *>("zoomOut"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 14.5);
        QCOMPARE(m.view().center, center);
    }
    void zoomInterruptions() {
        MapWidget m;
        m.resize(780, 550);
        m.setMaps(atlas);
        m.locate(foix.front(), 14);
        m.show();
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        const QPoint anchor(411, 205), delta(55, 33);
        wheelAt(&m, anchor, 240);
        QTRY_VERIFY_WITH_TIMEOUT(m.view().zoom > 14., 2000);
        auto before = m.view();
        auto grabbed = before.worldPoint(anchor);
        QTest::mousePress(&m, Qt::LeftButton, Qt::ShiftModifier, anchor);
        wheelAt(&m, anchor, -120);
        QTest::mouseMove(&m, anchor + delta);
        QTest::mouseRelease(&m, Qt::LeftButton, Qt::ShiftModifier, anchor + delta);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, before.zoom);
        QVERIFY(QLineF(m.view().screen(grabbed), anchor + delta).length() < .15);
        wheelAt(&m, anchor, -240);
        m.locate(foix.back(), 18.75);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 18.75);
        QCOMPARE(m.view().center, project(foix.back()));
        wheelAt(&m, anchor, 360);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 19.);
        wheelAt(&m, anchor, 120);
        QVERIFY(m.ready());
        m.locate(foix.front(), 3.25);
        wheelAt(&m, anchor, -240);
        QTRY_VERIFY_WITH_TIMEOUT(m.ready(), 10000);
        QCOMPARE(m.view().zoom, 3.);
        wheelAt(&m, anchor, -120);
        QVERIFY(m.ready());
    }
    void gestures() {
        if (obf("haute-garonne").isEmpty())
            QSKIP("Haute-Garonne absente");
        Planner w(atlas, false);
        w.resize(1280, 860);
        w.show();
        auto *m = w.canvas();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QVERIFY(m->lastImage().detailed);
        auto first = m->view().center;
        auto at = m->view().middle().toPoint();
        auto delta = QPoint(85, 70);
        QTest::mousePress(m, Qt::LeftButton, {}, at);
        QTest::mouseMove(m, at + delta, 30);
        QTest::mouseRelease(m, Qt::LeftButton, {}, at + delta);
        QVERIFY((m->view().screen(first) - (at + delta)).manhattanLength() < 2.);
        QVERIFY(w.draft().points.empty());
        auto ref = m->view().worldPoint(at + delta);
        wheelAt(m, at + delta, 120);
        QCOMPARE(m->view().zoom, 14.);
        QTRY_COMPARE_WITH_TIMEOUT(m->view().zoom, 15., 2000);
        QVERIFY(distance(m->view().worldPoint(at + delta), ref) < .1);
        m->locate({43.6015, 1.444}, 13);
        m->setFocus();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto click = [&](Geo g) {
            QPoint pos = m->view().screen(project(g)).toPoint();
            QVERIFY(m->rect().contains(pos));
            QTest::mouseClick(m, Qt::LeftButton, {}, pos);
        };
        click(toulouse[0]);
        click(toulouse[2]);
        click(toulouse[1]);
        QCOMPARE(w.draft().points.size(), size_t(3));
        QVERIFY(distance(w.draft().points[1].point, toulouse[1]) < 10);
        auto a = m->view().screen(project(w.draft().points[0].point)).toPoint();
        auto head = a - QPoint(0, 20);
        QTest::mousePress(m, Qt::LeftButton, {}, head);
        QTest::mouseMove(m, head + delta, 20);
        QTest::mouseRelease(m, Qt::LeftButton, {}, head + delta);
        QVERIFY((m->view().screen(project(w.draft().points[0].point)) - (a + delta)).manhattanLength() < 2.);
        QTest::mouseClick(action(w, "undo"), Qt::LeftButton);
        QVERIFY(distance(w.draft().points[0].point, toulouse[0]) < 10);
        QTest::keyClick(&w, Qt::Key_L, Qt::ControlModifier);
        QVERIFY(w.draft().loop);
        QSignalSpy success(&w, &Planner::calculated), failure(&w, &Planner::failed);
        QTest::keyClick(&w, Qt::Key_F6);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 20000);
        QVERIFY2(w.current(), qPrintable(w.lastError()));
        QCOMPARE(success.count(), 1);
        QCOMPARE(failure.count(), 0);
        auto result = w.current();
        QCOMPARE(result->points.front().geo, result->points.back().geo);
        QCOMPARE(result->mode, QString("vtt"));
        auto *chart = w.findChild<Chart *>();
        QVERIFY(chart->isVisible());
        auto *cues = w.findChild<QListWidget *>("directions");
        QVERIFY(cues && cues->count() > 3);
        QTest::mouseClick(chart, Qt::LeftButton, {}, chart->rect().center());
        QVERIFY(cues->currentRow() >= 0);
        QTest::keyClick(&w, Qt::Key_L, Qt::ControlModifier);
        QVERIFY(!w.draft().loop);
        QVERIFY(!w.current());
        QVERIFY(!action(w, "save")->isEnabled());
        QTest::mouseClick(action(w, "enduro"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 20000);
        QVERIFY2(w.current(), qPrintable(w.lastError()));
        QCOMPARE(w.current()->mode, QString("enduro"));
        QTest::mouseClick(action(w, "clear"), Qt::LeftButton);
        QVERIFY(!w.current() && w.draft().points.empty());
        QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
        auto *field = w.findChild<QLineEdit *>("search");
        QTRY_VERIFY(field->hasFocus());
        QTest::keyClicks(field, "Capitole, Toulouse");
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_VERIFY(distance(unproject(m->view().center), Geo{43.6045, 1.444}) < 250.);
        QTest::mouseClick(m, Qt::LeftButton, {}, m->rect().center());
        QCOMPARE(w.draft().points.size(), size_t(1));
        QTest::mouseClick(action(w, "trails"), Qt::LeftButton);
        QVERIFY(!m->view().trails);
        bool dialogVisible = false;
        QTimer::singleShot(100, &w, [&] {
            if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                dialogVisible = d->findChild<QListWidget *>("mapsList") != nullptr;
                d->reject();
            }
        });
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier);
        QVERIFY(dialogVisible);
    }
    void portionVtt() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto bytes = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto base = importGpx(bytes);
        Atlas one({obf("ariege")});
        auto result = reroute(one, base, {115, 215, {}}, Options{"vtt", true});
        auto &changed = result.updated;
        QCOMPARE(gpx(base), bytes);
        QCOMPARE(base.fords, 3);
        QCOMPARE(result.detour.fords, 0);
        QCOMPARE(changed.fords, 2);
        QVERIFY(result.detour.length() > 3000.);
        QVERIFY(changed.length() > base.length() + 850);
        QVERIFY(changed.length() < base.length() + 980);
        QCOMPARE(changed.stops.front(), 0);
        QCOMPARE(changed.stops.back(), int(changed.points.size()) - 1);
        for (int i = 0; i < int(base.points.size()); ++i)
            if (i <= 115 || i >= 215) {
                auto &pt = changed.points.at(i + (i >= 215 ? result.shift : 0));
                QCOMPARE(pt.geo, base.points[i].geo);
                QCOMPARE(pt.height, base.points[i].height);
            }
        auto right = reroute(one, base, {215, 115, {}}, Options{"vtt", true});
        QCOMPARE(right.updated.length(), changed.length());
        QCOMPARE(right.updated.points.front().geo, changed.points.front().geo);
        QCOMPARE(right.updated.sections.size(), changed.sections.size());
        auto serialized = gpx(changed);
        QVERIFY(serialized != bytes);
        auto roundtrip = importGpx(serialized);
        QCOMPARE(roundtrip.points.size(), changed.points.size());
        QCOMPARE(roundtrip.fords, 2);
        QCOMPARE(roundtrip.sections.size(), changed.sections.size());
        QVERIFY(serialized.contains("turnLanes="));
        QVERIFY(serialized.contains("OsmAndRouterV2"));
        QTemporaryDir tmp;
        saveGpx(tmp.filePath("nouvelle.gpx"), changed);
        QCOMPARE(read(tmp.filePath("nouvelle.gpx")), serialized);
        savePdf(tmp.filePath("livret.pdf"), changed);
        QVERIFY(read(tmp.filePath("livret.pdf")).startsWith("%PDF-"));
        auto second = reroute(one, changed, {300., 400., {}}, Options{"vtt", true});
        QCOMPARE(second.updated.points.front().geo, base.points.front().geo);
        QCOMPARE(second.updated.points.back().geo, base.points.back().geo);
        for (int i = 0; i <= 300; ++i)
            QCOMPARE(changed.points[i].geo, second.updated.points[i].geo);
        QVERIFY_EXCEPTION_THROWN(reroute(one, base, {150, 150, {}}, Options{}), Error);
        QVERIFY_EXCEPTION_THROWN(reroute(one, base, {-1, 150, {}}, Options{}), Error);
        QVERIFY_EXCEPTION_THROWN(reroute(one, base, {20, 150, {}}, Options{}, [] { return true; }), Error);
    }
    void portionEnduro() {
        if (obf("herault").isEmpty())
            QSKIP("Hérault absent");
        auto base = importGpx(read(TEST_ROOT "/demonstration/enduro-herault.gpx"));
        Atlas one({obf("herault")});
        auto result = reroute(one, base, {30, 420, {base.points[510].geo}}, Options{"enduro"});
        auto &changed = result.updated;
        QCOMPARE(changed.mode, QString("enduro"));
        QCOMPARE(changed.stops.size(), size_t(3));
        QVERIFY(gpx(changed).contains("<osmand:profile>motorcycle</osmand:profile>"));
        QVERIFY(changed.uncertain > 0.);
        auto via = changed.stops[1];
        QVERIFY(distance(changed.points[via].geo, base.points[510].geo) < 2.);
        QCOMPARE(changed.points[via].geo, changed.points[via - 1].geo);
        QCOMPARE(changed.points[30].geo, base.points[30].geo);
        QCOMPARE(changed.points[420 + result.shift].geo, base.points[420].geo);
        Profile moto(Options{"enduro"});
        for (auto &s : result.detour.sections)
            QVERIFY(moto.travel(view(s.tags)).allowed());
        QCOMPARE(importGpx(gpx(changed)).stops, changed.stops);
    }
    void portionEtapeOsmAnd() {
        if (obf("haute-garonne").isEmpty())
            QSKIP("Haute-Garonne absente");
        auto base = importGpx(read(TEST_ROOT "/demonstration/toulouse.gpx"));
        auto stop = base.stops[1];
        for (auto selection : std::vector<Portion>{
                 {22.25, 154.6, {}}, {22., double(stop), {}}, {double(stop - 1), 230., {}}, {28, 220, {}}}) {
            auto result = reroute(*atlas, base, selection, Options{"car"});
            auto &t = result.updated;
            QCOMPARE(t.stops.size(), size_t(selection.start < stop - 1 && selection.finish > stop ? 2 : 3));
            if (t.stops.size() == 3) {
                QCOMPARE(t.points[t.stops[1]].geo, base.points[stop].geo);
                QCOMPARE(t.points[t.stops[1] - 1].geo, base.points[stop].geo);
            }
            int next = 0;
            for (auto &section : t.sections) {
                QCOMPARE(section.from, next);
                next = section.to;
                if (t.stops.size() == 3 && t.stops.at(1) == next + 1)
                    ++next;
                QVERIFY(next < int(t.points.size()));
            }
            QCOMPARE(next, int(t.points.size()) - 1);
        }
    }
    void portionGpxSimple() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto real = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        QByteArray xml = "<gpx xmlns=\"http://www.topografix.com/GPX/1/1\" xmlns:aux=\"urn:test\" "
                         "version=\"1.1\" creator=\"GPS\">"
                         "          <metadata><name>Test GPX</name><bounds minlat=\"42.93\" maxlat=\"42.95\" "
                         "minlon=\"1.6\" maxlon=\"1.62\"/></metadata>"
                         "          <wpt lat=\"42\" lon=\"2\"><name>Point "
                         "libre</name><extensions><aux:data>conservé</aux:data></extensions></wpt>"
                         "          <trk><name>Essai d'édition</name><trkseg><trkpt lat=\"43\" "
                         "lon=\"2\"/><trkpt lat=\"43\" lon=\"2.01\"/></trkseg>"
                         "          <trkseg>";
        for (int i : {0, 110, 115, 160, 195, 215, 240, 500}) {
            auto &p = real.points[i];
            xml += "<trkpt lat=\"" + QByteArray::number(p.geo.lat, 'f', 7) + "\" lon=\"" +
                   QByteArray::number(p.geo.lon, 'f', 7) + "\">";
            xml += "<ele>" + QByteArray::number(p.height) +
                   "</ele><time>2026-04-04T12:05:00Z</time><extensions><aux:id>" + QByteArray::number(i) +
                   "</aux:id></extensions></trkpt>";
        }
        xml += "<extensions><aux:color>bleu</aux:color></extensions></trkseg></trk>"
               "          <trk><name>Seconde piste</name><trkseg><trkpt lat=\"44\" lon=\"1.5\"/><trkpt "
               "lat=\"44.01\" lon=\"1.6\"/></trkseg></trk></gpx>";
        auto base = importGpx(xml);
        QVERIFY(base.sections.empty());
        auto result = reroute(*atlas, base, {4, 7, {real.points[132].geo}}, Options{"vtt", true});
        auto &t = result.updated;
        auto out = gpx(t);
        QCOMPARE(gpx(base), xml);
        QCOMPARE(out.count("<trkseg>"), 3);
        QCOMPARE(out.count("<trk>"), 2);
        QVERIFY(out.contains("<aux:color>bleu</aux:color>"));
        QVERIFY(out.contains("<name>Point libre</name>"));
        QVERIFY(out.contains("<aux:data>conservé</aux:data>"));
        QVERIFY(out.contains("<aux:id>115</aux:id>"));
        QVERIFY(out.contains("<aux:id>215</aux:id>"));
        QVERIFY(!out.contains("<aux:id>195</aux:id>"));
        QCOMPARE(out.count("2026-04-04T12:05:00Z"), 6);
        QVERIFY(t.points[2].newPart);
        QVERIFY(t.points[t.points.size() - 2].newPart);
        QCOMPARE(t.points[0].geo, base.points[0].geo);
        QCOMPARE(t.points[4].geo, base.points[4].geo);
        QCOMPARE(t.points[7 + result.shift].geo, base.points[7].geo);
        QCOMPARE(t.points.back().geo, base.points.back().geo);
        QVERIFY(t.partialRouting);
        QCOMPARE(t.seconds, 0.);
        QCOMPARE(t.fords, 0);
        QCOMPARE(t.mode, QString("vtt"));
        QCOMPARE(importGpx(out).points.size(), t.points.size());
        QVERIFY_EXCEPTION_THROWN(reroute(*atlas, base, {1, 4, {}}, Options{}), Error);
        QVERIFY_EXCEPTION_THROWN(checkedPortion(base, {6, 10, {}}), Error);
        QVERIFY_EXCEPTION_THROWN(tracePoint(base, 1.4), Error);
        auto half = tracePoint(base, 3.5);
        auto pos = nearestPoint(base, half.geo, 8);
        QVERIFY(pos);
        QVERIFY(std::abs(*pos - 3.5) < .02);
        QVERIFY(!nearestPoint(base, {45, 3}, 12));
    }
    void portionInterface() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        auto original = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        w.openTrack(importGpx(original));
        MapWidget *m = w.canvas();
        QTRY_VERIFY(m->ready());
        auto source = w.current();
        auto xy = [&](int i) { return m->view().screen(project(source->points[i].geo)).toPoint(); };
        auto click = [&](int i) { QTest::mouseClick(m, Qt::LeftButton, {}, xy(i)); };
        // Avant la correction, ce premier clic faisait disparaître les 543 points.
        click(115);
        QVERIFY(w.editing());
        QCOMPARE(w.current(), source);
        QVERIFY(w.selectedPortion()->start >= 0);
        click(215);
        QVERIFY(w.selectedPortion()->complete());
        auto camera = m->view();
        QTest::mouseClick(action(w, "options"), Qt::LeftButton);
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu);
        QTRY_VERIFY(menu->isVisible());
        QTest::qWait(35);
        auto *avoidFords = menu->findChild<QAction *>("avoidFords");
        QVERIFY(avoidFords && avoidFords->isCheckable());
        QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(avoidFords).center());
        QTRY_VERIFY(!QApplication::activePopupWidget());
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::mouseClick(action(w, "calculate"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.preview(), qPrintable(w.lastError()));
        QCOMPARE(gpx(*w.current()), original);
        QVERIFY(!action(w, "save")->isEnabled());
        QCOMPARE(w.preview()->fords, 0);
        QVERIFY(action(w, "applyEdit")->isVisible());
        QCOMPARE(m->view().zoom, camera.zoom);
        QTest::mouseClick(action(w, "applyEdit"), Qt::LeftButton);
        QVERIFY(!w.editing());
        QVERIFY(action(w, "save")->isEnabled());
        auto accepted = w.current();
        QVERIFY(w.isWindowModified());
        QCOMPARE(accepted->fords, 2);
        QVERIFY(gpx(*accepted) != original);
        QCOMPARE(m->view().center, camera.center);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), original);
        QCOMPARE(w.current()->fords, 3);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(w.current(), accepted);
        QTest::mouseClick(action(w, "editTrace"), Qt::LeftButton);
        QVERIFY(w.editing());
        click(115);
        click(215);
        QVERIFY(w.selectedPortion()->complete());
        click(133);
        QCOMPARE(w.selectedPortion()->via.size(), size_t(1));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(w.selectedPortion()->via.empty());
        QTest::keyClick(&w, Qt::Key_F6);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.preview(), qPrintable(w.lastError()));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!w.editing());
        QCOMPARE(w.current(), accepted);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), source);
        // Une modification du plan général ne doit pas non plus supprimer l'import.
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(175, 180));
        QCOMPARE(w.current(), source);
        QCOMPARE(w.draft().points.size(), size_t(3));
        QVERIFY(!action(w, "save")->isEnabled());
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.draft().points.size(), size_t(2));
        QCOMPARE(gpx(*w.current()), original);
        QVERIFY(action(w, "save")->isEnabled());
    }
    void portionIndisponible() {
        Planner w(std::make_shared<const Atlas>(QStringList{}), false);
        w.resize(900, 600);
        w.show();
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        w.openTrack(importGpx(raw));
        QTRY_VERIFY(w.canvas()->ready());
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.editing());
        auto *chart = w.findChild<Chart *>();
        auto point = [&](double f) {
            return QPoint(74 + int(f * (chart->width() - 106)), chart->height() / 2);
        };
        QTest::mouseClick(chart, Qt::LeftButton, {}, point(.18));
        QTest::mouseClick(chart, Qt::LeftButton, {}, point(.46));
        QVERIFY(w.selectedPortion()->complete());
        QTest::mouseClick(action(w, "calculate"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(!w.preview());
        QVERIFY(!w.lastError().isEmpty());
        QVERIFY(w.editing());
        QCOMPARE(gpx(*w.current()), raw);
        QTest::mouseClick(action(w, "cancelEdit"), Qt::LeftButton);
        QCOMPARE(gpx(*w.current()), raw);
    }
    void portionProfilesAndGaps() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto bytes = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto base = importGpx(bytes);
        Atlas one({obf("ariege")});
        auto mixed = reroute(one, base, {257, 302, {}}, Options{"enduro"});
        QVERIFY(mixed.updated.mixedProfiles);
        QCOMPARE(mixed.updated.mode, base.mode);
        QCOMPARE(mixed.detour.mode, QString("enduro"));
        QVERIFY(mixed.updated.warning().contains("moto"));
        QVERIFY(mixed.updated.uncertain > 900);
        QVERIFY(std::abs(mixed.updated.uncertain - mixed.detour.uncertain) < .2);
        auto copy = importGpx(gpx(mixed.updated));
        QVERIFY(copy.mixedProfiles);
        QCOMPARE(copy.uncertain, mixed.updated.uncertain);
        auto gap = reroute(one, base, {25, 70, {}}, Options{"enduro"});
        QVERIFY(gap.detour.partialRouting);
        QCOMPARE(gap.detour.points.front().geo, base.points[25].geo);
        QVERIFY(view(gap.detour.sections.front().tags).has("highway", "unmatched"));
        QVERIFY(distance(gap.detour.points[0].geo, gap.detour.points[1].geo) < 30);
        try {
            reroute(one, base, {100, 145, {}}, Options{"enduro"});
            QFAIL("Raccord trop long non refusé");
        } catch (const Error &e) {
            QVERIFY(QString::fromUtf8(e.what()).contains("Repère 2"));
        }
        QCOMPARE(gpx(base), bytes);
    }
    void portionDragAndSave() {
        if (obf("herault").isEmpty())
            QSKIP("Hérault absent");
        QTemporaryDir tmp;
        auto raw = read(TEST_ROOT "/demonstration/enduro-herault.gpx");
        QString name = tmp.filePath("ma boucle.gpw");
        QVERIFY(isGpxFile(name));
        QFile f(name);
        QVERIFY(f.open(QFile::WriteOnly | QFile::NewOnly));
        QCOMPARE(f.write(raw), raw.size());
        f.close();
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(name)});
        QDragEnterEvent drag({50, 50}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &drag);
        QVERIFY(drag.isAccepted());
        QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &drop);
        QVERIFY(drop.isAccepted());
        auto m = w.canvas();
        QTRY_VERIFY(m->ready());
        auto source = w.current();
        auto xy = [&](int i) { return m->view().screen(project(source->points[i].geo)).toPoint(); };
        auto click = [&](int i) { QTest::mouseClick(m, Qt::LeftButton, {}, xy(i)); };
        auto slide = [&](QPoint a, QPoint b) {
            a -= QPoint(0, 22);
            b -= QPoint(0, 22);
            QTest::mousePress(m, Qt::LeftButton, {}, a);
            QTest::mouseMove(m, b, 15);
            QTest::mouseRelease(m, Qt::LeftButton, {}, b);
        };
        QTest::mouseClick(action(w, "editTrace"), Qt::LeftButton);
        click(80);
        click(420);
        QVERIFY(w.selectedPortion() && w.selectedPortion()->complete());
        slide(xy(80), xy(30));
        QVERIFY(std::abs(w.selectedPortion()->start - 30) < 2);
        click(550);
        QCOMPARE(w.selectedPortion()->via.size(), size_t(1));
        slide(xy(550), xy(510));
        QVERIFY(distance(w.selectedPortion()->via[0], source->points[510].geo) < 18);
        QTest::keyClick(&w, Qt::Key_F7);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.preview(), qPrintable(w.lastError()));
        QCOMPARE(w.preview()->mode, QString("enduro"));
        QTest::mouseClick(action(w, "fitPortion"), Qt::LeftButton);
        QTRY_VERIFY(m->ready());
        auto proposed = m->grab().toImage();
        auto *compare = action(w, "compareEdit");
        QTest::mousePress(compare, Qt::LeftButton);
        QVERIFY(m->grab().toImage() != proposed);
        QTest::mouseRelease(compare, Qt::LeftButton);
        QCOMPARE(m->grab().toImage(), proposed);
        // Une nouvelle demande invalide l'aperçu précédent sans effacer la trace.
        QTest::mouseClick(action(w, "resetPortion"), Qt::LeftButton);
        QVERIFY(!w.preview());
        QCOMPARE(w.current(), source);
        m->fit();
        QTRY_VERIFY(m->ready());
        click(30);
        click(420);
        click(510);
        QTest::mouseClick(action(w, "calculate"), Qt::LeftButton);
        QTest::mouseClick(action(w, "cancelEdit"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(!w.preview() && !w.editing());
        QCOMPARE(w.current(), source);
        QTest::mouseClick(action(w, "editTrace"), Qt::LeftButton);
        click(30);
        click(420);
        click(510);
        QTest::mouseClick(action(w, "calculate"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.preview(), qPrintable(w.lastError()));
        QTest::mouseClick(action(w, "applyEdit"), Qt::LeftButton);
        QVERIFY(w.current() != source);
        QString expected = tmp.filePath("ma boucle-modifie.gpx");
        bool valid = false;
        QTimer::singleShot(180, &w, [&] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                valid = dialog->selectedFiles() == QStringList{expected};
                if (valid)
                    QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
                else
                    dialog->reject();
            }
        });
        QTest::mouseClick(action(w, "save"), Qt::LeftButton);
        QVERIFY(valid);
        QVERIFY(!w.isWindowModified());
        QCOMPARE(read(name), raw);
        QCOMPARE(read(expected), gpx(*w.current()));
        auto reloaded = importGpx(read(expected));
        QCOMPARE(reloaded.stops.size(), size_t(3));
        QCOMPARE(reloaded.points.front().geo, source->points.front().geo);
        QCOMPARE(reloaded.points.back().geo, source->points.back().geo);
        QCOMPARE(reloaded.length(), w.current()->length());
    }
    void portionByDistance() {
        auto base = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        auto range = distanceRange(base, 1760, 4120);
        QVERIFY(std::abs(tracePoint(base, range.start).metres - 1760) < .0001);
        QVERIFY(std::abs(tracePoint(base, range.finish).metres - 4120) < .0001);
        QVERIFY_EXCEPTION_THROWN(distanceRange(base, 4200, 1700), Error);
        QVERIFY_EXCEPTION_THROWN(distanceRange(base, 0, base.length() + 10), Error);
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1280, 790);
        w.show();
        w.openTrack(std::move(base));
        QTRY_VERIFY(w.canvas()->ready());
        auto annotate = [&](bool save) {
            bool correct = false;
            QTimer::singleShot(100, &w, [&] {
                if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    auto *table = d->findChild<QTableWidget *>("roadbookTable");
                    if (table && table->rowCount() > 2) {
                        auto *item = table->item(table->rowCount() - 1, 4);
                        if (save)
                            item->setText("Rendez-vous à l’arrivée");
                        correct = item->text() == "Rendez-vous à l’arrivée";
                    }
                    d->accept();
                }
            });
            QTest::mouseClick(action(w, "book"), Qt::LeftButton);
            return correct;
        };
        QVERIFY(annotate(true));
        w.previewRange(range, Options{"vtt", true});
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.preview(), qPrintable(w.lastError()));
        QVERIFY(std::abs(w.preview()->length() - 3275.) < 4);
        QTest::mouseClick(action(w, "applyEdit"), Qt::LeftButton);
        QVERIFY(std::abs(w.current()->length() - 12489.2) < .5);
        QVERIFY(annotate(false));
        QTest::mouseClick(action(w, "undo"), Qt::LeftButton);
        QVERIFY(!w.isWindowModified());
        QVERIFY(annotate(false));
    }
    void liveBounds() {
        auto t = importGpx(read(TEST_ROOT "/demonstration/toulouse.gpx"));
        int stop = t.stops.at(1);
        auto left = dragSection(t, {double(stop - 12)}, 60, Options{"car"});
        auto right = dragSection(t, {double(stop + 12)}, 60, Options{"car"});
        QCOMPARE(int(left.part.finish), stop - 1);
        QCOMPARE(int(right.part.start), stop);
        auto over = dragSection(t, {double(stop), false, stop}, 10, Options{"car"});
        QVERIFY(over.part.start < stop && over.part.finish > stop);
        auto multi = importGpx("<gpx><trk><trkseg><trkpt lat='43' lon='1'/><trkpt lat='43' lon='1.005'/>"
                               "</trkseg><trkseg><trkpt lat='44' lon='2'/><trkpt lat='44' lon='2.01'/>"
                               "</trkseg></trk></gpx>");
        auto patch = dragSection(multi, {2.4}, 9, Options{});
        QCOMPARE(patch.part.start, 2.);
        QCOMPARE(patch.part.finish, 3.);
        patch = dragSection(multi, {.4}, 9, Options{});
        QCOMPARE(patch.part.start, 0.);
        QCOMPARE(patch.part.finish, 1.);
    }

    void liveRoutingCache() {
        for (auto name : {"vtt-ariege", "toulouse", "enduro-herault"}) {
            auto t = importGpx(read(QString(TEST_ROOT "/demonstration/") + name + ".gpx"));
            bool city = t.mode == "car", motor = t.mode == "enduro";
            if (obf(city ? "haute-garonne" : motor ? "herault" : "ariege").isEmpty())
                QSKIP("Cartes de comparaison absentes");
            int i = city ? 81 : motor ? 243 : 186;
            auto p = t.points[i].geo;
            double radius = city ? 700. : motor ? 1600. : 1150.;
            auto s = distanceRange(t, t.points[i].metres - radius, t.points[i].metres + radius);
            auto first = tracePoint(t, s.start), last = tracePoint(t, s.finish);
            Options o{t.mode};
            RoutingSession session(atlas, o);
            QElapsedTimer clock;
            for (int n : {0, 1, 2, 4, 7, 5, 0}) {
                Geo via{p.lat + n * .00013, p.lon + .001 + n * .0002};
                std::vector<Geo> stops{first.geo, via, last.geo};
                auto expected = route(*atlas, stops, o);
                clock.start();
                auto actual = session.calculate(stops);
                qInfo() << name << "position" << n << clock.nsecsElapsed() * 1e-6 << "ms";
                QCOMPARE(actual.offsets, expected.offsets);
                QCOMPARE(gpx(actual), gpx(expected));
            }
        }
    }

    void liveDragVtt() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto bytes = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto t = importGpx(bytes);
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(t);
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto camera = m->view();
        auto pixel = [&](Geo g) { return camera.screen(project(g)).toPoint(); };
        QPoint origin = pixel(t.points[195].geo);
        QPoint first = pixel({42.9474744, 1.6141158});
        QPoint last = pixel({42.9442112, 1.6139656});
        QSignalSpy changes(&w, &Planner::dragPreviewChanged), done(&w, &Planner::calculated);
        QTest::mousePress(m, Qt::LeftButton, {}, origin);
        QTest::mouseMove(m, first, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        auto a = w.preview();
        QVERIFY(w.draggingTrace() && m->pulling());
        QCOMPARE(done.count(), 0);
        QCOMPARE(gpx(*w.current()), bytes);
        QVERIFY(!action(w, "save")->isEnabled());
        QTest::mouseMove(m, last, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview() != a, 5000);
        QVERIFY(changes.count() >= 2);
        auto b = w.preview();
        QCOMPARE(b->mode, QString("vtt"));
        QVERIFY(std::abs(a->length() - b->length()) > 100.);
        QCOMPARE(b->fords, 0);
        QCOMPARE(w.current()->fords, 3);
        QCOMPARE(m->view().center, camera.center);
        QCOMPARE(m->view().zoom, camera.zoom);
        QTest::mouseRelease(m, Qt::LeftButton, {}, last);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QCOMPARE(done.count(), 1);
        QVERIFY(!w.editing());
        QVERIFY(!w.preview());
        QVERIFY(w.isWindowModified());
        QVERIFY(action(w, "save")->isEnabled());
        QCOMPARE(w.current()->fords, 2);
        QCOMPARE(w.current()->stops.size(), size_t(3));
        QVERIFY(distance(w.current()->points[w.current()->stops[1]].geo, unproject(camera.worldPoint(last))) <
                8.);
        QCOMPARE(w.current()->points.front().geo, t.points.front().geo);
        QCOMPARE(w.current()->points.back().geo, t.points.back().geo);
        for (size_t i = 0; i < 165; ++i)
            QCOMPARE(w.current()->points[i].geo, t.points[i].geo);
        for (size_t i = 1; i <= 300; ++i)
            QCOMPARE(w.current()->points[w.current()->points.size() - i].geo,
                     t.points[t.points.size() - i].geo);
        auto accepted = gpx(*w.current());
        QCOMPARE(importGpx(accepted).stops, w.current()->stops);
        QCOMPARE(importGpx(accepted).fords, 2);
        QTest::qWait(100);
        QCOMPARE(done.count(), 1);
        QCOMPARE(gpx(*w.current()), accepted);
        QCOMPARE(m->view().center, camera.center);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), bytes);
        QVERIFY(!action(w, "undo")->isEnabled());
        QTest::keyClick(&w, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), accepted);
        // Le repère intermédiaire posé par le glissement reste déplaçable.
        auto step = pixel(w.current()->points[w.current()->stops[1]].geo);
        QPoint head(0, 22);
        QTest::mousePress(m, Qt::LeftButton, {}, step - head);
        QTest::mouseMove(m, first - head, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QTest::mouseRelease(m, Qt::LeftButton, {}, first - head);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 2, 10000);
        QCOMPARE(w.current()->stops.size(), size_t(3));
        QVERIFY(distance(w.current()->points[w.current()->stops[1]].geo,
                         unproject(camera.worldPoint(first))) < 8.);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), accepted);
    }

    void liveReleaseAndBurst() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto t = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(t);
        auto *m = w.canvas();
        QTRY_VERIFY(m->ready());
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY(m->ready());
        auto camera = m->view();
        auto origin = camera.screen(project(t.points[195].geo)).toPoint();
        auto start = camera.screen(project({42.9474744, 1.6141158})).toPoint();
        auto target = camera.screen(project({42.9417589, 1.6127291})).toPoint();
        QSignalSpy done(&w, &Planner::calculated);
        QSignalSpy frames(&w, &Planner::dragPreviewChanged);
        QTest::mousePress(m, Qt::LeftButton, {}, origin);
        // Garder le débit de la souris pendant le chargement du premier graphe,
        // même quand les contrôles mémoire instrumentent le calcul.
        constexpr int moves = 104;
        for (int i = 0; i < moves; ++i) {
            QPoint pos = start + QPoint(0, i);
            QTest::mouseMove(m, pos, 1);
            QTest::qWait(5);
        }
        QVERIFY(w.draggingTrace());
        QVERIFY(frames.count() >= 2);
        QVERIFY(frames.count() < moves / 2);
        QCOMPARE(done.count(), 0);
        QCOMPARE(w.current()->points.size(), t.points.size());
        // Relâcher ailleurs sans mouseMove final doit lancer le calcul de la bonne position.
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QTRY_VERIFY_WITH_TIMEOUT(!w.draggingTrace(), 10000);
        QCOMPARE(done.count(), 1);
        QVERIFY(distance(w.current()->points[w.current()->stops.at(1)].geo,
                         unproject(camera.worldPoint(target))) < 8.);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(t));
        QTest::mousePress(m, Qt::LeftButton, {}, origin);
        QTest::mouseRelease(m, Qt::LeftButton, {}, start);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 2, 10000);
        QVERIFY(distance(w.current()->points[w.current()->stops.at(1)].geo,
                         unproject(camera.worldPoint(start))) < 8.);
    }

    void liveEnduroLastValid() {
        if (obf("herault").isEmpty())
            QSKIP("Hérault absent");
        auto raw = read(TEST_ROOT "/demonstration/enduro-herault.gpx");
        auto t = importGpx(raw);
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(t);
        auto *m = w.canvas();
        QTRY_VERIFY(m->ready());
        m->locate(t.points[243].geo, 14);
        QTRY_VERIFY(m->ready());
        auto start = m->view().middle().toPoint();
        auto valid = start + QPoint(72, -36), invalid = start + QPoint(130, -65);
        QSignalSpy done(&w, &Planner::calculated), failed(&w, &Planner::failed);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, valid, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        auto patch = w.preview();
        QCOMPARE(patch->mode, QString("enduro"));
        auto snap = patch->points[patch->stops.at(1)].geo;
        auto *session = w.findChild<LiveRoute *>();
        QVERIFY(session);
        QTest::mouseMove(m, invalid, 1);
        QTRY_VERIFY_WITH_TIMEOUT(!session->error().isEmpty(), 5000);
        QCOMPARE(w.preview(), patch);
        QCOMPARE(gpx(*w.current()), raw);
        QTest::mouseRelease(m, Qt::LeftButton, {}, invalid);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QCOMPARE(failed.count(), 0);
        QCOMPARE(w.current()->stops.size(), size_t(3));
        QVERIFY(distance(w.current()->points[w.current()->stops[1]].geo, snap) < .1);
        QCOMPARE(w.current()->mode, QString("enduro"));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), raw);
        // Un geste sans résultat valide ne reprend jamais le précédent.
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, invalid, 1);
        QTest::mouseRelease(m, Qt::LeftButton, {}, invalid);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
        QCOMPARE(done.count(), 1);
        QCOMPARE(gpx(*w.current()), raw);
        QVERIFY(!w.isWindowModified());
        QVERIFY(!action(w, "undo")->isEnabled());
    }

    void destroyDuringDrag() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto t = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        auto w = std::make_unique<Planner>(atlas, false);
        w->resize(1360, 890);
        w->show();
        w->openTrack(t);
        auto *m = w->canvas();
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto origin = m->view().screen(project(t.points[195].geo));
        auto target = m->view().screen(project({42.9442112, 1.6139656}));
        QMouseEvent press(QEvent::MouseButtonPress, origin, m->mapToGlobal(origin), Qt::LeftButton,
                          Qt::LeftButton, {});
        QMouseEvent move(QEvent::MouseMove, target, m->mapToGlobal(target), Qt::NoButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(m, &press);
        QCoreApplication::sendEvent(m, &move);
        QVERIFY(w->draggingTrace() && m->pulling());
        QPointer<LiveRoute> route = w->findChild<LiveRoute *>();
        QVERIFY(route);
        QSignalSpy canceled(m, &MapWidget::pullCanceled);
        w.reset();
        QVERIFY(!route);
        QCOMPARE(canceled.count(), 0);
    }

    void liveCancellation() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto t = importGpx(raw);
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(t);
        auto m = w.canvas();
        QTRY_VERIFY(m->ready());
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY(m->ready());
        auto center = m->view().center;
        auto start = m->view().screen(project(t.points[195].geo)).toPoint();
        auto target = m->view().screen(project({42.9442112, 1.6139656})).toPoint();
        QSignalSpy done(&w, &Planner::calculated);
        for (int test = 0; test < 4; ++test) {
            QTest::mousePress(m, Qt::LeftButton, {}, start);
            QTest::mouseMove(m, target, 1);
            QVERIFY(w.draggingTrace());
            if (test == 0) {
                QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
                QTest::keyClick(&w, Qt::Key_Escape);
            } else if (test == 1) {
                QEvent loss(QEvent::UngrabMouse);
                QCoreApplication::sendEvent(m, &loss);
            } else if (test == 2) {
                QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
            } else {
                w.openTrack(importGpx(raw));
            }
            QTest::mouseRelease(m, Qt::LeftButton, {}, target);
            QVERIFY(!w.draggingTrace());
            QTest::qWait(55);
            QCOMPARE(gpx(*w.current()), raw);
            QVERIFY(!w.isWindowModified());
            QVERIFY(!action(w, "undo")->isEnabled());
        }
        QCOMPARE(done.count(), 0);
        QTRY_VERIFY(m->ready());
        m->locate(unproject(center), 15);
        QTRY_VERIFY(m->ready());
        auto prev = m->view().center;
        QTest::mousePress(m, Qt::LeftButton, Qt::ShiftModifier, start);
        QTest::mouseMove(m, target, 1);
        QTest::mouseRelease(m, Qt::LeftButton, Qt::ShiftModifier, target);
        QVERIFY(!w.draggingTrace());
        QVERIFY(m->view().center != prev);
        QCOMPARE(gpx(*w.current()), raw);
    }

    void liveManualRange() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto t = importGpx(raw);
        Planner w(atlas, false);
        w.resize(1250, 825);
        w.show();
        w.openTrack(t);
        auto m = w.canvas();
        QTRY_VERIFY(m->ready());
        Portion s{115, 215, {}};
        w.previewRange(s, Options{"vtt", true});
        QTRY_VERIFY_WITH_TIMEOUT(w.preview() && !w.calculating(), 10000);
        auto old = w.preview();
        m->fitPortion();
        QTRY_VERIFY(m->ready());
        auto pick = m->view().screen(project(old->points.at(old->points.size() / 2).geo)).toPoint();
        auto target = m->view().screen(project({42.9442112, 1.6139656})).toPoint();
        QVERIFY((target - pick).manhattanLength() > 10);
        QTest::mousePress(m, Qt::LeftButton, {}, pick);
        QTest::mouseMove(m, target, 1);
        QVERIFY(w.draggingTrace());
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QCOMPARE(w.preview()->fords, 0);
        QCOMPARE(w.preview()->points.front().geo, t.points[115].geo);
        QCOMPARE(w.preview()->points.back().geo, t.points[215].geo);
        QTest::keyClick(&w, Qt::Key_Escape);
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QCOMPARE(w.preview(), old);
        QVERIFY(w.editing());
        QCOMPARE(*w.selectedPortion(), s);
        QTest::mousePress(m, Qt::LeftButton, {}, pick);
        QTest::mouseMove(m, target, 1);
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.isWindowModified());
        QVERIFY(!w.editing());
        for (int i = 0; i <= 115; ++i)
            QCOMPARE(w.current()->points[i].geo, t.points[i].geo);
        int delta = int(w.current()->points.size()) - int(t.points.size());
        for (int i = 215; i < int(t.points.size()); ++i)
            QCOMPARE(w.current()->points[i + delta].geo, t.points[i].geo);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), raw);
    }
    void elevationBounds() {
        const auto sparse = importGpx(
            "<gpx><trk><trkseg><trkpt lat='43' lon='1'><ele>-3.6</ele></trkpt>"
            "<trkpt lat='43.01' lon='1'/><trkpt lat='43.02' lon='1'><ele>19.5</ele></trkpt></trkseg>"
            "<trkseg><trkpt lat='43.1' lon='1'><ele>29.5</ele></trkpt>"
            "<trkpt lat='43.11' lon='1'><ele>25</ele></trkpt></trkseg></trk></gpx>");
        auto profile = elevationProfile(sparse);
        QCOMPARE(profile.minimum, -3.6);
        QCOMPARE(profile.maximum, 29.5);
        QCOMPARE(profile.unknown, size_t(1));
        QCOMPARE(profile.up, 0.);
        QCOMPARE(profile.down, 4.5);
        QVERIFY(profile.partial());
        // Une amplitude inférieure à un mètre doit occuper toute la hauteur,
        // sans ajouter artificiellement un mètre au profil.
        auto small = importGpx("<gpx><trk><trkseg><trkpt lat='43' lon='1'><ele>12.1</ele></trkpt>"
                               "<trkpt lat='43.1' lon='1'><ele>12.3</ele></trkpt></trkseg></trk></gpx>");
        auto touches = [&](int x, int y) {
            QImage image(820, 180, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            elevation(painter, image.rect(), small);
            painter.end();
            for (int i = x - 2; i <= x + 2; ++i)
                for (int j = y - 2; j <= y + 2; ++j) {
                    auto color = image.pixelColor(i, j);
                    if (color.red() < 80 && color.green() > color.red() + 45)
                        return true;
                }
            return false;
        };
        QVERIFY(touches(74, 138));
        QVERIFY(touches(788, 46));
        small.points[0].height = 12.3;
        QVERIFY(touches(410, 92));
        small.points[1].height = missing;
        auto one = elevationProfile(small);
        QCOMPARE(one.minimum, 12.3);
        QCOMPARE(one.maximum, 12.3);
        QVERIFY(touches(74, 92));
        small.points[0].height = missing;
        QVERIFY(!elevationProfile(small).available());
    }

    void elevationFromMaps() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto reference = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        // Garder un seul relevé au milieu de la sortie et ajouter un tronçon
        // hors carte. Le calcul du profil ne doit pas retoucher les points.
        auto partial = reference;
        partial.original.clear();
        for (auto &p : partial.points)
            p.height = missing;
        partial.points[190].height = 510.75;
        auto raw = gpx(partial);
        partial = importGpx(raw);
        auto profile = elevationProfile(partial, atlas.get());
        QCOMPARE(profile.heights[190], partial.points[190].height);
        QVERIFY(profile.estimated > 500);
        QVERIFY(std::abs(profile.minimum - 378.8) < 2);
        QVERIFY(std::abs(profile.maximum - 1269) < 2);
        QVERIFY(std::isnan(partial.points.front().height));
        QCOMPARE(gpx(partial), raw);
        partial.points.push_back({{0, 0}, missing, 0, true});
        partial.points.push_back({{0, .01}, missing});
        partial.summarize(false);
        auto extended = elevationProfile(partial, atlas.get());
        QVERIFY(std::isnan(extended.heights.back()));
        QCOMPARE(extended.minimum, profile.minimum);
        QCOMPARE(extended.maximum, profile.maximum);
        QCOMPARE(extended.up, profile.up);
        QCOMPARE(extended.down, profile.down);
        QCOMPARE(extended.unknown, profile.unknown + 2);
        QVERIFY(elevationProfile(partial, atlas.get(), [] { return true; }).heights.empty());
        Chart chart;
        chart.setTrack(std::make_shared<const Track>(importGpx(raw)), atlas);
        QTRY_VERIFY_WITH_TIMEOUT(chart.ready(), 10000);
        QCOMPARE(chart.profile().minimum, profile.minimum);
        QCOMPARE(chart.profile().maximum, profile.maximum);
        QCOMPARE(chart.profile().estimated, profile.estimated);
        // Changer de parcours avant la réception du calcul asynchrone.
        chart.setTrack(std::make_shared<const Track>(partial), atlas);
        chart.setTrack(std::make_shared<const Track>(reference), atlas);
        QTRY_VERIFY(chart.findChildren<QFutureWatcherBase *>().isEmpty());
        QCOMPARE(chart.profile().estimated, size_t(0));
        QCOMPARE(chart.profile().minimum, 378.8);
        QCOMPARE(chart.profile().maximum, 1269.);
    }

    void elevationAfterEdit() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto source = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        source.original.clear();
        // Placer les deux extrêmes dans la portion qui va être remplacée.
        source.points[150].height = -12.;
        source.points[202].height = 1600.;
        auto raw = gpx(source);
        Planner w(atlas, false);
        w.resize(1350, 880);
        w.show();
        w.openTrack(importGpx(raw));
        auto *chart = w.findChild<Chart *>();
        QVERIFY(chart);
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready() && w.profileReady(), 10000);
        chart->range(50., 250.);
        chart->highlight(1);
        w.canvas()->locate(source.points.front().geo, 17);
        QCOMPARE(chart->profile().minimum, -12.);
        QCOMPARE(chart->profile().maximum, 1600.);
        w.previewRange({115, 215, {}}, Options{"vtt", true});
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating() && w.preview(), 10000);
        QCOMPARE(chart->profile().minimum, -12.);
        QCOMPARE(chart->profile().maximum, 1600.);
        QTest::mouseClick(action(w, "applyEdit"), Qt::LeftButton);
        QTRY_VERIFY(w.profileReady());
        QCOMPARE(chart->profile().minimum, 378.8);
        QCOMPARE(chart->profile().maximum, 1269.);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(w.profileReady());
        QCOMPARE(chart->profile().minimum, -12.);
        QCOMPARE(chart->profile().maximum, 1600.);
        QCOMPARE(gpx(*w.current()), raw);
        QTest::keyClick(&w, Qt::Key_Y, Qt::ControlModifier);
        QTRY_VERIFY(w.profileReady());
        QCOMPARE(chart->profile().minimum, 378.8);
        QCOMPARE(chart->profile().maximum, 1269.);
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        QTest::mouseClick(action(w, "historyDelete"), Qt::LeftButton);
        QTRY_VERIFY(w.profileReady());
        QCOMPARE(chart->profile().minimum, -12.);
        QCOMPARE(chart->profile().maximum, 1600.);
    }

    void liveDragSession() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto initial = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const auto guard =
            qScopeGuard([&] { QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, initial); });
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
        QSettings conf(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
        QVERIFY(conf.fileName().startsWith(tmp.path() + "/"));
        // Une ancienne préférence ne doit pas rendre le tracé impossible à saisir.
        conf.setValue("directDrag", false);
        conf.setValue("mode", "enduro");
        conf.sync();
        const auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        const auto track = importGpx(raw);
        for (int pass = 0; pass < 2; ++pass) {
            Planner w(atlas, true);
            if (!pass)
                QCOMPARE(w.draft().options.mode, QString("enduro"));
            w.resize(1360, 890);
            w.show();
            w.openTrack(track);
            auto *m = w.canvas();
            QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
            m->locate({42.94635, 1.6125}, 15);
            QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
            const auto view = m->view();
            auto start = view.screen(project(track.points[195].geo)).toPoint();
            auto target = view.screen(project({42.9442112, 1.6139656})).toPoint();
            QTest::mousePress(m, Qt::LeftButton, {}, start);
            QTest::mouseMove(m, target, 1);
            QVERIFY(w.draggingTrace());
            QCOMPARE(m->view().center, view.center);
            QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
            QTest::mouseRelease(m, Qt::LeftButton, {}, target);
            QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
            QVERIFY(gpx(*w.current()) != raw);
            QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(gpx(*w.current()), raw);
            if (!pass) {
                // La suspension volontaire vaut jusqu'à la fermeture.
                QTest::mouseClick(action(w, "options"), Qt::LeftButton);
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                auto *toggle = menu->findChild<QAction *>("directDrag");
                QVERIFY(toggle && toggle->isChecked());
                toggle->trigger();
                menu->close();
                QTRY_VERIFY(!QApplication::activePopupWidget());
            }
            QVERIFY(w.close());
        }
    }

    void liveOptionAndRawTrack() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        // Même géométrie réelle, sans étapes ou extensions de guidage.
        auto t = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        QByteArray xml = "<gpx version='1.1' creator='Test'><wpt lat='43' lon='1'><name>Repère "
                         "libre</name></wpt><trk><name>Foix</name><trkseg>";
        for (auto &pt : t.points)
            xml += "<trkpt lat='" + QByteArray::number(pt.geo.lat, 'f', 7) + "' lon='" +
                   QByteArray::number(pt.geo.lon, 'f', 7) + "'/>";
        xml += "</trkseg></trk></gpx>";
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        w.openTrack(importGpx(xml));
        auto *m = w.canvas();
        QTRY_VERIFY(m->ready());
        auto aim = [&] { m->locate({42.94635, 1.6125}, 15); };
        aim();
        QTRY_VERIFY(m->ready());
        auto start = m->view().screen(project(t.points[195].geo)).toPoint();
        auto target = m->view().screen(project({42.9442112, 1.6139656})).toPoint();
        auto setting = [&](bool enabled) {
            QTest::mouseClick(action(w, "options"), Qt::LeftButton);
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            auto *toggle = menu->findChild<QAction *>("directDrag");
            QVERIFY(toggle && toggle->isCheckable());
            QCOMPARE(toggle->isChecked(), !enabled);
            QTest::qWait(35);
            QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(toggle).center());
            QTRY_VERIFY(!QApplication::activePopupWidget());
            w.activateWindow();
            QTRY_VERIFY(w.isActiveWindow());
        };
        auto camera = m->view();
        setting(false);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, target, 1);
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QVERIFY(!w.draggingTrace());
        QVERIFY(m->view().center != camera.center);
        QCOMPARE(gpx(*w.current()), xml);
        aim();
        QTRY_VERIFY(m->ready());
        // La mise en pause hors édition ne bloque pas une édition explicite.
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.editing());
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, target, 1);
        QVERIFY(w.draggingTrace());
        QCOMPARE(m->view().center, camera.center);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(gpx(*w.current()) != xml);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), xml);
        QVERIFY(!w.editing());
        setting(true);
        QMouseEvent hover(QEvent::MouseMove, start, m->mapToGlobal(start), Qt::NoButton, Qt::NoButton,
                          Qt::NoModifier);
        QCoreApplication::sendEvent(m, &hover);
        QCOMPARE(m->cursor().shape(), Qt::SizeAllCursor);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, target, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.isWindowModified());
        QVERIFY(w.current()->partialRouting);
        QCOMPARE(w.current()->points.front().geo, t.points.front().geo);
        QCOMPARE(w.current()->points.back().geo, t.points.back().geo);
        auto saved = gpx(*w.current());
        QVERIFY(saved.contains("<name>Repère libre</name>"));
        QCOMPARE(importGpx(saved).points.size(), w.current()->points.size());
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), xml);
    }

    void liveCalculatedRoute() {
        if (obf("haute-garonne").isEmpty())
            QSKIP("Haute-Garonne absente");
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        Plan d;
        d.options.mode = "car";
        for (auto p : toulouse)
            d.points.push_back({p, {}});
        w.setPlan(d);
        w.calculate();
        QTRY_VERIFY_WITH_TIMEOUT(w.current() && w.canvas()->ready(), 10000);
        auto initial = w.current();
        auto via = initial->stops[1];
        auto m = w.canvas();
        m->locate(initial->points[81].geo, 16);
        QTRY_VERIFY(m->ready());
        auto start = m->view().middle().toPoint();
        auto target = start + QPoint(160, -120);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, target, 1);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QCOMPARE(w.preview()->mode, QString("car"));
        QCOMPARE(w.current(), initial);
        QTest::mouseRelease(m, Qt::LeftButton, {}, target);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.current() != initial);
        QCOMPARE(w.current()->stops.size(), size_t(4));
        QCOMPARE(w.draft().points.front().point, toulouse.front());
        QCOMPARE(w.draft().points.back().point, toulouse.back());
        QCOMPARE(w.draft().points[2].point, toulouse[1]);
        QCOMPARE(w.current()->offsets.size(), size_t(4));
        QCOMPARE(w.current()->offsets[2], initial->offsets[1]);
        int after = w.current()->stops[2];
        QCOMPARE(w.current()->points[after].geo, initial->points[via].geo);
        QCOMPARE(w.current()->points[after - 1].geo, initial->points[via - 1].geo);
        for (int i = via; i < int(initial->points.size()); ++i)
            QCOMPARE(w.current()->points[after + i - via].geo, initial->points[i].geo);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), initial);
        QCOMPARE(w.draft(), d);
    }
    void historySelective() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto base = std::make_shared<const Track>(importGpx(raw));
        Snapshot initial{tracePlan(*base), base, {}, "source.gpx", true};
        EditHistory h;
        h.open(initial, "source.gpx");
        auto append = [&](Portion p, Options o) {
            auto &before = h.current().state;
            auto r = reroute(*atlas, *before.track, p, o);
            auto after =
                afterDetour(before, p, std::make_shared<const Track>(std::move(r.updated)), r.shift, o);
            h.recordDetour(std::move(after), {p, std::make_shared<const Track>(std::move(r.detour)), r.shift},
                           false);
            return r.shift;
        };
        // M1 fait varier les indices des points de M2 sans en changer la géométrie.
        int a = append({115, 215, {}}, Options{"vtt", true});
        QVERIFY(a != 0);
        Portion b{300., 400., {base->points.at(440).geo}};
        int deltaB = append({300. + a, 400. + a, b.via}, Options{});
        QVERIFY(deltaB != 0);
        auto both = h.current().state.track;
        int c = append({145., 195., {base->points.at(202).geo}}, Options{});
        QVERIFY(c != 0);
        auto triple = h.current().state.track;
        auto expected = reroute(*atlas, *base, b, Options{});
        QCOMPARE(h.current().id, 3);
        QCOMPARE(h.entries()[3].parents, std::vector<int>{1});
        QVERIFY(h.entries()[2].parents.empty());
        QCOMPARE(h.affected(1), (QSet<int>{1, 3}));
        QCOMPARE(h.affected(2), QSet<int>{2});
        h.erase(1);
        QCOMPARE(h.entries().size(), size_t(2));
        QCOMPARE(h.current().id, 2);
        QCOMPARE(h.current().patch->part, b);
        QCOMPARE(gpx(*h.current().state.track), gpx(expected.updated));
        QCOMPARE(h.current().state.source, initial.source);
        auto survivor = h.current().state.track;
        // La suppression de toute la branche est elle-même une seule action.
        h.move(true);
        QCOMPARE(h.current().state.track, triple);
        h.move(true);
        QCOMPARE(h.current().state.track, both);
        h.move(false);
        QCOMPARE(h.current().state.track, triple);
        h.move(false);
        QCOMPARE(h.current().state.track, survivor);
        h.erase(1);
        QCOMPARE(gpx(*h.current().state.track), raw);
        QVERIFY(h.canMove(true));
        h.move(true);
        QCOMPARE(h.current().state.track, survivor);
        h.move(true);
        QCOMPARE(h.current().state.track, triple);
        h.erase(2);
        QCOMPARE(h.entries().size(), size_t(3));
        QCOMPARE(h.current().id, 3);
        QCOMPARE(h.current().parents, std::vector<int>{1});
        auto withoutB =
            reroute(*atlas, *h.entries()[1].state.track, {145., 195., {base->points.at(202).geo}}, Options{});
        QCOMPARE(gpx(*h.current().state.track), gpx(withoutB.updated));
        h.move(true);
        // Une opération qui recouvre M2 et M3 dépend des deux.
        append({165., 360. + a + c, {}}, Options{});
        QCOMPARE(h.current().id, 4);
        QCOMPARE(h.current().parents, (std::vector<int>{3, 2}));
        QCOMPARE(h.affected(1), (QSet<int>{1, 3, 4}));
        QCOMPARE(h.affected(2), (QSet<int>{2, 4}));
        h.erase(1);
        QCOMPARE(gpx(*h.current().state.track), gpx(expected.updated));
    }
    void historyWaypoints() {
        Snapshot base;
        base.plan.points = {{{43, 1}, "A"}, {{43.4, 1}, "B"}};
        EditHistory h;
        h.open(base, "Plan");
        auto add = [&](Destination pt) {
            Snapshot state = h.current().state;
            state.plan.points.insert(state.plan.points.end() - 1, pt);
            h.record(state, HistoryEntry::PlanChange, "Insérer");
        };
        auto move = [&](int i, QString name) {
            Snapshot state = h.current().state;
            state.plan.points[i].name = name;
            h.record(state, HistoryEntry::PlanChange, "Déplacer");
        };
        add({{43.1, 1}, "X"});
        add({{43.2, 1}, "Y"});
        move(1, "X2");
        move(2, "Y2");
        move(1, "X3");
        QCOMPARE(h.affected(1), (QSet<int>{1, 3, 5}));
        QCOMPARE(h.affected(2), (QSet<int>{2, 4}));
        h.erase(1);
        QCOMPARE(h.current().state.plan.points.size(), size_t(3));
        QCOMPARE(h.current().state.plan.points[1].name, QString("Y2"));
        h.erase(2);
        QCOMPARE(h.current().state.plan.points[1].name, QString("Y"));
        h.move(true);
        QCOMPARE(h.current().state.plan.points[1].name, QString("Y2"));
        h.move(true);
        QCOMPARE(h.current().state.plan.points[1].name, QString("X3"));
        h.move(false);
        h.move(false);
        QCOMPARE(h.current().state.plan.points[1].name, QString("Y"));
        // Une nouvelle opération ne doit pas réutiliser un identifiant supprimé.
        add({{43.3, 1}, "Z"});
        QCOMPARE(h.current().id, 6);
        for (int i = 0; i < 80; ++i)
            move(2, QString("Z%1").arg(i));
        QCOMPARE(h.affected(2).size(), 81);
        h.erase(2);
        QCOMPARE(h.current().state.plan.points.size(), size_t(3));
        QCOMPARE(h.current().state.plan.points[1].name, QString("Y"));
        h.jump(0);
        QCOMPARE(h.current().state.plan, base.plan);
    }

    void historyWholePlan() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1310, 860);
        w.show();
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto t = importGpx(raw);
        w.openTrack(t, "original.gpx");
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        emit w.canvas()->moved(1, t.points[400].geo);
        auto plan = w.draft();
        QCOMPARE(gpx(*w.current()), raw);
        QVERIFY(!action(w, "save")->isEnabled());
        w.calculate();
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.lastError().isEmpty(), qPrintable(w.lastError()));
        auto recalculated = w.current();
        QVERIFY(gpx(*recalculated) != raw);
        QTest::mouseClick(action(w, "clear"), Qt::LeftButton);
        QVERIFY(!w.current());
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        auto *tree = w.findChild<QTreeWidget *>("historyTree");
        QVERIFY(tree);
        // Le recalcul utilise l'arrivée déplacée. L'effacement démarre
        // une branche indépendante, sans effacer l'historique de la trace.
        QCOMPARE(tree->topLevelItemCount(), 3);
        QCOMPARE(tree->topLevelItem(1)->childCount(), 1);
        QTest::keyClick(tree, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), recalculated);
        QCOMPARE(w.draft(), plan);
        QVERIFY(action(w, "save")->isEnabled());
        QTest::keyClick(tree, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), raw);
        QCOMPARE(w.draft(), plan);
        QVERIFY(!action(w, "save")->isEnabled());
        QTest::keyClick(tree, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.draft(), tracePlan(t));
        QVERIFY(action(w, "save")->isEnabled());
        QTest::keyClick(tree, Qt::Key_Y, Qt::ControlModifier);
        QTest::keyClick(tree, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(w.current(), recalculated);
        QTest::keyClick(tree, Qt::Key_Y, Qt::ControlModifier);
        QVERIFY(!w.current());
    }

    void historyRebuild() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto base = std::make_shared<const Track>(importGpx(raw));
        Snapshot initial{tracePlan(*base), base, {}, "source.gpx", true};
        // Forcer la reconstitution de chaque état sans garder les anciennes
        // traces en cache, même pour rétablir une suppression.
        EditHistory h(0);
        h.open(initial, "source.gpx");
        auto append = [&](Portion p, Options options) {
            auto &before = h.current().state;
            auto r = reroute(*atlas, *before.track, p, options);
            auto state =
                afterDetour(before, p, std::make_shared<const Track>(std::move(r.updated)), r.shift, options);
            h.recordDetour(state, {p, std::make_shared<const Track>(std::move(r.detour)), r.shift}, false);
            return r.shift;
        };
        int d = append({115, 215, {}}, Options{"vtt", true});
        auto first = gpx(*h.current().state.track);
        auto note = h.current().state;
        note.notes.resize(note.track->cues.size());
        note.notes.back() = "Refuge";
        h.record(note, HistoryEntry::Notes, "Note finale");
        Portion b{300, 400, {base->points.at(440).geo}};
        append({b.start + d, b.finish + d, b.via}, Options{});
        auto both = gpx(*h.current().state.track);
        QVERIFY(!h.entries()[1].state.track);
        QVERIFY(!h.entries()[2].state.track);
        h.jump(0);
        QVERIFY(!h.entries()[3].state.track);
        QVERIFY_EXCEPTION_THROWN(h.jump(3, [] { return true; }), Error);
        QCOMPARE(h.cursor(), 0);
        QCOMPARE(gpx(*h.current().state.track), raw);
        h.jump(3);
        QCOMPARE(gpx(*h.current().state.track), both);
        QCOMPARE(h.current().state.notes.back(), QString("Refuge"));
        QVERIFY(!h.entries()[1].state.track && !h.entries()[2].state.track);
        QVERIFY_EXCEPTION_THROWN(h.erase(1, [] { return true; }), Error);
        QCOMPARE(h.cursor(), 3);
        QVERIFY(!h.isRemoval(true));
        QCOMPARE(gpx(*h.current().state.track), both);
        // Une erreur de raccord ne doit jamais laisser une suppression partielle.
        auto detour = h.current().patch->detour;
        auto broken = std::make_shared<Track>(*detour);
        broken->points.front().geo.lat += .01;
        h.current().patch->detour = broken;
        QVERIFY_EXCEPTION_THROWN(h.erase(1), Error);
        QCOMPARE(h.cursor(), 3);
        QVERIFY(!h.isRemoval(true));
        QCOMPARE(gpx(*h.current().state.track), both);
        h.current().patch->detour = detour;
        h.jump(2);
        QCOMPARE(gpx(*h.current().state.track), first);
        h.erase(1);
        QCOMPARE(h.current().id, 2);
        QCOMPARE(h.current().state.notes.back(), QString("Refuge"));
        QCOMPARE(gpx(*h.current().state.track), raw);
        QVERIFY(h.canMove(false));
        h.move(false);
        auto onlyB = gpx(reroute(*atlas, *base, b, Options{}).updated);
        QCOMPARE(gpx(*h.current().state.track), onlyB);
        h.move(true);
        QVERIFY(h.isRemoval(true));
        h.move(true);
        QCOMPARE(gpx(*h.current().state.track), first);
        h.move(false);
        h.move(false);
        QCOMPARE(gpx(*h.current().state.track), onlyB);
        h.open(initial, "autre.gpx");
        QCOMPARE(h.otherUnsaved(), QStringList{"source.gpx"});
        QVERIFY_EXCEPTION_THROWN(h.selectDocument(0, [] { return true; }), Error);
        QCOMPARE(h.document(), 1);
        h.selectDocument(0);
        QCOMPARE(gpx(*h.current().state.track), onlyB);
        QCOMPARE(h.current().state.notes.back(), QString("Refuge"));
    }

    void historyNotesAndRoutes() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto base = std::make_shared<const Track>(importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx")));
        Snapshot initial{tracePlan(*base), base, {}, "source.gpx", true};
        EditHistory h;
        h.open(initial, "source.gpx");
        Portion p{115, 215, {base->points.at(302).geo}};
        auto r = reroute(*atlas, *base, p, Options{});
        auto changed =
            afterDetour(initial, p, std::make_shared<const Track>(std::move(r.updated)), r.shift, Options{});
        h.recordDetour(changed, {p, std::make_shared<const Track>(r.detour), r.shift}, true);
        auto accepted = h.current().state.track;
        QCOMPARE(changed.plan.points.size(), size_t(3));
        auto note = changed;
        note.notes.resize(accepted->cues.size());
        note.notes.back() = "À l’arrivée";
        h.record(note, HistoryEntry::Notes, "Note finale");
        auto step = note;
        step.plan.points[1].name = "Étape ajoutée";
        step.detached = true;
        h.record(step, HistoryEntry::PlanChange, "Déplacer");
        auto last = step;
        last.plan.points[2].name = "Arrivée renommée";
        h.record(last, HistoryEntry::PlanChange, "Déplacer");
        QCOMPARE(h.affected(1), (QSet<int>{1, 3}));
        h.erase(1);
        QCOMPARE(h.current().state.track, base);
        QCOMPARE(h.current().state.plan.points.size(), size_t(2));
        QCOMPARE(h.current().state.plan.points.back().name, QString("Arrivée renommée"));
        QCOMPARE(h.current().state.notes.back(), QString("À l’arrivée"));
        h.move(true);
        h.jump(1);
        // Forcer la reconstitution de la géométrie à partir du seul détour enregistré.
        h.current().state.track.reset();
        h.jump(0);
        h.jump(1);
        QCOMPARE(gpx(*h.current().state.track), gpx(*accepted));
    }
    void historyRawAndReversed() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto reference = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        // Un GPX brut avec deux trkseg, extensions, mesures et passage ajouté.
        QByteArray xml = "<gpx xmlns:x='urn:demo'><trk><trkseg><trkpt lat='43' lon='1'/><trkpt lat='43' "
                         "lon='1.1'/></trkseg><trkseg>";
        for (auto &point : reference.points)
            xml += "<trkpt lat='" + QByteArray::number(point.geo.lat, 'f', 7) + "' lon='" +
                   QByteArray::number(point.geo.lon, 'f', 7) +
                   "'><extensions><x:a>ok</x:a></extensions></trkpt>";
        xml += "</trkseg></trk></gpx>";
        auto base = std::make_shared<const Track>(importGpx(xml));
        Snapshot initial{tracePlan(*base), base, {}, "brut.gpx", true};
        EditHistory h;
        h.open(initial, "brut.gpx");
        auto append = [&](Portion p) {
            auto &before = h.current().state;
            auto r = reroute(*atlas, *before.track, p, Options{"vtt", true});
            auto after = afterDetour(before, p, std::make_shared<const Track>(std::move(r.updated)), r.shift,
                                     Options{"vtt", true});
            h.recordDetour(std::move(after), {p, std::make_shared<const Track>(std::move(r.detour)), r.shift},
                           true);
            return r.shift;
        };
        // M1 est en aval de M2. M3 se situe après les deux et ses bornes
        // tombent entre des sommets. La suppression doit remapper M3 une seule fois.
        int a = append({232., 302., {reference.points[325].geo}});
        int b = append({117., 217., {}});
        Portion c{351.25 + b, 411.5 + b, {reference.points[440].geo}};
        append({c.start + a, c.finish + a, c.via});
        auto all = h.current().state.track;
        auto first = reroute(*atlas, *base, {117., 217., {}}, Options{"vtt", true});
        auto expected = reroute(*atlas, first.updated, c, Options{"vtt", true});
        h.erase(1);
        QCOMPARE(h.entries().size(), size_t(3));
        QCOMPARE(h.current().patch->part, c);
        QCOMPARE(gpx(*h.current().state.track), gpx(expected.updated));
        QVERIFY(h.current().state.track->points.at(2).newPart);
        QVERIFY(gpx(*h.current().state.track).contains("<x:a>ok</x:a>"));
        h.move(true);
        QCOMPARE(h.current().state.track, all);
        h.erase(2);
        Portion shifted{c.start + a - b, c.finish + a - b, c.via};
        auto last = reroute(*atlas, *h.entries()[1].state.track, shifted, Options{"vtt", true});
        QCOMPARE(gpx(*h.current().state.track), gpx(last.updated));
        h.jump(0);
        QCOMPARE(gpx(*h.current().state.track), xml);
    }

    void historyAcrossModes() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        auto t = importGpx(raw);
        w.openTrack(t, "vtt.gpx");
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto start = m->view().screen(project(t.points[195].geo)).toPoint();
        auto dest = m->view().screen(project({42.9442112, 1.6139656})).toPoint();
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, dest, 10);
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QTest::mouseRelease(m, Qt::LeftButton, {}, dest);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        auto accepted = w.current();
        QVERIFY(gpx(*accepted) != raw);
        for (int i = 0; i < 3; ++i) {
            QTest::mouseClick(action(w, "editTrace"), Qt::LeftButton);
            QVERIFY(w.editing());
            QVERIFY(action(w, "undo")->isEnabled());
            QTest::mouseClick(action(w, "editTrace"), Qt::LeftButton);
            QVERIFY(!w.editing());
            QVERIFY(action(w, "undo")->isEnabled());
        }
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), raw);
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.editing() && action(w, "redo")->isVisible());
        QTest::keyClick(&w, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(w.current(), accepted);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), raw);
        QVERIFY(w.editing());
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(w.current(), accepted);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        // Brouillon quitté avant application, sans autre modification validée.
        w.previewRange({115, 215, {}}, Options{"vtt", true});
        QTRY_VERIFY_WITH_TIMEOUT(w.preview() && !w.calculating(), 10000);
        auto preview = w.preview();
        QTest::mouseClick(action(w, "editTrace"), Qt::LeftButton);
        QVERIFY(!w.editing() && !w.preview());
        QVERIFY(action(w, "undo")->isEnabled());
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(w.editing());
        QCOMPARE(w.preview(), preview);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!w.preview() && w.selectedPortion()->complete());
        QTest::keyClick(&w, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(w.preview(), preview);
        QCOMPARE(gpx(*w.current()), raw);
    }

    void historyDraft() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(900, 600);
        w.show();
        auto raw = read(TEST_ROOT "/demonstration/vtt-ariege.gpx");
        w.openTrack(importGpx(raw), "premier.gpx");
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        Portion part{115, 215, {}};
        w.previewRange(part, Options{"vtt", true});
        QTRY_VERIFY_WITH_TIMEOUT(w.preview() && !w.calculating(), 10000);
        auto proposal = w.preview();
        // Le choix d'une autre trace suspend aussi une édition en cours.
        w.openTrack(importGpx(read(TEST_ROOT "/demonstration/enduro-herault.gpx")), "deuxieme.gpx");
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        auto *list = w.findChild<QComboBox *>("historyDocument");
        QVERIFY(list && list->count() == 2);
        list->setCurrentIndex(0);
        emit list->activated(0);
        auto *resume = action(w, "historyResume");
        QVERIFY(resume->isVisible());
        QTest::mouseClick(resume, Qt::LeftButton);
        QVERIFY(w.editing());
        QVERIFY(action(w, "applyEdit")->isVisible());
        QCOMPARE(*w.selectedPortion(), part);
        QCOMPARE(w.preview(), proposal);
        QCOMPARE(gpx(*w.current()), raw);
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        changeRules(w, true, true, {"exception_tracktype_grade5"});
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.editing() && !w.preview());
        QCOMPARE(*w.selectedPortion(), part);
        QVERIFY(!action(w, "applyEdit")->isVisible());
        QTest::mouseClick(action(w, "cancelEdit"), Qt::LeftButton);
        QVERIFY(!action(w, "undo")->isEnabled());
        QCOMPARE(gpx(*w.current()), raw);
    }

    void historyDrags() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1440, 920);
        w.show();
        auto t = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        w.openTrack(t, "trois-gestes.gpx");
        auto *m = w.canvas();
        auto drag = [&](Geo grab, Geo target, bool marker = false) {
            auto before = w.current();
            // Attendre le cadrage différé du GPX avant de reproduire au
            // même zoom les deux glissements destinés à être comparés.
            QCoreApplication::processEvents();
            QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
            m->locate(grab, 15);
            QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
            QCOMPARE(m->view().zoom, 15.);
            auto pixel = [&](Geo pt) { return m->view().screen(project(pt)).toPoint(); };
            auto offset = marker ? QPoint(0, -22) : QPoint();
            QPoint from = pixel(grab) + offset, to = pixel(target) + offset;
            QVERIFY(m->rect().contains(to));
            QTest::mousePress(m, Qt::LeftButton, {}, from);
            QTest::mouseMove(m, to, 10);
            QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
            QTest::mouseRelease(m, Qt::LeftButton, {}, to);
            if (w.draggingTrace())
                QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
            QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
            QVERIFY(w.current() != before);
            QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
            QVERIFY(w.editing());
            QTest::keyClick(&w, Qt::Key_Escape);
            QVERIFY(!w.editing());
        };
        drag(t.points[195].geo, {42.9442112, 1.6139656});
        auto first = w.current();
        QCOMPARE(first->stops.size(), size_t(3));
        drag(t.points[360].geo, t.points[401].geo);
        QVERIFY(w.current()->length() > first->length() + 100);
        // Déplacer le repère créé par M1, et non celui de M2.
        drag(first->points[first->stops[1]].geo, t.points[194].geo, true);
        auto last = w.current();
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        auto *tree = w.findChild<QTreeWidget *>("historyTree");
        QVERIFY(tree);
        QCOMPARE(tree->topLevelItemCount(), 3);
        auto *item = tree->topLevelItem(1);
        QCOMPARE(item->childCount(), 1);
        QCOMPARE(item->child(0)->data(0, Qt::UserRole).toInt(), 3);
        tree->setCurrentItem(item);
        QTimer answer;
        answer.setSingleShot(true);
        connect(&answer, &QTimer::timeout, &w, [] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                if (auto *confirm = dialog->findChild<QPushButton *>("confirmRemove"))
                    confirm->click();
                else
                    dialog->close();
            }
        });
        answer.start(70);
        QTest::keyClick(tree, Qt::Key_Delete);
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QCOMPARE(tree->topLevelItemCount(), 2);
        auto survivor = gpx(*w.current());
        QTest::keyClick(tree, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), last);
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        w.openTrack(t, "geste-isolé.gpx");
        drag(t.points[360].geo, t.points[401].geo);
        QCOMPARE(gpx(*w.current()), survivor);
    }

    void historyLongTree() {
        Planner w(atlas, false);
        w.resize(900, 600);
        w.show();
        QTRY_VERIFY(w.isActiveWindow());
        Plan p;
        p.points = {{{43, 1}, "A"}, {{43.4, 1}, "B"}};
        w.setPlan(p);
        for (int i = 1; i <= 82; ++i)
            emit w.canvas()->moved(0, {43 + i * .001, 1});
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        auto *tree = w.findChild<QTreeWidget *>("historyTree");
        QTRY_VERIFY(tree && tree->isVisible());
        QTRY_COMPARE(tree->currentItem()->data(0, Qt::UserRole).toInt(), 82);
        QTRY_VERIFY(tree->visualItemRect(tree->currentItem()).intersected(tree->viewport()->rect()).width() >=
                    210);
        QVERIFY(tree->horizontalScrollBar()->maximum() > 500);
        QTest::mouseClick(action(w, "historyUndo"), Qt::LeftButton);
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toInt(), 81);
        QTest::mouseClick(action(w, "historyRedo"), Qt::LeftButton);
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toInt(), 82);
        tree->setFocus();
        QTest::keyClick(tree, Qt::Key_Delete);
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toInt(), 81);
        QTest::keyClick(tree, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toInt(), 82);
        tree->setCurrentItem(tree->topLevelItem(0));
        QTest::keyClick(tree, Qt::Key_Return);
        QCOMPARE(w.draft(), p);
        QTRY_VERIFY(tree->visualItemRect(tree->currentItem()).intersected(tree->viewport()->rect()).width() >=
                    210);
        auto *item = tree->topLevelItem(1);
        auto position = tree->visualItemRect(item).intersected(tree->viewport()->rect()).center();
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, position);
        QCOMPARE(w.draft(), p);
        QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, position);
        QTRY_COMPARE(w.draft().points.front().point.lat, 43.001);
        auto *search = w.findChild<QLineEdit *>();
        QVERIFY(search);
        search->setFocus();
        QTest::keyClicks(search, "Foix");
        QTest::keyClick(search, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(search->text(), QString());
        QCOMPARE(w.draft().points.front().point.lat, 43.001);
        QTest::keyClick(search, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.draft(), p);
    }

    void historyWindow() {
        if (obf("ariege").isEmpty())
            QSKIP("Ariège absente");
        auto t = importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
        Planner w(atlas, false);
        w.resize(1440, 920);
        w.show();
        w.openTrack(t, "sentier.gpx");
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto edit = [&](Portion part, Options o) {
            w.previewRange(part, o);
            QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
            QVERIFY2(w.preview(), qPrintable(w.lastError()));
            QTest::mouseClick(action(w, "applyEdit"), Qt::LeftButton);
        };
        edit({115, 215, {}}, Options{"vtt", true});
        auto first = w.current();
        int a = int(first->points.size()) - int(t.points.size());
        Portion b{300., 400., {t.points[440].geo}};
        edit({b.start + a, b.finish + a, b.via}, Options{});
        auto second = w.current();
        edit({145., 195., {t.points.at(202).geo}}, Options{});
        auto last = w.current();
        auto camera = m->view();
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        auto *tree = w.findChild<QTreeWidget *>("historyTree");
        QVERIFY(tree && tree->isVisible());
        QCOMPARE(tree->topLevelItemCount(), 3);
        auto *firstItem = tree->topLevelItem(1);
        QCOMPARE(firstItem->childCount(), 1);
        QCOMPARE(firstItem->child(0)->data(0, Qt::UserRole).toInt(), 3);
        QCOMPARE(tree->topLevelItem(2)->childCount(), 0);
        QCOMPARE(m->view().center, camera.center);
        QCOMPARE(m->view().zoom, camera.zoom);
        tree->setCurrentItem(firstItem);
        QCOMPARE(w.current(), last);
        QVERIFY(action(w, "historyLocate")->isVisible());
        QTest::mouseClick(action(w, "historyLocate"), Qt::LeftButton);
        QVERIFY(m->view().center != camera.center);
        auto select = [&](int i) {
            tree->setCurrentItem(tree->topLevelItem(i));
            QTest::mouseClick(action(w, "historyRestore"), Qt::LeftButton);
        };
        select(1);
        QCOMPARE(w.current(), first);
        QTest::keyClick(tree, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(w.current(), second);
        QTest::keyClick(tree, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(w.current(), last);
        auto remove = [&](bool confirm) {
            tree->setCurrentItem(tree->topLevelItem(1));
            bool seen = false;
            QTimer::singleShot(100, &w, [&] {
                auto *d = QApplication::activeModalWidget();
                if (!d)
                    return;
                auto *button = d->findChild<QPushButton *>("confirmRemove");
                seen = bool(button);
                if (button && confirm)
                    button->click();
                else
                    d->close();
            });
            QTest::mouseClick(action(w, "historyDelete"), Qt::LeftButton);
            QVERIFY(seen);
            w.activateWindow();
            QTRY_VERIFY(w.isActiveWindow());
        };
        remove(false);
        QCOMPARE(w.current(), last);
        remove(true);
        QCOMPARE(tree->topLevelItemCount(), 2);
        auto onlyB = reroute(*atlas, t, b, Options{});
        QCOMPARE(gpx(*w.current()), gpx(onlyB.updated));
        QTest::keyClick(tree, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), last);
        QCOMPARE(tree->topLevelItemCount(), 3);
        QTest::keyClick(tree, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(onlyB.updated));
        w.resize(900, 600);
        QTRY_VERIFY(m->ready());
        QVERIFY(tree->isVisible());
        QVERIFY(m->width() >= 525);
        QTest::mouseClick(action(w, "historyClose"), Qt::LeftButton);
        QVERIFY(!tree->isVisible());
        QVERIFY(action(w, "undo")->isVisible());
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(TEST_ROOT "/demonstration/enduro-herault.gpx")});
        QDragEnterEvent drag({60, 60}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &drag);
        QVERIFY(drag.isAccepted());
        QDropEvent drop(QPointF(60, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &drop);
        QVERIFY(drop.isAccepted());
        auto other = w.current();
        QCOMPARE(gpx(*other), read(TEST_ROOT "/demonstration/enduro-herault.gpx"));
        // La première trace reste en mémoire. La fermeture avertit encore
        // si elle contient des changements non exportés.
        bool warned = false;
        QTimer closePrompt;
        closePrompt.setSingleShot(true);
        connect(&closePrompt, &QTimer::timeout, &w, [&] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                warned = dialog->windowTitle() == "Autres parcours modifiés";
                dialog->close();
            }
        });
        closePrompt.start(70);
        QVERIFY(!w.close());
        QVERIFY(warned);
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::mouseClick(action(w, "history"), Qt::LeftButton);
        auto *list = w.findChild<QComboBox *>("historyDocument");
        QVERIFY(list && list->count() == 2);
        list->setCurrentIndex(0);
        emit list->activated(0);
        QCOMPARE(gpx(*w.current()), gpx(onlyB.updated));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), last);
        list->setCurrentIndex(1);
        emit list->activated(1);
        QCOMPARE(w.current(), other);
        QVERIFY(!action(w, "undo")->isEnabled());
    }
    void bookWindow() {
        Planner w(atlas, false);
        w.show();
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(TEST_ROOT "/demonstration/vtt-ariege.gpx")});
        QDragEnterEvent drag({60, 60}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &drag);
        QVERIFY(drag.isAccepted());
        QDropEvent drop(QPointF(60, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &drop);
        QVERIFY(drop.isAccepted());
        QTRY_VERIFY(w.current() && w.canvas()->ready());
        auto before = gpx(*w.current());
        for (int pass = 0; pass < 2; ++pass) {
            bool found = false;
            QTimer::singleShot(150, &w, [&] {
                if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    auto *table = d->findChild<QTableWidget *>("roadbookTable");
                    if (table && table->rowCount() > 2) {
                        auto *item = table->item(1, 4);
                        if (!pass) {
                            auto pos = table->visualItemRect(item).center();
                            QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, pos);
                            QTest::mouseDClick(table->viewport(), Qt::LeftButton, {}, pos);
                            if (auto *editor = table->findChild<QLineEdit *>()) {
                                QTest::keyClicks(editor, "Pause au col");
                                QTest::keyClick(editor, Qt::Key_Return);
                                // La validation du délégué Qt est mise en file.
                                found =
                                    QTest::qWaitFor([item] { return item->text() == "Pause au col"; }, 500);
                            }
                        } else {
                            found = item->text() == "Pause au col";
                        }
                    }
                    d->accept();
                }
            });
            QTest::mouseClick(action(w, "book"), Qt::LeftButton);
            QVERIFY(found);
        }
        QCOMPARE(gpx(*w.current()), before);
    }
};
QTEST_MAIN(Checks)
#include "tests.moc"
