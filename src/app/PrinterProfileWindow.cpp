// SlicerStudio - printer and filament settings window with profile save / load
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PrinterProfileWindow.hpp"

#include "AppStyle.hpp"
#include "GCode.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace {

QDoubleSpinBox* makeSpin(QWidget* parent, double lo, double hi, double inc, int decimals, double val) {
    auto* sp = new QDoubleSpinBox(parent);
    sp->setRange(lo, hi);
    sp->setSingleStep(inc);
    sp->setDecimals(decimals);
    sp->setValue(val);
    sp->setFixedWidth(96);
    sp->setKeyboardTracking(false);
    return sp;
}

std::string formatProfileSummary(const ss::PrinterProfile& p) {
    char buf[256];
    std::snprintf(buf, sizeof buf, "Loaded profile '%s': bed %.0f x %.0f x %.0f mm, nozzle %.2f mm, %s, %s.",
        p.name.c_str(), p.bedX, p.bedY, p.bedZ, p.nozzle,
        (p.flavor >= 0 && p.flavor < (int)ss::GCodeWriter::FlavorNames.size())
            ? ss::GCodeWriter::FlavorNames[(size_t)p.flavor].c_str() : "?",
        p.filamentName.c_str());
    return std::string(buf);
}

} // namespace

struct PrinterProfileWindow::Impl {
    PrinterProfileWindow* q = nullptr;
    ss::PrinterProfile profile;
    std::string dir;
    std::vector<ss::PrinterProfile> saved;

    QLineEdit* name = nullptr;
    QLineEdit* printer = nullptr;
    QLineEdit* filament = nullptr;
    QDoubleSpinBox* bed[3] = {nullptr, nullptr, nullptr};
    QDoubleSpinBox* nozzle = nullptr;
    QDoubleSpinBox* filDia = nullptr;
    QDoubleSpinBox* filDen = nullptr;
    QDoubleSpinBox* temps[4] = {nullptr, nullptr, nullptr, nullptr};
    QComboBox* flavor = nullptr;
    QComboBox* savedBox = nullptr;
    QLabel* status = nullptr;

    void refreshSaved(const std::string& selectName) {
        saved = ss::ProfileStore::loadAll(dir);
        savedBox->clear();
        for (const auto& p : saved) savedBox->addItem(QString::fromStdString(p.name));
        if (saved.empty()) {
            savedBox->setCurrentIndex(-1);
            return;
        }
        int idx = 0;
        for (size_t i = 0; i < saved.size(); ++i)
            if (saved[i].name == selectName) { idx = (int)i; break; }
        savedBox->setCurrentIndex(idx);
    }

    void writeFields(const ss::PrinterProfile& p) {
        name->setText(QString::fromStdString(p.name));
        printer->setText(QString::fromStdString(p.printer));
        bed[0]->setValue(p.bedX);
        bed[1]->setValue(p.bedY);
        bed[2]->setValue(p.bedZ);
        nozzle->setValue(p.nozzle);
        int fl = std::clamp(p.flavor, 0, std::max(0, (int)ss::GCodeWriter::FlavorNames.size() - 1));
        flavor->setCurrentIndex(fl);
        filament->setText(QString::fromStdString(p.filamentName));
        filDia->setValue(p.filamentDiameter);
        filDen->setValue(p.filamentDensity);
        temps[0]->setValue(p.nozzleTemp);
        temps[1]->setValue(p.nozzleTempFirstLayer);
        temps[2]->setValue(p.bedTemp);
        temps[3]->setValue(p.bedTempFirstLayer);
    }

    bool readFields() {
        std::string n = name->text().trimmed().toStdString();
        profile.name = n.empty() ? "Profile" : n;
        profile.printer = printer->text().toStdString();
        profile.bedX = bed[0]->value();
        profile.bedY = bed[1]->value();
        profile.bedZ = bed[2]->value();
        profile.nozzle = nozzle->value();
        profile.flavor = std::clamp(flavor->currentIndex(), 0, std::max(0, (int)ss::GCodeWriter::FlavorNames.size() - 1));
        std::string fn = filament->text().trimmed().toStdString();
        profile.filamentName = fn.empty() ? "PLA" : fn;
        profile.filamentDiameter = filDia->value();
        profile.filamentDensity = filDen->value();
        profile.nozzleTemp = temps[0]->value();
        profile.nozzleTempFirstLayer = temps[1]->value();
        profile.bedTemp = temps[2]->value();
        profile.bedTempFirstLayer = temps[3]->value();
        if (profile.bedX < 50 || profile.bedY < 50 || profile.bedZ < 20) {
            status->setText(QStringLiteral("Bed size is too small. Minimum is 50 x 50 x 20 mm."));
            return false;
        }
        return true;
    }

    void loadSelected() {
        if (saved.empty()) {
            saved = ss::ProfileStore::loadAll(dir);
        }
        int idx = savedBox->currentIndex();
        if (idx < 0 || idx >= (int)saved.size()) {
            status->setText(QStringLiteral("No saved profile selected. Save a profile first."));
            return;
        }
        const ss::PrinterProfile& p = saved[(size_t)idx];
        writeFields(p);
        profile = p.clone();
        status->setText(QString::fromStdString(formatProfileSummary(p)));
    }

    void saveCurrent() {
        if (!readFields()) return;
        std::string path;
        if (ss::ProfileStore::save(profile, dir, path)) {
            refreshSaved(profile.name);
            status->setText(QString::fromStdString("Profile saved: " + path));
        } else {
            status->setText(QString::fromStdString("Cannot save the profile to " + dir));
        }
    }
};

PrinterProfileWindow::PrinterProfileWindow(const ss::PrinterProfile& profile, QWidget* parent, const std::string& profileDirectory)
    : QDialog(parent), d(new Impl()) {
    d->q = this;
    d->profile = profile.clone();
    d->dir = profileDirectory.empty() ? ss::ProfileStore::defaultDirectory() : profileDirectory;
    setWindowTitle(QStringLiteral("Printer & Filament Settings"));
    setStyleSheet(ssgui::appStyleSheet());
    setMinimumSize(460, 520);
    resize(560, 640);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* panelWidget = new QWidget();
    auto* panel = new QVBoxLayout(panelWidget);
    panel->setContentsMargins(16, 16, 16, 16);
    panel->setSpacing(6);
    scroll->setWidget(panelWidget);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto addTitle = [&](const QString& text) {
        auto* l = new QLabel(text);
        QFont f = l->font();
        f.setBold(true);
        f.setPointSize(11);
        l->setFont(f);
        panel->addWidget(l);
    };
    auto addRow = [&](const QString& label, QWidget* editor) {
        auto* row = new QWidget();
        auto* lay = new QHBoxLayout(row);
        lay->setContentsMargins(0, 0, 0, 0);
        auto* lbl = new QLabel(label);
        lbl->setFixedWidth(220);
        lbl->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 11px;"));
        lay->addWidget(lbl);
        lay->addWidget(editor, 1);
        panel->addWidget(row);
    };

    d->name = new QLineEdit(QString::fromStdString(d->profile.name));
    d->printer = new QLineEdit(QString::fromStdString(d->profile.printer));
    d->filament = new QLineEdit(QString::fromStdString(d->profile.filamentName));
    d->bed[0] = makeSpin(panelWidget, 50, 2000, 1, 0, d->profile.bedX);
    d->bed[1] = makeSpin(panelWidget, 50, 2000, 1, 0, d->profile.bedY);
    d->bed[2] = makeSpin(panelWidget, 50, 2000, 1, 0, d->profile.bedZ);
    d->nozzle = makeSpin(panelWidget, 0.1, 2.0, 0.05, 2, d->profile.nozzle);
    d->filDia = makeSpin(panelWidget, 1.0, 3.0, 0.01, 2, d->profile.filamentDiameter);
    d->filDen = makeSpin(panelWidget, 0.5, 20.0, 0.01, 2, d->profile.filamentDensity);
    d->temps[0] = makeSpin(panelWidget, 0, 350, 5, 0, d->profile.nozzleTemp);
    d->temps[1] = makeSpin(panelWidget, 0, 350, 5, 0, d->profile.nozzleTempFirstLayer);
    d->temps[2] = makeSpin(panelWidget, 0, 350, 5, 0, d->profile.bedTemp);
    d->temps[3] = makeSpin(panelWidget, 0, 350, 5, 0, d->profile.bedTempFirstLayer);

    d->flavor = new QComboBox();
    for (const auto& n : ss::GCodeWriter::FlavorNames) d->flavor->addItem(QString::fromStdString(n));
    d->flavor->setMinimumWidth(180);
    d->flavor->setCurrentIndex(std::clamp(d->profile.flavor, 0, std::max(0, (int)ss::GCodeWriter::FlavorNames.size() - 1)));

    d->savedBox = new QComboBox();
    d->savedBox->setMinimumWidth(220);
    d->status = new QLabel();
    d->status->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 11px;"));
    d->status->setWordWrap(true);

    auto makeMulti = [&](std::initializer_list<QWidget*> ws) {
        auto* w = new QWidget();
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(4);
        for (QWidget* c : ws) l->addWidget(c);
        l->addStretch(1);
        return w;
    };

    addTitle(QStringLiteral("Printer"));
    addRow(QStringLiteral("Profile name"), d->name);
    addRow(QStringLiteral("Printer"), d->printer);
    addRow(QStringLiteral("Bed size X / Y / Z (mm)"), makeMulti({d->bed[0], d->bed[1], d->bed[2]}));
    addRow(QStringLiteral("Nozzle diameter (mm)"), d->nozzle);
    addRow(QStringLiteral("G-code flavour"), d->flavor);

    addTitle(QStringLiteral("Filament"));
    addRow(QStringLiteral("Filament name"), d->filament);
    addRow(QStringLiteral("Filament diameter (mm)"), d->filDia);
    addRow(QStringLiteral("Filament density (g/cm3)"), d->filDen);
    addRow(QStringLiteral("Nozzle temp / first layer (C)"), makeMulti({d->temps[0], d->temps[1]}));
    addRow(QStringLiteral("Bed temp / first layer (C)"), makeMulti({d->temps[2], d->temps[3]}));

    addTitle(QStringLiteral("Profiles"));
    auto* loadRow = new QWidget();
    auto* ll = new QHBoxLayout(loadRow);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->setSpacing(6);
    auto* loadBtn = new QPushButton(QStringLiteral("Load"));
    auto* saveBtn = new QPushButton(QStringLiteral("Save Profile"));
    auto* openDirBtn = new QPushButton(QStringLiteral("Profiles Folder..."));
    openDirBtn->setToolTip(QString::fromStdString("The folder that holds the saved profiles: " + d->dir));
    ll->addWidget(d->savedBox, 1);
    ll->addWidget(loadBtn);
    ll->addWidget(saveBtn);
    panel->addWidget(loadRow);
    panel->addWidget(openDirBtn);
    panel->addWidget(d->status);

    auto* buttons = new QWidget();
    auto* bl = new QHBoxLayout(buttons);
    bl->setContentsMargins(0, 10, 0, 0);
    bl->setSpacing(8);
    bl->addStretch(1);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"));
    cancel->setMinimumWidth(90);
    auto* ok = new QPushButton(QStringLiteral("OK"));
    ok->setMinimumWidth(90);
    bl->addWidget(cancel);
    bl->addWidget(ok);
    panel->addWidget(buttons);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, [this]() {
        if (d->readFields()) accept();
    });
    connect(loadBtn, &QPushButton::clicked, this, [this]() { d->loadSelected(); });
    connect(saveBtn, &QPushButton::clicked, this, [this]() { d->saveCurrent(); });
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        d->status->setText(QString::fromStdString("Profiles folder: " + d->dir));
    });

    ss::ProfileStore::ensureDefaultProfile(d->dir);
    d->refreshSaved(d->profile.name);
    d->status->setText(QString::fromStdString("Saved profiles: " + d->dir));
}

PrinterProfileWindow::~PrinterProfileWindow() = default;

ss::PrinterProfile PrinterProfileWindow::profile() const {
    return d->profile.clone();
}
