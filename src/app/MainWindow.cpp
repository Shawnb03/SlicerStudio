// SlicerStudio - main window, Simplify3D-style layout and workflow (Qt 6 + OpenGL 2.0 viewport)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MainWindow.hpp"

#include "AppStyle.hpp"
#include "Arranger.hpp"
#include "Calibration.hpp"
#include "CpuAffinity.hpp"
#include "Dialogs.hpp"
#include "DuetWindow.hpp"
#include "GCode.hpp"
#include "Icons.hpp"
#include "Layouts.hpp"
#include "Mesh.hpp"
#include "PrinterProfileWindow.hpp"
#include "TextEmboss.hpp"

#include <QAbstractSpinBox>
#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using ssgui::infoBox;

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string stds(const QString& s) { return s.toStdString(); }

QString dirName(const std::string& path) {
    return qs(std::filesystem::path(path).filename().string());
}

int firstIndexOfLayerMove(const std::vector<ss::ToolMove>& moves, int layer) {
    int lo = 0, hi = (int)moves.size();
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (moves[mid].layer < layer) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("SlicerStudio"));
    resize(1500, 950);
    setMinimumSize(1120, 700);

    // Restore the saved application configuration (processes and active process).
    {
        std::error_code ec;
        const std::string cfg = ss::ProfileStore::configurationPath();
        if (std::filesystem::exists(cfg, ec) && session_.loadConfig(cfg)) session_.modified = false;
    }

    buildUi();

    playTimer_ = new QTimer(this);
    playTimer_->setInterval(40);
    connect(playTimer_, &QTimer::timeout, this, [this]() { onPlayTick(); });

    refreshProcessesList();
    refreshModelsList();
    refreshPlateLabel();
    applyBedFromActiveProcess();
    updateTransformPanel();
    updateTitle();
    status(QStringLiteral("Ready. Import an STL, OBJ or 3MF model to start."));
}

MainWindow::~MainWindow() {
    if (playTimer_) playTimer_->stop();
}

void MainWindow::closeEvent(QCloseEvent* e) {
    persistConfig();
    QMainWindow::closeEvent(e);
}

void MainWindow::persistConfig() {
    session_.saveConfig(ss::ProfileStore::configurationPath());
}

void MainWindow::onSaveConfigFile() {
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save Configuration"),
        qs(ss::ProfileStore::configurationPath()),
        QStringLiteral("SlicerStudio Configuration (*.json);;All files (*)"));
    if (path.isEmpty()) return;
    if (!path.contains('.')) path += QStringLiteral(".json");
    if (!session_.saveConfig(stds(path))) {
        infoBox(this, QStringLiteral("Save Configuration"), qs(session_.lastError));
        return;
    }
    status(QStringLiteral("Configuration saved to ") + path);
}

void MainWindow::onLoadConfigFile() {
    QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Load Configuration"),
        QString(), QStringLiteral("SlicerStudio Configuration (*.json);;All files (*)"));
    if (path.isEmpty()) return;
    if (!session_.loadConfig(stds(path))) {
        infoBox(this, QStringLiteral("Load Configuration"),
            QStringLiteral("The configuration file could not be read."));
        return;
    }
    selected_ = -1;
    viewport_->setSelected(-1);
    undoStack_.clear();
    redoStack_.clear();
    refreshProcessesList();
    refreshModelsList();
    applyBedFromActiveProcess();
    updateTransformPanel();
    viewport_->refresh();
    updateTitle();
    invalidateSlice();
    status(QStringLiteral("Configuration loaded from ") + path);
}

// ---------------------------------------------------------------------------------------
// Layout construction
// ---------------------------------------------------------------------------------------

void MainWindow::buildStatusBar() {
    statusText_ = new QLabel(this);
    statusText_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    measureLabel_ = new QLabel(this);
    measureLabel_->setStyleSheet(QStringLiteral("color: #50e6ff;"));
    cursorLabel_ = new QLabel(this);
    cursorLabel_->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
    QStatusBar* sb = statusBar();
    sb->addWidget(statusText_, 1);
    sb->addPermanentWidget(measureLabel_);
    sb->addPermanentWidget(cursorLabel_);
}

void MainWindow::buildUi() {
    buildMenus();

    QWidget* central = new QWidget(this);
    QHBoxLayout* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    QWidget* left = buildLeftPanel();
    QWidget* right = buildRightPanel();
    QWidget* toolbar = buildToolBar();

    QWidget* center = new QWidget(central);
    QVBoxLayout* cl = new QVBoxLayout(center);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(0);

    viewport_ = new ssgui::Viewport(center);
    viewport_->setObjects(&session_.objects);
    {
        const ss::Settings& s = session_.activeProcessObj().settings;
        viewport_->setBed(ss::Vec3(s.bedSizeX, s.bedSizeY, s.bedSizeZ));
    }
    viewport_->objectPicked = [this](int i) { onObjectPicked(i); };
    viewport_->objectMoved = [this]() { onObjectMovedByDrag(); };
    viewport_->measureChanged = [this](const QString& t) { onMeasureText(t); };
    viewport_->cursorPosition = [this](const QString& t) { if (cursorLabel_) cursorLabel_->setText(t + "  "); };
    viewport_->paintStrokeStarting = [this]() { pushUndo(); };
    viewport_->paintChanged = [this]() { onPaintChanged(); };
    cl->addWidget(viewport_, 1);

    previewPanel_ = buildPreviewPanel();
    previewPanel_->setVisible(false);
    cl->addWidget(previewPanel_);

    root->addWidget(left);
    root->addWidget(center, 1);
    root->addWidget(right);
    root->addWidget(toolbar);
    setCentralWidget(central);
    buildStatusBar();

    busyControls_ = {left, right, toolbar, viewport_, previewPanel_, menuBar()};
}

void MainWindow::buildMenus() {
    QMenuBar* mb = menuBar();
    mb->setNativeMenuBar(false);

    auto add = [](QMenu* m, const QString& text, std::function<void()> fn) {
        QAction* a = m->addAction(text);
        QObject::connect(a, &QAction::triggered, m, [fn]() { if (fn) fn(); });
        return a;
    };

    QMenu* file = mb->addMenu(QStringLiteral("File"));
    add(file, QStringLiteral("Import Model...\tCtrl+I"), [this]() { onImportModel(); });
    file->addSeparator();
    add(file, QStringLiteral("New Project\tCtrl+N"), [this]() { onNewProject(); });
    add(file, QStringLiteral("Open Project...\tCtrl+O"), [this]() { onOpenProject(); });
    add(file, QStringLiteral("Save Project\tCtrl+S"), [this]() { onSaveProject(); });
    add(file, QStringLiteral("Save Project As...\tCtrl+Shift+S"), [this]() { onSaveProjectAs(); });
    file->addSeparator();
    add(file, QStringLiteral("Export G-code...\tCtrl+E"), [this]() { onExportGcode(); });
    add(file, QStringLiteral("Export G-code as .gcode.3mf..."), [this]() { onExportGcode3mf(); });
    add(file, QStringLiteral("Send G-code to Duet 3 6HC..."), [this]() { onDuet(); });
    file->addSeparator();
    add(file, QStringLiteral("Exit\tAlt+F4"), [this]() { close(); });

    QMenu* edit = mb->addMenu(QStringLiteral("Edit"));
    add(edit, QStringLiteral("Undo\tCtrl+Z"), [this]() { undo(); });
    add(edit, QStringLiteral("Redo\tCtrl+Y"), [this]() { redo(); });
    edit->addSeparator();
    add(edit, QStringLiteral("Duplicate Model\tCtrl+D"), [this]() { onDuplicateObject(); });
    add(edit, QStringLiteral("Delete Model\tDelete"), [this]() { onDeleteObject(); });
    edit->addSeparator();
    add(edit, QStringLiteral("Per-Object Settings...\tCtrl+P"), [this]() { onEditObjectOverrides(); });

    QMenu* view = mb->addMenu(QStringLiteral("View"));
    add(view, QStringLiteral("Reset View\tHome"), [this]() { viewport_->resetView(); });
    add(view, QStringLiteral("Iso"), [this]() { viewport_->viewIso(); });
    add(view, QStringLiteral("Top"), [this]() { viewport_->viewTop(); });
    add(view, QStringLiteral("Front"), [this]() { viewport_->viewFront(); });
    add(view, QStringLiteral("Right"), [this]() { viewport_->viewRight(); });
    view->addSeparator();
    add(view, QStringLiteral("Overhang Heatmap"), [this]() { setOverhangHeatmap(!overhangHeat_); });
    add(view, QStringLiteral("Compare Reference Layouts..."), [this]() { showLayoutCompare(); });

    QMenu* mesh = mb->addMenu(QStringLiteral("Mesh"));
    add(mesh, QStringLiteral("Place on Bed\tCtrl+T"), [this]() { onPlaceOnBed(); });
    add(mesh, QStringLiteral("Center and Arrange\tCtrl+R"), [this]() { onCenterArrange(); });
    mesh->addSeparator();
    add(mesh, QStringLiteral("Mirror X"), [this]() { onMirror(0); });
    add(mesh, QStringLiteral("Mirror Y"), [this]() { onMirror(1); });
    add(mesh, QStringLiteral("Mirror Z"), [this]() { onMirror(2); });
    add(mesh, QStringLiteral("Reset Transform"), [this]() { onResetTransform(); });
    mesh->addSeparator();
    add(mesh, QStringLiteral("Cut...\tCtrl+K"), [this]() { onCut(); });
    add(mesh, QStringLiteral("Free-Form Cut Plane..."), [this]() { onFreeformCut(); });
    add(mesh, QStringLiteral("Place on Face..."), [this]() { onPlaceOnFace(); });
    add(mesh, QStringLiteral("Reduce Mesh..."), [this]() { onReduceMesh(); });
    add(mesh, QStringLiteral("Emboss Text..."), [this]() { onEmbossText(); });
    add(mesh, QStringLiteral("Measure...\tCtrl+M"), [this]() { onMeasure(); });
    mesh->addSeparator();
    add(mesh, QStringLiteral("Repair Mesh (fix normals and holes)"), [this]() { onRepairMesh(); });
    add(mesh, QStringLiteral("Add Settings Modifier..."), [this]() { onAddModifier(ss::ModifierKind::Settings); });
    add(mesh, QStringLiteral("Add Support Blocker Volume..."), [this]() { onAddModifier(ss::ModifierKind::SupportBlocker); });
    add(mesh, QStringLiteral("Add Support Enforcer Volume..."), [this]() { onAddModifier(ss::ModifierKind::SupportEnforcer); });
    add(mesh, QStringLiteral("Remove Modifiers"), [this]() { onRemoveModifiers(); });

    QMenu* tools = mb->addMenu(QStringLiteral("Tools"));
    add(tools, QStringLiteral("Printer & Filament Settings..."), [this]() { onPrinterProfile(); });
    add(tools, QStringLiteral("Duet 3 6HC (SBC) Connection..."), [this]() { onDuet(); });
    add(tools, QStringLiteral("Save Configuration File..."), [this]() { onSaveConfigFile(); });
    add(tools, QStringLiteral("Load Configuration File..."), [this]() { onLoadConfigFile(); });
    tools->addSeparator();
    add(tools, QStringLiteral("Process Settings...\tCtrl+Shift+P"), [this]() { onEditProcess(); });
    add(tools, QStringLiteral("Z-Axis Contouring..."), [this]() { onEditZContour(); });
    add(tools, QStringLiteral("Variable Settings (Z ranges)..."), [this]() { onEditProcess(); });
    add(tools, QStringLiteral("Import Orca/Bambu/Prusa Profile..."), [this]() { onImportExternalProfile(); });
    add(tools, QStringLiteral("Extruders and Tools..."), [this]() { onExtruders(); });
    tools->addSeparator();
    add(tools, QStringLiteral("Add Support (Paint)"), [this]() { onPaintSupport(false); });
    add(tools, QStringLiteral("Remove Support (Paint)"), [this]() { onPaintSupport(true); });
    add(tools, QStringLiteral("Paint Seam"), [this]() { onPaintSeam(); });
    QMenu* paintMat = tools->addMenu(QStringLiteral("Paint Material"));
    for (int t = 0; t < 16; ++t) {
        add(paintMat, QStringLiteral("Tool %1").arg(t + 1), [this, t]() { onPaintMaterial(t); });
    }
    add(tools, QStringLiteral("Clear Paint on Selected Model"), [this]() { onClearPaint(); });
    QMenu* cal = tools->addMenu(QStringLiteral("Calibration"));
    for (const std::string& ct : ss::Calibration::types()) {
        add(cal, qs(ct), [this, ct]() { onCalibration(ct); });
    }
    tools->addSeparator();
    QAction* simAct = add(tools, QStringLiteral("Machine Simulation"), [this]() { onMachineSimulation(); });
    simAct->setCheckable(true);
    tools->addSeparator();
    add(tools, QStringLiteral("Add Plate"), [this]() { onAddPlate(); });
    add(tools, QStringLiteral("Remove Last Plate"), [this]() { onRemovePlate(); });
    tools->addSeparator();
    add(tools, QStringLiteral("Slice\tF6"), [this]() { onSlice(); });
    add(tools, QStringLiteral("Preview\tF5"), [this]() { togglePreview(); });

    QMenu* help = mb->addMenu(QStringLiteral("Help"));
    add(help, QStringLiteral("About SlicerStudio"), [this]() { onAbout(); });
}

QWidget* MainWindow::buildLeftPanel() {
    QWidget* panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("leftPanel"));
    panel->setFixedWidth(285);
    panel->setStyleSheet(QStringLiteral("#leftPanel { background-color: #262b34; border-right: 1px solid #343b47; }"));
    QVBoxLayout* lay = new QVBoxLayout(panel);
    lay->setContentsMargins(8, 8, 8, 8);
    lay->setSpacing(5);

    auto sectionTitle = [](const QString& text) {
        QLabel* l = new QLabel(text);
        QFont f = l->font();
        f.setBold(true);
        f.setPixelSize(13);
        l->setFont(f);
        return l;
    };
    lay->addWidget(sectionTitle(QStringLiteral("Models & Processes")));

    auto boldLabel = [](const QString& text) {
        QLabel* l = new QLabel(text);
        QFont f = l->font();
        f.setWeight(QFont::DemiBold);
        l->setFont(f);
        return l;
    };
    lay->addWidget(boldLabel(QStringLiteral("Models")));

    modelsList_ = new QListWidget(panel);
    modelsList_->setMinimumHeight(140);
    modelsList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(modelsList_, &QListWidget::currentRowChanged, this, [this](int) { onModelRowChanged(); });
    connect(modelsList_, &QListWidget::itemChanged, this, [this](QListWidgetItem* it) {
        if (updatingLists_) return;
        int idx = modelsList_->row(it);
        if (idx < 0 || idx >= (int)session_.objects.size()) return;
        bool vis = it->checkState() == Qt::Checked;
        if (session_.objects[idx].visible == vis) return;
        session_.objects[idx].visible = vis;
        session_.modified = true;
        invalidateSlice();
        updateTitle();
        viewport_->refresh();
    });
    connect(modelsList_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* it = modelsList_->itemAt(pos);
        if (it) {
            QSignalBlocker blocker(modelsList_);
            modelsList_->setCurrentRow(modelsList_->row(it));
            onModelRowChanged();
        }
        QMenu* menu = buildModelsContextMenu();
        if (menu) menu->popup(modelsList_->viewport()->mapToGlobal(pos));
    });
    lay->addWidget(modelsList_, 1);

    auto smallBtn = [](const QString& text, std::function<void()> fn) {
        QPushButton* b = new QPushButton(text);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        QObject::connect(b, &QPushButton::clicked, b, [fn]() { fn(); });
        return b;
    };
    QGridLayout* modelBtns = new QGridLayout();
    modelBtns->setSpacing(5);
    modelBtns->addWidget(smallBtn(QStringLiteral("Import..."), [this]() { onImportModel(); }), 0, 0);
    modelBtns->addWidget(smallBtn(QStringLiteral("Duplicate"), [this]() { onDuplicateObject(); }), 0, 1);
    modelBtns->addWidget(smallBtn(QStringLiteral("Delete"), [this]() { onDeleteObject(); }), 1, 0);
    modelBtns->addWidget(smallBtn(QStringLiteral("Object Settings..."), [this]() { onEditObjectOverrides(); }), 1, 1);
    QPushButton* arrangeBtn = smallBtn(QStringLiteral("Auto Arrange"), [this]() { onCenterArrange(); });
    arrangeBtn->setToolTip(QStringLiteral("Centre and nest all models on the active plate (Ctrl+R)."));
    modelBtns->addWidget(arrangeBtn, 2, 0, 1, 2);
    lay->addLayout(modelBtns);

    autoArrange_ = new QCheckBox(QStringLiteral("Auto arrange when models are added"));
    autoArrange_->setToolTip(QStringLiteral("Arrange the active plate after Import or Duplicate."));
    lay->addWidget(autoArrange_);

    // Plate selector (multi-plate projects).
    QHBoxLayout* plateBar = new QHBoxLayout();
    plateBar->setSpacing(4);
    QPushButton* prevPlate = smallBtn(QStringLiteral("<"), [this]() { onPrevPlate(); });
    prevPlate->setToolTip(QStringLiteral("Previous plate"));
    plateLabel_ = new QLabel(QStringLiteral("Plate 1/1"));
    plateLabel_->setAlignment(Qt::AlignCenter);
    QPushButton* nextPlate = smallBtn(QStringLiteral(">"), [this]() { onNextPlate(); });
    nextPlate->setToolTip(QStringLiteral("Next plate"));
    QPushButton* addPlate = smallBtn(QStringLiteral("+"), [this]() { onAddPlate(); });
    addPlate->setToolTip(QStringLiteral("Add a plate. New models go to the active plate."));
    QPushButton* delPlate = smallBtn(QStringLiteral("-"), [this]() { onRemovePlate(); });
    delPlate->setToolTip(QStringLiteral("Remove the last plate. Its models move to the previous plate."));
    plateBar->addWidget(prevPlate);
    plateBar->addWidget(plateLabel_, 1);
    plateBar->addWidget(nextPlate);
    plateBar->addWidget(addPlate);
    plateBar->addWidget(delPlate);
    lay->addLayout(plateBar);

    QLabel* procLbl = boldLabel(QStringLiteral("Processes"));
    procLbl->setContentsMargins(0, 4, 0, 0);
    lay->addWidget(procLbl);

    processList_ = new QListWidget(panel);
    processList_->setMinimumHeight(100);
    processList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(processList_, &QListWidget::currentRowChanged, this, [this](int) { onProcessRowChanged(); });
    connect(processList_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) { onEditProcess(); });
    connect(processList_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* it = processList_->itemAt(pos);
        if (it) {
            QSignalBlocker blocker(processList_);
            processList_->setCurrentRow(processList_->row(it));
        }
        QMenu* menu = buildProcessContextMenu();
        if (menu) menu->popup(processList_->viewport()->mapToGlobal(pos));
    });
    lay->addWidget(processList_, 1);

    QGridLayout* procBtns = new QGridLayout();
    procBtns->setSpacing(5);
    procBtns->addWidget(smallBtn(QStringLiteral("Add..."), [this]() { onAddProcess(); }), 0, 0);
    procBtns->addWidget(smallBtn(QStringLiteral("Duplicate"), [this]() { onDuplicateProcess(); }), 0, 1);
    procBtns->addWidget(smallBtn(QStringLiteral("Remove"), [this]() { onRemoveProcess(); }), 1, 0);
    procBtns->addWidget(smallBtn(QStringLiteral("Edit Process..."), [this]() { onEditProcess(); }), 1, 1);
    QPushButton* zBtn = smallBtn(QStringLiteral("Z-Contour..."), [this]() { onEditZContour(); });
    procBtns->addWidget(zBtn, 2, 0, 1, 2);
    lay->addLayout(procBtns);

    return panel;
}

QMenu* MainWindow::buildProcessContextMenu() {
    QMenu* menu = new QMenu(this);
    auto add = [menu](const QString& text, std::function<void()> fn) {
        QAction* a = menu->addAction(text);
        QObject::connect(a, &QAction::triggered, menu, [fn]() { if (fn) fn(); });
    };
    add(QStringLiteral("Edit Process Settings..."), [this]() { onEditProcess(); });
    add(QStringLiteral("Z-Axis Contouring..."), [this]() { onEditZContour(); });
    menu->addSeparator();
    add(QStringLiteral("Add Process..."), [this]() { onAddProcess(); });
    add(QStringLiteral("Duplicate Process"), [this]() { onDuplicateProcess(); });
    add(QStringLiteral("Remove Process"), [this]() { onRemoveProcess(); });
    return menu;
}

QMenu* MainWindow::buildModelsContextMenu() {
    QMenu* menu = new QMenu(this);
    auto add = [menu](const QString& text, std::function<void()> fn) {
        QAction* a = menu->addAction(text);
        QObject::connect(a, &QAction::triggered, menu, [fn]() { if (fn) fn(); });
    };
    QMenu* assign = menu->addMenu(QStringLiteral("Assign Process"));
    {
        QAction* a = assign->addAction(QStringLiteral("Active process"));
        QObject::connect(a, &QAction::triggered, assign, [this]() { assignProcess(selected_, -1); });
        for (int i = 0; i < (int)session_.processes.size(); ++i) {
            QAction* pa = assign->addAction(qs(session_.processes[i].name));
            QObject::connect(pa, &QAction::triggered, assign, [this, i]() { assignProcess(selected_, i); });
        }
    }
    menu->addSeparator();
    add(QStringLiteral("Per-Object Settings..."), [this]() { onEditObjectOverrides(); });
    QMenu* extruderMenu = menu->addMenu(QStringLiteral("Extruder"));
    for (int t = 0; t < 16; ++t) {
        add(QStringLiteral("Tool %1").arg(t + 1), [this, t]() {
            if (selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
            pushUndo();
            session_.objects[(size_t)selected_].extruder = t;
            session_.modified = true;
            invalidateSlice();
            status(QStringLiteral("Model assigned to tool %1.").arg(t + 1));
            updateTitle();
        });
    }
    add(QStringLiteral("Place on Bed"), [this]() { onPlaceOnBed(); });
    add(QStringLiteral("Mirror X"), [this]() { onMirror(0); });
    add(QStringLiteral("Mirror Y"), [this]() { onMirror(1); });
    add(QStringLiteral("Mirror Z"), [this]() { onMirror(2); });
    add(QStringLiteral("Cut..."), [this]() { onCut(); });
    add(QStringLiteral("Free-Form Cut Plane..."), [this]() { onFreeformCut(); });
    add(QStringLiteral("Place on Face..."), [this]() { onPlaceOnFace(); });
    add(QStringLiteral("Reduce Mesh..."), [this]() { onReduceMesh(); });
    add(QStringLiteral("Emboss Text..."), [this]() { onEmbossText(); });
    add(QStringLiteral("Repair Mesh"), [this]() { onRepairMesh(); });
    add(QStringLiteral("Add Settings Modifier..."), [this]() { onAddModifier(ss::ModifierKind::Settings); });
    add(QStringLiteral("Add Support Blocker Volume..."), [this]() { onAddModifier(ss::ModifierKind::SupportBlocker); });
    add(QStringLiteral("Add Support Enforcer Volume..."), [this]() { onAddModifier(ss::ModifierKind::SupportEnforcer); });
    add(QStringLiteral("Remove Modifiers"), [this]() { onRemoveModifiers(); });
    add(QStringLiteral("Move to Next Plate"), [this]() { onMoveToNextPlate(); });
    add(QStringLiteral("Duplicate"), [this]() { onDuplicateObject(); });
    add(QStringLiteral("Delete"), [this]() { onDeleteObject(); });
    return menu;
}

QWidget* MainWindow::buildRightPanel() {
    QWidget* outer = new QWidget(this);
    outer->setObjectName(QStringLiteral("rightPanel"));
    outer->setFixedWidth(322);
    outer->setStyleSheet(QStringLiteral("#rightPanel { background-color: #262b34; border-left: 1px solid #343b47; }"));
    QVBoxLayout* ol = new QVBoxLayout(outer);
    ol->setContentsMargins(0, 0, 0, 0);
    ol->setSpacing(0);

    QScrollArea* scroll = new QScrollArea(outer);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
    scroll->viewport()->setStyleSheet(QStringLiteral("background: transparent;"));

    QWidget* panel = new QWidget(scroll);
    panel->setStyleSheet(QStringLiteral("background: transparent;"));
    QVBoxLayout* lay = new QVBoxLayout(panel);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(8);

    QLabel* title = new QLabel(QStringLiteral("Model Settings"));
    {
        QFont f = title->font();
        f.setBold(true);
        f.setPixelSize(13);
        title->setFont(f);
    }
    lay->addWidget(title);

    auto makeSpin = [](double lo, double hi, double inc, int decimals, double value, const QString& tip) {
        QDoubleSpinBox* sp = new QDoubleSpinBox();
        sp->setRange(lo, hi);
        sp->setSingleStep(inc);
        sp->setDecimals(decimals);
        sp->setValue(value);
        sp->setFixedWidth(72);
        sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
        sp->setKeyboardTracking(false);
        sp->setToolTip(tip);
        return sp;
    };
    const QString names[3] = {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};
    auto makeTransformRow = [&](const QString& label, QDoubleSpinBox* spins[3], double lo, double hi,
                                double inc, int decimals, const QString& suffix, double initial, bool isScale) {
        QHBoxLayout* row = new QHBoxLayout();
        row->setSpacing(3);
        QLabel* l = new QLabel(label);
        l->setFixedWidth(54);
        l->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
        row->addWidget(l);
        for (int k = 0; k < 3; ++k) {
            QLabel* ax = new QLabel(names[k]);
            ax->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 11px;"));
            row->addWidget(ax);
            QDoubleSpinBox* sp = makeSpin(lo, hi, inc, decimals, initial,
                label + QStringLiteral(" ") + names[k] + QStringLiteral(" (") + suffix + QStringLiteral(")"));
            spins[k] = sp;
            connect(sp, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, k, isScale](double) {
                if (updatingPanel_) return;
                if (isScale) lastScaleEdited_ = k;
                onTransformEdited();
            });
            row->addWidget(sp, 1);
        }
        lay->addLayout(row);
    };
    makeTransformRow(QStringLiteral("Position"), pos_, -2000, 2000, 0.5, 2, QStringLiteral("mm"), 0, false);
    makeTransformRow(QStringLiteral("Rotation"), rot_, -360, 360, 5, 1, QStringLiteral("deg"), 0, false);
    makeTransformRow(QStringLiteral("Scale"), scale_, 1, 5000, 1, 1, QStringLiteral("%"), 100, true);

    uniform_ = new QCheckBox(QStringLiteral("Lock aspect ratio (uniform scale)"));
    uniform_->setChecked(true);
    lay->addWidget(uniform_);

    modelInfo_ = new QLabel(QStringLiteral("No model selected."));
    modelInfo_->setWordWrap(true);
    modelInfo_->setMinimumHeight(46);
    lay->addWidget(modelInfo_);

    auto panelBtn = [](const QString& text, std::function<void()> fn, const QString& tip = QString()) {
        QPushButton* b = new QPushButton(text);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (!tip.isEmpty()) b->setToolTip(tip);
        QObject::connect(b, &QPushButton::clicked, b, [fn]() { if (fn) fn(); });
        return b;
    };
    QGridLayout* grid = new QGridLayout();
    grid->setSpacing(5);
    grid->addWidget(panelBtn(QStringLiteral("Place on Bed"), [this]() { onPlaceOnBed(); },
        QStringLiteral("Drop the selected model to the bed (Ctrl+T)")), 0, 0);
    grid->addWidget(panelBtn(QStringLiteral("Center on Bed"), [this]() { onCenterOnBed(); }), 0, 1);
    grid->addWidget(panelBtn(QStringLiteral("Reset Transform"), [this]() { onResetTransform(); }), 1, 0);
    grid->addWidget(panelBtn(QStringLiteral("Cut..."), [this]() { onCut(); }), 1, 1);
    grid->addWidget(panelBtn(QStringLiteral("Mirror X"), [this]() { onMirror(0); }), 2, 0);
    grid->addWidget(panelBtn(QStringLiteral("Mirror Y"), [this]() { onMirror(1); }), 2, 1);
    grid->addWidget(panelBtn(QStringLiteral("Mirror Z"), [this]() { onMirror(2); }), 3, 0);
    grid->addWidget(panelBtn(QStringLiteral("Measure"), [this]() { onMeasure(); }), 3, 1);
    overridesBtn_ = panelBtn(QStringLiteral("Object Settings..."), [this]() { onEditObjectOverrides(); });
    grid->addWidget(overridesBtn_, 4, 0, 1, 2);
    lay->addLayout(grid);

    QLabel* hint = new QLabel(QStringLiteral(
        "Left-drag: orbit. Middle-drag or Shift+drag: pan. Wheel: zoom.\n"
        "Click a model to select it. Use the Process buttons on the left to change settings."));
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 11px;"));
    lay->addWidget(hint);
    lay->addStretch(1);

    scroll->setWidget(panel);
    ol->addWidget(scroll);
    return outer;
}

QWidget* MainWindow::makeToolButton(const QString& label, const QString& icon, const QString& tip,
    std::function<void()> onClick) {
    QToolButton* b = new QToolButton();
    b->setText(label);
    b->setIcon(ssgui::iconFor(icon, 24));
    b->setIconSize(QSize(24, 24));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setFixedWidth(84);
    b->setToolTip(tip);
    connect(b, &QToolButton::clicked, b, [onClick]() { if (onClick) onClick(); });
    return b;
}

QToolButton* MainWindow::makeToolToggle(const QString& label, const QString& icon, const QString& tip,
    std::function<void(bool)> onToggled) {
    QToolButton* b = new QToolButton();
    b->setText(label);
    b->setIcon(ssgui::iconFor(icon, 24));
    b->setIconSize(QSize(24, 24));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setFixedWidth(84);
    b->setToolTip(tip);
    b->setCheckable(true);
    connect(b, &QToolButton::toggled, b, [this, onToggled](bool on) {
        if (!updatingTools_) onToggled(on);
    });
    return b;
}

QWidget* MainWindow::buildToolBar() {
    QWidget* outer = new QWidget(this);
    outer->setObjectName(QStringLiteral("toolBarPanel"));
    outer->setFixedWidth(96);
    outer->setStyleSheet(QStringLiteral("#toolBarPanel { background-color: #262b34; border-left: 1px solid #343b47; }"));
    QVBoxLayout* ol = new QVBoxLayout(outer);
    ol->setContentsMargins(0, 0, 0, 0);
    ol->setSpacing(0);

    QScrollArea* scroll = new QScrollArea(outer);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
    scroll->viewport()->setStyleSheet(QStringLiteral("background: transparent;"));

    QWidget* bar = new QWidget(scroll);
    bar->setStyleSheet(QStringLiteral("background: transparent;"));
    QVBoxLayout* lay = new QVBoxLayout(bar);
    lay->setContentsMargins(4, 6, 4, 6);
    lay->setSpacing(1);

    auto sepLine = []() {
        QFrame* f = new QFrame();
        f->setFixedHeight(1);
        f->setStyleSheet(QStringLiteral("background-color: #343b47; margin: 5px 10px;"));
        return f;
    };

    lay->addWidget(makeToolButton(QStringLiteral("Import"), QStringLiteral("import"),
        QStringLiteral("Import an STL, OBJ or 3MF model (Ctrl+I)."), [this]() { onImportModel(); }), 0, Qt::AlignHCenter);
    lay->addWidget(sepLine());

    actSelect_ = makeToolToggle(QStringLiteral("Select"), QStringLiteral("select"),
        QStringLiteral("Select a model. Drag to orbit the view."), [this](bool on) {
            if (on) setTool(ssgui::ViewTool::Select);
            else recheckIfActive(actSelect_, ssgui::ViewTool::Select);
        });
    lay->addWidget(actSelect_, 0, Qt::AlignHCenter);

    actMove_ = makeToolToggle(QStringLiteral("Move"), QStringLiteral("move"),
        QStringLiteral("Drag the selected model on the bed."), [this](bool on) {
            if (on) {
                setTool(ssgui::ViewTool::Move);
                status(QStringLiteral("Move: drag the selected model on the bed."));
            } else {
                recheckIfActive(actMove_, ssgui::ViewTool::Move);
            }
        });
    lay->addWidget(actMove_, 0, Qt::AlignHCenter);

    lay->addWidget(makeToolButton(QStringLiteral("Add Support"), QStringLiteral("tree"),
        QStringLiteral("Paint support to add: click or drag on the model under a surface. A support column is added below it."),
        [this]() { onPaintSupport(false); }), 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Remove Support"), QStringLiteral("delete"),
        QStringLiteral("Paint support to remove: click or drag on the model. Supports under the stroke are removed."),
        [this]() { onPaintSupport(true); }), 0, Qt::AlignHCenter);
    {
        QDoubleSpinBox* brush = new QDoubleSpinBox();
        brush->setRange(1.0, 30.0);
        brush->setSingleStep(0.5);
        brush->setDecimals(1);
        brush->setValue(5.0);
        brush->setSuffix(QStringLiteral(" mm"));
        brush->setFixedWidth(84);
        brush->setToolTip(QStringLiteral("Support paint brush width."));
        connect(brush, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            if (viewport_) viewport_->paintRadius = std::max(0.5, v * 0.5);
        });
        lay->addWidget(brush, 0, Qt::AlignHCenter);
    }

    lay->addWidget(makeToolButton(QStringLiteral("Scale"), QStringLiteral("scale"),
        QStringLiteral("Edit the scale in the Model Settings panel."), [this]() {
            setTool(ssgui::ViewTool::Select);
            scale_[0]->setFocus();
        }), 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Rotate"), QStringLiteral("rotate"),
        QStringLiteral("Edit the rotation in the Model Settings panel."), [this]() {
            setTool(ssgui::ViewTool::Select);
            rot_[0]->setFocus();
        }), 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Mirror X"), QStringLiteral("mirror"),
        QStringLiteral("Mirror the selected model on the X axis."), [this]() { onMirror(0); }), 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Cut"), QStringLiteral("cut"),
        QStringLiteral("Cut the selected model with a plane."), [this]() { onCut(); }), 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Place on Bed"), QStringLiteral("bed"),
        QStringLiteral("Drop the selected model to the bed (Ctrl+T)."), [this]() { onPlaceOnBed(); }), 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Arrange"), QStringLiteral("arrange"),
        QStringLiteral("Auto arrange: centre and nest all models on the active plate (Ctrl+R)."), [this]() { onCenterArrange(); }), 0, Qt::AlignHCenter);

    actMeasure_ = makeToolToggle(QStringLiteral("Measure"), QStringLiteral("measure"),
        QStringLiteral("Click two points on the model or the bed."), [this](bool on) {
            if (on) onMeasure();
            else recheckIfActive(actMeasure_, ssgui::ViewTool::Measure);
        });
    lay->addWidget(actMeasure_, 0, Qt::AlignHCenter);
    lay->addWidget(sepLine());

    lay->addWidget(makeToolButton(QStringLiteral("Slice"), QStringLiteral("slice"),
        QStringLiteral("Slice all visible models with the active process (F6)."), [this]() { onSlice(); }), 0, Qt::AlignHCenter);
    actPreview_ = makeToolToggle(QStringLiteral("Preview"), QStringLiteral("preview"),
        QStringLiteral("Show the toolpath preview (F5)."), [this](bool on) { onPreviewToggled(on); });
    lay->addWidget(actPreview_, 0, Qt::AlignHCenter);
    lay->addWidget(makeToolButton(QStringLiteral("Export"), QStringLiteral("export"),
        QStringLiteral("Export the sliced G-code file (Ctrl+E)."), [this]() { onExportGcode(); }), 0, Qt::AlignHCenter);
    lay->addStretch(1);

    scroll->setWidget(bar);
    ol->addWidget(scroll);
    return outer;
}

QWidget* MainWindow::buildPreviewPanel() {
    QWidget* panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("previewPanel"));
    panel->setStyleSheet(QStringLiteral("#previewPanel { background-color: #262b34; border-top: 1px solid #343b47; }"));
    QVBoxLayout* outer = new QVBoxLayout(panel);
    outer->setContentsMargins(12, 6, 12, 8);
    outer->setSpacing(5);

    QHBoxLayout* row1 = new QHBoxLayout();
    row1->setSpacing(8);
    playBtn_ = new QPushButton(QStringLiteral("Play"));
    playBtn_->setCheckable(true);
    playBtn_->setFixedWidth(84);
    connect(playBtn_, &QPushButton::toggled, this, [this](bool on) {
        if (!updatingPlay_) onPlayToggled(on);
    });
    row1->addWidget(playBtn_);
    row1->addWidget(new QLabel(QStringLiteral("Layer:")));
    layerSlider_ = new QSlider(Qt::Horizontal);
    layerSlider_->setRange(0, 0);
    layerSlider_->setSingleStep(1);
    layerSlider_->setPageStep(1);
    layerSlider_->setTracking(true);
    connect(layerSlider_, &QSlider::valueChanged, this, [this](int v) {
        if (!updatingSlider_) onLayerSlider(v);
    });
    row1->addWidget(layerSlider_, 1);
    layerLabel_ = new QLabel(QStringLiteral("Layer 0 / 0"));
    layerLabel_->setMinimumWidth(170);
    row1->addWidget(layerLabel_);
    row1->addWidget(new QLabel(QStringLiteral("Speed:")));
    speedSlider_ = new QSlider(Qt::Horizontal);
    speedSlider_->setRange(1, 100);
    speedSlider_->setValue(10);
    speedSlider_->setSingleStep(1);
    speedSlider_->setPageStep(1);
    speedSlider_->setFixedWidth(110);
    speedSlider_->setToolTip(QStringLiteral("Simulation speed: toolpath moves shown per frame."));
    connect(speedSlider_, &QSlider::valueChanged, this, [this](int v) { onSpeedChanged(v); });
    row1->addWidget(speedSlider_);
    speedLabel_ = new QLabel(QStringLiteral("10 moves/tick"));
    speedLabel_->setMinimumWidth(96);
    row1->addWidget(speedLabel_);
    showModelCheck_ = new QCheckBox(QStringLiteral("Show model"));
    showModelCheck_->setToolTip(QStringLiteral("Show the solid model as a ghost behind the toolpaths."));
    connect(showModelCheck_, &QCheckBox::toggled, this, [this](bool on) {
        viewport_->setShowModelInPreview(on);
    });
    row1->addWidget(showModelCheck_);
    row1->addWidget(new QLabel(QStringLiteral("Line thickness:")));
    QDoubleSpinBox* lineThicknessSpin = new QDoubleSpinBox(panel);
    lineThicknessSpin->setRange(0.5, 4.0);
    lineThicknessSpin->setSingleStep(0.1);
    lineThicknessSpin->setDecimals(1);
    lineThicknessSpin->setValue(1.0);
    lineThicknessSpin->setSuffix(QStringLiteral("x"));
    lineThicknessSpin->setFixedWidth(66);
    lineThicknessSpin->setToolTip(QStringLiteral("Width scale of the preview extrusion strands. 1.0x uses the real line width from the process settings."));
    connect(lineThicknessSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        viewport_->setLayerLineScale(v);
    });
    row1->addWidget(lineThicknessSpin);
    QPushButton* layerHeightBtn = new QPushButton(QStringLiteral("Layer height..."));
    layerHeightBtn->setToolTip(QStringLiteral("Change the layer height of the current preview layer. Slice again to apply."));
    connect(layerHeightBtn, &QPushButton::clicked, this, [this]() { onEditLayerHeight(); });
    row1->addWidget(layerHeightBtn);
    outer->addLayout(row1);

    statsLabel_ = new QLabel(QString());
    outer->addWidget(statsLabel_);

    // Feature legend.
    QHBoxLayout* row3 = new QHBoxLayout();
    row3->setSpacing(8);
    QLabel* showLbl = new QLabel(QStringLiteral("Show:"));
    showLbl->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
    row3->addWidget(showLbl);
    QWidget* legend = new QWidget(panel);
    legend->setStyleSheet(QStringLiteral("background: transparent;"));
    QGridLayout* lg = new QGridLayout(legend);
    lg->setContentsMargins(0, 0, 0, 0);
    lg->setHorizontalSpacing(10);
    lg->setVerticalSpacing(1);
    const QString shortNames[ss::FEATURE_COUNT] = {
        QStringLiteral("Travel"), QStringLiteral("Skirt"), QStringLiteral("Brim"),
        QStringLiteral("Outer wall"), QStringLiteral("Inner wall"), QStringLiteral("Solid"),
        QStringLiteral("Infill"), QStringLiteral("Bridge"), QStringLiteral("Support"),
        QStringLiteral("Support iface"), QStringLiteral("Gap fill"), QStringLiteral("Ironing"),
        QStringLiteral("Prime tower")
    };
    for (int f = 0; f < ss::FEATURE_COUNT; ++f) {
        ss::Feature feat = (ss::Feature)f;
        QColor col = ssgui::Viewport::featureColor(feat);
        QWidget* cell = new QWidget(legend);
        cell->setStyleSheet(QStringLiteral("background: transparent;"));
        QHBoxLayout* ch = new QHBoxLayout(cell);
        ch->setContentsMargins(0, 0, 0, 0);
        ch->setSpacing(4);
        QLabel* swatch = new QLabel(cell);
        swatch->setFixedSize(11, 11);
        swatch->setStyleSheet(QStringLiteral("background-color: rgb(%1,%2,%3); border-radius: 2px;")
            .arg(col.red()).arg(col.green()).arg(col.blue()));
        ch->addWidget(swatch);
        QCheckBox* cb = new QCheckBox(shortNames[f], cell);
        cb->setChecked(feat != ss::Feature::Travel);
        cb->setToolTip(qs(ss::SettingsTable::featureName(feat)));
        connect(cb, &QCheckBox::toggled, this, [this](bool) {
            if (!updatingLegend_) syncViewportFeatures();
        });
        ch->addWidget(cb);
        legendChecks_.push_back(cb);
        lg->addWidget(cell, f / 6, f % 6);
    }
    row3->addWidget(legend, 1);
    outer->addLayout(row3);
    syncViewportFeatures();
    return panel;
}

// ---------------------------------------------------------------------------------------
// Lists, panels, helpers
// ---------------------------------------------------------------------------------------

void MainWindow::status(const QString& msg) {
    if (statusText_) statusText_->setText(msg);
}

void MainWindow::setTool(ssgui::ViewTool tool) {
    viewport_->setTool(tool);
    updatingTools_ = true;
    actSelect_->setChecked(tool == ssgui::ViewTool::Select);
    actMove_->setChecked(tool == ssgui::ViewTool::Move);
    actMeasure_->setChecked(tool == ssgui::ViewTool::Measure);
    updatingTools_ = false;
}

void MainWindow::recheckIfActive(QToolButton* btn, ssgui::ViewTool tool) {
    if (viewport_->tool() != tool) return;
    updatingTools_ = true;
    btn->setChecked(true);
    updatingTools_ = false;
}

void MainWindow::refreshModelsList() {
    QSignalBlocker blocker(modelsList_);
    updatingLists_ = true;
    modelsList_->clear();
    for (int i = 0; i < (int)session_.objects.size(); ++i) {
        const ss::SceneObject& o = session_.objects[i];
        QString procName = (o.processIndex >= 0 && o.processIndex < (int)session_.processes.size())
            ? qs(session_.processes[o.processIndex].name)
            : QStringLiteral("active process");
        QString text = qs(o.name) + QStringLiteral("  [") + procName + QStringLiteral("]") +
            (o.overrides.isEmpty() ? QString() : QStringLiteral(" *")) +
            (o.modifiers.empty() ? QString() : QStringLiteral(" +%1 mod").arg((int)o.modifiers.size()));
        QListWidgetItem* it = new QListWidgetItem(text);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(o.visible ? Qt::Checked : Qt::Unchecked);
        it->setToolTip(o.filePath.empty() ? qs(o.name) : qs(o.filePath));
        modelsList_->addItem(it);
    }
    modelsList_->setCurrentRow(selected_ >= 0 && selected_ < modelsList_->count() ? selected_ : -1);
    updatingLists_ = false;
}

void MainWindow::refreshProcessesList() {
    QSignalBlocker blocker(processList_);
    updatingLists_ = true;
    processList_->clear();
    for (const ss::Process& p : session_.processes) processList_->addItem(qs(p.name));
    processList_->setCurrentRow(session_.activeProcess >= 0 && session_.activeProcess < (int)session_.processes.size()
        ? session_.activeProcess : -1);
    updatingLists_ = false;
}

void MainWindow::updateTransformPanel() {
    updatingPanel_ = true;
    bool has = selected_ >= 0 && selected_ < (int)session_.objects.size();
    if (has) {
        const ss::SceneObject& o = session_.objects[selected_];
        const ss::Settings& bs = session_.activeProcessObj().settings;
        // Position is shown in printer coordinates (X0 Y0 at the bed bottom-left corner).
        pos_[0]->setValue(o.position.x + bs.bedSizeX * 0.5);
        pos_[1]->setValue(o.position.y + bs.bedSizeY * 0.5);
        pos_[2]->setValue(o.position.z);
        for (int k = 0; k < 3; ++k) {
            rot_[k]->setValue(o.rotation[k]);
            scale_[k]->setValue(o.scale[k] * 100.0);
            pos_[k]->setEnabled(true);
            rot_[k]->setEnabled(true);
            scale_[k]->setEnabled(true);
        }
        overridesBtn_->setEnabled(true);
    } else {
        for (int k = 0; k < 3; ++k) {
            pos_[k]->setEnabled(false);
            rot_[k]->setEnabled(false);
            scale_[k]->setEnabled(false);
        }
        overridesBtn_->setEnabled(false);
    }
    updatingPanel_ = false;
    updateModelInfo();
}

void MainWindow::updateModelInfo() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        modelInfo_->setText(QStringLiteral("No model selected."));
        return;
    }
    const ss::SceneObject& o = session_.objects[selected_];
    ss::Vec3 sz = o.worldBounds().size();
    QString text = QStringLiteral("%1\nSize: %2 x %3 x %4 mm   Triangles: %5")
        .arg(qs(o.name))
        .arg(sz.x, 0, 'f', 1).arg(sz.y, 0, 'f', 1).arg(sz.z, 0, 'f', 1)
        .arg((int)o.mesh.triangles.size());
    if (!o.overrides.isEmpty())
        text += QStringLiteral("\nPer-object overrides: %1 setting(s)").arg(o.overrides.count());
    modelInfo_->setText(text);
}

void MainWindow::applyBedFromActiveProcess() {
    const ss::Settings& s = session_.activeProcessObj().settings;
    viewport_->setBed(ss::Vec3(s.bedSizeX, s.bedSizeY, s.bedSizeZ));
    // Position fields use the bed offset, so refresh them when the bed changes.
    updateTransformPanel();
}

void MainWindow::syncViewportFeatures() {
    updatingLegend_ = true;
    for (int f = 0; f < ss::FEATURE_COUNT; ++f) {
        bool on = f < (int)legendChecks_.size() && legendChecks_[f]->isChecked();
        viewport_->setFeatureVisible((ss::Feature)f, on);
    }
    updatingLegend_ = false;
}

void MainWindow::invalidateSlice() {
    if (session_.hasResult() || previewMode_) {
        session_.result.reset();
        if (previewMode_) {
            exitPreviewMode();
            status(QStringLiteral("Model or settings changed. Press Slice (F6) to refresh the preview."));
        }
    }
    updateTitle();
}

void MainWindow::updateTitle() {
    QString name = session_.projectPath.empty() ? QStringLiteral("Untitled") : dirName(session_.projectPath);
    QString title = QStringLiteral("SlicerStudio %1 - %2%3")
        .arg(QString::fromLatin1(ss::Slicer::VERSION))
        .arg(name)
        .arg(session_.modified ? QStringLiteral(" *") : QString());
    if (previewMode_) title += QStringLiteral(" [Preview]");
    if (busy_) title += QStringLiteral(" [Slicing...]");
    setWindowTitle(title);
}

// ---------------------------------------------------------------------------------------
// Model operations
// ---------------------------------------------------------------------------------------

bool MainWindow::loadModel(const std::string& path, bool select) {
    lastError_.clear();
    pushUndo();
    // Store an absolute path so saved projects can reopen the model from any folder.
    std::error_code absEc;
    std::filesystem::path absPath = std::filesystem::absolute(std::filesystem::path(path), absEc);
    const std::string storedPath = absEc ? path : absPath.string();
    bool repair = session_.activeProcessObj().settings.getBool("repairOnImport");
    ss::SceneObject* o = session_.loadModel(storedPath, repair);
    if (!o) {
        lastError_ = session_.lastError;
        return false;
    }
    if (select) {
        selected_ = (int)session_.objects.size() - 1;
        viewport_->setSelected(selected_);
    }
    if (session_.objects.size() == 1) viewport_->frameBounds(o->worldBounds());
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();

    const ss::Settings& s = session_.activeProcessObj().settings;
    ss::Vec3 sz = o->mesh.bounds().size();
    QString msg;
    if (sz.x > (double)s.bedSizeX || sz.y > (double)s.bedSizeY || sz.z > (double)s.bedSizeZ) {
        msg = QStringLiteral("Loaded %1. Note: the model (%2 x %3 x %4 mm) is larger than the bed (%5 x %6 x %7 mm). Use Scale or Cut to fit it.")
            .arg(dirName(path)).arg(sz.x, 0, 'f', 1).arg(sz.y, 0, 'f', 1).arg(sz.z, 0, 'f', 1)
            .arg((double)s.bedSizeX, 0, 'f', 0).arg((double)s.bedSizeY, 0, 'f', 0).arg((double)s.bedSizeZ, 0, 'f', 0);
    } else {
        msg = QStringLiteral("Loaded %1 (%2 triangles, %3 x %4 x %5 mm).")
            .arg(dirName(path)).arg((int)o->mesh.triangles.size())
            .arg(sz.x, 0, 'f', 1).arg(sz.y, 0, 'f', 1).arg(sz.z, 0, 'f', 1);
    }
    if (autoArrange_ && autoArrange_->isChecked()) {
        QString summary;
        if (arrangeActivePlate(&summary)) msg += QStringLiteral(" ") + summary;
    }
    status(msg);
    return true;
}

void MainWindow::onImportModel() {
    QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Import Model"), QString(),
        QStringLiteral("3D Models (*.stl *.obj *.3mf);;STL (*.stl);;OBJ (*.obj);;3MF (*.3mf);;All files (*)"));
    for (const QString& f : files) {
        if (!loadModel(stds(f))) infoBox(this, QStringLiteral("Import Model"), qs(lastError_));
    }
}

void MainWindow::onObjectPicked(int index) {
    if (index < 0 || index >= (int)session_.objects.size()) {
        selected_ = -1;
        viewport_->setSelected(-1);
        {
            QSignalBlocker blocker(modelsList_);
            updatingLists_ = true;
            modelsList_->setCurrentRow(-1);
            updatingLists_ = false;
        }
        updateTransformPanel();
        return;
    }
    selected_ = index;
    viewport_->setSelected(index);
    {
        QSignalBlocker blocker(modelsList_);
        updatingLists_ = true;
        modelsList_->setCurrentRow(index);
        updatingLists_ = false;
    }
    updateTransformPanel();
}

void MainWindow::onModelRowChanged() {
    if (updatingLists_) return;
    int row = modelsList_->currentRow();
    selected_ = row >= 0 && row < (int)session_.objects.size() ? row : -1;
    viewport_->setSelected(selected_);
    updateTransformPanel();
}

void MainWindow::onObjectMovedByDrag() {
    updateTransformPanel();
    invalidateSlice();
    updateModelInfo();
}

void MainWindow::onTransformEdited() {
    if (updatingPanel_ || selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
    pushUndo();
    ss::SceneObject& o = session_.objects[selected_];
    const ss::Settings& bs = session_.activeProcessObj().settings;
    o.position = ss::Vec3(pos_[0]->value() - bs.bedSizeX * 0.5, pos_[1]->value() - bs.bedSizeY * 0.5,
        pos_[2]->value());
    o.rotation = ss::Vec3(rot_[0]->value(), rot_[1]->value(), rot_[2]->value());
    ss::Vec3 oldScale = o.scale;
    ss::Vec3 ns(scale_[0]->value() / 100.0, scale_[1]->value() / 100.0, scale_[2]->value() / 100.0);
    if (uniform_->isChecked() && lastScaleEdited_ >= 0 && oldScale[lastScaleEdited_] > 1e-9) {
        double factor = ns[lastScaleEdited_] / oldScale[lastScaleEdited_];
        ns = ss::Vec3(oldScale.x * factor, oldScale.y * factor, oldScale.z * factor);
        ns[lastScaleEdited_] = scale_[lastScaleEdited_]->value() / 100.0;
    }
    o.scale = ns;
    updatingPanel_ = true;
    for (int k = 0; k < 3; ++k) scale_[k]->setValue(ns[k] * 100.0);
    updatingPanel_ = false;
    invalidateSlice();
    updateModelInfo();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
}

void MainWindow::onPlaceOnBed() {
    pushUndo();
    if (selected_ >= 0 && selected_ < (int)session_.objects.size()) {
        session_.objects[selected_].placeOnBed();
    } else {
        for (auto& o : session_.objects) o.placeOnBed();
    }
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
    status(QStringLiteral("Placed on bed."));
}

void MainWindow::onCenterOnBed() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
    pushUndo();
    session_.objects[selected_].centerOnBed();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
}

bool MainWindow::arrangeActivePlate(QString* summary) {
    std::vector<int> vis;
    for (int i = 0; i < (int)session_.objects.size(); ++i) {
        const ss::SceneObject& o = session_.objects[i];
        if (o.visible && o.plateIndex == session_.activePlate) vis.push_back(i);
    }
    if (vis.empty()) return false;
    for (int i : vis) session_.objects[i].placeOnBed();
    if (vis.size() == 1) {
        session_.objects[vis[0]].centerOnBed();
        if (summary) *summary = QStringLiteral("Centred the model on the bed.");
    } else {
        // Real nesting: rotation (0/90/180/270) and shelf packing (see Arranger).
        std::vector<ss::Arranger::Placement> placed = session_.arrangeObjects(5.0);
        const ss::Settings& s = session_.activeProcessObj().settings;
        if (summary)
            *summary = QStringLiteral("Nested %1.")
                .arg(qs(ss::Arranger::describe(placed, (double)s.bedSizeX, (double)s.bedSizeY)));
    }
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
    return true;
}

void MainWindow::onCenterArrange() {
    pushUndo();
    QString summary;
    if (arrangeActivePlate(&summary)) status(summary);
}

void MainWindow::onMirror(int axis) {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    pushUndo();
    ss::SceneObject& o = session_.objects[selected_];
    ss::Vec3 c = o.localBounds().center();
    ss::Mat4 m = ss::Mat4::translation(c) * ss::Mat4::mirror(axis) * ss::Mat4::translation(-c);
    o.mesh = ss::MeshOps::transform(o.mesh, m);
    invalidateSlice();
    viewport_->refresh();
    updateModelInfo();
    const char* ax = "XYZ";
    status(QStringLiteral("Mirrored %1 on the %2 axis.").arg(qs(o.name)).arg(QChar(ax[axis])));
    session_.modified = true;
    updateTitle();
}

void MainWindow::onResetTransform() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
    pushUndo();
    ss::SceneObject& o = session_.objects[selected_];
    o.rotation = ss::Vec3(0, 0, 0);
    o.scale = ss::Vec3(1, 1, 1);
    o.placeOnBed();
    o.centerOnBed();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
}

void MainWindow::onDeleteObject() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
    pushUndo();
    session_.objects.erase(session_.objects.begin() + selected_);
    selected_ = std::min(selected_, (int)session_.objects.size() - 1);
    viewport_->setSelected(selected_);
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
}

void MainWindow::onDuplicateObject() {
    pushUndo();
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
    ss::SceneObject orig = session_.objects[selected_];
    ss::SceneObject copy = orig.clone();
    copy.name = copy.filePath.empty() ? copy.name + " copy" : copy.name;
    const ss::Settings& s = session_.activeProcessObj().settings;
    double nx = orig.position.x + 15.0;
    copy.position = ss::Vec3(nx > (double)s.bedSizeX * 0.5 - 5.0 ? orig.position.x : nx,
        orig.position.y, orig.position.z);
    double ny = orig.position.y + 15.0;
    copy.position = ss::Vec3(copy.position.x,
        ny > (double)s.bedSizeY * 0.5 - 5.0 ? orig.position.y : ny, copy.position.z);
    session_.objects.push_back(copy);
    selected_ = (int)session_.objects.size() - 1;
    viewport_->setSelected(selected_);
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
    if (autoArrange_ && autoArrange_->isChecked()) {
        QString summary;
        if (arrangeActivePlate(&summary)) status(summary);
    }
}

void MainWindow::assignProcess(int objIndex, int procIdx) {
    if (objIndex < 0 || objIndex >= (int)session_.objects.size()) return;
    pushUndo();
    session_.objects[objIndex].processIndex = procIdx;
    session_.modified = true;
    refreshModelsList();
    invalidateSlice();
    status(procIdx < 0 ? QStringLiteral("Model uses the active process.")
        : QStringLiteral("Model assigned to process '%1'.").arg(qs(session_.processes[procIdx].name)));
}

void MainWindow::onEditObjectOverrides() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    ss::SceneObject& o = session_.objects[selected_];
    ss::Settings baseSettings = session_.processFor(o).settings;
    ssgui::OverrideEditorWindow dlg(
        QStringLiteral("Per-Object Settings - %1").arg(qs(o.name)),
        QStringLiteral("Checked settings override the process settings for this model only. "
                       "The model is sliced with its own effective settings."),
        baseSettings, o.overrides, this);
    if (dlg.exec() != QDialog::Accepted) return;
    pushUndo();
    o.overrides = dlg.delta();
    session_.modified = true;
    refreshModelsList();
    invalidateSlice();
    updateModelInfo();
    updateTitle();
    status(o.overrides.isEmpty() ? QStringLiteral("Per-object overrides cleared.")
        : QStringLiteral("Per-object overrides applied to %1.").arg(qs(o.name)));
}

void MainWindow::onCut() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    ss::SceneObject& o = session_.objects[selected_];
    ss::Aabb b = o.worldBounds();
    if (!b.valid()) return;
    ssgui::CutWindow dlg(b.min, b.max, this);
    if (dlg.exec() != QDialog::Accepted) return;
    ss::Vec3 normal(0, 0, 0);
    normal[dlg.axis()] = 1.0;
    ss::Vec3 point(0, 0, 0);
    point[dlg.axis()] = dlg.offset();
    ss::Mat4 world = o.matrix();
    ss::Mesh wm = ss::MeshOps::transform(o.mesh, world);
    bool capOk = false;
    ss::Mesh partA = ss::MeshOps::cut(wm, point, normal, dlg.keepPositive(), capOk);
    if (partA.triangles.empty()) {
        infoBox(this, QStringLiteral("Cut"),
            QStringLiteral("The cut plane does not cross the model. Choose a plane position inside the model."));
        return;
    }
    pushUndo();
    std::string oldName = o.name;
    int procIdx = o.processIndex;
    o.mesh = partA;
    o.position = ss::Vec3(0, 0, 0);
    o.rotation = ss::Vec3(0, 0, 0);
    o.scale = ss::Vec3(1, 1, 1);
    o.filePath = "";
    o.name = oldName + " (A)";
    if (dlg.keepBoth()) {
        bool dummy = false;
        ss::Mesh partB = ss::MeshOps::cut(wm, point, normal, !dlg.keepPositive(), dummy);
        if (!partB.triangles.empty()) {
            ss::SceneObject nb;
            nb.name = oldName + " (B)";
            nb.mesh = partB;
            nb.position = ss::Vec3(0, 0, 0);
            nb.color = ss::Rgb(210, 160, 110);
            nb.processIndex = procIdx;
            session_.objects.push_back(std::move(nb));
        }
    }
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
    status(capOk ? QStringLiteral("Model cut and capped. Both parts stay closed.")
        : QStringLiteral("Model cut. Warning: the cut surface could not be capped (open mesh)."));
}

void MainWindow::onFreeformCut() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    auto parseVec = [](const QString& t, ss::Vec3& v) {
        std::string s = t.toStdString();
        return std::sscanf(s.c_str(), "%lf%*[ ,;]%lf%*[ ,;]%lf", &v.x, &v.y, &v.z) == 3;
    };
    bool ok = false;
    QString ptText = QInputDialog::getText(this, QStringLiteral("Free-Form Cut Plane"),
        QStringLiteral("Point on the plane (X,Y,Z in mm):"), QLineEdit::Normal, QStringLiteral("0,0,0"), &ok);
    if (!ok) return;
    ss::Vec3 point(0, 0, 0);
    if (!parseVec(ptText, point)) {
        infoBox(this, QStringLiteral("Free-Form Cut"), QStringLiteral("Enter three numbers for the point, for example 0,0,10."));
        return;
    }
    QString nText = QInputDialog::getText(this, QStringLiteral("Free-Form Cut Plane"),
        QStringLiteral("Plane normal (X,Y,Z):"), QLineEdit::Normal, QStringLiteral("0,0,1"), &ok);
    if (!ok) return;
    ss::Vec3 normal(0, 0, 1);
    if (!parseVec(nText, normal) || normal.length() < 1e-9) {
        infoBox(this, QStringLiteral("Free-Form Cut"), QStringLiteral("Enter a normal vector that is not zero, for example 1,0,1."));
        return;
    }
    bool keepPositive = QMessageBox::question(this, QStringLiteral("Free-Form Cut Plane"),
        QStringLiteral("Keep the side that the normal points to?"), QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
    bool keepBoth = QMessageBox::question(this, QStringLiteral("Free-Form Cut Plane"),
        QStringLiteral("Keep both parts?"), QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
    bool dowels = QMessageBox::question(this, QStringLiteral("Free-Form Cut Plane"),
        QStringLiteral("Add 4 dowel connector pins (6 mm x 12 mm)?"), QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
    pushUndo();
    ss::SceneObject& o = session_.objects[(size_t)selected_];
    bool cutOk = session_.cutObject(o, point, normal, keepPositive, keepBoth, dowels, 6.0, 12.0);
    if (!cutOk) {
        infoBox(this, QStringLiteral("Free-Form Cut"), qs(session_.lastError.empty() ? std::string("The cut failed.") : session_.lastError));
        return;
    }
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    session_.modified = true;
    updateTitle();
    status(QStringLiteral("Free-form cut done with plane normal %1,%2,%3. %4 downgrade%5.")
        .arg(normal.x, 0, 'f', 2).arg(normal.y, 0, 'f', 2).arg(normal.z, 0, 'f', 2)
        .arg(session_.lastError.empty() ? QString() : QStringLiteral("Note: ") + qs(session_.lastError))
        .arg(QString()));
}

void MainWindow::onPlaceOnFace() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    ss::SceneObject& o = session_.objects[(size_t)selected_];
    int tris = o.mesh.triangleCount();
    if (tris <= 0) return;
    bool ok = false;
    int face = QInputDialog::getInt(this, QStringLiteral("Place on Face"),
        QStringLiteral("Face index (0 to %1):").arg(tris - 1), 0, 0, tris - 1, 1, &ok);
    if (!ok) return;
    pushUndo();
    if (!session_.placeOnFace(session_.objects[(size_t)selected_], face)) {
        infoBox(this, QStringLiteral("Place on Face"), qs(session_.lastError));
        return;
    }
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    updateTitle();
    status(QStringLiteral("Model placed on face %1.").arg(face));
}

void MainWindow::onReduceMesh() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    ss::SceneObject& o = session_.objects[(size_t)selected_];
    int before = o.mesh.triangleCount();
    bool ok = false;
    double ratio = QInputDialog::getDouble(this, QStringLiteral("Reduce Mesh"),
        QStringLiteral("Triangle ratio to keep (0.05 to 1.0):"), 0.5, 0.05, 1.0, 2, &ok);
    if (!ok) return;
    pushUndo();
    if (!session_.reduceObject(session_.objects[(size_t)selected_], ratio)) {
        infoBox(this, QStringLiteral("Reduce Mesh"), qs(session_.lastError));
        return;
    }
    int after = session_.objects[(size_t)selected_].mesh.triangleCount();
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    updateTitle();
    status(QStringLiteral("Mesh reduced from %1 to %2 triangles.").arg(before).arg(after));
}

void MainWindow::onEmbossText() {
    bool ok = false;
    QString text = QInputDialog::getText(this, QStringLiteral("Emboss Text"),
        QStringLiteral("Text (A-Z, 0-9, - _ . / :):"), QLineEdit::Normal, QStringLiteral("TEXT"), &ok);
    if (!ok || text.trimmed().isEmpty()) return;
    double height = QInputDialog::getDouble(this, QStringLiteral("Emboss Text"),
        QStringLiteral("Character height in mm:"), 10.0, 1.0, 200.0, 2, &ok);
    if (!ok) return;
    double depth = QInputDialog::getDouble(this, QStringLiteral("Emboss Text"),
        QStringLiteral("Extrusion depth in mm:"), 1.0, 0.1, 50.0, 2, &ok);
    if (!ok) return;
    double stroke = QInputDialog::getDouble(this, QStringLiteral("Emboss Text"),
        QStringLiteral("Stroke width in mm:"), std::max(0.4, (double)session_.activeProcessObj().settings.lineWidth), 0.2, 5.0, 2, &ok);
    if (!ok) return;
    ss::Mesh mesh = ss::TextEmboss::create(stds(text), height, depth, stroke);
    if (mesh.empty()) {
        infoBox(this, QStringLiteral("Emboss Text"), QStringLiteral("The text has no printable characters."));
        return;
    }
    pushUndo();
    ss::SceneObject* o = session_.addMeshObject(mesh, "Embossed " + stds(text));
    if (!o) return;
    selected_ = (int)session_.objects.size() - 1;
    viewport_->setSelected(selected_);
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    updateTitle();
    status(QStringLiteral("Embossed text added as a new model."));
}

void MainWindow::onMeasure() {
    setTool(ssgui::ViewTool::Measure);
    viewport_->clearMeasure();
    status(QStringLiteral("Measure: click two points on the model or the bed. Press Esc to clear."));
}

void MainWindow::onMeasureText(const QString& text) {
    if (measureLabel_) measureLabel_->setText(text.isEmpty() ? QString() : text + QStringLiteral("   "));
}

void MainWindow::onRepairMesh() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    pushUndo();
    ss::SceneObject& o = session_.objects[selected_];
    std::string summary = session_.repairObject(o);
    refreshModelsList();
    updateTransformPanel();
    invalidateSlice();
    viewport_->refresh();
    updateTitle();
    status(QStringLiteral("Mesh repair for %1: %2.").arg(qs(o.name)).arg(qs(summary)));
}

void MainWindow::onAddModifier(ss::ModifierKind kind) {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    QString title = kind == ss::ModifierKind::Settings ? QStringLiteral("Add Settings Modifier Mesh")
        : (kind == ss::ModifierKind::SupportBlocker ? QStringLiteral("Add Support Blocker Mesh")
                                                    : QStringLiteral("Add Support Enforcer Mesh"));
    QString path = QFileDialog::getOpenFileName(this, title, QString(),
        QStringLiteral("3D Models (*.stl *.obj *.3mf);;All files (*)"));
    if (path.isEmpty()) return;
    ss::SceneObject& o = session_.objects[selected_];
    pushUndo();
    ss::ModifierVolume* mv = session_.addModifier(o, stds(path), kind);
    if (!mv) {
        infoBox(this, QStringLiteral("Modifier"), qs(session_.lastError));
        return;
    }
    if (kind == ss::ModifierKind::Settings) {
        mv->overrides["infillDensity"] = 100.0;
        ssgui::OverrideEditorWindow dlg(
            QStringLiteral("Settings Modifier - %1").arg(qs(mv->name)),
            QStringLiteral("Settings checked here apply only to the part of the model inside this modifier volume."),
            session_.processFor(o).settings, mv->overrides, this);
        if (dlg.exec() == QDialog::Accepted) mv->overrides = dlg.delta();
    }
    refreshModelsList();
    invalidateSlice();
    viewport_->refresh();
    updateTitle();
    status(kind == ss::ModifierKind::Settings
        ? QStringLiteral("Settings modifier '%1' added to %2.").arg(qs(mv->name)).arg(qs(o.name))
        : (kind == ss::ModifierKind::SupportBlocker
            ? QStringLiteral("Support blocker volume '%1' added to %2.").arg(qs(mv->name)).arg(qs(o.name))
            : QStringLiteral("Support enforcer volume '%1' added to %2.").arg(qs(mv->name)).arg(qs(o.name))));
}

void MainWindow::onRemoveModifiers() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) return;
    ss::SceneObject& o = session_.objects[selected_];
    if (o.modifiers.empty()) {
        status(QStringLiteral("The selected model has no modifiers."));
        return;
    }
    pushUndo();
    o.modifiers.clear();
    session_.modified = true;
    refreshModelsList();
    invalidateSlice();
    viewport_->refresh();
    status(QStringLiteral("Modifiers removed from %1.").arg(qs(o.name)));
}

// ---------------------------------------------------------------------------------------
// Processes
// ---------------------------------------------------------------------------------------

void MainWindow::onProcessRowChanged() {
    if (updatingLists_) return;
    int row = processList_->currentRow();
    if (row < 0 || row >= (int)session_.processes.size() || row == session_.activeProcess) return;
    session_.activeProcess = row;
    persistConfig();
    applyBedFromActiveProcess();
    invalidateSlice();
    status(QStringLiteral("Active process: ") + qs(session_.processes[row].name));
}

void MainWindow::onEditProcess() {
    ssgui::ProcessSettingsWindow dlg(session_.activeProcessObj(), this);
    if (dlg.exec() != QDialog::Accepted) return;
    pushUndo();
    session_.processes[session_.activeProcess] = dlg.result();
    session_.modified = true;
    persistConfig();
    refreshProcessesList();
    refreshModelsList();
    applyBedFromActiveProcess();
    invalidateSlice();
    updateTitle();
    status(QStringLiteral("Process settings updated."));
}

void MainWindow::onAddProcess() {
    ss::Process p = session_.activeProcessObj().clone();
    p.name = "Custom Process " + std::to_string(session_.processes.size() + 1);
    p.zRanges.clear();
    ssgui::ProcessSettingsWindow dlg(p, this);
    if (dlg.exec() != QDialog::Accepted) return;
    pushUndo();
    session_.processes.push_back(dlg.result());
    session_.activeProcess = (int)session_.processes.size() - 1;
    session_.modified = true;
    persistConfig();
    refreshProcessesList();
    applyBedFromActiveProcess();
    invalidateSlice();
    updateTitle();
}

void MainWindow::onDuplicateProcess() {
    pushUndo();
    ss::Process p = session_.activeProcessObj().clone();
    p.name += " (copy)";
    session_.processes.push_back(p);
    session_.activeProcess = (int)session_.processes.size() - 1;
    session_.modified = true;
    persistConfig();
    refreshProcessesList();
    invalidateSlice();
    updateTitle();
}

void MainWindow::onRemoveProcess() {
    if (session_.processes.size() <= 1) {
        infoBox(this, QStringLiteral("Remove Process"), QStringLiteral("At least one process is required."));
        return;
    }
    pushUndo();
    int removed = session_.activeProcess;
    session_.processes.erase(session_.processes.begin() + removed);
    for (auto& o : session_.objects) {
        if (o.processIndex == removed) o.processIndex = -1;
        else if (o.processIndex > removed) o.processIndex -= 1;
    }
    session_.activeProcess = std::min(removed, (int)session_.processes.size() - 1);
    session_.modified = true;
    persistConfig();
    refreshProcessesList();
    refreshModelsList();
    applyBedFromActiveProcess();
    invalidateSlice();
    updateTitle();
}

void MainWindow::onEditZContour() {
    ssgui::ZContourWindow dlg(session_.activeProcessObj().settings, this);
    if (dlg.exec() != QDialog::Accepted) return;
    pushUndo();
    ss::Settings s = dlg.result();
    session_.activeProcessObj().settings = s;
    session_.modified = true;
    persistConfig();
    invalidateSlice();
    updateTitle();
    const ss::Process& p = session_.activeProcessObj();
    status(p.settings.getBool("zContourEnabled")
        ? QStringLiteral("Z-axis contouring enabled for '%1'.").arg(qs(p.name))
        : QStringLiteral("Z-axis contouring disabled."));
}

// ---------------------------------------------------------------------------------------
// Slicing and preview
// ---------------------------------------------------------------------------------------

bool MainWindow::sliceNow() {
    lastError_.clear();
    if (!session_.sliceAll()) {
        lastError_ = session_.lastError;
        return false;
    }
    return true;
}

void MainWindow::stopPlay() {
    playTimer_->stop();
    updatingPlay_ = true;
    playBtn_->setChecked(false);
    updatingPlay_ = false;
    playBtn_->setText(QStringLiteral("Play"));
    if (session_.hasResult()) viewport_->setCurrentLayer(currentLayer_, moveLimit_);
}

void MainWindow::setSliderSilently(int value) {
    updatingSlider_ = true;
    layerSlider_->setValue(value);
    updatingSlider_ = false;
}

bool MainWindow::enterPreviewMode() {
    stopPlay();
    if (!session_.result || session_.result->layers.empty()) return false;
    previewMode_ = true;
    viewport_->setMode(ssgui::ViewMode::Preview);
    previewPanel_->setVisible(true);
    int maxLayer = std::max(0, (int)session_.result->layers.size() - 1);
    currentLayer_ = maxLayer;
    moveLimit_ = -1;
    updatingSlider_ = true;
    layerSlider_->setRange(0, maxLayer);
    layerSlider_->setValue(currentLayer_);
    updatingSlider_ = false;
    viewport_->setPreview(&*session_.result, session_.activeProcessObj().settings);
    viewport_->setCurrentLayer(currentLayer_, moveLimit_);
    if (machineSim_ && session_.result && !session_.result->moves.empty()) {
        const auto& mv = session_.result->moves;
        int st = firstIndexOfLayerMove(mv, currentLayer_);
        int en = firstIndexOfLayerMove(mv, currentLayer_ + 1);
        if (en > st) viewport_->setToolhead(true, mv[(size_t)(en - 1)].to);
    } else {
        viewport_->setToolhead(false, ss::Vec3());
    }
    updatingTools_ = true;
    actPreview_->setChecked(true);
    updatingTools_ = false;
    updatePreviewLabels();
    updateTitle();
    return true;
}

void MainWindow::exitPreviewMode() {
    stopPlay();
    previewMode_ = false;
    viewport_->setMode(ssgui::ViewMode::Prepare);
    viewport_->setToolhead(false, ss::Vec3());
    previewPanel_->setVisible(false);
    updatingTools_ = true;
    actPreview_->setChecked(false);
    updatingTools_ = false;
    updateTitle();
}

void MainWindow::onPreviewToggled(bool preview) {
    if (!preview) {
        exitPreviewMode();
        status(QStringLiteral("Prepare mode."));
        return;
    }
    sliceWithBusy([this](bool ran, bool ok) {
        if (!ran) {
            syncPreviewToggle();
            return;
        }
        if (!ok || !enterPreviewMode()) {
            syncPreviewToggle();
            infoBox(this, QStringLiteral("SlicerStudio"),
                qs(lastError_.empty() ? session_.lastError : lastError_));
        }
    });
}

bool MainWindow::beginBusy() {
    if (busy_) return false;
    busy_ = true;
    for (QWidget* c : busyControls_) if (c) c->setEnabled(false);
    updateTitle();
    return true;
}

void MainWindow::endBusy() {
    if (!busy_) return;
    busy_ = false;
    for (QWidget* c : busyControls_) if (c) c->setEnabled(true);
    updateTitle();
}

void MainWindow::syncPreviewToggle() {
    updatingTools_ = true;
    actPreview_->setChecked(previewMode_);
    updatingTools_ = false;
}

void MainWindow::togglePreview() {
    actPreview_->setChecked(!actPreview_->isChecked());
}

void MainWindow::sliceWithBusy(std::function<void(bool ran, bool ok)> done) {
    if (!beginBusy()) {
        if (done) done(false, false);
        return;
    }
    stopPlay();
    status(QStringLiteral("Slicing... ") + qs(ss::CpuAffinity::summary()));
    std::thread([this, done]() {
        ss::CpuAffinity::pinCurrentThread(0);
        bool ok = sliceNow();
        QMetaObject::invokeMethod(this, [this, done, ok]() {
            endBusy();
            if (done) done(true, ok);
        }, Qt::QueuedConnection);
    }).detach();
}

void MainWindow::onSlice() {
    sliceWithBusy([this](bool ran, bool ok) {
        if (!ran) {
            status(QStringLiteral("A slice is already running. Wait for it to finish."));
            return;
        }
        if (!ok) {
            infoBox(this, QStringLiteral("SlicerStudio"),
                qs(lastError_.empty() ? session_.lastError : lastError_));
            return;
        }
        if (!previewMode_) {
            if (!enterPreviewMode()) {
                infoBox(this, QStringLiteral("SlicerStudio"),
                    qs(lastError_.empty() ? session_.lastError : lastError_));
                return;
            }
        } else {
            viewport_->setPreview(&*session_.result, session_.activeProcessObj().settings);
            showPreviewAtLayer(session_.layerCount() - 1);
        }
        const ss::SliceResult& res = *session_.result;
        status(QStringLiteral("Slicing done: %1 layers, %2 moves, about %3, %4 of filament.")
            .arg(res.stats.layers)
            .arg(res.stats.moves)
            .arg(qs(ss::Slicer::formatDuration(res.stats.timeSeconds)))
            .arg(qs(ss::Slicer::formatFilament(res.stats.filamentMm))));
        if (!res.warnings.empty()) {
            QStringList lines;
            for (const std::string& w : res.warnings) lines << qs(w);
            infoBox(this, QStringLiteral("Slicing Notes"), lines.join(QStringLiteral("\n")));
        }
    });
}

void MainWindow::updatePreviewLabels() {
    if (!session_.result || session_.result->layers.empty()) return;
    const ss::SliceResult& res = *session_.result;
    int n = (int)res.layers.size();
    if (currentLayer_ >= 0 && currentLayer_ < n) {
        layerLabel_->setText(QStringLiteral("Layer %1 / %2   Z %3 mm")
            .arg(currentLayer_ + 1).arg(n).arg(res.layers[currentLayer_].z, 0, 'f', 2));
    }
    statsLabel_->setText(QStringLiteral("Time %1   Filament %2 (%3 g)   Layers %4   Moves %5")
        .arg(qs(ss::Slicer::formatDuration(res.stats.timeSeconds)))
        .arg(qs(ss::Slicer::formatFilament(res.stats.filamentMm)))
        .arg(res.stats.filamentGrams, 0, 'f', 1)
        .arg(n)
        .arg(res.stats.moves));
}

void MainWindow::showPreviewAtLayer(int layer) {
    if (!previewMode_) {
        if (!session_.hasResult() && !sliceNow()) return;
        if (!enterPreviewMode()) return;
    }
    if (!session_.result || session_.result->layers.empty()) return;
    int maxLayer = std::max(0, (int)session_.result->layers.size() - 1);
    layer = std::max(0, std::min(layer, maxLayer));
    setSliderSilently(layer);
    onLayerSlider(layer);
}

void MainWindow::onLayerSlider(int value) {
    if (!previewMode_ || !session_.result || session_.result->layers.empty()) return;
    stopPlay();
    currentLayer_ = std::max(0, std::min(value, (int)session_.result->layers.size() - 1));
    moveLimit_ = -1;
    viewport_->setCurrentLayer(currentLayer_, moveLimit_);
    if (machineSim_ && session_.result && !session_.result->moves.empty()) {
        const auto& mv = session_.result->moves;
        int st = firstIndexOfLayerMove(mv, currentLayer_);
        int en = firstIndexOfLayerMove(mv, currentLayer_ + 1);
        if (en > st) viewport_->setToolhead(true, mv[(size_t)(en - 1)].to);
    }
    updatePreviewLabels();
}

void MainWindow::onPlayToggled(bool play) {
    if (play) {
        if (!session_.result || session_.result->layers.empty() || session_.result->moves.empty()) {
            updatingPlay_ = true;
            playBtn_->setChecked(false);
            updatingPlay_ = false;
            return;
        }
        int layers = (int)session_.result->layers.size();
        // Restart from the beginning when the preview is at the end.
        if (currentLayer_ >= layers - 1 && (moveLimit_ < 0 || currentLayer_ == 0)) {
            currentLayer_ = 0;
            moveLimit_ = 0;
            setSliderSilently(0);
            viewport_->setCurrentLayer(0, 0);
            updatePreviewLabels();
        }
        if (moveLimit_ < 0) moveLimit_ = 0; // start from the beginning of the current layer
        playBtn_->setText(QStringLiteral("Pause"));
        playTimer_->start();
    } else {
        playTimer_->stop();
        playBtn_->setText(QStringLiteral("Play"));
    }
}

void MainWindow::onPlayTick() {
    if (!session_.result || session_.result->layers.empty() || session_.result->moves.empty()) {
        playTimer_->stop();
        return;
    }
    const auto& moves = session_.result->moves;
    int layers = (int)session_.result->layers.size();
    if (moveLimit_ < 0) moveLimit_ = 0;
    moveLimit_ += movesPerTick_;
    int start = firstIndexOfLayerMove(moves, currentLayer_);
    int end = currentLayer_ + 1 < layers ? firstIndexOfLayerMove(moves, currentLayer_ + 1) : (int)moves.size();
    if (start + moveLimit_ >= end) {
        if (currentLayer_ + 1 < layers) {
            ++currentLayer_;
            moveLimit_ = 0;
            setSliderSilently(currentLayer_);
        } else {
            moveLimit_ = end - start;
            playTimer_->stop();
            updatingPlay_ = true;
            playBtn_->setChecked(false);
            updatingPlay_ = false;
            playBtn_->setText(QStringLiteral("Play"));
        }
    }
    viewport_->setCurrentLayer(currentLayer_, moveLimit_);
    if (machineSim_) {
        int idx = std::min(start + std::max(0, moveLimit_) - 1, (int)moves.size() - 1);
        idx = std::max(0, std::min(idx, (int)moves.size() - 1));
        viewport_->setToolhead(true, moves[(size_t)idx].to);
    }
    updatePreviewLabels();
}

void MainWindow::onSpeedChanged(int value) {
    movesPerTick_ = std::max(1, value);
    speedLabel_->setText(QStringLiteral("%1 moves/tick").arg(movesPerTick_));
}

// ---------------------------------------------------------------------------------------
// Export and project files
// ---------------------------------------------------------------------------------------

bool MainWindow::exportGcode(const std::string& path) {
    if (!session_.hasResult() && !session_.sliceAll()) {
        lastError_ = session_.lastError;
        return false;
    }
    if (!session_.exportGcode(path)) {
        lastError_ = session_.lastError;
        return false;
    }
    return true;
}

bool MainWindow::exportGcode3mf(const std::string& path) {
    if (!session_.hasResult() && !session_.sliceAll()) {
        lastError_ = session_.lastError;
        return false;
    }
    if (!session_.exportGcode3mf(path)) {
        lastError_ = session_.lastError;
        return false;
    }
    return true;
}

void MainWindow::onExportGcode3mf() {
    if (session_.objects.empty()) {
        infoBox(this, QStringLiteral("Export .gcode.3mf"), QStringLiteral("Import a model first."));
        return;
    }
    QString suggested = qs(session_.objects[0].name) + QStringLiteral(".gcode.3mf");
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export .gcode.3mf"), suggested,
        QStringLiteral("3MF with G-code (*.gcode.3mf);;All files (*)"));
    if (path.isEmpty()) return;
    const std::string outPath = stds(path);
    auto finish = [this, path, outPath]() {
        if (!exportGcode3mf(outPath)) {
            infoBox(this, QStringLiteral("Export .gcode.3mf"),
                qs(lastError_.empty() ? std::string("Export failed.") : lastError_));
            return;
        }
        status(QStringLiteral("Saved .gcode.3mf to ") + path);
        infoBox(this, QStringLiteral("Export .gcode.3mf"),
            QStringLiteral("G-code archive saved to:\n%1\n\n%2").arg(path).arg(qs(lastSlicingSummary())));
    };
    if (!session_.hasResult()) {
        sliceWithBusy([this, finish](bool ran, bool ok) {
            if (!ran) {
                infoBox(this, QStringLiteral("Export .gcode.3mf"), QStringLiteral("A slice is already running. Wait for it to finish."));
                return;
            }
            if (!ok) {
                infoBox(this, QStringLiteral("Export .gcode.3mf"),
                    qs(lastError_.empty() ? std::string("Export failed.") : lastError_));
                return;
            }
            finish();
        });
        return;
    }
    finish();
}

void MainWindow::onCalibration(const std::string& type) {
    QString suggested = QStringLiteral("calibration-") + qs(type) + QStringLiteral(".gcode");
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Calibration Generator"), suggested,
        QStringLiteral("G-code (*.gcode);;All files (*)"));
    if (path.isEmpty()) return;
    if (!ss::Calibration::save(type, session_.activeProcessObj().settings, stds(path))) {
        infoBox(this, QStringLiteral("Calibration Generator"), QStringLiteral("Cannot write the calibration G-code."));
        return;
    }
    status(QStringLiteral("Saved %1 calibration G-code to %2").arg(qs(type), path));
}

void MainWindow::onImportExternalProfile() {
    QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import Orca/Bambu/Prusa Profile"), QString(),
        QStringLiteral("Printer profiles (*.ini *.json *.config *.profile);;All files (*)"));
    if (path.isEmpty()) return;
    ss::PrinterProfile prof;
    std::string fmt;
    if (!ss::PrinterProfile::importExternal(stds(path), prof, &fmt)) {
        infoBox(this, QStringLiteral("Import Profile"),
            QStringLiteral("This file has no recognized printer settings. Use a PrusaSlicer/OrcaSlicer INI printer config or an Orca/Bambu JSON printer profile."));
        return;
    }
    pushUndo();
    session_.applyPrinterProfile(prof);
    persistConfig();
    refreshModelsList();
    applyBedFromActiveProcess();
    updateTransformPanel();
    viewport_->refresh();
    updateTitle();
    int fl = std::max(0, std::min(prof.flavor, (int)ss::GCodeWriter::FlavorNames.size() - 1));
    status(QStringLiteral("Imported %1 profile '%2': bed %3 x %4 x %5 mm, nozzle %6 mm, %7.")
        .arg(qs(fmt)).arg(qs(prof.name))
        .arg(prof.bedX, 0, 'f', 0).arg(prof.bedY, 0, 'f', 0).arg(prof.bedZ, 0, 'f', 0)
        .arg(prof.nozzle, 0, 'f', 2).arg(qs(ss::GCodeWriter::FlavorNames[fl])));
}

void MainWindow::onExtruders() {
    ss::Settings s0 = session_.activeProcessObj().settings;
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Extruders and Tools"));
    dlg.resize(820, 540);
    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    QHBoxLayout* top = new QHBoxLayout();
    top->addWidget(new QLabel(QStringLiteral("Number of extruders / tools:"), &dlg));
    QSpinBox* count = new QSpinBox(&dlg);
    count->setRange(1, 16);
    count->setValue(std::max(1, std::min(16, (int)std::llround((double)s0.extruderCount))));
    top->addWidget(count);
    top->addStretch();
    lay->addLayout(top);
    QTableWidget* table = new QTableWidget(16, 7, &dlg);
    table->setHorizontalHeaderLabels({QStringLiteral("Tool"), QStringLiteral("Material"), QStringLiteral("Color"),
        QStringLiteral("Nozzle mm"), QStringLiteral("Filament mm"), QStringLiteral("Temp C"), QStringLiteral("First layer C")});
    auto setCell = [&](int r, int c, const QString& v) { table->setItem(r, c, new QTableWidgetItem(v)); };
    for (int i = 0; i < 16; ++i) {
        const ss::Extruder& e = i < (int)s0.extruders.size() ? s0.extruders[(size_t)i] : ss::Extruder();
        setCell(i, 0, QString::number(i + 1));
        table->item(i, 0)->setFlags(Qt::ItemIsEnabled);
        setCell(i, 1, qs(e.material));
        setCell(i, 2, qs(e.color));
        if (i == 0) {
            setCell(i, 3, QString::number((double)s0.nozzleDiameter));
            setCell(i, 4, QString::number((double)s0.filamentDiameter));
            setCell(i, 5, QString::number((double)s0.nozzleTemp));
            setCell(i, 6, QString::number((double)s0.nozzleTempFirstLayer));
        } else {
            setCell(i, 3, QString::number(e.nozzle));
            setCell(i, 4, QString::number(e.filamentDiameter));
            setCell(i, 5, QString::number(e.nozzleTemp));
            setCell(i, 6, QString::number(e.nozzleTempFirstLayer));
        }
    }
    lay->addWidget(table, 1);
    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted) return;
    pushUndo();
    ss::Settings& s = session_.activeProcessObj().settings;
    if (s.extruders.size() < 16) s.extruders.resize(16);
    s.extruderCount = count->value();
    auto cellText = [&](int r, int c) { return table->item(r, c) ? table->item(r, c)->text() : QString(); };
    auto cellNum = [&](int r, int c, double def) {
        bool good = false;
        double v = cellText(r, c).toDouble(&good);
        return good ? v : def;
    };
    for (int i = 0; i < 16; ++i) {
        ss::Extruder& e = s.extruders[(size_t)i];
        e.material = stds(cellText(i, 1));
        e.color = stds(cellText(i, 2));
        e.nozzle = std::max(0.1, cellNum(i, 3, e.nozzle));
        e.filamentDiameter = std::max(0.5, cellNum(i, 4, e.filamentDiameter));
        e.nozzleTemp = cellNum(i, 5, e.nozzleTemp);
        e.nozzleTempFirstLayer = cellNum(i, 6, e.nozzleTempFirstLayer);
    }
    s.nozzleDiameter = std::max(0.1, cellNum(0, 3, (double)s.nozzleDiameter));
    s.filamentDiameter = std::max(0.5, cellNum(0, 4, (double)s.filamentDiameter));
    s.nozzleTemp = cellNum(0, 5, (double)s.nozzleTemp);
    s.nozzleTempFirstLayer = cellNum(0, 6, (double)s.nozzleTempFirstLayer);
    session_.modified = true;
    persistConfig();
    invalidateSlice();
    updateTitle();
    status(QStringLiteral("%1 extruder(s)/tool(s) configured.").arg(count->value()));
}

void MainWindow::onPaintMaterial(int tool) {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    viewport_->materialTool = std::max(0, std::min(15, tool));
    setTool(ssgui::ViewTool::PaintMaterial);
    status(QStringLiteral("Paint material: click or drag on the model to print that area with tool %1. Press Esc or Select to stop.")
        .arg(viewport_->materialTool + 1));
}

void MainWindow::onMachineSimulation() {
    machineSim_ = !machineSim_;
    if (machineSim_ && previewMode_ && session_.result) {
        if (!session_.result->moves.empty()) {
            const auto& mv = session_.result->moves;
            int st = firstIndexOfLayerMove(mv, currentLayer_);
            int en = firstIndexOfLayerMove(mv, currentLayer_ + 1);
            if (en > st) viewport_->setToolhead(true, mv[(size_t)(en - 1)].to);
            else viewport_->setToolhead(true, mv.back().to);
        }
        status(QStringLiteral("Machine simulation on: the toolhead marker follows the preview playback."));
    } else {
        viewport_->setToolhead(false, ss::Vec3());
        status(QStringLiteral("Machine simulation off."));
    }
    viewport_->refresh();
}

void MainWindow::onEditLayerHeight() {
    if (!previewMode_ || !session_.result || session_.result->layers.empty()) {
        status(QStringLiteral("Slice and open the preview first, then edit a layer height."));
        return;
    }
    int li = std::max(0, std::min(currentLayer_, (int)session_.result->layers.size() - 1));
    double z = session_.result->layers[(size_t)li].z;
    double oldH = session_.result->layers[(size_t)li].height;
    bool ok = false;
    double newH = QInputDialog::getDouble(this, QStringLiteral("Edit Layer Height"),
        QStringLiteral("Layer height for layer %1 (Z = %2 mm):").arg(li).arg(z, 0, 'f', 2),
        oldH, 0.04, 2.0, 2, &ok);
    if (!ok || std::abs(newH - oldH) < 1e-6) return;
    pushUndo();
    ss::Process& p = session_.activeProcessObj();
    p.zRanges.erase(std::remove_if(p.zRanges.begin(), p.zRanges.end(), [z](const ss::ZRangeOverride& r) {
        return r.startZ <= z + 0.05 && r.endZ >= z - 0.05;
    }), p.zRanges.end());
    ss::ZRangeOverride r;
    r.startZ = z - 0.01;
    r.endZ = z + newH;
    r.values["layerHeight"] = newH;
    if (li == 0) r.values["firstLayerHeight"] = newH;
    p.zRanges.push_back(r);
    session_.modified = true;
    invalidateSlice();
    sliceWithBusy([this, li](bool ran, bool sliced) {
        if (!ran) {
            status(QStringLiteral("A slice is already running. Wait for it to finish."));
            return;
        }
        if (!sliced) {
            infoBox(this, QStringLiteral("Edit Layer Height"),
                qs(lastError_.empty() ? session_.lastError : lastError_));
            return;
        }
        enterPreviewMode();
        showPreviewAtLayer(li);
        status(QStringLiteral("Layer %1 height changed and the model re-sliced with variable layer heights.").arg(li));
    });
}

void MainWindow::onExportGcode() {
    if (session_.objects.empty()) {
        infoBox(this, QStringLiteral("Export G-code"), QStringLiteral("Import a model first."));
        return;
    }
    QString suggested = qs(session_.objects[0].name) + QStringLiteral(".gcode");
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export G-code"), suggested,
        QStringLiteral("G-code (*.gcode);;All files (*)"));
    if (path.isEmpty()) return;
    const std::string outPath = stds(path);

    auto finishExport = [this, path, outPath]() {
        if (!exportGcode(outPath)) {
            infoBox(this, QStringLiteral("Export G-code"),
                qs(lastError_.empty() ? std::string("Export failed.") : lastError_));
            return;
        }
        status(QStringLiteral("Saved G-code to ") + path);
        QString note = session_.lastError.empty() ? QString() : QStringLiteral("\n\nNote: ") + qs(session_.lastError);
        infoBox(this, QStringLiteral("Export G-code"),
            QStringLiteral("G-code saved to:\n%1\n\n%2%3")
                .arg(path).arg(qs(lastSlicingSummary())).arg(note));
    };

    if (!session_.hasResult()) {
        sliceWithBusy([this, finishExport](bool ran, bool ok) {
            if (!ran) {
                infoBox(this, QStringLiteral("Export G-code"),
                    QStringLiteral("A slice is already running. Wait for it to finish."));
                return;
            }
            if (!ok) {
                infoBox(this, QStringLiteral("Export G-code"),
                    qs(lastError_.empty() ? std::string("Export failed.") : lastError_));
                return;
            }
            finishExport();
        });
        return;
    }
    finishExport();
}

std::pair<bool, std::string> MainWindow::prepareDuetGcode() {
    if (session_.objects.empty()) return {false, "Import a model first."};
    if (!session_.hasResult()) {
        if (!sliceNow())
            return {false, lastError_.empty() ? session_.lastError : lastError_};
    }
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / "SlicerStudio";
    std::filesystem::create_directories(dir, ec);
    std::filesystem::path path = dir / "SlicerStudio-duet.gcode";
    if (!session_.exportGcode(path.string()))
        return {false, session_.lastError.empty() ? "Cannot write the G-code file." : session_.lastError};
    return {true, path.string()};
}

void MainWindow::onDuet() {
    DuetWindow dlg([this]() { return prepareDuetGcode(); }, this);
    dlg.exec();
}

bool MainWindow::saveProject(const std::string& path) {
    if (!session_.saveProject(path)) {
        lastError_ = session_.lastError;
        return false;
    }
    updateTitle();
    return true;
}

bool MainWindow::openProject(const std::string& path) {
    if (!session_.openProject(path)) {
        lastError_ = session_.lastError;
        return false;
    }
    if (previewMode_) exitPreviewMode();
    selected_ = session_.objects.empty() ? -1 : 0;
    viewport_->setSelected(selected_);
    viewport_->setObjects(&session_.objects);
    viewport_->clearPreview();
    viewport_->clearMeasure();
    undoStack_.clear();
    redoStack_.clear();
    refreshProcessesList();
    refreshModelsList();
    refreshPlateLabel();
    applyBedFromActiveProcess();
    updateTransformPanel();
    viewport_->resetView();
    viewport_->refresh();
    updateTitle();
    status(session_.lastError.empty()
        ? QStringLiteral("Project loaded: ") + dirName(path)
        : QStringLiteral("Project loaded, but some models could not be loaded: ") + qs(session_.lastError));
    return true;
}

void MainWindow::onNewProject() {
    if (previewMode_) exitPreviewMode();
    session_.newProject();
    selected_ = -1;
    viewport_->setSelected(-1);
    viewport_->setObjects(&session_.objects);
    viewport_->clearPreview();
    viewport_->clearMeasure();
    undoStack_.clear();
    redoStack_.clear();
    refreshProcessesList();
    refreshModelsList();
    refreshPlateLabel();
    applyBedFromActiveProcess();
    updateTransformPanel();
    viewport_->resetView();
    viewport_->refresh();
    updateTitle();
    status(QStringLiteral("New project. Import an STL, OBJ or 3MF model to start."));
}

void MainWindow::onOpenProject() {
    QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open Project"), QString(),
        QStringLiteral("SlicerStudio Project (*.slicerstudio *.json);;All files (*)"));
    if (path.isEmpty()) return;
    if (!openProject(stds(path))) infoBox(this, QStringLiteral("Open Project"), qs(lastError_));
}

void MainWindow::onSaveProject() {
    if (session_.projectPath.empty()) {
        onSaveProjectAs();
        return;
    }
    if (!saveProject(session_.projectPath)) {
        infoBox(this, QStringLiteral("Save Project"), qs(lastError_));
    } else {
        status(QStringLiteral("Project saved to ") + qs(session_.projectPath));
    }
}

void MainWindow::onSaveProjectAs() {
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save Project"),
        QStringLiteral("Untitled.slicerstudio"),
        QStringLiteral("SlicerStudio Project (*.slicerstudio);;All files (*)"));
    if (path.isEmpty()) return;
    if (!path.contains('.')) path += QStringLiteral(".slicerstudio");
    if (!saveProject(stds(path))) {
        infoBox(this, QStringLiteral("Save Project"), qs(lastError_));
        return;
    }
    status(QStringLiteral("Project saved to ") + path);
}

// ---------------------------------------------------------------------------------------
// Scriptable helpers
// ---------------------------------------------------------------------------------------

void MainWindow::applyProcessSettings(const ss::Settings& s) {
    session_.activeProcessObj().settings = s.clone();
    applyBedFromActiveProcess();
    invalidateSlice();
}

void MainWindow::setSupportsMode(int mode) {
    ss::Settings& s = session_.activeProcessObj().settings;
    if (mode <= 0) {
        s.supportEnabled = 0.0;
    } else {
        s.supportEnabled = 1.0;
        double t = 0.0;
        if (mode == 1) t = 0.0;
        else if (mode == 2) t = 2.0;
        else if (mode == 3) t = 1.0;
        else if (mode == 4) t = 3.0;
        s.supportType = t;
    }
    invalidateSlice();
}

void MainWindow::setZContourEnabled(bool on) {
    session_.activeProcessObj().settings.zContourEnabled = on ? 1.0 : 0.0;
    invalidateSlice();
}

void MainWindow::setBedSize(double x, double y, double z) {
    ss::Settings& s = session_.activeProcessObj().settings;
    s.bedSizeX = x;
    s.bedSizeY = y;
    s.bedSizeZ = z;
    applyBedFromActiveProcess();
    invalidateSlice();
}

// ---------------------------------------------------------------------------------------
// Undo / redo, plates, heatmap, paint, printer profile, layout view, about
// ---------------------------------------------------------------------------------------

void MainWindow::pushUndo() {
    undoStack_.push_back(session_.snapshot());
    if (undoStack_.size() > 60) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}

void MainWindow::markUndoPoint() { pushUndo(); }

bool MainWindow::undo() {
    if (undoStack_.empty()) {
        status(QStringLiteral("Nothing to undo."));
        return false;
    }
    redoStack_.push_back(session_.snapshot());
    ss::SessionSnapshot s = undoStack_.back();
    undoStack_.pop_back();
    restoreSnapshot(s);
    status(QStringLiteral("Undo."));
    return true;
}

bool MainWindow::redo() {
    if (redoStack_.empty()) {
        status(QStringLiteral("Nothing to redo."));
        return false;
    }
    undoStack_.push_back(session_.snapshot());
    ss::SessionSnapshot s = redoStack_.back();
    redoStack_.pop_back();
    restoreSnapshot(s);
    status(QStringLiteral("Redo."));
    return true;
}

void MainWindow::restoreSnapshot(const ss::SessionSnapshot& s) {
    if (previewMode_) exitPreviewMode();
    session_.restore(s);
    if (session_.objects.empty()) selected_ = -1;
    else if (selected_ < 0 || selected_ >= (int)session_.objects.size()) selected_ = (int)session_.objects.size() - 1;
    viewport_->setSelected(selected_);
    viewport_->setObjects(&session_.objects);
    viewport_->clearPreview();
    viewport_->clearMeasure();
    refreshProcessesList();
    refreshModelsList();
    refreshPlateLabel();
    applyBedFromActiveProcess();
    updateTransformPanel();
    viewport_->refresh();
    updateTitle();
}

void MainWindow::refreshPlateLabel() {
    if (plateLabel_)
        plateLabel_->setText(QStringLiteral("Plate %1/%2").arg(session_.activePlate + 1).arg(session_.plateCount));
}

void MainWindow::onPrevPlate() {
    if (session_.activePlate <= 0) return;
    session_.setActivePlate(session_.activePlate - 1);
    afterPlateChange(QStringLiteral("Active plate: %1 of %2.")
        .arg(session_.activePlate + 1).arg(session_.plateCount));
}

void MainWindow::onNextPlate() {
    if (session_.activePlate >= session_.plateCount - 1) return;
    session_.setActivePlate(session_.activePlate + 1);
    afterPlateChange(QStringLiteral("Active plate: %1 of %2.")
        .arg(session_.activePlate + 1).arg(session_.plateCount));
}

void MainWindow::onAddPlate() {
    pushUndo();
    int p = session_.addPlate();
    session_.setActivePlate(p);
    session_.modified = true;
    afterPlateChange(QStringLiteral(
        "Plate %1 added and selected. Models loaded now go to this plate. "
        "Move models with 'Move to Next Plate' in the Models menu.").arg(p + 1));
}

void MainWindow::onRemovePlate() {
    if (session_.plateCount <= 1) {
        status(QStringLiteral("There is only one plate."));
        return;
    }
    pushUndo();
    session_.removeLastPlate();
    afterPlateChange(QStringLiteral("Last plate removed. Its models moved to the previous plate."));
}

void MainWindow::onMoveToNextPlate() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    if (session_.plateCount <= 1) {
        status(QStringLiteral("Add a plate first (Tools > Add Plate, or the + button in the Models panel)."));
        return;
    }
    int target = (session_.objects[selected_].plateIndex + 1) % session_.plateCount;
    pushUndo();
    session_.moveObjectToPlate(session_.objects[selected_], target);
    session_.modified = true;
    selected_ = -1;
    viewport_->setSelected(-1);
    refreshModelsList();
    invalidateSlice();
    viewport_->refresh();
    updateTitle();
    status(QStringLiteral("Model moved to plate %1.").arg(target + 1));
}

void MainWindow::afterPlateChange(const QString& message) {
    if (previewMode_) exitPreviewMode();
    pushUndoNot();
    selected_ = -1;
    viewport_->setSelected(-1);
    viewport_->clearPreview();
    refreshModelsList();
    refreshPlateLabel();
    updateTransformPanel();
    viewport_->setObjects(&session_.objects);
    viewport_->refresh();
    updateTitle();
    status(message);
}

void MainWindow::pushUndoNot() { redoStack_.clear(); }

void MainWindow::setOverhangHeatmap(bool on) {
    overhangHeat_ = on;
    viewport_->setOverhangHeat(on, (double)session_.activeProcessObj().settings.supportThresholdAngle);
    status(on ? QStringLiteral("Overhang heatmap on: orange/red faces need support (flatter faces are redder).")
              : QStringLiteral("Overhang heatmap off."));
}

void MainWindow::onPaintChanged() {
    session_.modified = true;
    invalidateSlice();
    updateTitle();
}

void MainWindow::onPaintSupport(bool blocker) {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    viewport_->paintBlocker = blocker;
    setTool(ssgui::ViewTool::PaintSupport);
    status(blocker
        ? QStringLiteral("Remove support: click or drag on the model where supports should be removed. Press Esc or Select to stop.")
        : QStringLiteral("Add support: click or drag on the surface to support. A support column is added under the stroke. Press Esc or Select to stop."));
}

void MainWindow::onPaintSeam() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    setTool(ssgui::ViewTool::PaintSeam);
    status(QStringLiteral("Paint seam: click the model where the outer wall seam should go. Press Esc or Select to stop."));
}

void MainWindow::onClearPaint() {
    if (selected_ < 0 || selected_ >= (int)session_.objects.size()) {
        status(QStringLiteral("Select a model first."));
        return;
    }
    ss::SceneObject& o = session_.objects[selected_];
    if (o.supportPaints.empty() && o.seamPaints.empty() && o.materialPaints.empty()) {
        status(QStringLiteral("The selected model has no paint strokes."));
        return;
    }
    pushUndo();
    o.supportPaints.clear();
    o.seamPaints.clear();
    o.materialPaints.clear();
    session_.modified = true;
    invalidateSlice();
    updateTitle();
    status(QStringLiteral("Support, seam and material paint cleared on ") + qs(o.name) + QStringLiteral("."));
}

void MainWindow::onPrinterProfile() {
    ss::Settings s = session_.activeProcessObj().settings;
    ss::PrinterProfile cur = ss::PrinterProfile::fromSettings(
        s, ss::ProfileStore::defaultProfile().name, "Duet 3 6HC (SBC mode)", "PLA");
    PrinterProfileWindow dlg(cur, this);
    if (dlg.exec() != QDialog::Accepted) return;
    pushUndo();
    ss::PrinterProfile prof = dlg.profile();
    session_.applyPrinterProfile(prof);
    persistConfig();
    refreshModelsList();
    applyBedFromActiveProcess();
    updateTransformPanel();
    viewport_->refresh();
    updateTitle();
    int fl = std::max(0, std::min(prof.flavor, (int)ss::GCodeWriter::FlavorNames.size() - 1));
    status(QStringLiteral("Printer '%1' applied: bed %2 x %3 x %4 mm, nozzle %5 mm, %6 G-code, %7.")
        .arg(qs(prof.name))
        .arg(prof.bedX, 0, 'f', 0).arg(prof.bedY, 0, 'f', 0).arg(prof.bedZ, 0, 'f', 0)
        .arg(prof.nozzle, 0, 'f', 2)
        .arg(qs(ss::GCodeWriter::FlavorNames[fl]))
        .arg(qs(prof.filamentName)));
}

void MainWindow::showLayoutCompare() {
    LayoutCompareWindow* w = new LayoutCompareWindow(this);
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->show();
}

void MainWindow::onAbout() {
    infoBox(this, QStringLiteral("About SlicerStudio"),
        QStringLiteral("SlicerStudio %1\n\n"
            "A desktop 3D printing slicer for Windows 11 (64-bit), with a Simplify3D-style layout: "
            "model viewport, model list, process list, per-object settings, variable settings by Z range, "
            "toolpath preview by feature and layer, measurement, cut, scale, rotate, mirror and place on bed.\n\n"
            "Extra features: Z-axis contouring (variable layer height along Z) and tree supports (growing, merging branches).\n\n"
            "Written in C++20 with the Qt 6 Widgets UI framework. The 3D viewport uses an OpenGL 2.0 engine "
            "(GLSL 1.20 shaders and vertex buffer objects) and Clipper2 (Boost Software License 1.0).\n\n"
            "License: GNU AGPL-3.0-or-later.\n\n"
            "SlicerStudio is an independent project. It is not affiliated with or endorsed by Simplify3D, "
            "Prusa Research (PrusaSlicer) or the OrcaSlicer project. No code or assets from Simplify3D are used.")
            .arg(QString::fromLatin1(ss::Slicer::VERSION)));
}

// ---------------------------------------------------------------------------------------
// Keyboard shortcuts
// ---------------------------------------------------------------------------------------

void MainWindow::keyPressEvent(QKeyEvent* e) {
    if (busy_) {
        e->accept();
        return;
    }
    const bool ctrl = e->modifiers().testFlag(Qt::ControlModifier);
    const bool shift = e->modifiers().testFlag(Qt::ShiftModifier);
    const int key = e->key();
    if (ctrl && key == Qt::Key_Z && shift) redo();
    else if (ctrl && key == Qt::Key_Z) undo();
    else if (ctrl && key == Qt::Key_Y) redo();
    else if (ctrl && key == Qt::Key_I) onImportModel();
    else if (ctrl && key == Qt::Key_N) onNewProject();
    else if (ctrl && key == Qt::Key_O) onOpenProject();
    else if (ctrl && key == Qt::Key_S && shift) onSaveProjectAs();
    else if (ctrl && key == Qt::Key_S) onSaveProject();
    else if (ctrl && key == Qt::Key_E) onExportGcode();
    else if (ctrl && key == Qt::Key_T) onPlaceOnBed();
    else if (ctrl && key == Qt::Key_R) onCenterArrange();
    else if (ctrl && key == Qt::Key_K) onCut();
    else if (ctrl && key == Qt::Key_M) onMeasure();
    else if (ctrl && key == Qt::Key_P && shift) onEditProcess();
    else if (ctrl && key == Qt::Key_P) onEditObjectOverrides();
    else if (ctrl && key == Qt::Key_D) onDuplicateObject();
    else if (key == Qt::Key_F5) togglePreview();
    else if (key == Qt::Key_F6) onSlice();
    else if (key == Qt::Key_Home) viewport_->resetView();
    else if (key == Qt::Key_Delete) onDeleteObject();
    else {
        QMainWindow::keyPressEvent(e);
        return;
    }
    e->accept();
}

// ---------------------------------------------------------------------------------------
// Screenshot capture (GL viewport composited over the widget grab)
// ---------------------------------------------------------------------------------------

bool MainWindow::capturePng(const std::string& path) {
    QPixmap pix = grab();
    if (pix.isNull()) return false;
    if (viewport_ && viewport_->width() > 0 && viewport_->height() > 0) {
        QImage vp = viewport_->renderOffscreenGL(viewport_->width(), viewport_->height(), 1.0);
        if (!vp.isNull()) {
            QPainter p(&pix);
            p.drawImage(viewport_->mapTo(this, QPoint(0, 0)), vp);
            p.end();
        }
    }
    if (!pix.save(qs(path), "PNG")) return false;
    return QFileInfo(qs(path)).size() > 0;
}
