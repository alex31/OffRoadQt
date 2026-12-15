// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "roadbook.h"
#include "style.h"
#include "traceanalysis.h"
#include "tracepanel.h"
#include "trackrouting.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QListView>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
using namespace offroad;
namespace {
using C = TraceCommand;
QByteArray read(QString file) {
    QFile f(std::move(file));
    if (!f.open(QFile::ReadOnly))
        throw Error(f.errorString());
    return f.readAll();
}
Track foix() {
    return importGpx(read(TEST_ROOT "/demonstration/vtt-ariege.gpx"));
}
Track loop() {
    return importGpx(read(TEST_ROOT "/demonstration/qt/boucle-foix.gpx"));
}
Track rawTrace(int count = 24) {
    QByteArray data =
        "<gpx xmlns:ext='urn:demo' version='1.1' creator='Test'><metadata><name>Test</name><bounds "
        "minlat='1' maxlat='55' minlon='1' maxlon='2'/></metadata><wpt lat='43.02' "
        "lon='1.1'><name>Refuge</name><extensions><ext:data>conservé</ext:data></extensions></"
        "wpt><trk><name>Trace</name><trkseg>";
    for (int i = 0; i < count; ++i) {
        data += "<trkpt lat='" + QByteArray::number(42.90 + i * .001, 'f', 7) + "' lon='1.6'><ele>" +
                QByteArray::number(i + 200) +
                "</ele><time>2026-03-10T12:" + QByteArray::number(i % 60).rightJustified(2, '0') +
                ":00Z</time>";
        if (i == 6)
            data += "<name>Col</name>";
        data += "<hdop>" + QByteArray::number(i == 9 ? 8 : 1) + "</hdop><extensions><ext:p>" +
                QByteArray::number(i) + "</ext:p></extensions></trkpt>";
    }
    data += "<extensions><ext:part>maintenu</ext:part></extensions></trkseg></trk></gpx>";
    return importGpx(data);
}
void coherent(const Track &track) {
    auto t = importGpx(gpx(track));
    QCOMPARE(t.points.size(), track.points.size());
    QCOMPARE(t.sections.size(), track.sections.size());
    QCOMPARE(t.stops, track.stops);
    QCOMPARE(t.marks, track.marks);
    for (auto part : traceParts(t)) {
        int next = part.first;
        bool routed = false;
        for (auto &leg : t.sections) {
            if (leg.from < part.first || leg.from > part.last)
                continue;
            routed = true;
            QCOMPARE(leg.from, next);
            QVERIFY(leg.to <= part.last);
            next = leg.to;
            if (next + 1 < part.last && std::find(t.stops.begin(), t.stops.end(), next + 1) != t.stops.end())
                ++next;
        }
        if (routed)
            QCOMPARE(next, part.last);
    }
}
Snapshot initial(const Track &t) {
    auto base = std::make_shared<const Track>(t);
    return {tracePlan(t), base, {}, "source.gpx", true};
}
void record(EditHistory &h, C cmd) {
    auto &before = h.current().state;
    auto r = editTrack(*before.track, cmd);
    auto next = afterTraceChange(before, std::make_shared<const Track>(std::move(r.track)), r.oldToNew);
    h.recordChange(next, "Test", {}, std::make_shared<const C>(std::move(cmd)));
}
QPushButton *buttonOf(Planner &w, QString name) {
    auto *button = w.findChild<QPushButton *>(name);
    if (!button)
        throw Error(name);
    return button;
}
void click(Planner &w, QString name) {
    auto *button = buttonOf(w, name);
    QVERIFY2(button->isVisible() && button->isEnabled(), qPrintable(name));
    QTest::mouseClick(button, Qt::LeftButton);
}
void trigger(Planner &w, QString name) {
    QPointer<QMenu> menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QVERIFY(menu);
    QPointer<QAction> a = menu->findChild<QAction *>(name);
    QVERIFY2(a && a->isEnabled(), qPrintable(name));
    QTest::qWait(35);
    QVERIFY2(menu && menu->isVisible() && a, "Le gestionnaire de fenêtres a fermé le menu avant le clic.");
    QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(a).center());
    w.activateWindow();
    QTRY_VERIFY(w.isActiveWindow());
}
} // namespace

class EditorTests : public QObject {
    Q_OBJECT
    Maps atlas;
    bool ariege = false;
  private slots:
    void initTestCase() {
        applyStyle();
        auto files = Atlas::defaultFiles();
        for (auto &file : files)
            if (file.contains("occitania_ariege_"))
                ariege = true;
        atlas = std::make_shared<const Atlas>(files);
    }
    void geometry() {
        auto source = rawTrace();
        auto bytes = gpx(source);
        C cmd(C::InsertBefore, 3);
        cmd.positions = {{42.901, -1.2}, {42.902, -1.2}};
        auto edit = editTrack(source, cmd);
        QCOMPARE(edit.selected, 4);
        QCOMPARE(edit.track.points[3].geo, cmd.positions[0]);
        QCOMPARE(edit.track.points[4].geo, cmd.positions[1]);
        QCOMPARE(edit.oldToNew[3], 5);
        QCOMPARE(gpx(edit.track).count("<time>"), 24);
        QVERIFY(gpx(edit.track).contains("<ext:part>maintenu</ext:part>"));
        QCOMPARE(edit.track.marks, source.marks);
        C move(C::Move, 4);
        move.positions = {{42.901, -2.}};
        auto changed = editTrack(edit.track, move);
        QCOMPARE(changed.track.points[4].geo, move.positions[0]);
        auto order = editTrack(changed.track, C(C::Reorder, 4, 10));
        QCOMPARE(order.track.points[10].geo, move.positions[0]);
        auto removed = editTrack(order.track, C(C::Remove, 3, 11));
        QCOMPARE(removed.affected, 9);
        QCOMPARE(removed.track.points.size(), size_t(17));
        QCOMPARE(gpx(source), bytes);
        QVERIFY_EXCEPTION_THROWN(editTrack(source, C(C::Remove, 0, 23)), Error);
        QVERIFY_EXCEPTION_THROWN(editTrack(source, C(C::Reverse), [] { return true; }), Error);
        coherent(removed.track);
    }
    void parts() {
        auto source = foix();
        auto first = editTrack(source, C(C::SplitAfter, 201)).track;
        auto second = editTrack(source, C(C::SplitBefore, 202)).track;
        QCOMPARE(gpx(first), gpx(second));
        QCOMPARE(traceParts(first).size(), size_t(2));
        QCOMPARE(partAt(first, 203).first, 202);
        QCOMPARE(first.points[201].metres, first.points[202].metres);
        QVERIFY(first.points[202].newPart);
        coherent(first);
        auto combined = editTrack(first, C(C::Join, 201)).track;
        QCOMPARE(combined.length(), source.length());
        QCOMPARE(traceParts(combined).size(), size_t(1));
        QVERIFY(combined.partialRouting);
        coherent(combined);
        auto reverse = editTrack(first, C(C::ReversePart, 202)).track;
        QCOMPARE(reverse.points[0].geo, first.points[0].geo);
        QCOMPARE(reverse.points[202].geo, first.points.back().geo);
        coherent(reverse);
        auto swapped = editTrack(reverse, C(C::ReorderPart, 202, 0)).track;
        QCOMPARE(swapped.points.front().geo, first.points.back().geo);
        QCOMPARE(traceParts(swapped).size(), size_t(2));
        coherent(swapped);
        auto rest = editTrack(swapped, C(C::RemovePart, 0)).track;
        QCOMPARE(rest.points.size(), size_t(202));
        QCOMPARE(rest.points.front().geo, source.points.front().geo);
        coherent(rest);
        QVERIFY_EXCEPTION_THROWN(editTrack(first, C(C::SplitAfter, 201)), Error);
        QVERIFY_EXCEPTION_THROWN(editTrack(first, C(C::Reorder, 0, 500)), Error);
        QVERIFY_EXCEPTION_THROWN(editTrack(rest, C(C::RemovePart)), Error);
    }
    void loopsAndTrimming() {
        auto t = loop();
        auto from = editTrack(t, C(C::TrimBefore, 145)).track;
        QCOMPARE(from.points.front().geo, t.points[145].geo);
        QCOMPARE(from.points.size(), t.points.size() - 145);
        coherent(from);
        auto to = editTrack(t, C(C::TrimAfter, 640)).track;
        QCOMPARE(to.points.size(), size_t(641));
        coherent(to);
        auto switched = editTrack(t, C(C::SetStart, 104)).track;
        QCOMPARE(switched.points.front().geo, t.points[104].geo);
        QCOMPARE(switched.points.front().geo, switched.points.back().geo);
        QVERIFY(std::abs(switched.length() - t.length()) < 2);
        coherent(switched);
        auto reverse = editTrack(t, C(C::Reverse)).track;
        QCOMPARE(t.points.size(), reverse.points.size());
        for (size_t i = 0; i < t.points.size(); ++i)
            QCOMPARE(t.points[i].geo, reverse.points[t.points.size() - 1 - i].geo);
        coherent(reverse);
        auto closed = editTrack(to, C(C::CloseLoop)).track;
        QCOMPARE(closed.points.front().geo, closed.points.back().geo);
        coherent(closed);
    }
    void freeMarks() {
        auto t = rawTrace();
        QCOMPARE(t.marks.size(), size_t(1));
        C add(C::AddMark);
        add.mark.point = {43.22, 1.601};
        add.mark.category = "Points d'eau";
        add.mark.name = "Source & abri";
        add.mark.description = "Sur la gauche";
        add.mark.color = "#008080";
        add.mark.icon = "drinking_water";
        add.mark.comment = "En été";
        auto next = editTrack(t, add).track;
        QCOMPARE(next.marks.size(), size_t(2));
        QCOMPARE(next.marks.back(), add.mark);
        QCOMPARE(next.length(), t.length());
        auto changed = add;
        changed.type = C::ChangeMark;
        changed.point = 1;
        changed.mark.name = "Fontaine";
        next = editTrack(next, changed).track;
        QCOMPARE(next.marks[1].name, changed.mark.name);
        changed.type = C::MoveMark;
        changed.mark.point.lat += .003;
        next = editTrack(next, changed).track;
        QCOMPARE(next.marks[1].point, changed.mark.point);
        next = editTrack(next, C(C::RemoveMark, 1)).track;
        QCOMPARE(next.marks, t.marks);
        QVERIFY(gpx(next).contains("<ext:data>conservé</ext:data>"));
        C rename(C::Rename);
        rename.name = "La boucle";
        rename.activity = "cycling";
        rename.description = "Itinéraire d’hiver";
        auto renamed = editTrack(next, rename).track;
        QCOMPARE(renamed.name, rename.name);
        QCOMPARE(renamed.activity, rename.activity);
        QCOMPARE(renamed.description, rename.description);
    }
    void combinedFiles() {
        auto t = foix();
        C append(C::Append);
        append.other = std::make_shared<const Track>(rawTrace());
        auto combined = editTrack(t, append).track;
        QCOMPARE(traceParts(combined).size(), size_t(2));
        QCOMPARE(combined.points.size(), t.points.size() + append.other->points.size());
        QCOMPARE(combined.marks, append.other->marks);
        QCOMPARE(combined.sections.size(), t.sections.size());
        QVERIFY(std::abs(combined.length() - t.length() - append.other->length()) < .01);
        coherent(combined);
        auto simple = simplifiedTrack(combined);
        QCOMPARE(simple.marks, combined.marks);
        QCOMPARE(simple.points.size(), combined.points.size());
        QVERIFY(simple.sections.empty());
        QVERIFY(!gpx(simple).contains("<rte>"));
        QCOMPARE(gpx(simple).count("<time>"), 24);
        auto joined = editTrack(combined, C(C::Join)).track;
        QVERIFY(gpx(joined).contains("ext:p"));
        coherent(joined);
    }
    void gpsFilter() {
        auto t = rawTrace();
        C cmd(C::Filter, -1);
        cmd.filter.maxHdop = 3.;
        auto cut = editTrack(t, cmd);
        QCOMPARE(cut.affected, 1);
        QCOMPARE(cut.oldToNew[9], -1);
        QCOMPARE(cut.oldToNew[10], 9);
        cmd.filter.spacing = 300;
        cmd.filter.minHeight = 206;
        cmd.filter.maxHeight = 220;
        auto smooth = editTrack(t, cmd);
        QVERIFY(smooth.affected > 10);
        QVERIFY(smooth.oldToNew[6] >= 0);
        QCOMPARE(smooth.track.points.front().geo, t.points.front().geo);
        QCOMPARE(smooth.track.points.back().geo, t.points.back().geo);
        QCOMPARE(smooth.track.marks, t.marks);
        cmd.filter.minKmh = 40;
        auto few = editTrack(t, cmd);
        QCOMPARE(few.track.points.size(), size_t(3));
        cmd.filter.keepEnds = false;
        QVERIFY_EXCEPTION_THROWN(editTrack(t, cmd), Error);
        cmd.filter.keepNamed = false;
        cmd.filter.maxHeight = 150;
        QVERIFY_EXCEPTION_THROWN(editTrack(t, cmd), Error);
    }
    void rangeFilter() {
        auto source = rawTrace();
        C filter(C::Filter, 7, 11);
        filter.filter.minHeight = 1000.;
        auto edited = editTrack(source, filter);
        QCOMPARE(edited.affected, 3);
        for (int i = 0; i < 24; ++i) {
            auto newIndex = edited.oldToNew[i];
            if (i > 7 && i < 11) {
                QCOMPARE(newIndex, -1);
                continue;
            }
            QVERIFY(newIndex >= 0);
            QCOMPARE(edited.track.points[newIndex].geo, source.points[i].geo);
            QCOMPARE(edited.track.points[newIndex].timeMs, source.points[i].timeMs);
        }
        QCOMPARE(edited.track.marks, source.marks);
        auto split = editTrack(source, C(C::SplitAfter, 9)).track;
        QVERIFY_EXCEPTION_THROWN(editTrack(split, filter), Error);
        EditHistory h(0);
        h.open(initial(source), "GPX");
        C c(C::InsertAfter, 2);
        c.positions = {{42.991, 1.66}};
        record(h, c);
        ++filter.point;
        ++filter.target;
        record(h, filter);
        QCOMPARE(h.affected(1), (QSet<int>{1}));
        h.erase(1);
        QCOMPARE(gpx(*h.current().state.track), gpx(edited.track));
    }
    void rangeListClick() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto source = rawTrace();
        w.openTrack(source);
        click(w, "traceTools");
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready() && w.isActiveWindow(), 10000);
        auto *list = w.findChild<QListView *>("traceRows");
        auto *a = w.findChild<QSpinBox *>("deskFirst"), *b = w.findChild<QSpinBox *>("deskLast");
        auto row = [&](int n) { return list->visualRect(list->model()->index(n - 1, 0)).center(); };
        auto select = [&] {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, row(4));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ShiftModifier, row(10));
            QCOMPARE(list->selectionModel()->selectedIndexes().size(), 7);
            QCOMPARE(a->value(), 4);
            QCOMPARE(b->value(), 10);
        };
        select();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, row(10));
        QCOMPARE(list->selectionModel()->selectedIndexes().size(), 1);
        QCOMPARE(a->value(), 10);
        QCOMPARE(b->value(), 10);
        QTest::keyClick(list, Qt::Key_Delete);
        QCOMPARE(w.current()->points.size(), source.points.size() - 1);
        QVERIFY(list->hasFocus());
        QTest::keyClick(list, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(source));
        select();
        QTest::mouseClick(list->viewport(), Qt::RightButton, {}, row(7));
        QCOMPARE(list->selectionModel()->selectedIndexes().size(), 7);
        QCOMPARE(a->value(), 4);
        QCOMPARE(b->value(), 10);
        list->customContextMenuRequested(row(7));
        bool scoped = false;
        QTimer::singleShot(135, &w, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            auto *s = d->findChild<QComboBox *>("filterScope");
            scoped = s && s->currentText().contains("4 à 10");
            if (scoped) {
                d->findChild<QCheckBox *>("minHeightEnabled")->click();
                d->findChild<QDoubleSpinBox *>("minHeight")->setValue(1000.);
                d->accept();
            } else
                d->reject();
        });
        trigger(w, "filterRange");
        QVERIFY(scoped);
        click(w, "traceAccept");
        // Sur les cinq points intérieurs, le col nommé est conservé.
        QCOMPARE(w.current()->points.size(), source.points.size() - 4);
        QCOMPARE(w.current()->points[4].geo, source.points[6].geo);
        QCOMPARE(w.current()->points[5].geo, source.points[9].geo);
    }
    void independentPoints() {
        EditHistory h(0);
        auto raw = rawTrace();
        h.open(initial(raw), "GPX");
        C c(C::InsertAfter, 5);
        c.positions = {{42.991, 1.66}};
        record(h, c);
        C move(C::Move, 20);
        move.positions = {{42.94, 1.73}};
        record(h, move);
        C again(C::Move, 6);
        again.positions = {{42.9, 1.71}};
        record(h, again);
        QCOMPARE(h.affected(1), (QSet<int>{1, 3}));
        auto original = gpx(*h.current().state.track);
        h.erase(1);
        QCOMPARE(h.current().id, 2);
        move.point = 19;
        QCOMPARE(gpx(*h.current().state.track), gpx(editTrack(raw, move).track));
        h.move(true);
        QCOMPARE(gpx(*h.current().state.track), original);
        h.jump(0);
        h.jump(3);
        QCOMPARE(gpx(*h.current().state.track), original);
    }
    void independentMarks() {
        EditHistory h(0);
        auto raw = rawTrace();
        h.open(initial(raw), "GPX");
        C a(C::AddMark);
        a.mark.name = "Eau";
        a.mark.point = {43., 1.62};
        record(h, a);
        C vertex(C::Move, 7);
        vertex.positions = {{43.01, 1.68}};
        record(h, vertex);
        auto other = a;
        other.mark.name = "Pic";
        record(h, other);
        C rename(C::ChangeMark, 1);
        rename.mark = a.mark;
        rename.mark.name = "Fontaine";
        record(h, rename);
        record(h, C(C::SplitAfter, 12));
        QCOMPARE(h.affected(1), (QSet<int>{1, 4}));
        QCOMPARE(h.affected(2), (QSet<int>{2, 5}));
        auto full = gpx(*h.current().state.track);
        h.erase(1);
        auto &after = *h.current().state.track;
        QCOMPARE(traceParts(after).size(), size_t(2));
        QCOMPARE(after.marks.size(), size_t(2));
        QCOMPARE(after.marks.back(), other.mark);
        QCOMPARE(after.points[7].geo, vertex.positions.front());
        h.move(true);
        QCOMPARE(gpx(*h.current().state.track), full);
        h.erase(2);
        QCOMPARE(h.current().state.track->marks.size(), size_t(3));
        QCOMPARE(h.current().state.track->marks[1].name, rename.mark.name);
        QCOMPARE(traceParts(*h.current().state.track).size(), size_t(1));
    }
    void routeSection() {
        auto base = foix();
        SectionOptions config;
        config.direct = true;
        auto direct = routeBetween(atlas, base, 115, 215, config);
        QCOMPARE(direct.change.track.points.size(), base.points.size() - 99);
        QCOMPARE(direct.change.track.points[115].geo, base.points[115].geo);
        QCOMPARE(direct.change.track.points[116].geo, base.points[215].geo);
        QVERIFY(direct.change.track.partialRouting);
        coherent(direct.change.track);
        if (!ariege)
            QSKIP("Ariège absente");
        config.direct = false;
        config.profile.avoidFords = true;
        auto route = routeBetween(atlas, base, 115, 215, config);
        QCOMPARE(route.change.track.fords, 2);
        coherent(route.change.track);
        auto restored = routeBetween(atlas, direct.change.track, 115, 116, config);
        QVERIFY(restored.change.track.points.size() > direct.change.track.points.size());
        QCOMPARE(restored.change.track.fords, 2);
        coherent(restored.change.track);
    }
    void attach() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto t = foix();
        auto plain = simplifiedTrack(t);
        SectionOptions cfg;
        cfg.attach = true;
        auto result = routeBetween(atlas, plain, -1, -1, cfg);
        QVERIFY(result.attached > 11000.);
        QVERIFY(result.unmatched < 10);
        QCOMPARE(result.change.track.points.front().geo, t.points.front().geo);
        QCOMPARE(result.change.track.points.back().geo, t.points.back().geo);
        QVERIFY(!result.change.track.sections.empty());
        coherent(result.change.track);
        auto split = editTrack(t, C(C::SplitAfter, 220)).track;
        auto both = routeBetween(atlas, split, -1, -1, cfg);
        auto parts = traceParts(both.change.track);
        QCOMPARE(parts.size(), size_t(2));
        QCOMPARE(both.change.track.points[parts[1].first].geo, split.points[221].geo);
        coherent(both.change.track);
        QVERIFY_EXCEPTION_THROWN(routeBetween(atlas, t, -1, -1, cfg, [] { return true; }), Error);
    }
    void vertexWindow() {
        Planner w(atlas, false);
        w.resize(1360, 890);
        w.show();
        auto source = foix();
        w.openTrack(source);
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        auto *list = w.findChild<QListView *>("traceRows");
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        QVERIFY(list && list->isVisible() && tabs);
        QCOMPARE(list->model()->rowCount(), 543);
        list->setCurrentIndex(list->model()->index(195, 0));
        m->locate(source.points[195].geo, 17);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        const auto camera = m->view();
        auto start = camera.screen(project(source.points[195].geo)).toPoint();
        auto to = start + QPoint(36, -44);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, to, 10);
        QTest::mouseRelease(m, Qt::LeftButton, {}, to);
        QCOMPARE(m->view().center, camera.center);
        QVERIFY(distance(w.current()->points[195].geo, unproject(camera.worldPoint(to))) < 1.);
        QCOMPARE(w.current()->points[194].geo, source.points[194].geo);
        QCOMPARE(w.current()->points[196].geo, source.points[196].geo);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(source));
        list->setCurrentIndex(list->model()->index(201, 0));
        click(w, "traceContext");
        trigger(w, "splitAfter");
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
        QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(1).center());
        QCOMPARE(list->model()->rowCount(), 2);
        click(w, "traceSecond");
        QVERIFY(buttonOf(w, "traceAccept")->isVisible());
        click(w, "traceCancel");
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
        click(w, "traceSecond");
        click(w, "traceAccept");
        QCOMPARE(traceParts(*w.current()).size(), size_t(1));
        click(w, "traceClose");
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
    }
    void controlProfiles() {
        auto base = foix();
        auto a = traceSections(base);
        QCOMPARE(a.size(), size_t(1));
        QCOMPARE(a[0].mode, QString("vtt"));
        QCOMPARE(traceControls(base), (std::vector<int>{0, 542}));
        SectionOptions config;
        config.direct = true;
        auto shortcut = routeBetween(atlas, base, 115, 215, config).change.track;
        auto runs = traceSections(shortcut);
        QCOMPARE(runs.size(), size_t(3));
        QCOMPARE(runs[0].first, 0);
        QCOMPARE(runs[0].last, 115);
        QCOMPARE(runs[1].first, 115);
        QCOMPARE(runs[1].last, 116);
        QCOMPARE(runs[1].mode, QString());
        QCOMPARE(runs[2].mode, QString("vtt"));
        QCOMPARE(traceControls(shortcut), (std::vector<int>{0, 115, 116, 443}));
        auto cut = editTrack(shortcut, C(C::Extract, 115, 116)).track;
        QCOMPARE(cut.points.size(), size_t(2));
        coherent(cut);
        auto removed = editTrack(shortcut, C(C::RemoveSection, 115, 116)).track;
        QCOMPARE(traceParts(removed).size(), size_t(2));
        coherent(removed);
        auto reduced = editTrack(shortcut, C(C::Extract, 116, 443)).track;
        QCOMPARE(reduced.points.size(), size_t(328));
        coherent(reduced);
        auto l = loop();
        auto ctrl = traceControls(l);
        QCOMPARE(ctrl, l.stops);
        auto reversed = editTrack(l, C(C::Reverse)).track;
        QCOMPARE(traceControls(reversed).size(), ctrl.size());
    }
    void visitSequence() {
        auto t = directTrack({{43, 1}, {43, 1.3}, {43, 1.1}, {43, 1.2}, {43, 1.4}});
        auto order = visitOrder(t, {0, 1, 2, 3, 4});
        QCOMPARE(order, (std::vector<int>{0, 2, 3, 1, 4}));
        auto shorter = editTrack(t, C(C::ReorderRange, 0, 4)).track;
        QVERIFY(shorter.length() < t.length());
        QCOMPARE(t.points.front().geo, shorter.points.front().geo);
        QCOMPARE(t.points.back().geo, shorter.points.back().geo);
        QVERIFY_EXCEPTION_THROWN(editTrack(shorter, C(C::ReorderRange, 0, 4)), Error);
        QVERIFY_EXCEPTION_THROWN(visitOrder(t, {0, 1, 2, 3, 4}, [] { return true; }), Error);
    }
    void groups() {
        auto t = rawTrace();
        C add(C::AddMark);
        add.mark.name = "Source";
        add.mark.category = "Eau";
        add.mark.point = {43.21, 1.55};
        add.mark.comment = "En été";
        add.mark.address = "Rue de la mairie";
        add.mark.shape = "octagon";
        add.mark.hidden = true;
        t = editTrack(t, add).track;
        QCOMPARE(t.marks.back(), add.mark);
        add.mark.name = "Bassin";
        add.mark.point = {43.22, 1.55};
        t = editTrack(t, add).track;
        C sort(C::SortMarks, 0, 0);
        sort.group = "Eau";
        auto ordered = editTrack(t, sort).track;
        QCOMPARE(ordered.marks[0], t.marks[0]);
        QCOMPARE(ordered.marks[1].name, add.mark.name);
        C rename(C::GroupMarks, 0, 1);
        rename.group = "Eau";
        rename.mark.category = "Ravitaillement";
        rename.mark.color = "#d76518";
        rename.mark.icon = "drinking_water";
        rename.mark.shape = "square";
        auto changed = editTrack(ordered, rename).track;
        for (int i : {1, 2}) {
            QCOMPARE(changed.marks[i].category, rename.mark.category);
            QCOMPARE(changed.marks[i].shape, rename.mark.shape);
            QCOMPARE(changed.marks[i].color, rename.mark.color);
            QCOMPARE(changed.marks[i].address, add.mark.address);
        }
        C clear(C::ClearMarks);
        clear.group = rename.mark.category;
        auto one = editTrack(changed, clear).track;
        QCOMPARE(one.marks.size(), size_t(1));
        QCOMPARE(one.marks.front(), t.marks.front());
        QVERIFY(editTrack(one, C(C::ClearMarks)).track.marks.empty());
    }
    void measurements() {
        auto t = rawTrace();
        auto h = elevationProfile(t);
        auto stats = analyze(t, h);
        QVERIFY(std::abs(stats.meanAltitude - 211.5) < .1);
        QVERIFY(std::abs(stats.slope[10] - .9) < .02);
        QVERIFY(std::abs(stats.speed[2] - 6.67) < .1);
        QCOMPARE(stats.roads.value("Inconnu"), t.length());
        auto part = editTrack(t, C(C::SplitAfter, 12)).track;
        auto split = analyze(part, elevationProfile(part));
        QVERIFY(!std::isfinite(split.speed[13]));
        t.points[4].height = missing;
        auto gaps = analyze(t, elevationProfile(t));
        QVERIFY(!std::isfinite(gaps.slope[4]));
        C fill(C::FillAltitude);
        fill.heights = h.heights;
        auto original = importGpx("<gpx><trk><trkseg><trkpt lat='43' lon='1'/><trkpt lat='43.02' "
                                  "lon='1'><ele>23</ele></trkpt></trkseg></trk></gpx>");
        fill.heights = {312.5, 50};
        auto complete = editTrack(original, fill);
        QCOMPARE(complete.affected, 1);
        QCOMPARE(complete.track.points.front().height, 312.5);
        QCOMPARE(complete.track.points.back().height, 23.);
        QVERIFY(!std::isfinite(original.points.front().height));
        auto routed = foix();
        auto result = analyze(routed, elevationProfile(routed));
        QVERIFY(result.estimatedSpeed);
        for (auto *data : {&result.roads, &result.surfaces, &result.smoothness}) {
            double total = 0;
            for (double n : data->values())
                total += n;
            QVERIFY(std::abs(total - routed.length()) < .01);
        }
    }
    void directAndRoutedDraw() {
        SectionOptions line;
        line.direct = true;
        auto blank = drawSection(atlas, nullptr, 0, C::NewPart, {{43, 1}, {43, 1.1}}, line);
        QCOMPARE(blank.track.points.size(), size_t(2));
        auto added = drawSection(atlas, &blank.track, 0, C::NewPart, {{44, 1}, {44, 1.1}}, line);
        QCOMPARE(added.track.points.size(), size_t(4));
        QCOMPARE(traceParts(added.track).size(), size_t(2));
        if (!ariege)
            QSKIP("Ariège absente");
        auto t = foix();
        SectionOptions vtt;
        auto routed = drawSection(atlas, nullptr, 0, C::NewPart, {t.points[0].geo, t.points[153].geo}, vtt);
        QVERIFY(!routed.track.sections.empty());
        auto extension =
            drawSection(atlas, &t, int(t.points.size()) - 1, C::InsertAfter, {t.points[410].geo}, vtt);
        QCOMPARE(extension.track.points.front().geo, t.points.front().geo);
        QVERIFY(extension.track.points.size() > t.points.size());
        QCOMPARE(extension.track.points[542].geo, t.points[542].geo);
        coherent(extension.track);
        auto before = drawSection(atlas, &t, 0, C::InsertBefore, {t.points[100].geo}, vtt);
        QCOMPARE(before.track.points.back().geo, t.points.back().geo);
        QVERIFY(before.track.points.size() > t.points.size());
        coherent(before.track);
        auto appended =
            drawSection(atlas, &blank.track, 0, C::NewPart, {t.points[115].geo, t.points[215].geo}, vtt);
        QCOMPARE(traceParts(appended.track).size(), size_t(2));
        coherent(appended.track);
    }
    void createWindow() {
        Planner w(atlas, false);
        w.resize(900, 600);
        w.show();
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        click(w, "traceTools");
        QVERIFY(!w.current());
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(130, 138));
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(176, 207));
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(255, 266));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(&w, Qt::Key_Y, Qt::ControlModifier);
        click(w, "traceAccept");
        QVERIFY(w.current());
        QCOMPARE(w.current()->points.size(), size_t(3));
        auto original = w.current();
        auto *list = w.findChild<QListView *>("traceRows");
        list->setCurrentIndex(list->model()->index(1, 0));
        click(w, "traceSecond");
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(200, 218));
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(222, 221));
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(5));
        QCOMPARE(w.current()->points[4].geo, original->points.back().geo);
        QCOMPARE(w.current()->points[1].geo, original->points[1].geo);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), original);
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        tabs->setCurrentIndex(1);
        click(w, "traceFirst");
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(325, 150));
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(385, 184));
        click(w, "traceAccept");
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
        click(w, "traceUp");
        QCOMPARE(traceParts(*w.current()).front().count(), 2);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(traceParts(*w.current()).front().count(), 3);
        click(w, "traceClose");
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), original);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!w.current());
    }
    void markAndAnalyzeWindow() {
        Planner w(atlas, false);
        w.resize(1360, 820);
        w.show();
        w.openTrack(foix());
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        click(w, "traceTools");
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        tabs->setCurrentIndex(2);
        click(w, "traceFirst");
        bool edited = false;
        QTimer::singleShot(70, &w, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            if (d->objectName() != "markProperties") {
                d->close();
                return;
            }
            d->findChild<QLineEdit *>("markName")->setText("Col du test");
            d->findChild<QComboBox *>("markCategory")->setCurrentText("Cols");
            d->findChild<QComboBox *>("markShape")->setCurrentIndex(2);
            d->findChild<QLineEdit *>("markAddress")->setText("Foix");
            edited = true;
            d->accept();
        });
        QTest::mouseClick(m, Qt::LeftButton, {}, m->rect().center());
        QVERIFY(edited);
        QCOMPARE(w.current()->marks.size(), size_t(1));
        QCOMPARE(w.current()->marks[0].name, QString("Col du test"));
        QCOMPARE(w.current()->marks[0].category, QString("Cols"));
        QCOMPARE(w.current()->marks[0].shape, QString("square"));
        QCOMPARE(w.current()->marks[0].address, QString("Foix"));
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        auto start = m->rect().center(), to = start + QPoint(60, 40);
        QTest::mousePress(m, Qt::LeftButton, {}, start);
        QTest::mouseMove(m, to, 5);
        QTest::mouseRelease(m, Qt::LeftButton, {}, to);
        QVERIFY(distance(w.current()->marks.front().point, unproject(m->view().worldPoint(to))) < 1.);
        bool graph = false;
        QTimer::singleShot(70, &w, [&] {
            auto *d = QApplication::activeModalWidget();
            if (!d)
                return;
            auto *tabs = d->findChild<QTabBar *>("analysisTabs");
            if (!tabs) {
                d->close();
                return;
            }
            tabs->setCurrentIndex(1);
            d->findChild<QComboBox *>("analysisBreakdown")->setCurrentIndex(2);
            auto *plot = d->findChild<QWidget *>("tracePlot");
            graph = d->findChild<QTreeWidget *>("analysisTable")->topLevelItemCount() > 0;
            QTest::mouseClick(plot, Qt::LeftButton, {}, plot->rect().center());
        });
        click(w, "traceAnalysis");
        QVERIFY(graph);
        QCOMPARE(tabs->currentIndex(), 0);
        auto *list = w.findChild<QListView *>("traceRows");
        QVERIFY(list->currentIndex().row() > 0);
    }
    void fullRecalculationPreservesMarks() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto base = foix();
        C add(C::AddMark);
        add.mark.name = "Refuge";
        add.mark.category = "Étapes";
        add.mark.point = {42.95, 1.57};
        add.mark.color = "#4488aa";
        add.mark.address = "Foix";
        auto t = editTrack(base, add).track;
        C rename(C::Rename);
        rename.name = "Sortie du club";
        rename.description = "Parcours proposé";
        t = editTrack(t, rename).track;
        Planner w(atlas, false);
        w.show();
        w.openTrack(t, "base.gpx");
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        w.calculate();
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY2(w.lastError().isEmpty(), qPrintable(w.lastError()));
        QVERIFY(gpx(*w.current()) != gpx(t));
        auto reload = importGpx(gpx(*w.current()));
        QCOMPARE(reload.name, t.name);
        QCOMPARE(reload.description, t.description);
        QCOMPARE(reload.marks, t.marks);
        QCOMPARE(reload.activity, QString("mountain_biking"));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(t));
    }
    void routeWindow() {
        if (!ariege)
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1410, 900);
        w.show();
        auto original = foix();
        w.openTrack(original);
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        click(w, "traceTools");
        auto *list = w.findChild<QListView *>("traceRows");
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        auto *profile = w.findChild<QComboBox *>("traceMode");
        list->setCurrentIndex(list->model()->index(257, 0));
        click(w, "traceRoute");
        bool changed = false;
        QTimer::singleShot(90, &w, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            if (d->objectName() != "traceRouter") {
                d->close();
                return;
            }
            auto *scope = d->findChild<QComboBox *>("routeScope");
            scope->setCurrentIndex(scope->count() - 1);
            d->findChild<QSpinBox *>("routeFirst")->setValue(258);
            d->findChild<QSpinBox *>("routeLast")->setValue(303);
            auto *mode = d->findChild<QComboBox *>("sectionProfile");
            mode->setCurrentIndex(mode->findData("enduro"));
            changed = true;
            d->accept();
        });
        trigger(w, "changeProfile");
        QVERIFY(changed);
        QCOMPARE(gpx(*w.current()), gpx(original));
        QVERIFY2(buttonOf(w, "traceAccept")->isVisible(),
                 qPrintable(w.findChild<QLabel *>("traceHint")->text()));
        click(w, "traceAccept");
        QVERIFY(w.current()->mixedProfiles);
        auto sections = traceSections(*w.current());
        QCOMPARE(sections.front().mode, QString("vtt"));
        QCOMPARE(sections.back().mode, QString("vtt"));
        auto it = std::find_if(sections.begin(), sections.end(), [](auto &s) { return s.mode == "enduro"; });
        QVERIFY(it != sections.end());
        tabs->setCurrentIndex(3);
        QCOMPARE(list->model()->rowCount(), int(sections.size()));
        list->setCurrentIndex(list->model()->index(int(it - sections.begin()), 0));
        QCOMPARE(profile->currentData().toString(), QString("enduro"));
        profile->setCurrentIndex(0);
        auto prior = w.current();
        click(w, "traceFirst");
        click(w, "traceAccept");
        QVERIFY(w.current() != prior);
        QVERIFY(w.current()->partialRouting);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current(), prior);
        click(w, "traceRoute");
        bool attached = false;
        QTimer::singleShot(100, &w, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            auto *tolerance = d->findChild<QSpinBox *>("matchDistance");
            if (tolerance) {
                tolerance->setValue(40);
                attached = true;
                d->accept();
            } else
                d->close();
        });
        trigger(w, "attachRoads");
        QVERIFY(attached);
        click(w, "traceAccept");
        QVERIFY(w.current() != prior);
        coherent(*w.current());
    }
    void filterWindow() {
        Planner w(atlas, false);
        w.resize(900, 600);
        w.show();
        auto t = rawTrace();
        w.openTrack(t);
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        click(w, "traceTools");
        auto open = [&] {
            click(w, "traceToolsMenu");
            bool configured = false;
            QTimer::singleShot(90, &w, [&] {
                auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!d)
                    return;
                auto *hdop = d->findChild<QCheckBox *>("maxHdopEnabled");
                if (!hdop) {
                    d->close();
                    return;
                }
                hdop->click();
                configured = true;
                d->accept();
            });
            trigger(w, "filterTrack");
            QVERIFY(configured);
        };
        open();
        QCOMPARE(gpx(*w.current()), gpx(t));
        QVERIFY(buttonOf(w, "traceCompare")->isVisible());
        QTest::mousePress(buttonOf(w, "traceCompare"), Qt::LeftButton);
        QTest::mouseRelease(buttonOf(w, "traceCompare"), Qt::LeftButton);
        click(w, "traceCancel");
        QCOMPARE(gpx(*w.current()), gpx(t));
        open();
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), t.points.size() - 1);
        QCOMPARE(w.current()->marks, t.marks);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(t));
    }
    void exportWindow() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto t = loop();
        auto raw = gpx(t);
        QString original = tmp.filePath("ma boucle.gpx");
        saveGpx(original, t);
        Planner w(atlas, false);
        w.resize(1360, 820);
        w.show();
        w.openTrack(t, original);
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        click(w, "traceTools");
        auto *list = w.findChild<QListView *>("traceRows");
        list->setCurrentIndex(list->model()->index(209, 0));
        click(w, "traceContext");
        trigger(w, "splitAfter");
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        tabs->setCurrentIndex(1);
        auto save = [&](QString expected, bool part) {
            bool seen = false;
            if (part)
                click(w, "traceContext");
            QTimer::singleShot(155, &w, [&] {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (dialog) {
                    seen = dialog->selectedFiles() == QStringList{expected};
                    if (seen)
                        QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
                    else
                        dialog->reject();
                }
            });
            if (part)
                trigger(w, "exportPart");
            else
                QTest::keyClick(&w, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
            QVERIFY(seen);
            w.activateWindow();
            QTRY_VERIFY(w.isActiveWindow());
        };
        auto segment = tmp.filePath("ma boucle-troncon.gpx");
        save(segment, true);
        auto selected = importGpx(read(segment));
        QCOMPARE(selected.points.size(), size_t(210));
        coherent(selected);
        QVERIFY(w.isWindowModified());
        auto simple = tmp.filePath("ma boucle-simple.gpx");
        save(simple, false);
        auto copy = importGpx(read(simple));
        QCOMPARE(copy.points.size(), t.points.size());
        QCOMPARE(traceParts(copy).size(), size_t(2));
        QVERIFY(copy.sections.empty());
        QCOMPARE(read(original), raw);
        QVERIFY(w.isWindowModified());
    }
    void desktopLayout_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("1600x1200") << QSize(1600, 1200);
        QTest::newRow("4K-145") << QSize(2649, 1490);
        QTest::newRow("4K-100") << QSize(3840, 2160);
    }
    void desktopLayout() {
        QFETCH(QSize, size);
        Planner w(atlas, false);
        w.resize(size);
        w.show();
        w.openTrack(foix());
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        click(w, "traceTools");
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        QCOMPARE(w.size(), size);
        auto *bar = w.findChild<QWidget *>("editToolbar");
        auto *inspector = w.findChild<QWidget *>("editInspector");
        auto *list = w.findChild<QListView *>("traceRows");
        auto *tree = w.findChild<QTreeWidget *>("historyTree");
        auto *chart = w.findChild<Chart *>();
        auto *split = w.findChild<QSplitter *>("profileSplitter");
        QVERIFY(bar && inspector && list && tree && chart && split);
        for (auto *item : std::array<QWidget *, 5>{bar, inspector, list, chart, tree}) {
            QVERIFY(item->isVisible());
            QVERIFY(w.rect().contains(QRect(item->mapTo(&w, QPoint()), item->size())));
        }
        QVERIFY(w.canvas()->width() > size.width() / 2);
        QVERIFY(w.canvas()->height() > size.height() / 2);
        QVERIFY(chart->height() >= 200);
        QVERIFY(tree->height() > 100);
        for (auto *b : bar->findChildren<QPushButton *>()) {
            QVERIFY2(bar->rect().contains(b->geometry()), qPrintable(b->objectName()));
            QVERIFY2(b->width() > b->fontMetrics().horizontalAdvance(b->text()), qPrintable(b->text()));
        }
        auto old = chart->height();
        split->setSizes({size.height() / 2, old + 120});
        QVERIFY(chart->height() > old);
        QTest::keyClick(&w, Qt::Key_H, Qt::ControlModifier);
        QVERIFY(!tree->isVisible() && inspector->isVisible());
        click(w, "traceClose");
        QVERIFY(!bar->isVisible() && !inspector->isVisible() && !tree->isVisible());
        QCOMPARE(w.size(), size);
    }
    void desktopRange() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto original = foix();
        w.openTrack(original);
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        click(w, "traceTools");
        auto *chart = w.findChild<Chart *>();
        auto *from = w.findChild<QSpinBox *>("deskFirst"), *to = w.findChild<QSpinBox *>("deskLast");
        auto *list = w.findChild<QListView *>("traceRows");
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto pos = [&](int i) {
            return QPoint(74 + qRound(original.points[i].metres * (chart->width() - 106) / original.length()),
                          chart->height() / 2);
        };
        QTest::mousePress(chart, Qt::LeftButton, {}, pos(115));
        QTest::mouseMove(chart, pos(215), 10);
        QTest::mouseRelease(chart, Qt::LeftButton, {}, pos(215));
        int a = from->value(), b = to->value();
        QVERIFY(a >= 114 && a <= 118 && b >= 214 && b <= 218);
        QVERIFY(list->selectionModel()->selectedIndexes().size() == b - a + 1);
        QTest::keyClick(&w, Qt::Key_Escape);
        QCOMPARE(from->value(), to->value());
        QTest::mouseClick(chart, Qt::LeftButton, {}, pos(115));
        QTest::mouseClick(chart, Qt::LeftButton, Qt::ShiftModifier, pos(215));
        QCOMPARE(from->value(), a);
        QCOMPARE(to->value(), b);
        QTest::keyClick(&w, Qt::Key_C);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto pixel = [&](int n) { return m->view().screen(project(original.points[n].geo)).toPoint(); };
        QTest::mouseClick(m, Qt::LeftButton, {}, pixel(173));
        QTest::mouseClick(m, Qt::LeftButton, Qt::ShiftModifier, pixel(198));
        QCOMPARE(from->value(), 174);
        QCOMPARE(to->value(), 199);
        list->setCurrentIndex(list->model()->index(193, 0));
        auto target = list->visualRect(list->model()->index(190, 0));
        if (!list->viewport()->rect().contains(target.center())) {
            list->scrollTo(list->model()->index(190, 0), QAbstractItemView::PositionAtCenter);
            target = list->visualRect(list->model()->index(190, 0));
        }
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ShiftModifier, target.center());
        QCOMPARE(from->value(), 191);
        QCOMPARE(to->value(), 194);
        QTest::keyClick(list, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(from->value(), 190);
        QCOMPARE(to->value(), 194);
        from->setValue(116);
        to->setValue(216);
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier);
        QVERIFY(w.editing());
        QCOMPARE(*w.selectedPortion(), (Portion{115, 215, {}}));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!w.editing());
        click(w, "traceTools");
        from->setValue(116);
        to->setValue(216);
        click(w, "desk_keep");
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), size_t(101));
        QCOMPARE(w.current()->points.front().geo, original.points[115].geo);
        QCOMPARE(w.current()->points.back().geo, original.points[215].geo);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(original));
        from->setValue(116);
        to->setValue(216);
        QTest::keyClick(&w, Qt::Key_Delete);
        click(w, "traceAccept");
        QCOMPARE(w.current()->points.size(), original.points.size() - 101);
        QVERIFY(w.current()->partialRouting);
        coherent(*w.current());
    }
    void desktopKeys() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto t = foix();
        w.openTrack(t);
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto *list = w.findChild<QListView *>("traceRows");
        auto *jump = w.findChild<QLineEdit *>("traceJump");
        auto *from = w.findChild<QSpinBox *>("deskFirst");
        QTest::keyClick(&w, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(jump->hasFocus());
        QTest::keyClicks(jump, "196");
        QTest::keyClick(jump, Qt::Key_Return);
        QCOMPARE(from->value(), 196);
        QCOMPARE(list->currentIndex().row(), 195);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QTest::keyClick(&w, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
        QTest::keyClick(&w, Qt::Key_J);
        click(w, "traceAccept");
        QCOMPARE(traceParts(*w.current()).size(), size_t(1));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(t));
        QTest::keyClick(&w, Qt::Key_J, Qt::ControlModifier);
        QTest::keyClicks(jump, "3,57 km");
        QCOMPARE(jump->text(), QString("3,57 km"));
        QTest::keyClick(jump, Qt::Key_Return);
        QVERIFY(std::abs(w.current()->points.at(from->value() - 1).metres - 3570) < 30.);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QPoint near = m->view().middle().toPoint() + QPoint(75, -40);
        QTest::mouseClick(m, Qt::LeftButton, Qt::ControlModifier, near);
        QCOMPARE(w.current()->points.size(), t.points.size() + 1);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(t));
        bool seen = false;
        QTimer::singleShot(110, &w, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            auto *field = d->findChild<QLineEdit *>("commandSearch");
            auto *catalog = d->findChild<QTreeWidget *>("commandList");
            if (!field || !catalog) {
                d->close();
                return;
            }
            seen = catalog->columnCount() == 3 && catalog->topLevelItemCount() > 35;
            field->setText("scinder apr");
            QTest::keyClick(field, Qt::Key_Return);
            if (d->isVisible())
                d->close();
        });
        QTest::keyClick(&w, Qt::Key_F8);
        QVERIFY(seen);
        QCOMPARE(traceParts(*w.current()).size(), size_t(2));
    }
    void desktopDetails() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto original = rawTrace();
        w.openTrack(original);
        click(w, "traceTools");
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        auto *profile = w.findChild<QComboBox *>("deskProfile");
        auto *list = w.findChild<QListView *>("traceRows");
        list->setCurrentIndex(list->model()->index(4, 0));
        QTest::keyClick(list, Qt::Key_F7);
        QCOMPARE(profile->currentData().toString(), QString("enduro"));
        auto details = [&](QWidget *target, QString id, QString value) {
            bool opened = false;
            QTimer::singleShot(75, &w, [&] {
                auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!d)
                    return;
                if (auto *field = d->findChild<QLineEdit *>(id)) {
                    opened = true;
                    field->selectAll();
                    QTest::keyClicks(field, value);
                    d->accept();
                } else
                    d->close();
            });
            QTest::keyClick(target, Qt::Key_F2);
            QVERIFY(opened);
            w.activateWindow();
            QTRY_VERIFY(w.isActiveWindow());
            QCOMPARE(profile->currentData().toString(), QString("enduro"));
        };
        details(list, "vertexName", "Sommet");
        QCOMPARE(w.current()->annotations.value(4), QString("Sommet"));
        details(w.canvas(), "vertexHeight", "430,25");
        QCOMPARE(w.current()->points[4].height, 430.25);
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        tabs->setCurrentIndex(2);
        details(list, "markName", "Fontaine");
        QCOMPARE(w.current()->marks.front().name, QString("Fontaine"));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current()->marks, original.marks);
        tabs->setCurrentIndex(0);
        w.canvas()->trailRulesRequested();
        auto *filters = w.findChild<QComboBox *>("trailProfile");
        QVERIFY(filters && filters->isVisible());
        QCOMPARE(filters->currentText(), modeLabel("enduro"));
    }
    void rangeWithoutHeights() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        w.openTrack(directTrack({{11., 11.}, {11., 11.01}, {11., 11.02}}));
        click(w, "traceTools");
        QTRY_VERIFY(w.isActiveWindow());
        QTest::keyClick(&w, Qt::Key_A, Qt::ControlModifier);
        auto *metrics = w.findChild<QLabel *>("selectionMetrics");
        QVERIFY(metrics->text().contains("Dénivelé inconnu"));
        QVERIFY(!metrics->text().contains("D+ 0"));
    }
    void desktopPreview() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto original = foix();
        w.openTrack(original);
        click(w, "traceTools");
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready() && w.isActiveWindow(), 10000);
        auto *from = w.findChild<QSpinBox *>("deskFirst"), *to = w.findChild<QSpinBox *>("deskLast");
        from->setValue(116);
        to->setValue(216);
        QTest::keyClick(&w, Qt::Key_D);
        QCOMPARE(from->value(), 116);
        QCOMPARE(to->value(), 216);
        QCOMPARE(w.findChild<QComboBox *>("deskProfile")->currentIndex(), 0);
        QTest::keyClick(&w, Qt::Key_R);
        QVERIFY2(buttonOf(w, "traceAccept")->isVisible(),
                 qPrintable(w.findChild<QLabel *>("traceHint")->text()));
        QVERIFY(buttonOf(w, "desk_fit")->isEnabled());
        QTRY_VERIFY(m->hasFocus());
        QTest::keyClick(m, Qt::Key_C);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        for (int i = 115; i <= 215; ++i) {
            auto pos = m->view().screen(project(original.points[i].geo)).toPoint();
            QVERIFY(m->rect().adjusted(20, 20, -20, -20).contains(pos));
        }
        m->flash({});
        auto proposed = m->grab().toImage();
        QTest::keyPress(m, Qt::Key_Space);
        auto before = m->grab().toImage();
        QVERIFY(before != proposed);
        QCOMPARE(gpx(*w.current()), gpx(original));
        QTest::keyRelease(m, Qt::Key_Space);
        QCOMPARE(m->grab().toImage(), proposed);
        auto *b = buttonOf(w, "traceCompare");
        QTest::mousePress(b, Qt::LeftButton);
        QCOMPARE(m->grab().toImage(), before);
        QTest::mouseRelease(b, Qt::LeftButton);
        QCOMPARE(m->grab().toImage(), proposed);
        QTest::keyClick(m, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(w.current()->length() < original.length());
        QTest::keyClick(m, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(original));
    }
    void desktopLiveDrag() {
        if (!ariege)
            QSKIP("Ariège absente");
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto base = foix();
        w.openTrack(base);
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        click(w, "traceTools");
        m->locate({42.94635, 1.6125}, 15);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto camera = m->view();
        auto start = camera.screen(project(base.points[195].geo)).toPoint();
        auto end = camera.screen(project({42.9442112, 1.6139656})).toPoint();
        auto *from = w.findChild<QSpinBox *>("deskFirst"), *to = w.findChild<QSpinBox *>("deskLast");
        from->setValue(116);
        to->setValue(216);
        QTest::mousePress(m, Qt::LeftButton, Qt::ControlModifier, start);
        QTest::mouseMove(m, end, 5);
        QVERIFY(w.draggingTrace());
        QTRY_VERIFY_WITH_TIMEOUT(w.preview(), 5000);
        QCOMPARE(w.preview()->points.front().geo, base.points[115].geo);
        QCOMPARE(w.preview()->points.back().geo, base.points[215].geo);
        QTest::mouseRelease(m, Qt::LeftButton, Qt::ControlModifier, end);
        QTRY_VERIFY_WITH_TIMEOUT(!w.calculating(), 10000);
        QVERIFY(w.current()->points.size() != base.points.size());
        QCOMPARE(m->view().center, camera.center);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(gpx(*w.current()), gpx(base));
        QTest::mousePress(m, Qt::LeftButton, Qt::ShiftModifier, start);
        QTest::mouseMove(m, end, 10);
        QTest::mouseRelease(m, Qt::LeftButton, Qt::ShiftModifier, end);
        QVERIFY(m->view().center != camera.center);
        QCOMPARE(gpx(*w.current()), gpx(base));
    }
    void mobileProfiles() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto base = foix();
        auto mixed = reroute(*atlas, base, {257, 302, {}}, Options{"enduro"}).updated;
        auto raw = mobileGpx(mixed);
        auto reloaded = importGpx(raw);
        QVERIFY(raw.contains("<osmand:profile>motorcycle</osmand:profile>"));
        QVERIFY(reloaded.mixedProfiles);
        QCOMPARE(reloaded.length(), mixed.length());
        QCOMPARE(reloaded.sections.size(), mixed.sections.size());
        QVERIFY(reloaded.stops.size() >= 4);
        for (size_t i = 1; i + 1 < reloaded.stops.size(); ++i) {
            auto stop = reloaded.stops[i];
            QCOMPARE(reloaded.points[stop].geo, reloaded.points[stop - 1].geo);
        }
        QCOMPARE(mobileGpx(reloaded), raw);
        coherent(reloaded);
        auto reversed = editTrack(mixed, C(C::Reverse)).track;
        auto again = importGpx(mobileGpx(reversed));
        QCOMPARE(again.marks, mixed.marks);
        QVERIFY(again.mixedProfiles);
        coherent(again);
        auto direct = editTrack(base, C(C::Remove, 140, 147)).track;
        auto simple = mobileGpx(direct);
        QVERIFY(simple.contains("<osmand:profile>default</osmand:profile>"));
        auto check = importGpx(simple);
        QCOMPARE(check.length(), direct.length());
        coherent(check);
    }
    void noInventedMeasurements() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto base = foix();
        QByteArray xml = "<gpx xmlns:test='urn:demo'><trk><trkseg>";
        for (int i = 140; i <= 240; ++i) {
            auto g = base.points[i].geo;
            if (i == 180) {
                g.lat += .005;
                g.lon += .005;
            }
            xml += "<trkpt lat='" + QByteArray::number(g.lat, 'f', 7) + "' lon='" +
                   QByteArray::number(g.lon, 'f', 7) + "'>";
            if (i == 180)
                xml += "<time>2026-03-10T12:15:00Z</time><hdop>2.8</hdop><extensions><test:sensor>A</"
                       "test:sensor></extensions>";
            xml += "</trkpt>";
        }
        xml += "</trkseg></trk></gpx>";
        auto t = importGpx(xml);
        SectionOptions config;
        config.attach = true;
        config.tolerance = 8.;
        auto result = routeBetween(atlas, t, 0, 100, config);
        QVERIFY(result.unmatched > 0.);
        QVERIFY(result.attached > 0.);
        auto &after = result.change.track;
        auto raw = gpx(after);
        QCOMPARE(raw.count("<time>"), 1);
        QVERIFY(raw.contains("<test:sensor>A</test:sensor>"));
        int kept = result.change.oldToNew.at(40);
        QVERIFY(kept >= 0);
        QCOMPARE(after.points.at(kept).geo, t.points[40].geo);
        QCOMPARE(after.points.at(kept).hdop, 2.8);
        QCOMPARE(after.points.at(kept).timeMs, t.points[40].timeMs);
        QCOMPARE(gpx(t), xml);
        coherent(importGpx(mobileGpx(after)));
    }
    void routeAcrossGap() {
        if (!ariege)
            QSKIP("Ariège absente");
        auto source = foix();
        auto split = editTrack(source, C(C::RemoveSection, 115, 215)).track;
        QCOMPARE(traceParts(split).size(), size_t(2));
        auto link = joinByRoute(atlas, split, 115, Options{"vtt", true});
        auto expected = reroute(*atlas, source, {115, 215, {}}, Options{"vtt", true});
        QCOMPARE(traceParts(link.track).size(), size_t(1));
        QVERIFY(std::abs(link.track.length() - expected.updated.length()) < 1.);
        QCOMPARE(link.track.points.front().geo, source.points.front().geo);
        QCOMPARE(link.track.points.back().geo, source.points.back().geo);
        QCOMPARE(link.track.fords, 2);
        coherent(link.track);
    }
    void workspaceDraft() {
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        w.openTrack(foix());
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        click(w, "traceTools");
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto *from = w.findChild<QSpinBox *>("deskFirst"), *to = w.findChild<QSpinBox *>("deskLast");
        from->setValue(116);
        to->setValue(216);
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(from->value(), 116);
        QCOMPARE(to->value(), 216);
        QTest::keyClick(&w, Qt::Key_D);
        QTest::keyClick(&w, Qt::Key_I);
        QTest::mouseClick(m, Qt::LeftButton, {}, QPoint(321, 362));
        QVERIFY(buttonOf(w, "traceAccept")->isVisible());
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(buttonOf(w, "traceAccept")->isVisible());
        QVERIFY(buttonOf(w, "traceAccept")->isEnabled());
        QTest::keyClick(&w, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(w.current()->points.size(), size_t(544));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current()->points.size(), size_t(543));
        QVERIFY(!buttonOf(w, "traceAccept")->isVisible());
        QCOMPARE(from->value(), 216);
    }
    void routeOnlyGpx() {
        auto source = importGpx(
            "<gpx><rte><name>Test</name><rtept lat='43' lon='1'/><rtept lat='43.02' "
            "lon='1.02'><name>Col</name></rtept>"
            "<rtept lat='43.03' lon='1.01'/></rte><wpt lat='44' lon='1'><name>Abri</name></wpt></gpx>");
        QVERIFY(source.airLine);
        auto plain = simplifiedTrack(source);
        QVERIFY(!plain.airLine);
        QCOMPARE(plain.points.size(), size_t(3));
        QCOMPARE(plain.marks, source.marks);
        C move(C::Move, 1);
        move.positions = {{43.02, 1.03}};
        auto edit = editTrack(source, move);
        QCOMPARE(edit.track.points[1].geo, move.positions.front());
        QVERIFY(!edit.track.airLine);
        QCOMPARE(edit.track.marks, source.marks);
    }
    void onePoint() {
        auto t = directTrack({{43, 1}});
        QCOMPARE(t.length(), 0.);
        QCOMPARE(t.points.size(), size_t(1));
        QCOMPARE(t.stops, (std::vector<int>{0}));
        C add(C::InsertAfter);
        add.positions = {{43.01, 1.02}, {43.02, 1.03}};
        auto grown = editTrack(t, add).track;
        QCOMPARE(grown.points.size(), size_t(3));
        QVERIFY(grown.length() > 1000);
        auto split = editTrack(grown, C(C::SplitAfter, 0)).track;
        QCOMPARE(traceParts(split).size(), size_t(2));
        QCOMPARE(traceParts(split).front().count(), 1);
        auto single = editTrack(split, C(C::Extract, 0, 0)).track;
        QCOMPARE(single.points.size(), size_t(1));
        QCOMPARE(single.points[0].geo, t.points[0].geo);
        auto tail = editTrack(split, C(C::RemoveSection, 0, 0)).track;
        QCOMPARE(tail.points.size(), size_t(2));
        QCOMPARE(tail.points[0].geo, grown.points[1].geo);
        auto merged = editTrack(split, C(C::Join)).track;
        QCOMPARE(merged.length(), grown.length());
        auto sample = foix();
        auto cut = editTrack(sample, C(C::SplitAfter, 0)).track;
        QCOMPARE(cut.points.size(), sample.points.size());
        QCOMPARE(cut.points[1].metres, 0.);
        coherent(cut);
        if (ariege) {
            auto patch = reroute(*atlas, cut, {115, 215, {}}, Options{"vtt", true});
            QCOMPARE(patch.updated.points[0].geo, sample.points[0].geo);
            QCOMPARE(patch.updated.points[215 + patch.shift].geo, sample.points[215].geo);
            coherent(patch.updated);
        }
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        w.openTrack(t);
        QTRY_VERIFY_WITH_TIMEOUT(w.canvas()->ready(), 10000);
        click(w, "traceTools");
        auto *m = w.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        auto *tabs = w.findChild<QTabBar *>("traceTabs");
        tabs->setCurrentIndex(3);
        tabs->setCurrentIndex(0);
        QTest::mouseClick(m, Qt::LeftButton, Qt::ControlModifier, m->rect().center() + QPoint(26, 17));
        QCOMPARE(w.current()->points.size(), size_t(2));
        QVERIFY(w.findChild<Chart *>()->isVisible());
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.current()->points.size(), size_t(1));
    }
    void namedPlaces() {
        auto base = foix();
        auto a = base.points[115].geo, b = base.points[215].geo;
        C draw(C::NewPart);
        draw.positions = {a, b};
        draw.names = {"Fontaine", "Arrivée à vélo"};
        auto result = editTrack(Track{}, draw).track;
        QCOMPARE(result.annotations[0], draw.names[0]);
        QCOMPARE(result.annotations[1], draw.names[1]);
        C props(C::PointDetails, 1);
        props.name = "Départ bis";
        props.heights = {500.45};
        auto changed = editTrack(result, props).track;
        QCOMPARE(changed.annotations[1], props.name);
        QCOMPARE(changed.points[1].height, 500.45);
        if (!ariege)
            QSKIP("Ariège absente");
        SectionOptions config;
        config.names = draw.names;
        auto routed = drawSection(atlas, nullptr, 0, C::NewPart, {a, b}, config);
        auto copy = importGpx(mobileGpx(routed.track));
        QCOMPARE(copy.annotations[0], draw.names[0]);
        QCOMPARE(copy.annotations[int(copy.points.size()) - 1], draw.names[1]);
        Planner w(atlas, false);
        w.resize(1600, 1200);
        w.show();
        auto *m = w.canvas();
        m->locate(base.points[100].geo, 15);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        click(w, "traceTools");
        QTest::keyClick(&w, Qt::Key_D);
        QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
        auto *search = w.findChild<QLineEdit *>("search");
        QVERIFY(search && search->hasFocus());
        QTest::keyClicks(search, "Foix");
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(m->ready(), 10000);
        QTest::mouseClick(m, Qt::LeftButton, {}, m->rect().center() + QPoint(83, -30));
        click(w, "traceAccept");
        QVERIFY(w.current());
        QCOMPARE(w.current()->points.size(), size_t(2));
        QVERIFY(w.current()->annotations.value(0).contains("Foix", Qt::CaseInsensitive));
        QCOMPARE(importGpx(gpx(*w.current())).annotations, w.current()->annotations);
    }
};
QTEST_MAIN(EditorTests)
#include "testedit.moc"
