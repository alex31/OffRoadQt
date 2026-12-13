// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "chart.h"
#include "history.h"
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QScrollArea>
#include <QSettings>
#include <QVBoxLayout>

namespace offroad {
class HistoryPanel;
std::optional<Geo> parseCoord(QString text);
class Planner final : public QMainWindow {
    Q_OBJECT
  public:
    explicit Planner(Maps atlas, bool remember = true);
    ~Planner() override;
    void setPlan(Plan draft);
    void openTrack(Track track, QString file = {});
    bool editing() const { return bool(selection); }
    Journey preview() const { return live ? live->preview() : proposal.detour; }
    bool draggingTrace() const { return live != nullptr; }
    const std::optional<Portion> &selectedPortion() const { return selection; }
    void calculate();
    void previewRange(Portion range, Options options);
    void fit();
    MapWidget *canvas() const { return map; }
    Journey current() const { return result; }
    const Plan &draft() const { return plan; }
    QString lastError() const { return problem; }
    bool calculating() const { return working || live != nullptr; }
    bool profileReady() const { return chart->ready(); }
  signals:
    void calculated();
    void dragPreviewChanged();
    void failed(QString message);

  protected:
    void closeEvent(QCloseEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *e) override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    Maps maps;
    MapWidget *map = nullptr;
    Chart *chart = nullptr;
    Plan plan;
    EditHistory changes;
    HistoryPanel *historyPanel = nullptr;
    QPushButton *historyButton = nullptr;
    QHBoxLayout *body = nullptr;
    QString sourceFile;
    bool retained = false, detached = false, modified = false;
    std::optional<Portion> selection;
    Options portionOptions;
    std::vector<DraftState> previousSelections, nextSelections;
    Calculation proposal;
    LiveRoute *live = nullptr;
    // Hors édition, on peut suspendre le glissement pour la session en cours.
    bool directDrag = true;
    bool canDragTrace() const;
    QHash<QString, TrailRules> trailRules;
    void chooseTrailRules();
    void startDrag(TraceHit hit);
    void cancelDrag();
    void completeDrag();
    int armed = -1;
    QWidget *boundaries = nullptr;
    QScrollArea *comparison = nullptr;
    QLabel *sectionTitle = nullptr, *helpEdit = nullptr, *beforeText = nullptr, *afterText = nullptr,
           *summaryEdit = nullptr, *warningEdit = nullptr;
    QPushButton *forward = nullptr, *resetSelection = nullptr, *cancelEdit = nullptr, *startMark = nullptr,
                *endMark = nullptr, *fitEdit = nullptr, *applyEdit = nullptr, *compareEdit = nullptr;
    Journey result;
    QStringList notes;
    QString problem;
    bool remember, working = false;
    QSettings settings;
    QFutureWatcher<Calculation> worker;
    std::shared_ptr<std::atomic_bool> stop;
    bool queued = false;
    QLineEdit *search = nullptr;
    QListWidget *suggestions = nullptr, *directions = nullptr;
    std::vector<Place> matches;
    QTimer typing;
    int edit = -1;
    std::vector<Destination> favourites;
    QVBoxLayout *rows = nullptr;
    QScrollArea *waypoints = nullptr;
    QWidget *panel = nullptr, *stats = nullptr, *guide = nullptr;
    QPushButton *vtt = nullptr, *motor = nullptr, *other = nullptr, *clear = nullptr, *back = nullptr,
                *swap = nullptr, *loop = nullptr, *go = nullptr, *save = nullptr, *book = nullptr,
                *catalogue = nullptr, *adjust = nullptr;
    QLabel *length = nullptr, *ascent = nullptr, *time = nullptr, *notice = nullptr, *surfaceInfo = nullptr;
    QWidget *header();
    QWidget *side();
    QWidget *emptyState();
    void shortcuts();
    void settingMenu();
    void refresh();
    void updateRows();
    void change(Plan p);
    void selectMode(QString mode, bool run);
    void toggleLoop();
    void add(Geo p, int role, QString name = {});
    void remove(int i);
    void updateButtons();
    void showTrack(Journey track, bool reframe = true);
    Snapshot snapshot() const;
    void replacePlan(Plan draft);
    void restoreState(const Snapshot &state, bool reframe = false);
    void syncHistory();
    void refreshHistory();
    void openHistory();
    void layoutHistory();
    void showHistoryPart(int row, bool fit);
    void navigateHistory(int row, bool document = false);
    void removeHistory(int row);
    bool runHistory(bool rebuild, const std::function<void(EditHistory &, const Stop &)> &operation);
    void updateDraft(bool keep);
    DraftState draftState() const;
    void restoreDraft(DraftState state);
    void history(bool previous);
    bool confirmClose();
    void setupEditor(QVBoxLayout *layout);
    void toggleEdit();
    void updateEditor();
    void finishEditing();
    void pickPoint(Geo p);
    void setBoundary(double at, int which);
    void moveHandle(int i, Geo p);
    void removeHandle(int i);
    void newSelection(Portion value);
    void invalidatePreview();
    void applyProposal(bool dragged = false);
    void jump(int row);
    void focusSearch(int index = -1);
    void showMatches();
    void choose(int index);
    void pinFavourite(Geo p);
    void placesMenu(QPushButton *origin);
    void manageMaps();
    void chooseFile();
    void loadFile(const QString &file);
    bool exportFile();
    void warn(QString error);
};
} // namespace offroad
