// SlicerStudio - main window, Simplify3D-style layout and workflow (Qt 6 + OpenGL 2.0 viewport)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ViewportGL.hpp"
#include "WorkSession.hpp"

#include <QMainWindow>

#include <functional>
#include <string>
#include <vector>

class QCheckBox;
class QCloseEvent;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QMenu;
class QPushButton;
class QSlider;
class QTimer;
class QToolButton;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    const std::string& lastError() const { return lastError_; }
    bool previewMode() const { return previewMode_; }
    bool isBusy() const { return busy_; }
    ss::WorkSession& session() { return session_; }
    const ss::WorkSession& session() const { return session_; }
    int layerCount() const { return session_.layerCount(); }

    // Scriptable helpers used by --screenshot and --self-test.
    void applyProcessSettings(const ss::Settings& s);
    // 0 = none, 1 = grid, 2 = tree organic, 3 = snug, 4 = tree slim.
    void setSupportsMode(int mode);
    void setZContourEnabled(bool on);
    void setBedSize(double x, double y, double z);
    void markUndoPoint();
    bool undo();
    bool redo();
    bool loadModel(const std::string& path, bool select = true);
    bool sliceNow();
    std::string lastSlicingSummary() const { return session_.slicingSummary(); }
    bool exportGcode(const std::string& path);
    bool exportGcode3mf(const std::string& path);
    void showPreviewAtLayer(int layer);
    bool saveProject(const std::string& path);
    bool openProject(const std::string& path);
    void setOverhangHeatmap(bool on);
    bool capturePng(const std::string& path);

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void closeEvent(QCloseEvent* e) override;

private:
    // UI construction
    void buildUi();
    void buildMenus();
    void buildStatusBar();
    QWidget* buildLeftPanel();
    QWidget* buildRightPanel();
    QWidget* buildToolBar();
    QWidget* buildPreviewPanel();
    QMenu* buildModelsContextMenu();
    QMenu* buildProcessContextMenu();
    QWidget* makeToolButton(const QString& label, const QString& icon, const QString& tip,
        std::function<void()> onClick);
    QToolButton* makeToolToggle(const QString& label, const QString& icon, const QString& tip,
        std::function<void(bool)> onToggled);

    // Model operations
    void onImportModel();
    void onObjectPicked(int index);
    void onModelRowChanged();
    void onObjectMovedByDrag();
    void onTransformEdited();
    void onPlaceOnBed();
    void onCenterOnBed();
    void onCenterArrange();
    bool arrangeActivePlate(QString* summary = nullptr);
    void onMirror(int axis);
    void onResetTransform();
    void onDeleteObject();
    void onDuplicateObject();
    void assignProcess(int objIndex, int procIdx);
    void onEditObjectOverrides();
    void onCut();
    void onFreeformCut();
    void onPlaceOnFace();
    void onReduceMesh();
    void onEmbossText();
    void onMeasure();
    void onMeasureText(const QString& text);
    void onRepairMesh();
    void onAddModifier(ss::ModifierKind kind);
    void onRemoveModifiers();

    // Processes
    void onProcessRowChanged();
    void onEditProcess();
    void onAddProcess();
    void onDuplicateProcess();
    void onRemoveProcess();
    void onEditZContour();

    // Slicing and preview
    void stopPlay();
    void setSliderSilently(int value);
    bool enterPreviewMode();
    void exitPreviewMode();
    void onPreviewToggled(bool preview);
    bool beginBusy();
    void endBusy();
    void syncPreviewToggle();
    void togglePreview();
    void sliceWithBusy(std::function<void(bool ran, bool ok)> done);
    void onSlice();
    void updatePreviewLabels();
    void onLayerSlider(int value);
    void onPlayToggled(bool play);
    void onPlayTick();
    void onSpeedChanged(int value);

    // Export, project files, Duet
    void onExportGcode();
    void onExportGcode3mf();
    void onCalibration(const std::string& type);
    void onImportExternalProfile();
    void onExtruders();
    void onPaintMaterial(int tool);
    void onMachineSimulation();
    void onEditLayerHeight();
    std::pair<bool, std::string> prepareDuetGcode();
    void onDuet();
    void onNewProject();
    void onOpenProject();
    void onSaveProject();
    void onSaveProjectAs();
    void onSaveConfigFile();
    void onLoadConfigFile();
    void persistConfig();

    // Undo / redo, plates, heatmap, paint, printer profile, layout view, about
    void pushUndo();
    void pushUndoNot();
    void restoreSnapshot(const ss::SessionSnapshot& s);
    void refreshPlateLabel();
    void onPrevPlate();
    void onNextPlate();
    void onAddPlate();
    void onRemovePlate();
    void onMoveToNextPlate();
    void afterPlateChange(const QString& message);
    void onPaintChanged();
    void onPaintSupport(bool blocker);
    void onPaintSeam();
    void onClearPaint();
    void onPrinterProfile();
    void showLayoutCompare();
    void onAbout();

    // Lists, panels, helpers
    void recheckIfActive(QToolButton* btn, ssgui::ViewTool tool);
    void refreshModelsList();
    void refreshProcessesList();
    void updateTransformPanel();
    void updateModelInfo();
    void applyBedFromActiveProcess();
    void syncViewportFeatures();
    void invalidateSlice();
    void updateTitle();
    void status(const QString& msg);
    void setTool(ssgui::ViewTool tool);

    ss::WorkSession session_;
    int selected_ = -1;
    bool previewMode_ = false;
    int currentLayer_ = 0;
    int moveLimit_ = -1;
    int movesPerTick_ = 10;
    QTimer* playTimer_ = nullptr;

    ssgui::Viewport* viewport_ = nullptr;
    QWidget* previewPanel_ = nullptr;
    QPushButton* playBtn_ = nullptr;
    QSlider* layerSlider_ = nullptr;
    QSlider* speedSlider_ = nullptr;
    QLabel* layerLabel_ = nullptr;
    QLabel* speedLabel_ = nullptr;
    QLabel* statsLabel_ = nullptr;
    QLabel* statusText_ = nullptr;
    QLabel* measureLabel_ = nullptr;
    QLabel* cursorLabel_ = nullptr;
    QLabel* modelInfo_ = nullptr;
    QDoubleSpinBox* pos_[3] = {nullptr, nullptr, nullptr};
    QDoubleSpinBox* rot_[3] = {nullptr, nullptr, nullptr};
    QDoubleSpinBox* scale_[3] = {nullptr, nullptr, nullptr};
    QCheckBox* uniform_ = nullptr;
    QCheckBox* autoArrange_ = nullptr;
    QCheckBox* showModelCheck_ = nullptr;
    QPushButton* overridesBtn_ = nullptr;
    QListWidget* modelsList_ = nullptr;
    QListWidget* processList_ = nullptr;
    std::vector<QCheckBox*> legendChecks_;
    QToolButton* actSelect_ = nullptr;
    QToolButton* actMove_ = nullptr;
    QToolButton* actMeasure_ = nullptr;
    QToolButton* actPreview_ = nullptr;
    std::vector<ss::SessionSnapshot> undoStack_;
    std::vector<ss::SessionSnapshot> redoStack_;
    QLabel* plateLabel_ = nullptr;
    bool overhangHeat_ = false;
    bool machineSim_ = false;

    bool updatingLists_ = false;
    bool updatingPanel_ = false;
    bool updatingLegend_ = false;
    bool updatingTools_ = false;
    bool updatingSlider_ = false;
    bool updatingPlay_ = false;
    bool busy_ = false;
    std::vector<QWidget*> busyControls_;
    int lastScaleEdited_ = -1;
    std::string lastError_ = "";
};
