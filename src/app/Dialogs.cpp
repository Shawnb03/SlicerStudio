// SlicerStudio - dialogs: process settings, variable settings, per-object overrides,
// Z-axis contour profile, cut plane, message boxes
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Dialogs.hpp"

#include "AppStyle.hpp"
#include "PrusaEngine.hpp"
#include "SettingsView.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFont>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace ssgui {

namespace {

std::string fmt2(double v) {
    return QString::number(v, 'f', 2).toStdString();
}

QDialogButtonBox* makeOkCancel(QDialog* dlg, const QString& okText = QStringLiteral("OK")) {
    auto* box = new QDialogButtonBox(dlg);
    QPushButton* ok = box->addButton(okText, QDialogButtonBox::AcceptRole);
    QPushButton* cancel = box->addButton(QStringLiteral("Cancel"), QDialogButtonBox::RejectRole);
    ok->setMinimumWidth(84);
    ok->setDefault(true);
    cancel->setMinimumWidth(84);
    QObject::connect(ok, &QPushButton::clicked, dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, dlg, &QDialog::reject);
    return box;
}

QLabel* hintLabel(const QString& text, QWidget* parent = nullptr) {
    auto* l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setStyleSheet(hintStyle());
    l->setContentsMargins(0, 0, 0, 6);
    return l;
}

QDoubleSpinBox* makeSpin(double lo, double hi, double inc, int decimals, double value, QWidget* parent = nullptr) {
    auto* sp = new QDoubleSpinBox(parent);
    sp->setRange(lo, hi);
    sp->setSingleStep(inc);
    sp->setDecimals(decimals);
    sp->setValue(value);
    sp->setKeyboardTracking(false);
    return sp;
}

// Small dialog for a Z band (start Z, end Z).
class ZRangeWindow : public QDialog {
public:
    ZRangeWindow(double startZ, double endZ, QWidget* parent = nullptr) : QDialog(parent) {
        setWindowTitle(QStringLiteral("Z Range"));
        setFixedWidth(380);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 18, 18, 18);
        root->setSpacing(10);
        start_ = makeSpin(0, 100000, 0.5, 2, startZ, this);
        start_->setFixedWidth(140);
        end_ = makeSpin(0, 100000, 0.5, 2, endZ, this);
        end_->setFixedWidth(140);
        root->addLayout(makeRow(QStringLiteral("Start Z:"), start_, QStringLiteral("mm")));
        root->addLayout(makeRow(QStringLiteral("End Z:"), end_, QStringLiteral("mm")));
        auto* note = new QLabel(QStringLiteral("The overrides apply to layers above Start Z and up to End Z."), this);
        note->setWordWrap(true);
        note->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 11px;"));
        root->addWidget(note);
        auto* buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
        auto* ok = new QPushButton(QStringLiteral("OK"), this);
        cancel->setMinimumWidth(84);
        ok->setMinimumWidth(84);
        ok->setDefault(true);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        buttons->addWidget(cancel);
        buttons->addWidget(ok);
        root->addLayout(buttons);
    }
    double startZ() const { return start_->value(); }
    double endZ() const { return end_->value(); }

private:
    QHBoxLayout* makeRow(const QString& label, QWidget* editor, const QString& suffix) {
        auto* row = new QHBoxLayout();
        auto* l = new QLabel(label, this);
        l->setFixedWidth(80);
        row->addWidget(l);
        row->addWidget(editor);
        auto* s = new QLabel(suffix, this);
        s->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
        row->addWidget(s);
        row->addStretch(1);
        return row;
    }
    QDoubleSpinBox* start_ = nullptr;
    QDoubleSpinBox* end_ = nullptr;
};

// Small dialog for one row of the manual Z contour profile.
class ZProfileRowWindow : public QDialog {
public:
    ZProfileRowWindow(double z, double h, QWidget* parent = nullptr) : QDialog(parent) {
        setWindowTitle(QStringLiteral("Profile Row"));
        setFixedWidth(360);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 18, 18, 18);
        root->setSpacing(10);
        z_ = makeSpin(0, 5000, 1, 2, z, this);
        z_->setFixedWidth(140);
        h_ = makeSpin(0.03, 1.0, 0.01, 2, h, this);
        h_->setFixedWidth(140);
        addRow(root, QStringLiteral("Z position (mm):"), z_);
        addRow(root, QStringLiteral("Layer height (mm):"), h_);
        auto* buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
        auto* ok = new QPushButton(QStringLiteral("OK"), this);
        cancel->setMinimumWidth(84);
        ok->setMinimumWidth(84);
        ok->setDefault(true);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        buttons->addWidget(cancel);
        buttons->addWidget(ok);
        root->addLayout(buttons);
    }
    double z() const { return z_->value(); }
    double h() const { return h_->value(); }

private:
    void addRow(QVBoxLayout* root, const QString& label, QWidget* editor) {
        auto* row = new QHBoxLayout();
        auto* l = new QLabel(label, this);
        l->setFixedWidth(140);
        row->addWidget(l);
        row->addWidget(editor);
        row->addStretch(1);
        root->addLayout(row);
    }
    QDoubleSpinBox* z_ = nullptr;
    QDoubleSpinBox* h_ = nullptr;
};

} // namespace

// ---------------------------------------------------------------------------------------
// Message boxes

void infoBox(QWidget* parent, const QString& title, const QString& text) {
    QMessageBox box(parent);
    box.setWindowTitle(title);
    box.setIcon(QMessageBox::Information);
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

bool confirmBox(QWidget* parent, const QString& title, const QString& text, const QString& okText) {
    QMessageBox box(parent);
    box.setWindowTitle(title);
    box.setIcon(QMessageBox::Question);
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    QPushButton* ok = box.addButton(okText, QMessageBox::AcceptRole);
    QPushButton* cancel = box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(ok);
    box.setEscapeButton(cancel);
    box.exec();
    return box.clickedButton() == ok;
}

// ---------------------------------------------------------------------------------------
// OverrideEditorWindow

struct OverrideEditorWindow::Impl {
    struct Row {
        ss::SettingDef def;
        QCheckBox* check = nullptr;
        SettingEditor* editor = nullptr;
    };
    std::vector<Row> rows;
};

OverrideEditorWindow::OverrideEditorWindow(const QString& title, const QString& hint,
    const ss::Settings& baseSettings, const ss::SettingsDelta& current, QWidget* parent)
    : QDialog(parent), d(new Impl) {
    setWindowTitle(title);
    resize(640, 700);
    setMinimumSize(520, 420);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(8);
    if (!hint.isEmpty()) root->addWidget(hintLabel(hint, this));

    auto* rowButtons = new QHBoxLayout();
    auto* clearBtn = new QPushButton(QStringLiteral("Clear All"), this);
    clearBtn->setMinimumWidth(84);
    rowButtons->addWidget(clearBtn);
    rowButtons->addStretch(1);
    root->addLayout(rowButtons);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* panel = new QWidget(scroll);
    auto* grid = new QGridLayout(panel);
    grid->setContentsMargins(4, 4, 4, 4);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    grid->addItem(new QSpacerItem(24, 1), 0, 0);
    auto* hSetting = new QLabel(QStringLiteral("Setting"), panel);
    hSetting->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
    auto* hValue = new QLabel(QStringLiteral("Value"), panel);
    hValue->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
    auto* hOverride = new QLabel(QStringLiteral("Override"), panel);
    hOverride->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
    grid->addWidget(hOverride, 0, 0);
    grid->addWidget(hSetting, 0, 1);
    grid->addWidget(hValue, 0, 2);
    grid->setColumnMinimumWidth(1, 220);
    grid->setColumnStretch(2, 1);

    int r = 1;
    for (const std::string& key : ss::SettingsTable::overrideKeys()) {
        const ss::SettingDef* def = ss::SettingsTable::find(key);
        if (!def) continue;
        bool has = current.contains(key);
        double value = has ? current.get(key) : baseSettings.get(key);
        auto* check = new QCheckBox(panel);
        check->setChecked(has);
        auto* label = new QLabel(QString::fromStdString(def->label), panel);
        label->setToolTip(QString::fromStdString(def->tooltip));
        auto* editor = new SettingEditor(*def, value, true, panel);
        auto* control = editor->control();
        control->setParent(panel);
        QCheckBox* checkPtr = check;
        editor->valueChanged = [checkPtr]() { checkPtr->setChecked(true); };
        grid->addWidget(check, r, 0);
        grid->addWidget(label, r, 1);
        auto* holder = new QHBoxLayout();
        holder->addWidget(control);
        holder->addStretch(1);
        grid->addLayout(holder, r, 2);
        d->rows.push_back(Impl::Row{*def, check, editor});
        ++r;
    }
    grid->setRowStretch(r, 1);
    scroll->setWidget(panel);
    root->addWidget(scroll, 1);

    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        for (auto& row : d->rows) row.check->setChecked(false);
    });

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
    auto* ok = new QPushButton(QStringLiteral("OK"), this);
    cancel->setMinimumWidth(84);
    ok->setMinimumWidth(84);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    root->addLayout(buttons);
}

OverrideEditorWindow::~OverrideEditorWindow() = default;

ss::SettingsDelta OverrideEditorWindow::delta() const {
    ss::SettingsDelta out;
    for (const auto& row : d->rows) {
        if (row.check->isChecked()) out[row.def.key] = row.editor->value();
    }
    return out;
}

// ---------------------------------------------------------------------------------------
// ProcessSettingsWindow

struct ProcessSettingsWindow::Impl {
    ss::Process process;
    QLineEdit* name = nullptr;
    SettingsView* settingsView = nullptr;
    QDoubleSpinBox* quickLayerHeight = nullptr;
    QDoubleSpinBox* quickFirstLayerHeight = nullptr;
    QComboBox* engineCombo = nullptr;
    QLabel* engineNote = nullptr;
    QListWidget* rangeList = nullptr;
    QPlainTextEdit* startScript = nullptr;
    QPlainTextEdit* layerScript = nullptr;
    QPlainTextEdit* retractScript = nullptr;
    QPlainTextEdit* toolScript = nullptr;
    QPlainTextEdit* processScript = nullptr;
    QPlainTextEdit* endScript = nullptr;
    QPlainTextEdit* postScript = nullptr;
    bool syncingQuick = false;
};

namespace {

QString deltaSummary(const ss::SettingsDelta& delta) {
    QStringList parts;
    for (const auto& kv : delta.items()) {
        const ss::SettingDef* def = ss::SettingsTable::find(kv.first);
        QString label = def ? QString::fromStdString(def->label) : QString::fromStdString(kv.first);
        QString val = QString::number(kv.second, 'g', 12);
        if (def && !def->suffix.empty()) val += QStringLiteral(" ") + QString::fromStdString(def->suffix);
        // Trim trailing zeros of numbers printed with %g when they look like decimals.
        if (val.contains('.')) {
            int space = val.indexOf(' ');
            QString num = space >= 0 ? val.left(space) : val;
            while (num.endsWith('0')) num.chop(1);
            if (num.endsWith('.')) num.chop(1);
            val = space >= 0 ? num + val.mid(space) : num;
        }
        parts << (label + QStringLiteral(" = ") + val);
    }
    return parts.join(QStringLiteral(", "));
}

} // namespace

ProcessSettingsWindow::ProcessSettingsWindow(const ss::Process& process, QWidget* parent)
    : QDialog(parent), d(new Impl) {
    d->process = process.clone();
    setWindowTitle(QStringLiteral("Process Settings - ") + QString::fromStdString(process.name));
    resize(920, 720);
    setMinimumSize(700, 480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(8);

    // Top row: name and quick layer heights.
    auto* nameRow = new QHBoxLayout();
    nameRow->setSpacing(8);
    nameRow->addWidget(new QLabel(QStringLiteral("Process name:"), this));
    d->name = new QLineEdit(QString::fromStdString(d->process.name), this);
    d->name->setFixedWidth(230);
    nameRow->addWidget(d->name);
    auto* lhLabel = new QLabel(QStringLiteral("Layer height:"), this);
    lhLabel->setContentsMargins(10, 0, 0, 0);
    nameRow->addWidget(lhLabel);
    d->quickLayerHeight = makeSpin(0.04, 1.0, 0.01, 2, d->process.settings.layerHeight, this);
    d->quickLayerHeight->setFixedWidth(110);
    d->quickLayerHeight->setToolTip(QStringLiteral("Layer height in millimetres for the whole print (same as Quality > Layer height)."));
    nameRow->addWidget(d->quickLayerHeight);
    nameRow->addWidget(new QLabel(QStringLiteral("mm  First layer:"), this));
    d->quickFirstLayerHeight = makeSpin(0.04, 1.2, 0.01, 2, d->process.settings.firstLayerHeight, this);
    d->quickFirstLayerHeight->setFixedWidth(110);
    d->quickFirstLayerHeight->setToolTip(QStringLiteral("First layer height in millimetres (same as Quality > First layer height)."));
    nameRow->addWidget(d->quickFirstLayerHeight);
    nameRow->addWidget(new QLabel(QStringLiteral("mm"), this));
    nameRow->addWidget(new QLabel(QStringLiteral("   Engine:"), this));
    d->engineCombo = new QComboBox(this);
    d->engineCombo->addItem(QStringLiteral("Built-in (SlicerStudio)"));
    d->engineCombo->addItem(QStringLiteral("PrusaSlicer"));
    d->engineCombo->setCurrentIndex((int)std::llround((double)d->process.settings.slicingEngine) == 1 ? 1 : 0);
    d->engineCombo->setMinimumWidth(170);
    d->engineCombo->setToolTip(QStringLiteral(
        "Slicing engine for this process. Built-in = the SlicerStudio engine. "
        "PrusaSlicer = run prusa-slicer-console.exe with an INI file built from these settings."));
    nameRow->addWidget(d->engineCombo);
    nameRow->addStretch(1);
    root->addLayout(nameRow);
    d->engineNote = new QLabel(this);
    d->engineNote->setStyleSheet(QStringLiteral("color: #c9a24a;"));
    d->engineNote->setWordWrap(true);
    root->addWidget(d->engineNote);

    auto* tabs = new QTabWidget(this);

    // Settings tab.
    d->settingsView = new SettingsView(this);
    d->settingsView->setSettings(d->process.settings);
    tabs->addTab(d->settingsView, QStringLiteral("Settings"));

    // Variable Settings tab.
    auto* varPage = new QWidget(this);
    auto* varLayout = new QVBoxLayout(varPage);
    varLayout->setContentsMargins(10, 10, 10, 10);
    varLayout->setSpacing(8);
    varLayout->addWidget(hintLabel(QStringLiteral(
        "Variable settings override the process settings inside a Z interval (like Simplify3D variable settings). "
        "Use it for a different infill density or layer height in part of a model."), varPage));
    auto* addBtn = new QPushButton(QStringLiteral("Add Range..."), varPage);
    auto* editBtn = new QPushButton(QStringLiteral("Edit Overrides..."), varPage);
    auto* removeBtn = new QPushButton(QStringLiteral("Remove"), varPage);
    auto* rangeButtons = new QHBoxLayout();
    rangeButtons->setSpacing(8);
    rangeButtons->addWidget(addBtn);
    rangeButtons->addWidget(editBtn);
    rangeButtons->addWidget(removeBtn);
    rangeButtons->addStretch(1);
    d->rangeList = new QListWidget(varPage);
    varLayout->addWidget(d->rangeList, 1);
    varLayout->addLayout(rangeButtons);
    tabs->addTab(varPage, QStringLiteral("Variable Settings"));

    auto refreshRanges = [this]() {
        d->rangeList->clear();
        for (const auto& r : d->process.zRanges) {
            QString text = QStringLiteral("Z %1 - %2 mm: %3")
                .arg(QString::number(r.startZ, 'f', 2), QString::number(r.endZ, 'f', 2), deltaSummary(r.values));
            d->rangeList->addItem(text);
        }
    };

    auto addRange = [this, refreshRanges]() {
        OverrideEditorWindow dlg(QStringLiteral("Variable Settings Overrides"),
            QStringLiteral("Pick the settings to change inside the Z range."), d->settingsView->getSettings(),
            ss::SettingsDelta(), this);
        if (dlg.exec() != QDialog::Accepted) return;
        ss::SettingsDelta delta = dlg.delta();
        if (delta.isEmpty()) return;
        ZRangeWindow band(0.0, 10.0, this);
        if (band.exec() != QDialog::Accepted) return;
        ss::ZRangeOverride r;
        r.startZ = band.startZ();
        r.endZ = band.endZ();
        r.values = delta;
        d->process.zRanges.push_back(r);
        refreshRanges();
        d->rangeList->setCurrentRow((int)d->process.zRanges.size() - 1);
    };

    auto editRange = [this, refreshRanges]() {
        int row = d->rangeList->currentRow();
        if (row < 0 || row >= (int)d->process.zRanges.size()) return;
        ss::ZRangeOverride& r = d->process.zRanges[row];
        OverrideEditorWindow dlg(QStringLiteral("Variable Settings Overrides"),
            QStringLiteral("Pick the settings to change inside the Z range."), d->settingsView->getSettings(),
            r.values, this);
        if (dlg.exec() != QDialog::Accepted) return;
        ss::SettingsDelta delta = dlg.delta();
        if (delta.isEmpty()) {
            d->process.zRanges.erase(d->process.zRanges.begin() + row);
            refreshRanges();
            return;
        }
        ZRangeWindow band(r.startZ, r.endZ, this);
        if (band.exec() == QDialog::Accepted) {
            r.startZ = band.startZ();
            r.endZ = band.endZ();
        }
        r.values = delta;
        refreshRanges();
    };

    connect(addBtn, &QPushButton::clicked, this, addRange);
    connect(editBtn, &QPushButton::clicked, this, editRange);
    connect(removeBtn, &QPushButton::clicked, this, [this, refreshRanges]() {
        int row = d->rangeList->currentRow();
        if (row < 0 || row >= (int)d->process.zRanges.size()) return;
        d->process.zRanges.erase(d->process.zRanges.begin() + row);
        refreshRanges();
    });
    connect(d->rangeList, &QListWidget::itemDoubleClicked, this, [editRange](QListWidgetItem*) { editRange(); });

    auto updateEngineNote = [this]() {
        bool prusa = d->engineCombo->currentIndex() == 1;
        if (!prusa) {
            d->engineNote->clear();
            d->engineNote->setVisible(false);
            return;
        }
        if (ss::PrusaEngine::available()) {
            d->engineNote->setText(QStringLiteral("PrusaSlicer engine: uses ") +
                QString::fromStdString(ss::PrusaEngine::consolePath()));
            d->engineNote->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
        } else {
            d->engineNote->setText(QStringLiteral(
                "PrusaSlicer console tool not found. Put prusa-slicer-console.exe in the 'prusa' folder next to "
                "SlicerStudio.exe, or set the SLICERSTUDIO_PRUSA_CONSOLE environment variable."));
            d->engineNote->setStyleSheet(QStringLiteral("color: #c9a24a;"));
        }
        d->engineNote->setVisible(true);
    };
    d->settingsView->changed = [this, updateEngineNote]() {
        if (d->syncingQuick) return;
        d->syncingQuick = true;
        d->quickLayerHeight->setValue(d->settingsView->getValue("layerHeight"));
        d->quickFirstLayerHeight->setValue(d->settingsView->getValue("firstLayerHeight"));
        int engine = (int)std::llround(d->settingsView->getValue("slicingEngine"));
        d->engineCombo->setCurrentIndex(engine == 1 ? 1 : 0);
        updateEngineNote();
        d->syncingQuick = false;
    };
    connect(d->engineCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, updateEngineNote](int idx) {
        if (d->syncingQuick) return;
        d->settingsView->setValue("slicingEngine", idx == 1 ? 1.0 : 0.0);
        updateEngineNote();
    });
    updateEngineNote();
    connect(d->quickLayerHeight, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (d->syncingQuick) return;
        d->settingsView->setValue("layerHeight", v);
        if (d->settingsView->changed) d->settingsView->changed();
    });
    connect(d->quickFirstLayerHeight, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (d->syncingQuick) return;
        d->settingsView->setValue("firstLayerHeight", v);
        if (d->settingsView->changed) d->settingsView->changed();
    });
    d->syncingQuick = true;
    d->quickLayerHeight->setValue(d->settingsView->getValue("layerHeight"));
    d->quickFirstLayerHeight->setValue(d->settingsView->getValue("firstLayerHeight"));
    d->syncingQuick = false;

    // Scripts tab.
    auto* scriptScroll = new QScrollArea(this);
    scriptScroll->setWidgetResizable(true);
    scriptScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* scriptPage = new QWidget(scriptScroll);
    auto* scriptLayout = new QVBoxLayout(scriptPage);
    scriptLayout->setContentsMargins(12, 12, 12, 12);
    scriptLayout->setSpacing(6);
    scriptLayout->addWidget(hintLabel(QStringLiteral(
        "Scripts run at fixed points of the print. Leave a box empty to use the built-in script. "
        "Tokens: {nozzleTemp}, {nozzleTempFirstLayer}, {bedTemp}, {bedTempFirstLayer}, {fanSpeed}, {layerHeight}, {model}, {layer}, {z}. "
        "Post-processing is an external command that runs after Export G-code; {file} is the saved G-code path (the path is added as the last argument when {file} is not used)."), scriptPage));

    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto addScript = [scriptPage, scriptLayout, &mono](const QString& label, const QString& tip, QPlainTextEdit*& box, const std::string& text) {
        auto* l = new QLabel(label, scriptPage);
        QFont f = l->font();
        f.setBold(true);
        l->setFont(f);
        l->setContentsMargins(0, 6, 0, 0);
        scriptLayout->addWidget(l);
        box = new QPlainTextEdit(scriptPage);
        box->setPlainText(QString::fromStdString(text));
        box->setFont(mono);
        box->setMinimumHeight(74);
        box->setToolTip(tip);
        box->setLineWrapMode(QPlainTextEdit::NoWrap);
        scriptLayout->addWidget(box);
    };
    addScript(QStringLiteral("Starting script (replaces the built-in start block)"),
        QStringLiteral("Runs once at the start of the print. Use M140/M104/G28/M190/M109 and so on."), d->startScript, d->process.scripts.start);
    addScript(QStringLiteral("Layer change script"),
        QStringLiteral("Runs at every layer change, after the ;LAYER tag and temperatures."), d->layerScript, d->process.scripts.layerChange);
    addScript(QStringLiteral("Retraction script"),
        QStringLiteral("Runs after every retract move (negative extrusion)."), d->retractScript, d->process.scripts.retraction);
    addScript(QStringLiteral("Tool change script"),
        QStringLiteral("Runs once after the start script for the initial tool selection (single extruder, tool 0)."), d->toolScript, d->process.scripts.toolChange);
    addScript(QStringLiteral("Process change script"),
        QStringLiteral("Runs on the first layer above every Z-range start (Variable Settings)."), d->processScript, d->process.scripts.processChange);
    addScript(QStringLiteral("Ending script (replaces the built-in end block)"),
        QStringLiteral("Runs once at the end of the print. Use M104 S0/M140 S0/M107/M84 and so on."), d->endScript, d->process.scripts.end);
    addScript(QStringLiteral("Post-processing command"),
        QStringLiteral("External command that runs after the G-code file is saved. {file} is replaced by the quoted path."), d->postScript, d->process.scripts.postProcess);
    scriptLayout->addStretch(1);
    scriptScroll->setWidget(scriptPage);
    tabs->addTab(scriptScroll, QStringLiteral("Scripts"));

    root->addWidget(tabs, 1);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
    auto* ok = new QPushButton(QStringLiteral("OK"), this);
    cancel->setMinimumWidth(84);
    ok->setMinimumWidth(84);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    root->addLayout(buttons);

    refreshRanges();
}

ProcessSettingsWindow::~ProcessSettingsWindow() = default;

ss::Process ProcessSettingsWindow::result() const {
    ss::Process p = d->process.clone();
    QString name = d->name->text().trimmed();
    if (!name.isEmpty()) p.name = name.toStdString();
    p.settings = d->settingsView->getSettings();
    p.scripts.start = d->startScript->toPlainText().toStdString();
    p.scripts.layerChange = d->layerScript->toPlainText().toStdString();
    p.scripts.retraction = d->retractScript->toPlainText().toStdString();
    p.scripts.toolChange = d->toolScript->toPlainText().toStdString();
    p.scripts.processChange = d->processScript->toPlainText().toStdString();
    p.scripts.end = d->endScript->toPlainText().toStdString();
    p.scripts.postProcess = d->postScript->toPlainText().toStdString();
    return p;
}

// ---------------------------------------------------------------------------------------
// ZContourWindow

struct ZContourWindow::Impl {
    ss::Settings base;
    QCheckBox* enable = nullptr;
    QComboBox* mode = nullptr;
    QDoubleSpinBox* minH = nullptr;
    QDoubleSpinBox* maxH = nullptr;
    QDoubleSpinBox* detail = nullptr;
    QListWidget* profileList = nullptr;
    std::vector<std::pair<double, double>> rows;
};

ZContourWindow::ZContourWindow(const ss::Settings& settings, QWidget* parent)
    : QDialog(parent), d(new Impl) {
    d->base = settings.clone();
    setWindowTitle(QStringLiteral("Z-Axis Contouring"));
    resize(680, 640);
    setMinimumSize(520, 460);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(8);
    root->addWidget(hintLabel(QStringLiteral(
        "Z-axis contouring changes the layer height along the Z axis. Thin layers are used on sloped and "
        "overhanging areas (less visible stair-stepping); thick layers are used on straight walls (faster prints). "
        "Automatic mode follows the model geometry. Manual profile mode follows the table below: layer height as a function of Z."), this));

    d->enable = new QCheckBox(QStringLiteral("Enable Z-axis contouring"), this);
    d->enable->setChecked(settings.getBool("zContourEnabled"));
    root->addWidget(d->enable);

    auto formRow = [this, root](const QString& label, QWidget* editor) {
        auto* row = new QHBoxLayout();
        auto* l = new QLabel(label, this);
        l->setFixedWidth(230);
        row->addWidget(l);
        row->addWidget(editor);
        row->addStretch(1);
        root->addLayout(row);
    };

    d->mode = new QComboBox(this);
    d->mode->addItem(QStringLiteral("Automatic (follow model geometry)"));
    d->mode->addItem(QStringLiteral("Manual profile (table below)"));
    d->mode->setCurrentIndex(settings.zContourMode >= 0.5 ? 1 : 0);
    d->mode->setFixedWidth(300);
    formRow(QStringLiteral("Mode:"), d->mode);

    d->minH = makeSpin(0.03, 0.6, 0.01, 2, settings.zContourMinHeight, this);
    d->minH->setFixedWidth(150);
    formRow(QStringLiteral("Minimum layer height (mm):"), d->minH);
    d->maxH = makeSpin(0.05, 0.8, 0.01, 2, settings.zContourMaxHeight, this);
    d->maxH->setFixedWidth(150);
    formRow(QStringLiteral("Maximum layer height (mm):"), d->maxH);
    d->detail = makeSpin(0.1, 3.0, 0.05, 2, settings.zContourDetail, this);
    d->detail->setFixedWidth(150);
    formRow(QStringLiteral("Detail strength (automatic):"), d->detail);

    auto* profTitle = new QLabel(QStringLiteral("Manual profile (Z in mm -> layer height in mm). The height is interpolated between rows:"), this);
    profTitle->setWordWrap(true);
    profTitle->setContentsMargins(0, 12, 0, 0);
    root->addWidget(profTitle);

    d->profileList = new QListWidget(this);
    root->addWidget(d->profileList, 1);

    auto refreshRows = [this]() {
        d->profileList->clear();
        for (const auto& r : d->rows) {
            d->profileList->addItem(QStringLiteral("Z %1 mm  ->  layer height %2 mm")
                .arg(QString::number(r.first, 'f', 2), QString::number(r.second, 'f', 2)));
        }
    };

    auto editRow = [this, refreshRows]() {
        int i = d->profileList->currentRow();
        if (i < 0 || i >= (int)d->rows.size()) return;
        ZProfileRowWindow dlg(d->rows[i].first, d->rows[i].second, this);
        if (dlg.exec() != QDialog::Accepted) return;
        d->rows[i] = {dlg.z(), dlg.h()};
        refreshRows();
    };

    auto* addBtn = new QPushButton(QStringLiteral("Add Row"), this);
    auto* remBtn = new QPushButton(QStringLiteral("Remove Row"), this);
    auto* fillBtn = new QPushButton(QStringLiteral("Fill Default Profile"), this);
    auto* rowButtons = new QHBoxLayout();
    rowButtons->setSpacing(8);
    rowButtons->addWidget(addBtn);
    rowButtons->addWidget(remBtn);
    rowButtons->addWidget(fillBtn);
    rowButtons->addStretch(1);
    root->addLayout(rowButtons);

    connect(addBtn, &QPushButton::clicked, this, [this, refreshRows]() {
        double z = 0.0, h = 0.15;
        if (!d->rows.empty()) {
            z = d->rows.back().first + 5.0;
            h = d->rows.back().second;
        }
        ZProfileRowWindow dlg(z, h, this);
        if (dlg.exec() != QDialog::Accepted) return;
        d->rows.push_back({dlg.z(), dlg.h()});
        refreshRows();
    });
    connect(remBtn, &QPushButton::clicked, this, [this, refreshRows]() {
        int i = d->profileList->currentRow();
        if (i >= 0 && i < (int)d->rows.size()) {
            d->rows.erase(d->rows.begin() + i);
            refreshRows();
        }
    });
    connect(fillBtn, &QPushButton::clicked, this, [this, refreshRows]() {
        d->rows.clear();
        d->rows.push_back({0.0, 0.28});
        d->rows.push_back({8.0, 0.12});
        d->rows.push_back({16.0, 0.2});
        d->rows.push_back({30.0, 0.28});
        refreshRows();
    });
    connect(d->profileList, &QListWidget::itemDoubleClicked, this, [editRow](QListWidgetItem*) { editRow(); });

    if (!settings.zContourProfile.empty()) {
        for (const auto& v : settings.zContourProfile) d->rows.push_back({v.x, v.y});
    } else {
        d->rows.push_back({0.0, 0.25});
        d->rows.push_back({5.0, 0.12});
        d->rows.push_back({15.0, 0.25});
    }
    refreshRows();

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
    auto* ok = new QPushButton(QStringLiteral("OK"), this);
    cancel->setMinimumWidth(84);
    ok->setMinimumWidth(84);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    root->addLayout(buttons);
}

ZContourWindow::~ZContourWindow() = default;

ss::Settings ZContourWindow::result() const {
    ss::Settings s = d->base.clone();
    s.zContourEnabled = d->enable->isChecked() ? 1.0 : 0.0;
    s.zContourMode = (double)d->mode->currentIndex();
    s.zContourMinHeight = std::min(d->minH->value(), d->maxH->value());
    s.zContourMaxHeight = std::max(d->minH->value(), d->maxH->value());
    s.zContourDetail = d->detail->value();
    std::vector<ss::Vec2> profile;
    for (const auto& r : d->rows) {
        profile.emplace_back(std::max(0.0, r.first), ss::Math::clamp(r.second, 0.03, 1.0));
    }
    std::sort(profile.begin(), profile.end(), [](const ss::Vec2& a, const ss::Vec2& b) { return a.x < b.x; });
    s.zContourProfile = profile;
    return s;
}

// ---------------------------------------------------------------------------------------
// CutWindow

struct CutWindow::Impl {
    ss::Vec3 min, max;
    QComboBox* axisBox = nullptr;
    QDoubleSpinBox* offsetBox = nullptr;
    QComboBox* keepBox = nullptr;
    QCheckBox* bothBox = nullptr;
    int axis = 2;

    void updateRange() {
        int idx = axisBox->currentIndex();
        axis = idx == 0 ? 2 : (idx == 1 ? 0 : 1);
        double lo = axis == 0 ? min.x : (axis == 1 ? min.y : min.z);
        double hi = axis == 0 ? max.x : (axis == 1 ? max.y : max.z);
        if (lo > hi) std::swap(lo, hi);
        offsetBox->blockSignals(true);
        offsetBox->setRange(lo, hi);
        offsetBox->setValue((lo + hi) * 0.5);
        offsetBox->blockSignals(false);
    }
};

CutWindow::CutWindow(ss::Vec3 worldMin, ss::Vec3 worldMax, QWidget* parent)
    : QDialog(parent), d(new Impl) {
    d->min = worldMin;
    d->max = worldMax;
    setWindowTitle(QStringLiteral("Cut Model"));
    setFixedWidth(500);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);
    root->addWidget(hintLabel(QStringLiteral("Cuts the selected model with a plane. The cut is capped so the new model stays solid."), this));

    auto addRow = [this, root](const QString& label, QWidget* editor) {
        auto* row = new QHBoxLayout();
        auto* l = new QLabel(label, this);
        l->setFixedWidth(150);
        row->addWidget(l);
        row->addWidget(editor);
        row->addStretch(1);
        root->addLayout(row);
    };

    d->axisBox = new QComboBox(this);
    d->axisBox->addItem(QStringLiteral("Z (horizontal cut)"));
    d->axisBox->addItem(QStringLiteral("X (vertical cut)"));
    d->axisBox->addItem(QStringLiteral("Y (vertical cut)"));
    d->axisBox->setCurrentIndex(0);
    d->axisBox->setFixedWidth(220);
    addRow(QStringLiteral("Cut plane normal:"), d->axisBox);

    d->offsetBox = makeSpin(-100000, 100000, 0.5, 2, 0, this);
    d->offsetBox->setFixedWidth(150);
    addRow(QStringLiteral("Plane position:"), d->offsetBox);

    d->keepBox = new QComboBox(this);
    d->keepBox->addItem(QStringLiteral("Keep the positive side (above / +X / +Y)"));
    d->keepBox->addItem(QStringLiteral("Keep the negative side (below / -X / -Y)"));
    d->keepBox->setCurrentIndex(0);
    d->keepBox->setFixedWidth(340);
    addRow(QStringLiteral("Keep:"), d->keepBox);

    d->bothBox = new QCheckBox(QStringLiteral("Keep both parts as two models"), this);
    root->addWidget(d->bothBox);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
    auto* ok = new QPushButton(QStringLiteral("OK"), this);
    cancel->setMinimumWidth(84);
    ok->setMinimumWidth(84);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    root->addLayout(buttons);

    connect(d->axisBox, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { d->updateRange(); });
    d->updateRange();
}

CutWindow::~CutWindow() = default;
int CutWindow::axis() const { return d->axis; }
double CutWindow::offset() const { return d->offsetBox->value(); }
bool CutWindow::keepPositive() const { return d->keepBox->currentIndex() == 0; }
bool CutWindow::keepBoth() const { return d->bothBox->isChecked(); }

} // namespace ssgui
