// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "history.h"
#include "trackedit.h"
#include <QFrame>

class QComboBox;
class QLabel;
class QListView;
class QMenu;
class QPushButton;
class QTabBar;
class QVBoxLayout;
class QSlider;
namespace offroad {
class Planner;
struct Adaptation;
class TraceRows;
struct RouteChange;
class EditDesk;
class TracePanel final : public QFrame {
    Q_OBJECT
    friend class EditDesk;
    friend class Planner;
    friend class PlacePicker;
    friend class ComparisonPanel;
    EditDesk *desk = nullptr;
    Planner &w;
    Journey trip;
    std::vector<TracePart> parts;
    std::vector<TraceSection> sections;
    std::vector<int> anchors;
    TraceRows *model;
    QLabel *summary, *hint, *info, *empty;
    QListView *list;
    QTabBar *tabs;
    QComboBox *profile;
    QPushButton *undo, *redo, *up, *down, *remove, *focus, *context, *first, *second, *third, *tools, *route,
        *accept, *cancel, *anchorMode, *compare, *analysis, *variant;
    QWidget *controls, *buttons, *previewBar;
    enum Tab { Points, Parts, Marks, Sections };
    enum Mode { Select, Before, After, Move, Draw, NewMark, MoveMark, Preview };
    Mode mode = Select, previousMode = Select;
    int point = 0, mark = 0;
    int anchor = -1;
    Ranges ranges;
    bool vacant = false;
    bool picked = false;
    int passage = -1;
    QFrame *pointerBar = nullptr;
    QLabel *pointerInfo = nullptr;
    QPushButton *fixPoint, *removePassage, *rerouteSelection, *shortenSelection, *pointActions, *clearBounds;
    std::shared_ptr<std::atomic_bool> removalCancel;
    std::shared_ptr<RouteChange> removalPreview;
    std::optional<Options> removalOptions;
    bool unifiedPointer() const;
    bool hasGrip() const;
    Ranges pinned() const;
    std::optional<TracePart> boundsFor(int index) const;
    void setupPointer();
    void syncPointer();
    void positionPointerBar();
    void selectPassage(int index, bool remove = false);
    void releasePoint(int index, bool fixed);
    void resetGrips();
    void cancelRemoval();
    void previewRemoval();
    void removeSelectedPassage();
    void applyRemoval(RouteChange next, int id);
    void pointerMenu(QMenu *menu, int index);
    void visitMark(int index);
    void showRemovalCost();
    void restoreRanges(const Ranges &prior, const std::function<int(int)> &mapped, int reference);
    bool multiple() const { return ranges.size() > 1; }
    Ranges selectedRanges() const;
    void setRanges(Ranges chosen, int focus = -1);
    void combineRanges(Ranges extra, SelectionOp op);
    void rangeCommand(TraceCommand::Type type);
    void copy(bool cut = false);
    void paste(std::optional<TraceCommand::Type> type = {});
    void pasteMenu(QMenu *menu);
    void exportSelection();
    void shorten();
    void routeMany(QString mode, bool attach, bool shortest, double tolerance = 30., bool preserve = true,
                   std::optional<Options> options = {});
    void fillHeights(bool terrainOnly = false, bool replace = false, Ranges selected = {});
    bool automaticHistory = false;
    bool desktop = false;
    std::vector<Geo> pending, undone;
    QStringList names;
    using Proposal = EditorProposal;
    std::optional<Proposal> proposal;
    std::shared_ptr<const Adaptation> adaptation;
    QWidget *shapeControls;
    QSlider *fidelity;
    QComboBox *shapeVariants;
    QLabel *shapeValue, *shapeSummary;
    void setupAdaptation(QVBoxLayout *layout);
    void adaptWhole(Options settings);
    void updateAdaptation(int overrideIndex = -1);
    int partIndex() const;
    int sectionIndex() const;
    bool anchorsOnly() const;
    int pointAtRow(int index) const;
    TracePart selectedRange() const;
    std::optional<TracePart> keptAfterTrim() const;
    void selectRange(int left, int right, bool follow = true);
    void setDesktop(bool enabled);
    void directClick(int index, Geo at, Qt::KeyboardModifiers modifiers);
    bool eventFilter(QObject *, QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    int row() const;
    void changeRow(int index, bool follow);
    void redraw();
    void remember();
    bool resume();
    void showMenu(QPoint position, int at = -1);
    void menuForRange(QMenu *menu);
    void contextMenu(QMenu *menu, int index, Geo p, int tag);
    void menuForPoint(QMenu *menu, int index);
    void menuForPart(QMenu *menu, int index);
    void menuForSection(QMenu *menu, int index);
    void exportRange(int a, int b);
    void optimize(int a, int b);
    void reorderAnchors(int from, int to);
    void menuForMark(QMenu *menu, int index);
    void actionMenu();
    void routingMenu(QMenu *menu, int index);
    void mapPosition(int index, Geo at, QString name = {});
    bool place(Geo at, const QString &name);
    void drag(int index, Geo at);
    void begin(Mode tool);
    void select(int tab, int index, bool follow = false);
    void step(int direction);
    void deleteSelected();
    void apply();
    void stage(TrackChange result, QString title, QString detail, bool preview = false,
               std::optional<TraceEdit> patch = {}, std::shared_ptr<const TraceCommand> command = {});
    void perform(TraceCommand cmd, bool preview = false);
    void message(const QString &text);
    void rename();
    void editDetails();
    void pointDetails(int index);
    void editMark(int id, Geo pos = {}, const QString &name = {});
    void groupsMenu(QMenu *menu);
    void changeGroup(QString group);
    void filter();
    void analyzeTrack();
    void appendFile(bool prepend);
    void exportSimple();
    void routeSection(int first, int last, const QString &mode, bool attach, double tolerance = 30.,
                      bool keepStops = true, std::optional<std::vector<Geo>> ordered = {},
                      bool useOptions = false, Options settings = {});
    void routeOptions(int source, bool attach);
    void drawPoints();
    void routeJoin(int index);

    Options optionsFor(const QString &mode) const;
    Options routingOptions() const;
    void runJob(const QString &label, std::function<TrackChange(const Stop &)> fn,
                std::function<void(TrackChange)> publish, std::atomic_int *progress = nullptr);

  public:
    TracePanel(Planner &planner, QWidget *parent);
    void sync();
    void open(bool enabled);
    bool active() const;
    bool pendingEdit() const { return mode != Select; }
    bool escape();
    bool canStep(bool backwards) const;
    bool history(bool backwards);
    void selectOnChart(int index, bool extend = false);
    void planMode(const QString &profile);
    void confirmAction();
};
} // namespace offroad
