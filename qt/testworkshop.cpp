// SPDX-License-Identifier: GPL-3.0-or-later
#include "adaptation.h"
#include "planner.h"
#include "project.h"
#include "style.h"
#include "terrain.h"
#include "terrainmanager.h"
#include "trackrouting.h"
#include "trailcontrols.h"
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QListView>
#include <QMimeData>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QXmlStreamReader>
#include <QtEndian>
#include <bit>
using namespace offroad;
namespace {
using C = TraceCommand;
Track sample(QString path = "vtt-ariege") {
    QFile f(TEST_ROOT "/demonstration/" + path + ".gpx");
    if (!f.open(QFile::ReadOnly))
        throw Error(f.errorString());
    return importGpx(f.readAll());
}
QByteArray grid(TerrainTile tile, float z) {
    QByteArray data(tile.bytes(), Qt::Uninitialized);
    for (qsizetype i = 0; i < data.size() / 4; ++i)
        qToLittleEndian(std::bit_cast<quint32>(z + float(i % tile.side()) * .125f), data.data() + 4 * i);
    return data;
}
Track branches() {
    // Trois traversées du même rectangle à des abscisses bien différentes.
    std::vector<Geo> v;
    for (int row = 0; row < 3; ++row)
        for (int p = 0; p < 10; ++p)
            v.push_back({42.96 - .005 * row, 1.60 + .003 * (row % 2 ? 9 - p : p)});
    return directTrack(v, "Lacets");
}
template <typename T> T *get(Planner &w, QString id) {
    auto *v = w.findChild<T *>(id);
    if (!v)
        throw Error(id);
    return v;
}
void click(Planner &w, QString id) {
    auto *b = get<QPushButton>(w, id);
    QVERIFY2(b->isEnabled() && b->isVisible(), qPrintable(id));
    QTest::mouseClick(b, Qt::LeftButton);
}
void ready(Planner &w) {
    w.activateWindow();
    QTRY_VERIFY_WITH_TIMEOUT(
        w.isActiveWindow() && w.canvas()->ready() && !w.calculating() && w.profileReady(), 12000);
}
void edit(Planner &w, Track t) {
    w.resize(1600, 1200);
    w.show();
    w.openTrack(std::move(t));
    ready(w);
    click(w, "traceTools");
    w.fit();
    ready(w);
}
void rect(Planner &w, Geo a, Geo b, Qt::KeyboardModifiers modifiers = Qt::ControlModifier) {
    auto *m = w.canvas();
    auto v = m->view();
    auto start = v.screen(project(a)).toPoint(), end = v.screen(project(b)).toPoint();
    QVERIFY(m->rect().contains(start));
    QVERIFY(m->rect().contains(end));
    QTest::mousePress(m, Qt::LeftButton, modifiers, start);
    QTest::mouseMove(m, end, 5);
    QTest::mouseRelease(m, Qt::LeftButton, modifiers, end);
    QCOMPARE(m->view().center, v.center);
}
} // namespace

class WorkshopTests : public QObject {
    Q_OBJECT
    bool ariege = false;
    Maps maps;
    Maps empty = std::make_shared<const Atlas>(QStringList{});
  private slots:
    void initTestCase() {
        applyStyle();
        auto files = Atlas::defaultFiles();
        for (auto &file : files)
            if (file.contains("occitania_ariege_"))
                ariege = true;
        maps = std::make_shared<const Atlas>(files);
    }
    void traceShortcutOnOpen() {
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        ready(w);
        auto *search = get<QLineEdit>(w, "search");
        search->setFocus();
        w.openTrack(sample());
        ready(w);
        QCOMPARE(w.focusWidget(), w.canvas());
        QTest::keyClick(w.focusWidget(), Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(w.canvas()->traceDimmed());
        QVERIFY(search->text().isEmpty());
        QTest::keyClick(w.focusWidget(), Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(!w.canvas()->traceDimmed());
    }
    void trailOpacityWithoutTrack() {
        Planner w(maps, false);
        w.resize(1600, 1200);
        w.show();
        auto *m = w.canvas();
        m->setFocus();
        m->setTrails(true);
        m->locate({42.91319, 1.58041}, 16.75);
        ready(w);
        QVERIFY(!w.current());
        QSignalSpy rendered(m, &MapWidget::rendered);
        auto start = m->view();
        auto normal = m->lastImage().image.cacheKey();
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(m->traceDimmed() && m->lastImage().subdued);
        QVERIFY(m->view().trails && m->ready());
        if (ariege)
            QVERIFY(m->lastImage().image.cacheKey() != normal);
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        QCOMPARE(m->lastImage().image.cacheKey(), normal);
        QVERIFY(!m->traceDimmed());
        QCOMPARE(m->view().center, start.center);
        QCOMPARE(m->view().zoom, start.zoom);
        QCOMPARE(rendered.size(), 0);
        // Une réponse du moteur commencée avant Maj+A doit suivre le nouvel état.
        m->setTrailScale(TrailScale::Mtb);
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        ready(w);
        QVERIFY(m->lastImage().subdued);
        QCOMPARE(m->lastImage().view.scale, TrailScale::Mtb);
        m->setTrails(false);
        ready(w);
        auto hidden = m->lastImage().image.cacheKey();
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(!m->view().trails && !m->traceDimmed());
        QCOMPARE(m->lastImage().image.cacheKey(), hidden);
        m->setTrails(true);
        ready(w);
        QVERIFY(!m->lastImage().subdued);
        QVERIFY(!w.current());
    }
    void traceOpacity() {
        Planner w(empty, false);
        const Geo center{43.62, 1.44};
        auto src = directTrack({{43.61, 1.43}, {43.63, 1.45}, {43.63, 1.43}, {43.61, 1.45}});
        edit(w, src);
        auto *m = w.canvas();
        auto original = w.current();
        int cursor = w.historyState().cursor();
        auto data = gpx(*original);
        auto alpha = [&] {
            View v;
            v.center = project(center);
            v.size = {500, 500};
            v.zoom = 14;
            QImage image(v.size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter p(&image);
            m->drawReference(p, v);
            p.end();
            return qAlpha(image.pixel(v.size.width() / 2, v.size.height() / 2));
        };
        QVERIFY(std::abs(alpha() - 204) <= 1);
        QCOMPARE(get<QAction>(w, "cmd_match")->shortcut(), QKeySequence("A"));
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(m->traceDimmed());
        QVERIFY(std::abs(alpha() - 128) <= 1);
        QTest::keyClick(m, Qt::Key_F11, Qt::ShiftModifier);
        ready(w);
        QVERIFY(m->isMapOnly() && m->traceDimmed());
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(!m->traceDimmed());
        QVERIFY(std::abs(alpha() - 204) <= 1);
        QTest::keyClick(m, Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(m->traceDimmed());
        QTest::keyClick(m, Qt::Key_Escape);
        ready(w);
        QVERIFY(!m->isMapOnly() && m->traceDimmed());
        auto *search = get<QLineEdit>(w, "search");
        search->setFocus();
        QTest::keyClick(search, Qt::Key_A, Qt::ShiftModifier);
        QVERIFY(!search->text().isEmpty());
        QVERIFY(m->traceDimmed());
        QCOMPARE(w.current(), original);
        QCOMPARE(gpx(*w.current()), data);
        QCOMPARE(w.historyState().cursor(), cursor);
    }
    void mapOnly() {
        Planner w(maps, false);
        w.resize(1600, 1200);
        w.show();
        auto src = sample("qt/boucle-foix");
        w.openTrack(src);
        ready(w);
        auto *m = w.canvas();
        auto *header = get<QWidget>(w, "header");
        auto *panes = get<QSplitter>(w, "mapPanes");
        auto *profile = get<QSplitter>(w, "profileSplitter");
        auto *search = get<QLineEdit>(w, "search");
        auto *surface = get<QWidget>(w, "mapDisplay");
        auto enter = [&] {
            QTest::keyClick(&w, Qt::Key_F11, Qt::ShiftModifier);
            ready(w);
            QVERIFY(w.isFullScreen());
            QVERIFY(m->isMapOnly());
            QVERIFY(m->isVisible());
            QVERIFY(!header->isVisible());
            QVERIFY(!profile->isVisible());
            QCOMPARE(m->mapTo(&w, QPoint{}), QPoint{});
            QCOMPARE(m->size(), w.size());
            QCOMPARE(surface->size(), w.size());
            QVERIFY(surface->isVisible());
            for (auto *b : w.findChildren<QPushButton *>())
                QVERIFY2(!b->isVisible(), qPrintable(b->objectName()));
        };
        auto normal = w.size();
        auto *chart = w.findChild<Chart *>();
        QVERIFY(chart && chart->isVisible());
        const auto initial = m->view();
        search->setFocus();
        QTRY_VERIFY(search->hasFocus());
        enter();
        QCOMPARE(m->view().center, initial.center);
        QCOMPARE(m->view().zoom, initial.zoom);
        QTest::keyClick(m, Qt::Key_Right);
        ready(w);
        QVERIFY(m->view().center != initial.center);
        QTest::keyClick(m, Qt::Key_Plus);
        ready(w);
        auto zoomed = m->view();
        QVERIFY(zoomed.zoom > initial.zoom);
        QTest::keyClick(m, Qt::Key_F11, Qt::ShiftModifier);
        ready(w);
        QVERIFY(!m->isMapOnly());
        QVERIFY(!w.isFullScreen());
        QCOMPARE(w.size(), normal);
        QVERIFY(header->isVisible() && chart->isVisible());
        QVERIFY(search->hasFocus());
        QCOMPARE(m->view().center, zoomed.center);
        QCOMPARE(m->view().zoom, zoomed.zoom);
        QCOMPARE(panes->widget(0), static_cast<QWidget *>(m));
        QCOMPARE(m->size(), initial.size);
        QCOMPARE(gpx(*w.current()), gpx(src));

        QTest::keyClick(&w, Qt::Key_F11);
        QCoreApplication::processEvents();
        ready(w);
        QVERIFY(w.isFullScreen());
        click(w, "legend");
        QVERIFY(get<QPushButton>(w, "legend")->isChecked());
        auto maximum = w.size();
        enter();
        QTest::keyClick(m, Qt::Key_Escape);
        ready(w);
        QVERIFY(w.isFullScreen());
        QCOMPARE(w.size(), maximum);
        QVERIFY(!m->isMapOnly());
        QVERIFY(header->isVisible() && chart->isVisible());
        QVERIFY(get<QPushButton>(w, "legend")->isChecked());
        QVERIFY(m->closeLegend());
        QTest::keyClick(&w, Qt::Key_F11);
        ready(w);
        QVERIFY(!w.isFullScreen());
        QTRY_COMPARE(w.size(), normal);
    }
    void mapOnlyWithMouse() {
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        ready(w);
        auto *m = w.canvas();
        auto *button = get<QPushButton>(w, "fullScreen");
        QVERIFY(button->toolTip().contains("Maj+F11"));
        QTest::keyPress(button, Qt::Key_Shift);
        QTest::mouseClick(button, Qt::LeftButton, Qt::ShiftModifier);
        QTest::keyRelease(m, Qt::Key_Shift);
        ready(w);
        QVERIFY(m->isMapOnly());
        QTest::keyClick(m, Qt::Key_K, Qt::ControlModifier);
        QTRY_VERIFY(!m->isMapOnly());
        QTRY_VERIFY(get<QLineEdit>(w, "search")->hasFocus());
        QVERIFY(!w.current());
    }
    void mapOnlyEditing() {
        Planner w(maps, false);
        auto src = sample("qt/boucle-foix");
        edit(w, src);
        auto *m = w.canvas();
        auto *from = get<QSpinBox>(w, "deskFirst"), *to = get<QSpinBox>(w, "deskLast");
        from->setValue(410);
        to->setValue(697);
        QTest::keyClick(m, Qt::Key_F10);
        ready(w);
        auto *bar = get<QFrame>(w, "pointerBar");
        auto *table = get<QTreeWidget>(w, "comparisonTable");
        auto *history = get<QTreeWidget>(w, "historyTree");
        auto *profile = get<QSplitter>(w, "profileSplitter");
        auto *panes = get<QSplitter>(w, "mapPanes");
        auto *reference = new QFrame;
        reference->setObjectName("ignViewer");
        panes->addWidget(reference);
        reference->show();
        panes->setSizes({530, 245});
        profile->setSizes({595, 231});
        ready(w);
        const auto workspace = m->size();
        const auto vertical = profile->sizes(), horizontal = panes->sizes();
        const auto original = w.current();
        int step = w.historyState().cursor();
        for (int i = 0; i < 3; ++i) {
            QVERIFY(bar->isVisible() && table->isVisible() && history->isVisible() && reference->isVisible());
            QTest::keyClick(m, Qt::Key_F11, Qt::ShiftModifier);
            ready(w);
            QVERIFY(!bar->isVisible() && !table->isVisible() && !history->isVisible() &&
                    !reference->isVisible());
            QVERIFY(m->isMapOnly());
            QCOMPARE(m->size(), w.size());
            QTest::keyClick(m, Qt::Key_F);
            ready(w);
            if (i == 1)
                QTest::keyClick(m, Qt::Key_Escape);
            else
                QTest::keyClick(m, Qt::Key_F11, Qt::ShiftModifier);
            ready(w);
            QVERIFY(!m->isMapOnly());
            QCOMPARE(from->value(), 410);
            QCOMPARE(to->value(), 697);
            QCOMPARE(w.current(), original);
            QCOMPARE(w.historyState().cursor(), step);
            QCOMPARE(profile->sizes(), vertical);
            QCOMPARE(panes->sizes(), horizontal);
            QCOMPARE(m->size(), workspace);
            QCOMPARE(panes->widget(0), static_cast<QWidget *>(m));
        }
    }
    void grips_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("1600x1200") << QSize(1600, 1200);
        QTest::newRow("4K-145") << QSize(2649, 1490);
        QTest::newRow("4K-100") << QSize(3840, 2160);
    }
    void grips() {
        QFETCH(QSize, size);
        Planner w(empty, false);
        w.resize(size);
        w.show();
        auto src = branches();
        auto original = gpx(src);
        w.openTrack(src);
        ready(w);
        auto *m = w.canvas();
        auto pos = [&](int i) { return m->view().screen(project(src.points[i].geo)).toPoint(); };
        auto *bar = get<QFrame>(w, "pointerBar");
        auto *info = get<QLabel>(w, "pointerInfo");
        auto *details = get<QPushButton>(w, "traceTools");
        QVERIFY(!details->isChecked());
        QVERIFY(!bar->isVisible());
        QVERIFY(!m->verticesVisible());
        auto camera = m->view();
        QTest::mouseClick(m, Qt::LeftButton, {}, pos(2));
        QVERIFY(bar->isVisible());
        QVERIFY(info->text().contains("Nº 3"));
        QVERIFY(!w.editing());
        QTest::mouseClick(m, Qt::LeftButton, Qt::ShiftModifier, pos(7));
        QVERIFY2(info->text().contains("A 3") && info->text().contains("B 8"), qPrintable(info->text()));
        QVERIFY(!details->isChecked());
        QVERIFY(bar->width() < m->width() && m->rect().contains(bar->geometry()));
        auto slide = [&](bool first, int i, bool cancel = false) {
            auto grip = m->boundaryCenter(first).toPoint();
            QVERIFY(m->rect().contains(grip));
            QTest::mousePress(m, Qt::LeftButton, {}, grip);
            QTest::mouseMove(m, pos(i), 5);
            if (cancel)
                QTest::keyClick(m, Qt::Key_Escape);
            QTest::mouseRelease(m, Qt::LeftButton, {}, pos(i));
            QVERIFY(!w.draggingTrace());
            QCOMPARE(m->view().center, camera.center);
        };
        slide(true, 3);
        slide(false, 8);
        slide(false, 6, true);
        QVERIFY2(info->text().contains("A 4") && info->text().contains("B 9"), qPrintable(info->text()));
        QCOMPARE(gpx(*w.current()), original);
        QCOMPARE(w.historyState().cursor(), 0);
        click(w, "traceTools");
        ready(w);
        auto *a = get<QSpinBox>(w, "deskFirst"), *b = get<QSpinBox>(w, "deskLast");
        QCOMPARE(a->value(), 4);
        QCOMPARE(b->value(), 9);
        click(w, "traceClose");
        ready(w);
        QVERIFY(bar->isVisible());
        QTemporaryDir tmp;
        w.saveProjectFile(tmp.filePath("bornes.orqt"));
        ready(w);
        QTest::keyClick(m, Qt::Key_Escape);
        QVERIFY(!bar->isVisible());
        w.openProjectFile(tmp.filePath("bornes.orqt"));
        ready(w);
        QVERIFY(bar->isVisible());
        QVERIFY2(info->text().contains("A 4") && info->text().contains("B 9"), qPrintable(info->text()));
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(a->value(), 4);
        QCOMPARE(b->value(), 9);
        QTest::keyClick(m, Qt::Key_Escape);
        QVERIFY(!bar->isVisible());
        QVERIFY(details->isChecked());
        click(w, "showAllPoints");
        QVERIFY(m->verticesVisible());
        click(w, "traceClose");
        QVERIFY(m->verticesVisible());
    }
    void imposeOnGps() {
        auto src = branches();
        auto fixed = editTrack(src, C(C::ImposePassage, 6)).track;
        QCOMPARE(routePassages(fixed), std::vector<int>{6});
        QCOMPARE(routePassages(importGpx(mobileGpx(fixed))), std::vector<int>{6});
        auto free = editTrack(fixed, C(C::ReleasePassage, 6)).track;
        QVERIFY(routePassages(free).empty());
        QCOMPARE(free.points.size(), src.points.size());
        for (int i = 0; i < int(src.points.size()); ++i)
            QCOMPARE(src.points[i].geo, free.points[i].geo);
        QVERIFY_EXCEPTION_THROWN(editTrack(src, C(C::ImposePassage, 0)), Error);
        auto foix = sample("qt/boucle-foix");
        auto ids = routePassages(foix);
        QCOMPARE(ids, (std::vector<int>{543, 803, 1021}));
        auto minus = editTrack(foix, C(C::ReleasePassage, 543)).track;
        QCOMPARE(routePassages(minus), (std::vector<int>{803, 1021}));
        QCOMPARE(routePassages(importGpx(mobileGpx(minus))), routePassages(minus));
        QCOMPARE(passageBounds(foix, 543, TracePart{409, 696}), (TracePart{409, 696}));
        QCOMPARE(passageBounds(foix, 803), (TracePart{543, 1021}));
        QCOMPARE(minus.sections.size(), foix.sections.size());
        QCOMPARE(minus.length(), foix.length());
        QCOMPARE(routePassages(editTrack(minus, C(C::ImposePassage, 543)).track), ids);
    }
    void pointerGps() {
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        auto src = branches();
        w.openTrack(src);
        ready(w);
        auto *m = w.canvas();
        auto pos = [&](int i) { return m->view().screen(project(src.points[i].geo)).toPoint(); };
        auto begin = pos(4), end = begin + QPoint(16, 31);
        auto camera = m->view();
        QTest::mouseClick(m, Qt::LeftButton, {}, begin);
        QTest::mousePress(m, Qt::LeftButton, {}, begin);
        QTest::mouseMove(m, end, 5);
        QTest::mouseRelease(m, Qt::LeftButton, {}, end);
        ready(w);
        QCOMPARE(w.historyState().cursor(), 1);
        QCOMPARE(w.current()->points.size(), src.points.size());
        for (int i = 0; i < int(src.points.size()); ++i)
            if (i != 4)
                QCOMPARE(w.current()->points[i].geo, src.points[i].geo);
        QVERIFY(distance(w.current()->points[4].geo, src.points[4].geo) > 1.);
        QCOMPARE(m->view().center, camera.center);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(src));
        QTest::mouseClick(m, Qt::LeftButton, {}, pos(5));
        click(w, "pointerFix");
        QCOMPARE(routePassages(*w.current()), std::vector<int>{5});
        QVERIFY(get<QPushButton>(w, "pointerRemove")->isVisible());
        click(w, "pointerFix");
        QVERIFY(routePassages(*w.current()).empty());
        QTest::mouseClick(m, Qt::LeftButton, Qt::ControlModifier, (pos(5) + pos(6)) / 2);
        QCOMPARE(w.current()->points.size(), src.points.size() + 1);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        click(w, "lockTrace");
        QTest::mousePress(m, Qt::LeftButton, {}, begin);
        QTest::mouseMove(m, end, 5);
        QTest::mouseRelease(m, Qt::LeftButton, {}, end);
        QVERIFY(!w.draggingTrace());
        QVERIFY(camera.center != m->view().center);
        QCOMPARE(w.current()->points[4].geo, src.points[4].geo);
        click(w, "lockTrace");
        m->fit();
        ready(w);
        const auto count = w.historyState().cursor();
        QTest::mousePress(m, Qt::LeftButton, Qt::ShiftModifier, pos(4));
        QTest::mouseMove(m, pos(5), 5);
        QTest::mouseRelease(m, Qt::LeftButton, Qt::ShiftModifier, pos(5));
        QCOMPARE(count, w.historyState().cursor());
        QVERIFY(!w.draggingTrace());
    }
    void passageFoix() {
        if (!ariege)
            QSKIP("Ariège absente");
        Planner w(maps, false);
        auto src = sample("qt/boucle-foix");
        edit(w, src);
        auto *m = w.canvas();
        auto *a = get<QSpinBox>(w, "deskFirst"), *b = get<QSpinBox>(w, "deskLast");
        a->setValue(410);
        b->setValue(697);
        QTest::keyClick(m, Qt::Key_C);
        ready(w);
        auto p = m->view().screen(project(src.points[543].geo)).toPoint();
        QVERIFY(m->rect().contains(p));
        QTest::mouseClick(m, Qt::LeftButton, {}, p);
        auto *remove = get<QPushButton>(w, "pointerRemove");
        QVERIFY2(remove->isVisible() && remove->isEnabled(),
                 qPrintable(get<QLabel>(w, "pointerInfo")->text()));
        QCOMPARE(a->value(), 410);
        QCOMPARE(b->value(), 697);
        QTest::mouseMove(remove, remove->rect().center());
        QTest::qWait(250);
        QCOMPARE(gpx(*w.current()), gpx(src));
        click(w, "pointerRemove");
        ready(w);
        QVERIFY2(!get<QPushButton>(w, "traceAccept")->isVisible(),
                 qPrintable(get<QLabel>(w, "traceHint")->text()));
        QVERIFY(std::abs(w.current()->length() - 19450) < 60);
        QCOMPARE(routePassages(*w.current()).size(), size_t(2));
        int shift = int(w.current()->points.size()) - int(src.points.size());
        QCOMPARE(a->value(), 410);
        QCOMPARE(b->value(), 697 + shift);
        for (int i = 0; i < int(src.points.size()); ++i)
            if (i <= 409 || i >= 696)
                QCOMPARE(src.points[i].geo, w.current()->points[i >= 696 ? i + shift : i].geo);
        click(w, "traceClose");
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        ready(w);
        QCOMPARE(gpx(*w.current()), gpx(src));
        auto *info = get<QLabel>(w, "pointerInfo");
        QVERIFY2(info->isVisible() && info->text().contains("A 410") && info->text().contains("B 697"),
                 qPrintable(info->text()));
        QTest::keyClick(m, Qt::Key_S);
        ready(w);
        QVERIFY2(get<QPushButton>(w, "traceAccept")->isVisible(),
                 qPrintable(get<QLabel>(w, "traceHint")->text()));
        QTest::keyClick(m, Qt::Key_Escape);
        QCOMPARE(a->value(), 410);
        QCOMPARE(b->value(), 697);
        QTest::keyClick(m, Qt::Key_Escape);
        QVERIFY(!info->isVisible());
    }
    void dragBetweenGrips_data() {
        QTest::addColumn<bool>("raw");
        QTest::newRow("indexé") << false;
        QTest::newRow("brut") << true;
    }
    void dragBetweenGrips() {
        if (!ariege)
            QSKIP("Ariège absente");
        QFETCH(bool, raw);
        auto src = sample();
        if (raw)
            src = simplifiedTrack(src);
        QVERIFY(routePassages(src).empty());
        auto original = gpx(src);
        Planner w(maps, false);
        edit(w, src);
        auto *m = w.canvas();
        auto *a = get<QSpinBox>(w, "deskFirst"), *b = get<QSpinBox>(w, "deskLast");
        a->setValue(116);
        b->setValue(216);
        QTest::keyClick(m, Qt::Key_F6);
        click(w, "traceClose");
        auto drag = [&](Geo source, Geo target, bool cancel = false) {
            m->locate(source, 15);
            ready(w);
            auto view = m->view();
            const auto start = view.screen(project(source)).toPoint(),
                       end = view.screen(project(target)).toPoint();
            QVERIFY(m->rect().contains(end));
            QTest::mousePress(m, Qt::LeftButton, {}, start);
            QTest::mouseMove(m, end, 2);
            QVERIFY(w.draggingTrace());
            QTRY_VERIFY_WITH_TIMEOUT(bool(w.preview()), 7000);
            QCOMPARE(w.preview()->points.front().geo, src.points[115].geo);
            QCOMPARE(w.preview()->points.back().geo, src.points[215].geo);
            if (cancel)
                QTest::keyClick(m, Qt::Key_Escape);
            QTest::mouseRelease(m, Qt::LeftButton, {}, end);
            QTRY_VERIFY_WITH_TIMEOUT(!w.draggingTrace(), 8000);
            ready(w);
            QCOMPARE(m->view().center, view.center);
        };
        auto check = [&] {
            auto ids = routePassages(*w.current());
            QCOMPARE(ids.size(), size_t(1));
            int delta = int(w.current()->points.size()) - int(src.points.size());
            QCOMPARE(passageBounds(*w.current(), ids[0]), (TracePart{115, 215 + delta}));
            QCOMPARE(routePassages(importGpx(mobileGpx(*w.current()))).size(), size_t(1));
            for (int i = 0; i < int(src.points.size()); ++i)
                if (i <= 115 || i >= 215)
                    QCOMPARE(src.points[i].geo, w.current()->points[i >= 215 ? i + delta : i].geo);
            auto *info = get<QLabel>(w, "pointerInfo");
            QVERIFY2(info->isVisible() && info->text().contains("A 116") &&
                         info->text().contains(QString("B %1").arg(216 + delta)),
                     qPrintable(info->text()));
        };
        Geo detour{42.9442112, 1.6139656};
        drag(src.points[195].geo, detour, true);
        QCOMPARE(gpx(*w.current()), original);
        auto base = w.historyState().cursor();
        drag(src.points[195].geo, detour);
        QCOMPARE(w.historyState().cursor(), base + 1);
        check();
        if (routePassages(*w.current()).empty())
            return;
        auto initial = w.current();
        auto marker = initial->points[routePassages(*initial).at(0)].geo;
        click(w, "traceTools");
        ready(w);
        drag(marker, src.points[194].geo);
        check();
        QCOMPARE(w.historyState().cursor(), base + 2);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(*initial));
        check();
        QTest::keyClick(m, Qt::Key_Y, Qt::ControlModifier);
        check();
        click(w, "traceClose");
        QTest::keyClick(m, Qt::Key_Escape);
        auto id = routePassages(*w.current()).at(0);
        auto at = w.current()->points[id].geo;
        m->locate(at, 16);
        ready(w);
        QTest::mouseClick(m, Qt::LeftButton, {}, m->view().screen(project(at)).toPoint());
        QVERIFY(get<QPushButton>(w, "pointerRemove")->isVisible());
        QTest::keyClick(m, Qt::Key_Delete);
        if (get<QPushButton>(w, "traceAccept")->isVisible())
            click(w, "traceAccept");
        QCOMPARE(routePassages(*w.current()).size(), size_t(0));
        ready(w);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(routePassages(*w.current()).size(), size_t(1));
    }
    void editDenseRawTrack() {
        std::vector<Geo> coords;
        for (int i = 0; i < 50000; ++i)
            coords.push_back({42.9 + std::sin(i * .001) * .007, 1.5 + i * .000035});
        auto src = directTrack(coords);
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        w.openTrack(src);
        ready(w);
        auto *m = w.canvas();
        constexpr int id = 24252;
        m->locate(src.points[id].geo, 19.);
        ready(w);
        auto start = m->view().screen(project(src.points[id].geo)).toPoint();
        auto end = start + QPoint(0, 51);
        QTest::mouseClick(m, Qt::LeftButton, {}, start);
        auto *info = get<QLabel>(w, "pointerInfo");
        QVERIFY2(info->text().contains(QString::number(id + 1)), qPrintable(info->text()));
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, end, 3);
        QTest::mouseRelease(m, Qt::LeftButton, {}, end);
        ready(w);
        auto result = w.current();
        QCOMPARE(result->points.size(), src.points.size());
        for (int i = 0; i < int(src.points.size()); ++i)
            if (i != id)
                QCOMPARE(src.points[i].geo, result->points[i].geo);
        QVERIFY(distance(src.points[id].geo, result->points[id].geo) > 1.);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(src));
    }
    void pointerDraft() {
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        auto src = branches();
        w.openTrack(src);
        ready(w);
        auto *m = w.canvas();
        auto pos = [&](int i) { return m->view().screen(project(src.points[i].geo)).toPoint(); };
        auto *bar = get<QFrame>(w, "pointerBar");
        auto *info = get<QLabel>(w, "pointerInfo");
        auto initial = w.draft();
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(64, 130));
        QCOMPARE(w.draft(), initial);
        QTest::keyClick(m, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.editing());
        for (int i : {2, 7})
            QTest::mouseClick(m, Qt::LeftButton, {}, pos(i));
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(380, 290));
        QVERIFY(w.selectedPortion() && w.selectedPortion()->complete());
        auto staged = *w.selectedPortion();
        QCOMPARE(staged.via.size(), 1);
        QTest::keyClick(m, Qt::Key_Escape);
        QVERIFY(!w.editing());
        QVERIFY(bar->isVisible());
        QVERIFY2(info->text().contains("A 3") && info->text().contains("B 8"), qPrintable(info->text()));
        QTest::keyClick(m, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.selectedPortion());
        QCOMPARE(staged, *w.selectedPortion());
        QTest::keyClick(m, Qt::Key_Escape);
        QTest::keyClick(m, Qt::Key_Escape);
        QVERIFY(!bar->isVisible());
        click(w, "traceTools");
        QVERIFY(!bar->isVisible());
        click(w, "traceClose");
        QTest::mouseClick(m, Qt::LeftButton, {}, pos(3));
        QTest::mouseClick(m, Qt::LeftButton, Qt::ShiftModifier, pos(8));
        QVERIFY(info->text().contains("B 9"));
        QTest::keyClick(m, Qt::Key_F7);
        click(w, "traceTools");
        QCOMPARE(get<QComboBox>(w, "deskProfile")->currentData().toString(), "enduro");
        QCOMPARE(get<QComboBox>(w, "trailProfile")->currentData().toString(), "enduro");
        QCOMPARE(get<QSpinBox>(w, "deskFirst")->value(), 4);
        QCOMPARE(get<QSpinBox>(w, "deskLast")->value(), 9);
        QTest::keyClick(m, Qt::Key_Escape);
        auto before = w.current();
        auto start = pos(5), end = start + QPoint(40, 41);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, end, 2);
        QTest::mouseRelease(m, Qt::LeftButton, {}, end);
        QTRY_VERIFY_WITH_TIMEOUT(!w.draggingTrace(), 6000);
        QCOMPARE(before, w.current());
    }
    void visitPreservesMark() {
        if (!ariege)
            QSKIP("Ariège absente");
        Planner w(maps, false);
        auto src = sample();
        C cmd(C::AddMark);
        cmd.mark.name = "Rendez-vous";
        cmd.mark.point = {42.9442112, 1.6139656};
        src = editTrack(src, cmd).track;
        edit(w, src);
        auto *m = w.canvas();
        auto *a = get<QSpinBox>(w, "deskFirst"), *b = get<QSpinBox>(w, "deskLast");
        a->setValue(116);
        b->setValue(216);
        QTest::keyClick(m, Qt::Key_F6);
        m->locate(cmd.mark.point, 16);
        ready(w);
        auto menuAction = [&](Geo position, QString object) {
            QPoint at = m->view().screen(project(position)).toPoint();
            QVERIFY(m->rect().contains(at));
            QTest::mouseClick(m, Qt::RightButton, {}, at);
            QTRY_VERIFY(QApplication::activePopupWidget());
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            auto *action = menu->findChild<QAction *>(object);
            QVERIFY2(action, qPrintable(object));
            // À 200 % la surface hors écran de Qt ne mesure parfois que
            // 400 × 400. Certaines lignes du menu sont alors hors champ.
            auto rect = menu->actionGeometry(action);
            QVERIFY(rect.isValid());
            if (menu->actionAt(rect.center()) == action)
                QTest::mouseClick(menu, Qt::LeftButton, {}, rect.center());
            else {
                menu->setActiveAction(action);
                QCOMPARE(menu->activeAction(), action);
                QTest::keyPress(menu, Qt::Key_Return);
                QTest::keyRelease(m, Qt::Key_Return);
            }
            ready(w);
        };
        menuAction(cmd.mark.point, "visitMark");
        QVERIFY2(get<QPushButton>(w, "traceAccept")->isVisible(),
                 qPrintable(get<QLabel>(w, "traceHint")->text()));
        QCOMPARE(gpx(*w.current()), gpx(src));
        click(w, "traceAccept");
        QCOMPARE(w.current()->marks, src.marks);
        auto ids = routePassages(*w.current());
        QCOMPARE(ids.size(), size_t(1));
        QVERIFY(distance(w.current()->points[ids.front()].geo, cmd.mark.point) < 100);
        QCOMPARE(a->value(), 116);
        menuAction(w.current()->points[ids.front()].geo, "restoreHere");
        QCOMPARE(w.historyState().cursor(), 0);
        QCOMPARE(gpx(*w.current()), gpx(src));
    }
    void selectCrossing() {
        Planner w(empty, false);
        auto src = sample("qt/boucle-foix");
        edit(w, src);
        auto *m = w.canvas();
        m->locate(src.points[464].geo, 18);
        ready(w);
        auto pos = m->view().screen(project(src.points[464].geo)).toPoint();
        QTest::mouseClick(m, Qt::LeftButton, {}, pos);
        QTest::mouseClick(m, Qt::RightButton, {}, pos);
        QTRY_VERIFY(QApplication::activePopupWidget());
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu);
        auto *occ = menu->findChild<QMenu *>("occurrences");
        QVERIFY(occ);
        auto rows = occ->actions();
        QVERIFY(rows.size() >= 4);
        QVERIFY(rows[0]->text().contains("465"));
        QVERIFY(rows[2]->text().contains("622"));
        rows[0]->trigger();
        rows[3]->trigger();
        menu->close();
        ready(w);
        QCOMPARE(get<QSpinBox>(w, "deskFirst")->value(), 465);
        QCOMPARE(get<QSpinBox>(w, "deskLast")->value(), 622);
        QTest::keyClick(m, Qt::Key_F6);
        QTest::keyClick(m, Qt::Key_S);
        QVERIFY2(get<QPushButton>(w, "traceAccept")->isVisible(),
                 qPrintable(get<QLabel>(w, "traceHint")->text()));
        click(w, "traceAccept");
        QVERIFY(std::abs(w.current()->length() - 21070) < 22.);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(src));
    }
    void changingProfilesNeverAddsStops() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto trace = sample("qt/boucle-foix");
        Options m{"enduro"};
        for (auto g : {4, 5, 6, 7})
            m.paths.set(TrailScale::Tracks, g, TrailUse::Excluded);
        auto route = adaptTrack(maps, trace, m);
        QVERIFY(route.choices.size() > 1);
        bool hasExtra = false;
        for (auto &variant : route.choices) {
            auto &t = *variant.track;
            hasExtra |= t.stops.size() > trace.stops.size();
            QCOMPARE(routePassages(t).size(), routePassages(trace).size());
            QCOMPARE(tracePlan(t).points.size(), tracePlan(trace).points.size());
            auto decoded = importGpx(mobileGpx(t));
            QCOMPARE(routePassages(decoded), routePassages(t));
            QCOMPARE(tracePlan(t).points.size(), tracePlan(decoded).points.size());
            QVERIFY(variant.startOffset < 1000.);
            QVERIFY(variant.endOffset < 1000.);
        }
        QVERIFY(hasExtra);
        auto back = adaptTrack(maps, *route.choices.back().track, Options{"rando"});
        QVERIFY(!back.choices.empty());
        QCOMPARE(routePassages(*back.choices.back().track).size(), routePassages(trace).size());
    }
    void rectangles() {
        auto t = branches();
        Bounds box;
        box.include(project({42.962, 1.607}));
        box.include(project({42.948, 1.6155}));
        auto r = pointsInBox(t, box);
        QCOMPARE(r, (Ranges{{3, 5}, {14, 16}, {23, 25}}));
        auto more = selectRanges(t, r, {{0, 3}, {6, 6}}, SelectionOp::Add);
        QCOMPARE(more, (Ranges{{0, 6}, {14, 16}, {23, 25}}));
        QCOMPARE(selectRanges(t, more, {{2, 4}, {16, 23}}, SelectionOp::Subtract),
                 (Ranges{{0, 1}, {5, 6}, {14, 15}, {24, 25}}));
        QCOMPARE(complement(t, r), (Ranges{{0, 2}, {6, 13}, {17, 22}, {26, 29}}));
        auto split = editTrack(t, C(C::SplitAfter, 4)).track;
        QCOMPARE(selectRanges(split, {}, {{2, 8}}, SelectionOp::Replace), (Ranges{{2, 4}, {5, 8}}));
        QVERIFY_EXCEPTION_THROWN(selectRanges(t, {}, {{-1, 4}}, SelectionOp::Replace), Error);
    }
    void geometry() {
        auto base = sample();
        Ranges ranges{{98, 125}, {199, 224}, {308, 321}};
        C extract(C::ExtractRanges);
        extract.ranges = ranges;
        extract.clipboardOnly = true;
        auto copied = editTrack(base, extract);
        QCOMPARE(copied.track.points.size(), size_t(68));
        QCOMPARE(traceParts(copied.track).size(), size_t(3));
        double length = 0;
        for (auto s : ranges)
            length += s.length(base);
        QVERIFY(std::abs(copied.track.length() - length) < .01);
        auto piece = std::make_shared<const Track>(importGpx(mobileGpx(copied.track)));
        auto target = sample("qt/boucle-foix");
        for (auto type : {C::RemoveRanges, C::LeaveGaps, C::PasteAfter, C::PasteBefore, C::ReplaceRanges,
                          C::PasteParts}) {
            C op(type);
            op.ranges = ranges;
            op.other = piece;
            auto next = editTrack(target, op);
            auto copy = importGpx(mobileGpx(next.track));
            QCOMPARE(traceParts(copy).size(),
                     type == C::LeaveGaps || type == C::PasteParts ? size_t(4) : size_t(1));
            int prev = -1;
            for (int i = 0; i < int(target.points.size()); ++i) {
                auto j = next.oldToNew.at(i);
                bool removed =
                    (type == C::LeaveGaps || type == C::RemoveRanges || type == C::ReplaceRanges) &&
                    withinRanges(ranges, i);
                if (removed)
                    QCOMPARE(j, -1);
                else {
                    QVERIFY(j > prev);
                    prev = j;
                    QCOMPARE(next.track.points[j].geo, target.points[i].geo);
                }
            }
        }
        C paste(C::ReplaceRanges);
        paste.ranges = {{1, 2}, {10, 11}};
        paste.other = piece;
        QVERIFY_EXCEPTION_THROWN(editTrack(target, paste), Error);
        paste.other = std::make_shared<const Track>(directTrack({{42.92, 1.61}, {42.93, 1.62}}));
        auto twice = editTrack(target, paste);
        QCOMPARE(twice.track.points[1].geo, twice.track.points[10].geo);
        QCOMPARE(twice.track.points[9].geo, target.points[9].geo);
    }
    void coincidentSamples() {
        auto source = sample("qt/boucle-foix");
        QCOMPARE(source.points.at(542).geo, source.points.at(543).geo);
        C cmd(C::ExtractRanges);
        cmd.ranges = {{542, 543}};
        cmd.clipboardOnly = true;
        auto pair = editTrack(source, cmd);
        auto copy = importGpx(mobileGpx(pair.track));
        QCOMPARE(copy.points.size(), 2);
        QCOMPARE(traceParts(copy).size(), 1);
        QCOMPARE(copy.length(), 0.);
        cmd.ranges.emplace_back(556, 571);
        auto two = editTrack(source, cmd);
        copy = importGpx(mobileGpx(two.track));
        QCOMPARE(copy.points.size(), 18);
        QCOMPARE(traceParts(copy).size(), 2);
        QVERIFY(copy.points[2].newPart);
        QCOMPARE(copy.points[2].geo, source.points[556].geo);
    }
    void routeOnlyShortcut() {
        if (!ariege)
            QSKIP("Ariège absente");
        // Relever le premier point à quelques mètres du chemin. Le calcul
        // ordinaire indique le raccord. Le raccourci doit le refuser.
        auto route = importGpx(
            "<gpx><rte><rtept lat='42.9220023' lon='1.5964106'/>"
            "<rtept lat='42.9165659' lon='1.5809771'/><rtept lat='42.9192825' lon='1.6111171'/></rte></gpx>");
        QVERIFY(route.airLine);
        SectionOptions config;
        config.keepStops = false;
        auto joined = routeBetween(maps, route, 0, 2, config);
        QVERIFY(joined.change.track.partialRouting);
        QVERIFY(joined.change.track.length() < route.length());
        QVERIFY_EXCEPTION_THROWN(routeRanges(maps, route, {{0, 2}}, config, true), Error);
    }
    void shortRoute() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto base = sample("qt/boucle-foix");
        auto result = routeRanges(maps, base, {{409, 696}}, SectionOptions{}, true);
        QVERIFY(result.detour && result.detour->length() < 2300.);
        QVERIFY(result.change.track.length() < base.length() - 4000);
        QVERIFY(!result.detour->partialRouting && !result.detour->hasPrivateAccess());
        for (int i = 0; i <= 409; ++i)
            QCOMPARE(base.points[i].geo, result.change.track.points[i].geo);
        for (int i = 696; i < int(base.points.size()); ++i)
            QCOMPARE(base.points[i].geo, result.change.track.points.at(i + result.shift).geo);
        QVERIFY_EXCEPTION_THROWN(
            routeRanges(maps, base, {{0, int(base.points.size()) - 1}}, SectionOptions{}, true), Error);
        QVERIFY_EXCEPTION_THROWN(
            routeRanges(maps, base, {{409, 696}}, SectionOptions{}, true, [] { return true; }), Error);
        auto branch = routeRanges(maps, base, {{464, 621}}, SectionOptions{}, true);
        QCOMPARE(branch.change.track.points.size(), size_t(984));
        QVERIFY(std::abs(branch.change.track.length() - 21066.) < 1.);
        QVERIFY(!branch.change.track.partialRouting);
        QCOMPARE(branch.change.track.points.at(465).geo, base.points.at(622).geo);
        auto copy = importGpx(mobileGpx(branch.change.track));
        QCOMPARE(copy.sections.size(), branch.change.track.sections.size());
        auto two = routeRanges(maps, base, {{409, 696}, {949, 1059}}, SectionOptions{}, true);
        QCOMPARE(two.changed, 2);
        for (int i = 697; i <= 948; i++)
            QCOMPARE(two.change.track.points.at(two.change.oldToNew.at(i)).geo, base.points[i].geo);
    }
    void excludedWay() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto base = sample();
        auto ex = nearestWay(*maps, base.points.at(195).geo, 20.);
        QVERIFY(ex && ex->id && ex->line.size() > 1);
        auto use = [&](auto &s) { return s.id == ex->id; };
        QVERIFY(std::any_of(base.sections.begin(), base.sections.end(), use));
        SectionOptions config;
        config.profile.avoidedWays.insert(ex->id);
        auto altered = routeBetween(maps, base, 115, 215, config);
        QVERIFY(std::none_of(altered.detour->sections.begin(), altered.detour->sections.end(), use));
        RoutingSession drag(maps, config.profile, DragRouting{1, 15, 160});
        try {
            auto computed =
                drag.calculate({base.points[115].geo, base.points[195].geo, base.points[215].geo});
            QVERIFY(std::none_of(computed.sections.begin(), computed.sections.end(), use));
        } catch (const Error &err) {
            QVERIFY(!QString::fromUtf8(err.what()).isEmpty());
        }
        auto normal = routeBetween(maps, base, 115, 215, SectionOptions{});
        QVERIFY(std::any_of(normal.detour->sections.begin(), normal.detour->sections.end(), use));
    }
    void offlineModel() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto path = tmp.path();
        TerrainTile tile{586, 6208, 5};
        auto point = Geo{42.963, 1.606};
        auto p = lambert93(point);
        QVERIFY(std::abs(p.x() - 586163.62) < .02 && std::abs(p.y() - 6208074.39) < .02);
        saveTerrain(path, tile, grid(tile, 380));
        TerrainSampler lookup(path);
        auto z = lookup.sample(point);
        QCOMPARE(z.step, 5);
        QVERIFY(std::abs(z.height - (380 + (.5 + (p.x() - 586000) / 5.) * .125)) < .0001);
        QVERIFY(!std::isfinite(lookup.sample({43.5, 1.4}).height));
        auto g = directTrack({point, {42.967, 1.612}, {43.5, 1.4}});
        auto first = elevationProfile(g, nullptr, {}, path);
        QCOMPARE(first.fromTerrain, size_t(2));
        QCOMPARE(first.unknown, size_t(1));
        g.points[0].height = 125.;
        auto second = elevationProfile(g, nullptr, {}, path);
        QCOMPARE(second.heights[0], 125.);
        auto preferred = elevationProfile(g, nullptr, {}, path, true);
        QCOMPARE(preferred.resolution(0), 5);
        QCOMPARE(preferred.heights[0], z.height);
        C op(C::TerrainHeight);
        op.heights = preferred.heights;
        auto src = directTrack({point, {42.967, 1.612}, {43.5, 1.4}});
        auto next = editTrack(src, op);
        QCOMPARE(next.affected, 2);
        for (size_t i = 0; i < 3; ++i)
            QCOMPARE(src.points[i].geo, next.track.points[i].geo);
        auto tiles = terrainForTrack(src, {{0, 1}}, 5, 0);
        QCOMPARE(tiles.size(), size_t(1));
        QCOMPARE(tiles.front(), tile);
        QVERIFY(tile.url().toEncoded().contains("WIDTH=202"));
        TerrainTile precise{586, 6208, 1};
        saveTerrain(path, precise, grid(precise, 220));
        TerrainSampler fresh(path);
        QCOMPARE(fresh.sample(point).step, 1);
        QVERIFY_EXCEPTION_THROWN(saveTerrain(path, tile, "incomplete"), Error);
        QVERIFY(hasTerrain(path, tile));
        QFile f(QDir(path).filePath(precise.name()));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.seek(f.size() - 5));
        f.write("ERR", 3);
        f.close();
        QVERIFY(!hasTerrain(path, precise));
        QCOMPARE(TerrainSampler(path).sample(point).step, 5);
    }
    void boxWithMouse() {
        auto t = branches();
        Planner w(empty, false);
        edit(w, t);
        auto *m = w.canvas();
        auto *list = get<QListView>(w, "traceRows");
        auto count = [&] { return list->selectionModel()->selectedIndexes().size(); };
        rect(w, {42.962, 1.607}, {42.948, 1.6155});
        QCOMPARE(count(), 9);
        QCOMPARE(get<QComboBox>(w, "selectedRanges")->count(), 3);
        QVERIFY(!get<QPushButton>(w, "desk_cutStart")->isEnabled());
        QVERIFY(!get<QPushButton>(w, "desk_cutEnd")->isEnabled());
        rect(w, {42.962, 1.617}, {42.948, 1.6189}, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(count(), 12);
        rect(w, {42.962, 1.611}, {42.948, 1.613}, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(count(), 9);
        QCOMPARE(get<QComboBox>(w, "selectedRanges")->count(), 6);
        QTest::keyClick(m, Qt::Key_C, Qt::ControlModifier);
        auto clip = importGpx(QApplication::clipboard()->mimeData()->data("application/gpx+xml"));
        QCOMPARE(clip.points.size(), size_t(9));
        QCOMPARE(traceParts(clip).size(), size_t(6));
        QTest::keyClick(m, Qt::Key_Delete);
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(21));
        QCOMPARE(traceParts(*w.current()).size(), size_t(7));
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(t));
        QCOMPARE(count(), 9);
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(count(), 9);
        w.openTrack(sample());
        ready(w);
        QTest::keyClick(m, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        click(w, "traceAccept");
        QCOMPARE(traceParts(*w.current()).size(), size_t(7));
    }
    void rectangleAndTrim_data() {
        QTest::addColumn<bool>("before");
        QTest::newRow("avant") << true;
        QTest::newRow("apres") << false;
    }
    void rectangleAndTrim() {
        QFETCH(bool, before);
        auto source = branches();
        Planner w(empty, false);
        edit(w, source);
        auto *m = w.canvas();
        auto *first = get<QSpinBox>(w, "deskFirst"), *last = get<QSpinBox>(w, "deskLast");
        auto *rows = get<QListView>(w, "traceRows");
        auto *review = get<QWidget>(w, "trimReview");
        auto *tools = get<QPushButton>(w, "traceTools");
        const auto start = m->view().center;
        const double scale = m->view().zoom;
        click(w, "showAllPoints");
        QVERIFY(m->verticesVisible());
        // Vérifier les cercles réellement peints. Le réglage "Points de la
        // trace" restait coché même lorsque l'aperçu les masquait tous.
        auto handles = [&](int index) {
            QPointF at = m->view().screen(project(source.points.at(index).geo));
            auto patch = [&] {
                auto img = m->grab().toImage();
                auto pos = (at * img.devicePixelRatio()).toPoint();
                return img.copy(QRect(pos - QPoint(5, 5), QSize(11, 11)));
            };
            auto with = patch();
            m->setPointVisibility(false, true);
            auto without = patch();
            m->setPointVisibility(true, true);
            return with != without;
        };
        rect(w, {42.9585, 1.6065}, {42.9575, 1.616});
        QVERIFY(rows->selectionModel()->selectedIndexes().empty());
        QVERIFY(handles(4));
        rect(w, {42.957, 1.6065}, {42.953, 1.616});
        QCOMPARE(first->value(), 15);
        QCOMPARE(last->value(), 17);
        QCOMPARE(rows->selectionModel()->selectedIndexes().size(), 3);
        int kept = before ? 24 : 4;
        int removed = before ? 4 : 24;
        QVERIFY(handles(kept));
        QVERIFY(handles(removed));
        auto *cut = get<QPushButton>(w, before ? "desk_cutStart" : "desk_cutEnd");
        const QRect cutRect(cut->mapTo(&w, QPoint{}), cut->size());
        click(w, cut->objectName());
        ready(w);
        for (auto id : {"desk_validate", "desk_cancel"}) {
            auto *action = get<QPushButton>(w, id);
            QVERIFY(action->isVisible());
            QVERIFY(!cutRect.intersects(QRect(action->mapTo(&w, QPoint{}), action->size())));
        }
        QVERIFY(tools->isChecked());
        QVERIFY(review->isVisible());
        QCOMPARE(w.historyState().cursor(), 0);
        QCOMPARE(gpx(*w.current()), gpx(source));
        QVERIFY(get<QLabel>(w, "trimKept")->text().contains(before ? "15 à 30" : "1 à 17"));
        QVERIFY(get<QLabel>(w, "trimRemoved")->text().contains(before ? "1 à 14" : "18 à 30"));
        QVERIFY(get<QLabel>(w, "selectionMetrics")->text().contains(before ? "départ" : "arrivée"));
        QVERIFY(handles(kept));
        QVERIFY(!handles(removed));
        QTest::keyPress(m, Qt::Key_Space);
        QVERIFY(handles(removed));
        QTest::keyRelease(m, Qt::Key_Space);
        QVERIFY(!handles(removed));
        click(w, "desk_cancel");
        QVERIFY(!review->isVisible());
        QVERIFY(cut->isEnabled());
        QCOMPARE(first->value(), 15);
        QCOMPARE(last->value(), 17);
        QVERIFY(handles(removed));
        QTest::keyClick(m, before ? Qt::Key_Left : Qt::Key_Right, Qt::ControlModifier);
        QVERIFY(review->isVisible());
        click(w, "desk_validate");
        ready(w);
        QVERIFY(tools->isChecked());
        QVERIFY(!review->isVisible());
        QVERIFY(rows->isEnabled());
        QCOMPARE(w.current()->points.size(), before ? 16 : 17);
        QCOMPARE(w.current()->points.front().geo, source.points[before ? 14 : 0].geo);
        QCOMPARE(w.current()->points.back().geo, source.points[before ? 29 : 16].geo);
        QCOMPARE(first->value(), before ? 1 : 15);
        QCOMPARE(last->value(), before ? 3 : 17);
        QCOMPARE(rows->selectionModel()->selectedIndexes().size(), 3);
        QCOMPARE(m->view().center, start);
        QCOMPARE(m->view().zoom, scale);
        QVERIFY(handles(kept));
        click(w, before ? "desk_cutEnd" : "desk_cutStart");
        QTest::keyClick(m, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(w.current()->points.size(), 3);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(w.current()->points[i].geo, source.points[14 + i].geo);
        QCOMPARE(first->value(), 1);
        QCOMPARE(last->value(), 3);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current()->points.size(), before ? 16 : 17);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(source));
        QCOMPARE(first->value(), 15);
        QCOMPARE(last->value(), 17);
        QCOMPARE(rows->selectionModel()->selectedIndexes().size(), 3);
        QVERIFY(tools->isChecked());
    }
    void reopenTrimAtBreak() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto file = tmp.filePath("Coupe en cours.orqt");
        auto source = editTrack(branches(), C(C::SplitAfter, 9)).track;
        {
            Planner w(empty, false);
            edit(w, source);
            get<QSpinBox>(w, "deskFirst")->setValue(11);
            get<QSpinBox>(w, "deskLast")->setValue(16);
            click(w, "desk_cutStart");
            QVERIFY(get<QWidget>(w, "trimReview")->isVisible());
            w.saveProjectFile(file);
        }
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        w.openProjectFile(file);
        ready(w);
        QVERIFY(get<QWidget>(w, "trimReview")->isVisible());
        QCOMPARE(w.current()->points.size(), 30);
        auto *m = w.canvas();
        click(w, "desk_fit");
        ready(w);
        for (int i : {0, 9, 10}) {
            auto pos = m->view().screen(project(source.points[i].geo));
            QVERIFY(m->rect().contains(pos.toPoint()));
        }
        click(w, "desk_validate");
        QCOMPARE(w.current()->points.size(), 20);
        QCOMPARE(w.current()->points.front().geo, source.points[10].geo);
        QCOMPARE(get<QSpinBox>(w, "deskFirst")->value(), 1);
        QCOMPARE(get<QSpinBox>(w, "deskLast")->value(), 6);
        QCOMPARE(traceParts(*w.current()).size(), 1);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(source));
        QCOMPARE(get<QSpinBox>(w, "deskFirst")->value(), 11);
        QCOMPARE(get<QSpinBox>(w, "deskLast")->value(), 16);
    }
    void shortenWindow() {
        if (!ariege)
            QSKIP("Ariège absente");
        Planner w(maps, false);
        edit(w, sample("qt/boucle-foix"));
        get<QSpinBox>(w, "deskFirst")->setValue(410);
        get<QSpinBox>(w, "deskLast")->setValue(697);
        click(w, "desk_shorten");
        QVERIFY(get<QPushButton>(w, "traceAccept")->isVisible());
        QCOMPARE(w.current()->points.size(), size_t(1141));
        click(w, "traceAccept");
        QVERIFY(w.current()->length() < 20000.);
    }
    void projectHistory() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto path = tmp.filePath("Ma balade.orqt");
        Project project;
        auto &h = project.history;
        h = EditHistory(0);
        auto a = std::make_shared<const Track>(sample());
        h.open({tracePlan(*a), a, {}, "source.gpx", true}, "Ariège");
        auto record = [&](C action) {
            auto old = h.current().state;
            auto r = editTrack(*old.track, action);
            auto next = afterTraceChange(old, std::make_shared<const Track>(std::move(r.track)), r.oldToNew);
            h.recordChange(next, "Test", {}, std::make_shared<const C>(std::move(action)));
        };
        C c(C::PointDetails, 30);
        c.name = "Calvaire";
        record(c);
        C m(C::Move, 250);
        m.positions = {{42.94, 1.605}};
        record(m);
        auto expected = editTrack(*a, m);
        c.name = "Col";
        record(c);
        auto three = gpx(*h.current().state.track);
        QCOMPARE(h.affected(1), (QSet<int>{1, 3}));
        h.erase(1);
        auto one = gpx(*h.current().state.track);
        QCOMPARE(one, gpx(expected.track));
        h.duplicate("Variante");
        h.move(true);
        QCOMPARE(gpx(*h.current().state.track), three);
        h.setDisplay(0, {true, false, 0xff123456});
        TraceCursor state;
        state.ranges = {{4, 6}, {25, 40}};
        state.point = 40;
        state.anchor = 25;
        state.pending = {{42.96, 1.61}, {42.93, 1.61}};
        state.names = {"Essai", "Col"};
        state.mode = 4;
        h.current().cursor = std::make_shared<const TraceCursor>(state);
        project.coloring = TraceColor::Slope;
        project.editing = true;
        project.exclusions.push_back({777, "Piste", {42.92, 1.62}, {{42.92, 1.62}, {42.925, 1.61}}});
        project.profiles["vtt"].set(TrailScale::Tracks, 5, TrailUse::Excluded);
        saveProject(path, project);
        auto restored = readProject(path);
        auto &l = restored.history;
        QCOMPARE(l.document(), 1);
        QCOMPARE(l.documentCount(), 2);
        QCOMPARE(l.display(0), h.display(0));
        QCOMPARE(restored.profiles.value("vtt"), project.profiles.value("vtt"));
        QCOMPARE(restored.coloring, TraceColor::Slope);
        QCOMPARE(restored.exclusions, project.exclusions);
        QVERIFY(l.current().cursor);
        QCOMPARE(l.current().cursor->ranges, state.ranges);
        QCOMPARE(l.current().cursor->pending, state.pending);
        QCOMPARE(gpx(*l.current().state.track), three);
        l.move(false);
        QCOMPARE(gpx(*l.current().state.track), one);
        l.selectDocument(0);
        QCOMPARE(gpx(*l.current().state.track), one);
        l.move(true);
        QCOMPARE(gpx(*l.current().state.track), three);
        l.erase(1);
        QCOMPARE(gpx(*l.current().state.track), one);
        l.move(true);
        l.jump(1);
        QCOMPARE(l.current().state.track->annotations.value(30), "Calvaire");
        QVERIFY_EXCEPTION_THROWN(saveProject(path, restored, [] { return true; }), Error);
        QCOMPARE(readProject(path).history.document(), 1);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        file.seek(file.size() - 8);
        file.write("corrupt");
        file.close();
        QVERIFY_EXCEPTION_THROWN(readProject(path), Error);
        QVERIFY_EXCEPTION_THROWN(saveProject(tmp.filePath("original.gpx"), restored), Error);
    }
    void projectDetour() {
        if (!ariege)
            QSKIP("Ariège absente");
        QTemporaryDir dir;
        auto path = dir.filePath("GPX.orqt");
        Project p;
        auto &h = p.history;
        h = EditHistory(0);
        auto t = std::make_shared<const Track>(sample());
        h.open({tracePlan(*t), t, {}, "source.gpx", true}, "Foix");
        auto initial = h.current().state;
        SectionOptions cfg;
        cfg.profile.avoidFords = true;
        auto change = routeBetween(maps, *t, 115, 215, cfg);
        auto expected = std::make_shared<const Track>(change.change.track);
        auto next = afterDetour(initial, change.part, expected, change.shift, cfg.profile);
        h.recordDetour(next, {change.part, change.detour, change.shift}, false);
        auto note = next;
        note.notes.resize(expected->cues.size());
        note.notes[0] = "Pause";
        h.record(note, HistoryEntry::Notes, "Note");
        h.current().draft =
            std::make_shared<Draft>(Draft{DraftState{Portion{12, 30, {}}, cfg.profile, {}}, {}, {}});
        saveProject(path, p);
        auto copy = readProject(path);
        auto &c = copy.history;
        QVERIFY(c.current().draft);
        QCOMPARE(c.current().state.notes.first(), "Pause");
        c.jump(0);
        c.jump(1);
        QCOMPARE(gpx(*c.current().state.track), gpx(*expected));
        c.jump(2);
        c.erase(1);
        QCOMPARE(gpx(*c.current().state.track), gpx(*t));
        c.move(true);
        QCOMPARE(gpx(*c.current().state.track), gpx(*expected));
    }
    void colors() {
        auto t = sample();
        auto h = elevationProfile(t);
        auto f = measureTrace(t, h);
        QCOMPARE(f.length, t.length());
        QCOMPARE(f.fords, 3);
        QVERIFY(f.grade > 0);
        QCOMPARE(f.unknown + f.paved + f.dirt, t.length());
        for (auto mode :
             {TraceColor::Slope, TraceColor::Difficulty, TraceColor::Surface, TraceColor::Access}) {
            auto paint = tracePaint(t, h, mode);
            QCOMPARE(paint.edges.size(), t.points.size());
            QVERIFY(paint.legend.size() >= 3);
            for (auto rgb : paint.edges)
                QVERIFY(std::any_of(paint.legend.begin(), paint.legend.end(),
                                    [&](auto &k) { return rgb == k.rgb; }));
        }
        t.sections.front().tags = {{"highway", "track"}, {"access", "private"}, {"mtb:scale", "4"}};
        auto p = tracePaint(t, h, TraceColor::Access);
        QCOMPARE(p.edges.front(), p.legend.back().rgb);
        p = tracePaint(t, h, TraceColor::Difficulty);
        QCOMPARE(p.edges.front(), p.legend.at(5).rgb);
        auto raw = branches();
        p = tracePaint(raw, elevationProfile(raw), TraceColor::Slope);
        for (auto rgb : p.edges)
            QCOMPARE(rgb, p.legend[0].rgb);
    }
    void accessByProfile() {
        Planner w(empty, false);
        auto track = sample();
        auto &section = track.sections.front();
        section.tags = {{"highway", "track"}, {"bicycle", "yes"}, {"motor_vehicle", "no"}};
        edit(w, std::move(track));
        auto *m = w.canvas();
        auto *color = get<QComboBox>(w, "traceColor");
        color->setCurrentIndex(int(TraceColor::Access));
        QTest::keyClick(m, Qt::Key_F6);
        QCOMPARE(m->traceStyle().accessProfile, "VTT");
        QCOMPARE(m->traceStyle().edges.front(), m->traceStyle().legend.at(1).rgb);
        QTest::keyClick(m, Qt::Key_F7);
        QCOMPARE(m->traceStyle().accessProfile, "Moto");
        QCOMPARE(m->traceStyle().edges.front(), m->traceStyle().legend.at(3).rgb);
        // Replier les détails conserve le profil choisi et son diagnostic
        // d'accès. Le changement de profil reste possible depuis la carte.
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(get<QComboBox>(w, "trailProfile")->currentData().toString(), "enduro");
        QCOMPARE(m->traceStyle().accessProfile, "Moto");
        QCOMPARE(m->traceStyle().edges.front(), m->traceStyle().legend.at(3).rgb);
        QTest::keyClick(m, Qt::Key_F6);
        QCOMPARE(m->traceStyle().accessProfile, "VTT");
        QCOMPARE(m->traceStyle().edges.front(), m->traceStyle().legend.at(1).rgb);
        auto raw = sample("qt/relief-foix");
        QVERIFY(measureTrace(raw, elevationProfile(raw)).noRoadData);
        w.openTrack(std::move(raw));
        QTest::keyClick(m, Qt::Key_F10);
        auto *table = get<QTreeWidget>(w, "comparisonTable");
        QTRY_COMPARE(table->topLevelItemCount(), 2);
        QCOMPARE(table->topLevelItem(1)->text(10), "?");
    }
    void overlayProject() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto name = tmp.filePath("sortie à deux.orqt");
        auto a = sample("qt/boucle-foix");
        {
            Planner w(empty, false);
            edit(w, a);
            auto m = w.canvas();
            auto table = get<QTreeWidget>(w, "comparisonTable");
            QTest::keyClick(m, Qt::Key_F10);
            QTRY_VERIFY(table->isVisible());
            QCOMPARE(table->topLevelItemCount(), 1);
            auto *colors = get<QComboBox>(w, "traceColor");
            colors->setCurrentIndex(3);
            QCOMPARE(m->traceStyle().mode, TraceColor::Surface);
            get<QSpinBox>(w, "deskFirst")->setValue(116);
            get<QSpinBox>(w, "deskLast")->setValue(216);
            QTest::keyClick(m, Qt::Key_D);
            QTest::keyClick(m, Qt::Key_R);
            QTRY_COMPARE(table->topLevelItemCount(), 2);
            QCOMPARE(table->topLevelItem(1)->text(0), "Aperçu");
            w.saveProjectFile(tmp.filePath("aperçu.orqt"));
            click(w, "traceVariant");
            ready(w);
            QCOMPARE(w.historyState().documentCount(), 2);
            QCOMPARE(w.historyState().document(), 1);
            QCOMPARE(w.historyState().cursor(), 1);
            QCOMPARE(m->overlaysVisible().size(), size_t(1));
            QVERIFY(w.current()->length() < a.length());
            QCOMPARE(gpx(*m->overlaysVisible()[0].track), gpx(a));
            auto active = gpx(*w.current());
            QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(gpx(*w.current()), gpx(a));
            QTest::keyClick(m, Qt::Key_Y, Qt::ControlModifier);
            QCOMPARE(gpx(*w.current()), active);
            click(w, "hideLayers");
            QTRY_COMPARE(m->overlaysVisible().size(), size_t(0));
            click(w, "showLayers");
            QTRY_COMPARE(m->overlaysVisible().size(), size_t(1));
            get<QSpinBox>(w, "deskFirst")->setValue(12);
            get<QSpinBox>(w, "deskLast")->setValue(35);
            auto *chart = w.findChild<Chart *>();
            emit chart->rangeCombined(56, 78, SelectionOp::Add);
            QCOMPARE(get<QComboBox>(w, "selectedRanges")->count(), 2);
            w.saveProjectFile(name);
            QVERIFY(w.close());
        }
        {
            Planner w(empty, false);
            w.resize(1600, 1200);
            w.show();
            w.openProjectFile(name);
            ready(w);
            auto table = get<QTreeWidget>(w, "comparisonTable");
            QCOMPARE(table->topLevelItemCount(), 2);
            QCOMPARE(get<QComboBox>(w, "selectedRanges")->count(), 2);
            QCOMPARE(get<QComboBox>(w, "traceColor")->currentIndex(), 3);
            QCOMPARE(w.historyState().document(), 1);
            QCOMPARE(w.historyState().cursor(), 1);
            auto active = gpx(*w.current());
            table->setCurrentItem(table->topLevelItem(0));
            click(w, "activateLayer");
            ready(w);
            QCOMPARE(gpx(*w.current()), gpx(a));
            QCOMPARE(w.historyState().cursor(), 0);
            table->setCurrentItem(table->topLevelItem(1));
            click(w, "activateLayer");
            ready(w);
            QCOMPARE(gpx(*w.current()), active);
            QCOMPARE(w.historyState().cursor(), 1);
            QTest::keyClick(w.canvas(), Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(gpx(*w.current()), gpx(a));
            w.saveProjectFile(tmp.filePath("avant.orqt"));
        }
        {
            Planner w(empty, false);
            w.resize(1600, 1200);
            w.show();
            w.openProjectFile(tmp.filePath("aperçu.orqt"));
            ready(w);
            QVERIFY(get<QPushButton>(w, "traceAccept")->isVisible());
            QCOMPARE(gpx(*w.current()), gpx(a));
            click(w, "traceAccept");
            QVERIFY(w.current()->length() < a.length());
        }
        {
            Planner w(empty, false);
            w.resize(1600, 1200);
            w.show();
            w.openProjectFile(tmp.filePath("avant.orqt"));
            ready(w);
            QCOMPARE(w.historyState().cursor(), 0);
            QVERIFY(w.historyState().canMove(false));
            QTest::keyClick(w.canvas(), Qt::Key_Y, Qt::ControlModifier);
            QVERIFY(w.current()->length() < a.length());
        }
    }
    void multiFileDrop() {
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        ready(w);
        QStringList names = {TEST_ROOT "/demonstration/vtt-ariege.gpx",
                             TEST_ROOT "/demonstration/enduro-herault.gpx"};
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(names[0]), QUrl::fromLocalFile(names[1])});
        QDragEnterEvent enter({80, 80}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(80, 80), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &drop);
        QVERIFY(drop.isAccepted());
        ready(w);
        QCOMPARE(w.historyState().documentCount(), 2);
        QCOMPARE(w.current()->points.size(), size_t(1042));
        QCOMPARE(w.canvas()->overlaysVisible().size(), size_t(1));
        QCOMPARE(get<QTreeWidget>(w, "comparisonTable")->topLevelItemCount(), 2);
        auto active = w.current();
        names.append(TEST_ROOT "/demonstration/absent.gpx");
        QVERIFY_EXCEPTION_THROWN(w.openFiles(names), Error);
        QCOMPARE(w.current(), active);
        QCOMPARE(w.historyState().documentCount(), 2);
    }
    void reliefDialogOffline() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto dir = tmp.path();
        TerrainTile tile{586, 6208, 5};
        saveTerrain(dir, tile, grid(tile, 380));
        auto review = downloadTerrain(dir, {tile}, false);
        QVERIFY(review.error.isEmpty());
        QCOMPARE(review.existing, 1);
        auto stopped = downloadTerrain(dir, {tile}, true, [] { return true; });
        QVERIFY(stopped.canceled);
        QCOMPARE(stopped.added, 0);
        auto t = directTrack({{42.963, 1.606}, {42.963, 1.611}, {42.968, 1.612}});
        C property(C::PointDetails, 0);
        property.heights = {180.};
        t = editTrack(t, property).track;
        auto raw = gpx(t);
        Planner w(empty, false);
        edit(w, t);
        auto *chart = w.findChild<Chart *>();
        chart->useTerrain(dir);
        auto process = [&](bool replace) {
            bool shown = false, fits = true;
            QTimer::singleShot(90, &w, [&] {
                auto *d = QApplication::activeModalWidget();
                if (!d)
                    return;
                shown = d->objectName() == "terrainDialog";
                if (!shown) {
                    d->close();
                    return;
                }
                for (auto *combo : d->findChildren<QComboBox *>())
                    fits &= combo->height() >= combo->fontMetrics().height() + 14;
                d->findChild<QCheckBox *>("terrainReplace")->setChecked(replace);
                d->findChild<QPushButton *>("terrainApply")->click();
            });
            click(w, "terrainButton");
            QVERIFY(shown);
            QVERIFY(fits);
            ready(w);
            click(w, "traceAccept");
            ready(w);
        };
        process(false);
        QCOMPARE(w.current()->points.front().height, 180.);
        QCOMPARE(w.current()->points.back().terrainStep, 5);
        w.saveProjectFile(tmp.filePath("relief.orqt"));
        QVERIFY(readProject(tmp.filePath("relief.orqt"))
                    .history.current()
                    .state.track->points.back()
                    .terrainStep == 5);
        // Une sauvegarde qui a affiché sa progression rend la main au
        // prochain tour de boucle. Attendre la fenêtre avant le raccourci.
        ready(w);
        QTest::keyClick(w.canvas(), Qt::Key_Z, Qt::ControlModifier);
        ready(w);
        QCOMPARE(gpx(*w.current()), raw);
        auto *from = get<QSpinBox>(w, "deskFirst"), *to = get<QSpinBox>(w, "deskLast");
        from->setValue(1);
        to->setValue(2);
        process(true);
        QVERIFY(w.current()->points[0].height > 380.);
        QVERIFY(!std::isfinite(w.current()->points[2].height));
        for (size_t i = 0; i < 3; ++i)
            QCOMPARE(t.points[i].geo, w.current()->points[i].geo);
        auto reloaded = importGpx(mobileGpx(*w.current()));
        QCOMPARE(reloaded.points[0].terrainStep, 5);
    }
    void excludedInWindow() {
        if (!ariege)
            QSKIP("Ariège absente");
        QTemporaryDir tmp;
        Planner w(maps, false);
        auto t = sample();
        edit(w, t);
        auto *m = w.canvas();
        m->locate(t.points[195].geo, 17);
        ready(w);
        auto at = m->rect().center();
        QTest::mouseClick(m, Qt::RightButton, {}, at);
        auto *menu = get<QMenu>(w, "mapMenu");
        QPointer<QAction> action = menu->findChild<QAction *>("toggleWay");
        QVERIFY(action);
        action->trigger();
        menu->close();
        ready(w);
        QCOMPARE(w.exclusions().size(), size_t(1));
        auto id = w.exclusions()[0].id;
        QVERIFY(w.draft().options.avoidedWays.contains(id));
        QCOMPARE(gpx(*w.current()), gpx(t));
        auto name = tmp.filePath("barré.orqt");
        w.saveProjectFile(name);
        Planner again(maps, false);
        again.resize(1600, 1200);
        again.show();
        again.openProjectFile(name);
        ready(again);
        QCOMPARE(again.exclusions(), w.exclusions());
        QVERIFY(again.draft().options.avoidedWays.contains(id));
        bool listed = false;
        QTimer::singleShot(100, &again, [&] {
            auto *dialog = QApplication::activeModalWidget();
            if (!dialog)
                return;
            auto *tree = dialog->findChild<QTreeWidget *>("blockedTable");
            if (tree) {
                listed = tree->topLevelItemCount() == 1;
                dialog->findChild<QPushButton *>("allowBlocked")->click();
            }
            dialog->close();
        });
        QTest::keyClick(again.canvas(), Qt::Key_B, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(listed);
        QVERIFY(again.exclusions().empty());
        QVERIFY(again.draft().options.avoidedWays.empty());
    }
    void rawAttributes() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto raw = simplifiedTrack(sample());
        auto bytes = gpx(raw);
        auto near = nearbyAttributes(raw, *maps);
        QVERIFY(!near.empty());
        auto numbers = measureTrace(raw, elevationProfile(raw), near);
        QVERIFY(numbers.inferred);
        QVERIFY(numbers.dirt > 500);
        auto paint = tracePaint(raw, elevationProfile(raw), TraceColor::Surface, {}, near);
        QVERIFY(paint.estimated);
        QCOMPARE(gpx(raw), bytes);
        auto part = routeBetween(maps, raw, 115, 215, SectionOptions{});
        auto &mixed = part.change.track;
        auto found = nearbyAttributes(mixed, *maps);
        QVERIFY(!found.empty());
        auto direct = tracePaint(mixed, elevationProfile(mixed), TraceColor::Surface);
        auto combined = tracePaint(mixed, elevationProfile(mixed), TraceColor::Surface, {}, found);
        QVERIFY(combined.estimated);
        int inside = 215 + part.shift;
        for (auto &s : found)
            QVERIFY(s.to <= 115 || s.from >= inside);
        for (int i = 115; i < inside; ++i)
            QCOMPARE(combined.edges[i], direct.edges[i]);
        auto facts = measureTrace(mixed, elevationProfile(mixed), found);
        QVERIFY(facts.dirt + facts.paved > mixed.dirt + mixed.paved);
        QVERIFY(facts.dirt + facts.paved <= mixed.length() + .01);
        QVERIFY(!needsRoadHints(sample()));
        Planner w(maps, false);
        edit(w, raw);
        auto *mode = get<QComboBox>(w, "traceColor");
        mode->setCurrentIndex(int(TraceColor::Access));
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->traceStyle().estimated, 9000);
        w.openTrack(sample());
        ready(w);
        QVERIFY(!w.canvas()->traceStyle().estimated);
        QCOMPARE(w.canvas()->traceStyle().mode, TraceColor::Access);
    }
    void multiEditAndUndo() {
        Planner w(empty, false);
        auto source = branches();
        edit(w, source);
        auto *m = w.canvas();
        auto *chart = w.findChild<Chart *>();
        auto *list = get<QListView>(w, "traceRows");
        auto *first = get<QSpinBox>(w, "deskFirst"), *last = get<QSpinBox>(w, "deskLast");
        first->setValue(3);
        last->setValue(5);
        emit chart->rangeCombined(12, 14, SelectionOp::Add);
        QCOMPARE(list->selectionModel()->selectedIndexes().size(), 6);
        auto clip = directTrack({{42.959, 1.608}, {42.959, 1.609}});
        QApplication::clipboard()->setText(QString::fromUtf8(gpx(clip)));
        QTest::keyClick(m, Qt::Key_V, Qt::ControlModifier);
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(28));
        QCOMPARE(w.current()->points[2].geo, clip.points.front().geo);
        QCOMPARE(w.current()->points[11].geo, clip.points.front().geo);
        for (int i = 5; i < 12; ++i)
            QCOMPARE(w.current()->points[i - 1].geo, source.points[i].geo);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(list->selectionModel()->selectedIndexes().size(), 6);
        QTest::keyClick(m, Qt::Key_D);
        QTest::keyClick(m, Qt::Key_I);
        QTest::mouseClick(m, Qt::LeftButton, {}, m->rect().center());
        click(w, "traceAccept");
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(32));
        QCOMPARE(w.current()->points[5].geo, w.current()->points[16].geo);
        for (int i = 5; i < 12; ++i)
            QCOMPARE(w.current()->points[i + 1].geo, source.points[i].geo);
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(m, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(6));
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(m, Qt::Key_X, Qt::ControlModifier);
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(24));
        QCOMPARE(traceParts(*w.current()).size(), size_t(3));
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(m, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(36));
        QCOMPARE(traceParts(*w.current()).size(), size_t(3));
        auto now = gpx(*w.current());
        QTemporaryDir tmp;
        auto file = tmp.filePath("Plages multiples.orqt");
        w.saveProjectFile(file);
        Planner next(empty, false);
        next.resize(1600, 1200);
        next.show();
        next.openProjectFile(file);
        ready(next);
        QCOMPARE(gpx(*next.current()), now);
        QTest::keyClick(next.canvas(), Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*next.current()), gpx(source));
        QCOMPARE(get<QComboBox>(next, "selectedRanges")->count(), 2);
    }
    void tightMapSelection() {
        auto t = branches();
        Planner w(empty, false);
        edit(w, t);
        auto *m = w.canvas();
        auto *list = get<QListView>(w, "traceRows");
        auto size = [&] { return list->selectionModel()->selectedIndexes().size(); };
        QTest::keyClick(m, Qt::Key_U);
        QVERIFY(get<QPushButton>(w, "desk_rect")->isChecked());
        rect(w, {42.962, 1.607}, {42.948, 1.6155}, Qt::NoModifier);
        QCOMPARE(size(), 9);
        auto *choose = get<QComboBox>(w, "rectMode");
        choose->setCurrentIndex(2);
        emit choose->activated(2);
        rect(w, {42.962, 1.611}, {42.948, 1.613}, Qt::NoModifier);
        QCOMPARE(size(), 6);
        QTest::keyClick(m, Qt::Key_V);
        QCOMPARE(size(), 6);
        QVERIFY(!get<QPushButton>(w, "desk_rect")->isChecked());
        click(w, "dropRange");
        QCOMPARE(size(), 5);
        auto at = m->rect().center() + QPoint(10, 30);
        QTest::mousePress(m, Qt::LeftButton, Qt::ControlModifier, at);
        QTest::mouseMove(m, at + QPoint(120, 50), 10);
        QTest::keyClick(m, Qt::Key_Escape);
        QTest::mouseRelease(m, Qt::LeftButton, Qt::ControlModifier, at + QPoint(120, 50));
        QCOMPARE(size(), 5);
        emit w.findChild<Chart *>()->rangeCombined(0, 29, SelectionOp::Subtract);
        QCOMPARE(size(), 0);
        QVERIFY(!get<QPushButton>(w, "desk_delete")->isEnabled());
        QVERIFY(!get<QPushButton>(w, "desk_filters")->isEnabled());
        QTest::keyClick(m, Qt::Key_Delete);
        QCOMPARE(gpx(*w.current()), gpx(t));
    }
    void routeOnlyElevation() {
        auto t = importGpx(
            "<gpx><rte><rtept lat='42.963' lon='1.606'/><rtept lat='42.968' lon='1.612'/></rte></gpx>");
        C cmd(C::TerrainHeight);
        cmd.heights = {386.8, 486.9};
        cmd.terrainSteps = {1, 1};
        auto next = editTrack(t, cmd);
        QVERIFY(next.track.airLine);
        QCOMPARE(next.track.points.size(), size_t(2));
        QCOMPARE(next.track.points.front().geo, t.points.front().geo);
        QCOMPARE(next.track.points.front().terrainStep, 1);
        QCOMPARE(next.track.points.back().height, 486.9);
        C edit(C::PointDetails, 1);
        edit.heights = {500};
        QCOMPARE(editTrack(next.track, edit).track.points.back().terrainStep, 0);
    }
    void rawWayChoice() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto t = sample();
        auto baseline = gpx(t);
        C filter(C::Filter, -1);
        filter.ranges = {{116, 140}, {272, 296}};
        filter.filter.spacing = 500.;
        auto next = editTrack(t, filter);
        QVERIFY(next.affected > 25);
        for (int i = 141; i < 272; ++i) {
            auto n = next.oldToNew.at(i);
            QVERIFY(n >= 0);
            QCOMPARE(next.track.points[n].geo, t.points[i].geo);
        }
        auto clip = std::make_shared<const Track>(next.track);
        TraceOverlay preview;
        preview.track = clip;
        preview.difference(t, next.oldToNew);
        QCOMPARE(preview.removed.size(), size_t(2));
        QCOMPARE(preview.added.size(), size_t(2));
        QVERIFY(preview.removed.front().last < preview.removed.back().first);
        QCOMPARE(gpx(t), baseline);
    }
    void offlineGuide() {
        Planner w(empty, false);
        edit(w, branches());
        auto original = w.current();
        QTest::keyClick(w.canvas(), Qt::Key_F8, Qt::ShiftModifier);
        QTRY_VERIFY(w.findChild<QDialog *>("workshopGuide"));
        auto *manual = get<QDialog>(w, "workshopGuide");
        QVERIFY(!manual->isModal());
        auto *viewer = get<QTextBrowser>(w, "guidePage");
        auto *toc = get<QListWidget>(w, "guideContents");
        auto *filter = get<QLineEdit>(w, "guideFilter");
        QVERIFY(viewer->toPlainText().contains("variantes-foix.orqt"));
        QVERIFY(toc->count() >= 24);
        emit viewer->anchorClicked(QUrl("README.md#trouver-un-lieu-dans-le-monde"));
        QVERIFY(viewer->toPlainText().contains("Photon"));
        QVERIFY(viewer->toPlainText().contains("Maj+Entrée"));
        filter->setText("RACCOURCIR 697");
        QVERIFY(viewer->toPlainText().contains("5,01 km"));
        filter->setText("selection rectangulaire");
        QVERIFY(viewer->toPlainText().contains("Soustraire"));
        filter->setText("adapter toute la trace");
        QVERIFY(viewer->toPlainText().contains("Ctrl+Alt+R"));
        filter->setText("losange P1");
        QVERIFY(viewer->toPlainText().contains("Libérer sans recalcul"));
        filter->setText("zzz-nul");
        QVERIFY(viewer->toPlainText().contains("Aucun chapitre"));
        filter->clear();
        for (int i = 0; i < toc->count(); ++i) {
            toc->setCurrentRow(i);
            QVERIFY2(viewer->toPlainText().contains(toc->item(i)->text()), qPrintable(toc->item(i)->text()));
        }
        manual->close();
        QTRY_VERIFY(!w.findChild<QDialog *>("workshopGuide"));
        QCOMPARE(w.current(), original);
    }
    void exampleProject() {
        Planner w(empty, false);
        w.resize(1600, 1200);
        w.show();
        w.openProjectFile(TEST_ROOT "/demonstration/qt/variantes-foix.orqt");
        ready(w);
        QCOMPARE(w.historyState().documentCount(), 3);
        auto h = w.historyState();
        auto *table = get<QTreeWidget>(w, "comparisonTable");
        QTRY_COMPARE(table->topLevelItemCount(), 3);
        QTRY_COMPARE(w.canvas()->overlaysVisible().size(), 2);
        QCOMPARE(qRound(h.documentTrack(0)->length() / 10), 2446);
        QCOMPARE(qRound(h.documentTrack(2)->length() / 10), 2107);
        QCOMPARE(qRound(w.current()->length() / 10), 1945);
        QTest::keyClick(w.canvas(), Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(qRound(w.current()->length() / 10), 2446);
        QTest::keyClick(w.canvas(), Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(qRound(w.current()->length() / 10), 1945);
        QCOMPARE(w.historyState().documentCount(), 3);
        auto t = sample("qt/relief-foix");
        QCOMPARE(t.points.size(), 3);
        QCOMPARE(terrainForTrack(t, {}, 1, 0).size(), 1);
    }
    void hikingAndMoto() {
        QCOMPARE(modeLabel("enduro"), "Moto");
        QCOMPARE(modeLabel("motorcycle"), "Moto route");
        QCOMPARE(mobileProfile("rando"), "pedestrian");
        QCOMPARE(mobileProfile("enduro"), "motorcycle");
        QCOMPARE(profileForKeyword("offroad-enduro"), "enduro");
        QCOMPARE(profileForKeyword("offroad-moto"), "enduro");
        QCOMPARE(activityFor("rando"), "hiking");
        QCOMPARE(activityFor("enduro"), "motorcycling");
        Rules path{{"highway", "path"}, {"route_hiking", "yes"}};
        Profile hiking(Options{"rando"}), walk(Options{"pedestrian"});
        auto prefer = hiking.travel(view(path)), normal = walk.travel(view(path));
        QVERIFY(prefer.allowed() && normal.allowed());
        QVERIFY(prefer.effective > normal.effective);
        for (const auto &mode : modes) {
            Options o{mode};
            o.paths.set(TrailScale::Tracks, 6, TrailUse::Excluded);
            Profile disabled(o);
            for (auto use : {RoutingUse::Normal, RoutingUse::Drag, RoutingUse::Pointed})
                QVERIFY(!disabled.travel(view(path), use).allowed());
        }
    }
    void wikilocImport() {
        const QByteArray raw =
            "<gpx version='1.1' creator='Wikiloc'><trk><extensions>"
            "<gpxx:TrackExtension><gpxx:DisplayColor>Red</gpxx:DisplayColor></gpxx:TrackExtension>"
            "</extensions><trkseg><trkpt lat='43.1' lon='1.6'/><trkpt lat='43.2' "
            "lon='1.6'/></trkseg></trk></gpx>";
        auto tr = importGpx(raw);
        QCOMPARE(gpx(tr), raw);
        C cmd(C::PointDetails, 0);
        cmd.name = "Test";
        auto changed = gpx(editTrack(tr, cmd).track);
        QVERIFY(changed.contains("xmlns:gpxx="));
        QVERIFY(changed.contains("gpxx:DisplayColor"));
        QXmlStreamReader check(changed);
        while (!check.atEnd())
            check.readNext();
        QVERIFY2(!check.hasError(), qPrintable(check.errorString()));
        auto bad = raw;
        bad.replace("gpxx:", "unrelated:");
        QVERIFY_EXCEPTION_THROWN(importGpx(bad), Error);
    }
    void profileModule_data() { workshopLayout_data(); }
    void profileModule() {
        QFETCH(QSize, size);
        Planner w(empty, false);
        w.resize(size);
        w.show();
        w.openTrack(sample());
        ready(w);
        auto *panel = get<TrailPanel>(w, "allowedTrails");
        auto *combo = get<QComboBox>(w, "trailProfile");
        auto *heading = get<QPushButton>(w, "trailHeading");
        auto *recalc = get<QPushButton>(w, "recalculateTrack");
        auto *g5 = get<QCheckBox>(w, "general_tracktype_grade5");
        auto *s4 = get<QCheckBox>(w, "general_mtb:scale_4");
        QVERIFY(panel->isVisible() && panel->expanded());
        QCOMPARE(panel->findChildren<QCheckBox *>().size(), 33);
        QVERIFY(panel->findChildren<QCheckBox *>(QRegularExpression("^exception_")).isEmpty());
        QVERIFY(recalc->isVisible());
        QCOMPARE(w.size(), size);
        QVERIFY(g5->isVisible() && g5->isChecked());
        QTest::mouseClick(g5, Qt::LeftButton);
        QVERIFY(!g5->isChecked());
        QCOMPARE(w.draft().options.paths.excludedCount(), 1);
        auto pick = [&](QString name) {
            int index = combo->findData(name);
            QVERIFY(index >= 0);
            combo->setCurrentIndex(index);
            emit combo->activated(index);
        };
        auto original = w.current();
        pick("enduro");
        QCOMPARE(w.current(), original);
        QVERIFY(g5->isChecked());
        click(w, "traceTools");
        ready(w);
        panel->reveal(TrailScale::Mtb);
        QVERIFY(s4->isVisible());
        QTest::mouseClick(s4, Qt::LeftButton);
        QVERIFY(!s4->isChecked());
        QTest::keyClick(w.canvas(), Qt::Key_F3, Qt::ShiftModifier);
        QCOMPARE(panel->mode(), "rando");
        QCOMPARE(get<QComboBox>(w, "deskProfile")->currentData().toString(), "rando");
        QVERIFY(s4->isChecked());
        QTest::keyClick(w.canvas(), Qt::Key_F7);
        QCOMPARE(panel->mode(), "enduro");
        QVERIFY(!s4->isChecked());
        QCOMPARE(panel->value().excludedCount(), 1);
        QTest::keyClick(w.canvas(), Qt::Key_F6);
        QVERIFY(!g5->isChecked() && s4->isChecked());
        click(w, "trailHeading");
        QVERIFY(!panel->expanded() && !g5->isVisible());
        QVERIFY(recalc->isVisible());
        w.canvas()->trailRulesRequested();
        QVERIFY(panel->expanded());
        QVERIFY(heading->isVisible());
        click(w, "showComparison");
        ready(w);
        auto *inspector = get<QWidget>(w, "editInspector");
        auto *history = get<QWidget>(w, "historyPanel");
        QVERIFY(inspector->isVisible() && history->isVisible() && panel->isVisible());
        QVERIFY(!inspector->geometry().intersects(panel->geometry()));
        QVERIFY(!history->geometry().intersects(panel->geometry()));
        for (int i = 0; i < trailScaleCount; i++) {
            panel->reveal(TrailScale(i));
            QCoreApplication::processEvents();
            int visible = 0;
            for (auto *check : panel->findChildren<QCheckBox *>()) {
                if (!check->isVisible())
                    continue;
                ++visible;
                QVERIFY2(panel->rect().contains(QRect(check->mapTo(panel, QPoint{}), check->size())),
                         qPrintable(check->objectName()));
            }
            QVERIFY(visible == 33 || visible == int(trailGroup(TrailScale(i)).levels.size()));
        }
        QCOMPARE(w.size(), size);
        QCOMPARE(w.current(), original);
    }
    void adaptationCore() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto source = sample("qt/boucle-foix");
        auto original = gpx(source);
        Options o{"enduro"};
        for (int level : {4, 5, 6, 7})
            o.paths.set(TrailScale::Tracks, level, TrailUse::Excluded);
        auto candidates = adaptTrack(maps, source, o);
        QVERIFY(!candidates.choices.empty());
        QCOMPARE(candidates.best(.5), size_t(0));
        QCOMPARE(candidates.best(2.), candidates.choices.size() - 1);
        double prev = -1, error = 1e30;
        for (int i = 0; i <= 150; ++i) {
            auto &trial = candidates.choices.at(candidates.best(.5 + i / 100.));
            double delta = std::abs(trial.track->length() - source.length());
            QVERIFY(delta + .001 >= prev);
            QVERIFY(trial.shapeError <= error + .001);
            prev = delta;
            error = trial.shapeError;
        }
        for (const auto &trial : candidates.choices) {
            const auto &t = *trial.track;
            QVERIFY(t.length() > source.length() * .5);
            QCOMPARE(t.points.front().geo, t.points.back().geo);
            QCOMPARE(t.mode, o.mode);
            QCOMPARE(t.activity, QString("motorcycling"));
            QVERIFY(!t.hasPrivateAccess() && !t.partialRouting);
            QVERIFY(std::isfinite(trial.shapeError));
            QVERIFY(!t.sections.empty());
            for (auto &leg : t.sections)
                QCOMPARE(o.paths.use(view(leg.tags)), TrailUse::General);
            auto exported = mobileGpx(t);
            QVERIFY(exported.contains("<osmand:profile>motorcycle</osmand:profile>"));
            auto check = importGpx(exported);
            QCOMPARE(check.mode, o.mode);
            QCOMPARE(check.activity, t.activity);
            QCOMPARE(check.marks, source.marks);
        }
        QCOMPARE(gpx(source), original);
        QVERIFY_EXCEPTION_THROWN(adaptTrack(empty, source, o), Error);
        QVERIFY_EXCEPTION_THROWN(adaptTrack(maps, source, o, [] { return true; }), Error);
        auto almost = simplifiedTrack(source);
        C cmd(C::Move, int(almost.points.size()) - 1);
        Geo p = almost.points.front().geo;
        p.lon += .00005;
        cmd.positions = {p};
        auto raw = editTrack(almost, cmd).track;
        auto rawCandidates = adaptTrack(maps, raw, Options{"rando"});
        QVERIFY(!rawCandidates.choices.empty());
        for (const auto &entry : rawCandidates.choices) {
            QVERIFY(entry.track->length() > source.length() * .35);
            QCOMPARE(entry.track->activity, QString("hiking"));
            auto copy = importGpx(mobileGpx(*entry.track));
            QCOMPARE(copy.mode, QString("rando"));
            QCOMPARE(copy.activity, QString("hiking"));
        }
    }
    void adaptInWindow() {
        if (!ariege)
            QSKIP("Ariège absente");
        Planner w(maps, false);
        w.resize(1600, 1200);
        w.show();
        auto source = sample("qt/boucle-foix");
        w.openTrack(source);
        ready(w);
        auto *panel = get<TrailPanel>(w, "allowedTrails");
        auto *slider = get<QSlider>(w, "shapeSlider");
        QTest::keyClick(w.canvas(), Qt::Key_F7);
        QCOMPARE(panel->mode(), "enduro");
        for (auto key : {"grade4", "grade5", "path", "bridleway"}) {
            auto *box = get<QCheckBox>(w, "general_tracktype_" + QString(key));
            QVERIFY(box->isVisible());
            QTest::mouseClick(box, Qt::LeftButton);
        }
        auto snap = gpx(*w.current());
        QTest::keyClick(w.canvas(), Qt::Key_R, Qt::ControlModifier | Qt::AltModifier);
        ready(w);
        QVERIFY2(slider->isVisible(), qPrintable(get<QLabel>(w, "traceHint")->text()));
        QVERIFY(get<QPushButton>(w, "traceAccept")->isVisible());
        QCOMPARE(gpx(*w.current()), snap);
        slider->setValue(-100);
        QCOMPARE(get<QLabel>(w, "shapeValue")->text(), "0,50");
        auto *choice = get<QComboBox>(w, "shapeVariants");
        QVERIFY(choice->isVisible());
        QVERIFY(choice->count() > 1);
        QCOMPARE(choice->currentIndex(), 0);
        emit choice->activated(choice->count() - 1);
        QCOMPARE(get<QLabel>(w, "shapeValue")->text(), "Choix manuel");
        QCOMPARE(choice->currentIndex(), choice->count() - 1);
        QCOMPARE(gpx(*w.current()), snap);
        slider->setValue(-99);
        slider->setValue(-100);
        QCOMPARE(choice->currentIndex(), 0);
        QTemporaryDir tmp;
        w.saveProjectFile(tmp.filePath("traces.orqt"));
        auto small = readProject(tmp.filePath("traces.orqt"));
        QVERIFY(small.preview);
        slider->setValue(100);
        QCOMPARE(get<QLabel>(w, "shapeValue")->text(), "2,00");
        QCOMPARE(gpx(*w.current()), snap);
        click(w, "traceVariant");
        ready(w);
        QVERIFY(!slider->isVisible());
        QCOMPARE(w.historyState().documentCount(), 2);
        QCOMPARE(w.current()->mode, "enduro");
        QCOMPARE(w.draft().options.mode, "enduro");
        QCOMPARE(w.draft().options.paths.excludedCount(), 4);
        QCOMPARE(w.current()->activity, "motorcycling");
        QVERIFY(std::abs(w.current()->length() - source.length()) + .01 >=
                std::abs(small.preview->track->length() - source.length()));
        QTest::keyClick(w.canvas(), Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), snap);
        QTest::keyClick(w.canvas(), Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(w.current()->mode, "enduro");
    }
    void conversionWithParts() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto a = sample("qt/boucle-foix");
        auto t = editTrack(a, C(C::SplitAfter, 345)).track;
        C mark(C::AddMark);
        mark.mark.point = Geo{42.95, 1.610};
        mark.mark.name = "Pause";
        mark.mark.category = "Eau";
        t = editTrack(t, mark).track;
        auto raw = gpx(t);
        Options profile{"rando"};
        auto variants = adaptTrack(maps, t, profile);
        for (const auto &trial : variants.choices) {
            auto &out = *trial.track;
            QCOMPARE(out.marks, t.marks);
            QCOMPARE(traceParts(out).size(), 2);
            QCOMPARE(out.mode, profile.mode);
            QCOMPARE(out.activity, QString("hiking"));
            for (auto &seg : out.sections)
                QVERIFY(!out.points[seg.to].newPart);
            for (auto part : traceParts(t)) {
                QVERIFY(trial.oldToNew.at(part.first) >= 0);
                QVERIFY(trial.oldToNew.at(part.last) > trial.oldToNew.at(part.first));
            }
            auto decoded = importGpx(mobileGpx(out));
            QCOMPARE(decoded.marks, t.marks);
            QCOMPARE(traceParts(decoded).size(), 2);
            QCOMPARE(decoded.mode, profile.mode);
            QVERIFY(!decoded.partialRouting);
        }
        QCOMPARE(gpx(t), raw);
        QTemporaryDir tmp;
        Planner w(empty, false);
        edit(w, t);
        click(w, "recalculateTrack");
        QCOMPARE(gpx(*w.current()), raw);
        QVERIFY(!get<QSlider>(w, "shapeSlider")->isVisible());
        QCOMPARE(w.historyState().cursor(), 0);
    }
    void rulesForEveryTool() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto src = sample("vtt-ariege");
        auto t = sample("qt/boucle-foix");
        Options o{"vtt"};
        // Une exclusion manuelle et une classe décochée sont cumulatives.
        auto way = nearestWay(*maps, src.points[195].geo, 20.);
        QVERIFY(way);
        o.avoidedWays.insert(way->id);
        o.paths.set(TrailScale::Tracks, 5, TrailUse::Excluded);
        auto allowed = [&](const Track &r) {
            bool routed = false;
            for (const auto &s : r.sections) {
                if (s.straight || view(s.tags).has("highway", "unmatched"))
                    continue;
                routed = true;
                QCOMPARE(o.paths.use(view(s.tags)), TrailUse::General);
                QVERIFY(!o.avoidedWays.contains(s.id));
            }
            QVERIFY(routed);
        };
        SectionOptions config;
        config.profile = o;
        auto start = src.points.front().geo, finish = src.points.back().geo;
        auto ref = route(*maps, {start, finish}, o);
        allowed(ref);
        auto path = routeBetween(maps, src, 0, int(src.points.size()) - 1, config);
        allowed(*path.detour);
        auto draw = drawSection(maps, nullptr, 0, C::NewPart, {start, finish}, config);
        allowed(draw.track);
        auto raw = simplifiedTrack(src);
        config.attach = true;
        auto attached = routeBetween(maps, raw, 0, int(raw.points.size()) - 1, config);
        allowed(*attached.detour);
        config.attach = false;
        auto shortcut = routeRanges(maps, t, {{409, 696}}, config, true);
        allowed(*shortcut.detour);
        for (auto &x : adaptTrack(maps, src, o).choices)
            allowed(*x.track);
    }
    void importPreviousSettings() {
        QTemporaryDir tmp;
        const auto initial = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const auto rollback =
            qScopeGuard([&] { QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, initial); });
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
        QVERIFY(settings.fileName().startsWith(tmp.path() + "/"));
        settings.setValue("chemins/enduro", QStringList{"tracktype/grade4/drag", "tracktype/grade5/off"});
        settings.sync();
        Planner w(empty, true);
        w.resize(1600, 1200);
        w.show();
        w.openTrack(sample());
        ready(w);
        auto *m = w.canvas();
        auto *pane = get<TrailPanel>(w, "allowedTrails");
        QTest::keyClick(m, Qt::Key_F7);
        QCOMPARE(pane->mode(), "enduro");
        QCOMPARE(pane->value().excludedCount(), 2);
        auto *g4 = get<QCheckBox>(w, "general_tracktype_grade4");
        QVERIFY(!g4->isChecked());
        auto *g5 = get<QCheckBox>(w, "general_tracktype_grade5");
        QVERIFY(!g5->isChecked());
        QTest::mouseClick(g4, Qt::LeftButton);
        settings.sync();
        QCOMPARE(settings.value("chemins/enduro").toStringList(), QStringList{"tracktype/grade5/off"});
        auto orig = gpx(*w.current());
        QTest::keyClick(m, Qt::Key_F6);
        QCOMPARE(pane->value().excludedCount(), 0);
        QTest::keyClick(m, Qt::Key_F7);
        QCOMPARE(pane->value().excludedCount(), 1);
        QCOMPARE(w.draft().options.paths, pane->value());
        QCOMPARE(gpx(*w.current()), orig);
        QTest::keyClick(m, Qt::Key_T, Qt::ControlModifier);
        QTest::keyClick(m, Qt::Key_F3, Qt::ShiftModifier);
        QCOMPARE(pane->mode(), "rando");
        QCOMPARE(pane->value().excludedCount(), 0);
        QTest::mouseClick(g4, Qt::LeftButton);
        QTest::keyClick(m, Qt::Key_F7);
        QVERIFY(g4->isChecked() && !g5->isChecked());
        settings.sync();
        QCOMPARE(settings.value("chemins/rando").toStringList(), QStringList{"tracktype/grade4/off"});
    }
    void workshopLayout_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("1600x1200") << QSize(1600, 1200);
        QTest::newRow("4K-145") << QSize(2649, 1490);
        QTest::newRow("4K-100") << QSize(3840, 2160);
    }
    void workshopLayout() {
        QFETCH(QSize, size);
        Planner w(empty, false);
        edit(w, branches());
        w.resize(size);
        ready(w);
        click(w, "showComparison");
        click(w, "createVariant");
        ready(w);
        QCOMPARE(w.size(), size);
        for (auto id : {"projects", "terrainButton", "traceColor", "showComparison", "desk_shorten",
                        "rectMode", "desk_clipboard", "traceRows", "comparisonTable", "historyTree"}) {
            auto *item = get<QWidget>(w, id);
            QVERIFY2(item->isVisible(), id);
            QVERIFY2(w.rect().contains(QRect(item->mapTo(&w, QPoint{}), item->size())), id);
        }
        auto *table = get<QTreeWidget>(w, "comparisonTable");
        QCOMPARE(table->topLevelItemCount(), 2);
        QCOMPARE(table->horizontalScrollBar()->maximum(), 0);
        QVERIFY(w.canvas()->width() > size.width() / 2);
        QVERIFY(w.canvas()->height() > size.height() / 2);
    }
};
QTEST_MAIN(WorkshopTests)
#include "testworkshop.moc"
