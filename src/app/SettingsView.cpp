// SlicerStudio - settings editor widget generated from the core settings table
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SettingsView.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

int decimalsForStep(double step) {
    if (step >= 1.0) return 0;
    if (step >= 0.1) return 1;
    if (step >= 0.01) return 2;
    return 3;
}

} // namespace

SettingEditor::SettingEditor(const ss::SettingDef& def, double value, bool boolAsCombo, QWidget* parent)
    : def_(def) {
    if (def_.type == ss::SettingType::Bool && !boolAsCombo) {
        auto* cb = new QCheckBox(QString::fromStdString(def_.label), parent);
        cb->setChecked(value > 0.5);
        cb->setToolTip(QString::fromStdString(def_.tooltip));
        QObject::connect(cb, &QCheckBox::toggled, cb, [this](bool) {
            if (!updating_ && valueChanged) valueChanged();
        });
        control_ = cb;
        read_ = [cb]() { return cb->isChecked() ? 1.0 : 0.0; };
        write_ = [cb](double v) { cb->setChecked(v > 0.5); };
        return;
    }
    if (def_.type == ss::SettingType::Bool || def_.type == ss::SettingType::Enum) {
        auto* combo = new QComboBox(parent);
        if (def_.type == ss::SettingType::Bool) {
            combo->addItem(QStringLiteral("Off"));
            combo->addItem(QStringLiteral("On"));
        } else {
            for (const auto& name : def_.enumNames) combo->addItem(QString::fromStdString(name));
        }
        int count = combo->count();
        int idx = std::clamp((int)std::nearbyint(value), 0, std::max(0, count - 1));
        combo->setCurrentIndex(idx);
        combo->setMinimumWidth(180);
        combo->setToolTip(QString::fromStdString(def_.tooltip));
        QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), combo, [this](int) {
            if (!updating_ && valueChanged) valueChanged();
        });
        control_ = combo;
        read_ = [combo]() { return (double)combo->currentIndex(); };
        write_ = [combo](double v) {
            int n = combo->count();
            combo->setCurrentIndex(std::clamp((int)std::nearbyint(v), 0, std::max(0, n - 1)));
        };
        return;
    }

    // Double or Int
    bool isInt = def_.type == ss::SettingType::Int;
    QWidget* spin = nullptr;
    if (isInt) {
        auto* sp = new QSpinBox(parent);
        sp->setRange((int)def_.min, (int)def_.max);
        sp->setSingleStep(std::max(1, (int)std::llround(std::max(1.0, def_.step))));
        sp->setValue((int)std::llround(value));
        sp->setToolTip(QString::fromStdString(def_.tooltip));
        QObject::connect(sp, QOverload<int>::of(&QSpinBox::valueChanged), sp, [this](int) {
            if (!updating_ && valueChanged) valueChanged();
        });
        read_ = [sp]() { return (double)sp->value(); };
        write_ = [sp](double v) { sp->setValue((int)std::llround(v)); };
        spin = sp;
    } else {
        auto* sp = new QDoubleSpinBox(parent);
        sp->setDecimals(decimalsForStep(def_.step > 0 ? def_.step : 0.01));
        sp->setRange(def_.min, def_.max);
        sp->setSingleStep(def_.step > 0 ? def_.step : 0.01);
        sp->setValue(value);
        sp->setToolTip(QString::fromStdString(def_.tooltip));
        QObject::connect(sp, QOverload<double>::of(&QDoubleSpinBox::valueChanged), sp, [this](double) {
            if (!updating_ && valueChanged) valueChanged();
        });
        read_ = [sp]() { return sp->value(); };
        write_ = [sp](double v) { sp->setValue(v); };
        spin = sp;
    }
    spin->setFixedWidth(150);

    if (def_.suffix.empty()) {
        control_ = spin;
    } else {
        auto* wrap = new QWidget(parent);
        auto* row = new QHBoxLayout(wrap);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        row->addWidget(spin);
        auto* suffix = new QLabel(QString::fromStdString(def_.suffix), wrap);
        suffix->setStyleSheet(QStringLiteral("color: #9aa6b8;"));
        row->addWidget(suffix);
        row->addStretch(1);
        control_ = wrap;
    }
}

double SettingEditor::value() const {
    return read_ ? read_() : def_.def;
}

void SettingEditor::setValue(double v) {
    updating_ = true;
    if (write_) write_(v);
    updating_ = false;
}

SettingsView::SettingsView(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    tabs_ = new QTabWidget(this);
    outer->addWidget(tabs_);

    int groupCount = (int)ss::SettingGroup::Count;
    std::vector<QWidget*> pages(groupCount, nullptr);
    for (int g = 0; g < groupCount; ++g) {
        auto* page = new QWidget();
        auto* col = new QVBoxLayout(page);
        col->setContentsMargins(12, 12, 12, 12);
        col->setSpacing(6);
        col->setAlignment(Qt::AlignTop);
        pages[g] = page;
        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setWidget(page);
        scroll->setFrameShape(QFrame::NoFrame);
        tabs_->addTab(scroll, QString::fromStdString(ss::SettingsTable::groupName((ss::SettingGroup)g)));
    }

    for (const auto& def : ss::SettingsTable::Defs) {
        auto* editor = new SettingEditor(def, def.def);
        editor->valueChanged = [this]() {
            if (!updating_ && changed) changed();
        };
        fields_.push_back(editor);
        int gi = (int)def.group;
        if (gi < 0 || gi >= groupCount) gi = 0;
        auto* col = qobject_cast<QVBoxLayout*>(pages[gi]->layout());

        if (def.type == ss::SettingType::Bool) {
            col->addWidget(editor->control());
        } else {
            auto* rowWidget = new QWidget(pages[gi]);
            auto* row = new QHBoxLayout(rowWidget);
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(8);
            auto* label = new QLabel(QString::fromStdString(def.label), rowWidget);
            label->setFixedWidth(240);
            label->setToolTip(QString::fromStdString(def.tooltip));
            row->addWidget(label);
            editor->control()->setParent(rowWidget);
            row->addWidget(editor->control());
            row->addStretch(1);
            col->addWidget(rowWidget);
        }
    }

    setSettings(settings_);
}

void SettingsView::setSettings(const ss::Settings& s) {
    settings_ = s;
    updating_ = true;
    for (auto* f : fields_) f->setValue(settings_.get(f->def().key));
    updating_ = false;
}

ss::Settings SettingsView::getSettings() const {
    ss::Settings s = settings_;
    for (auto* f : fields_) s.set(f->def().key, f->value());
    return s;
}

double SettingsView::getValue(const std::string& key) const {
    for (auto* f : fields_)
        if (f->def().key == key) return f->value();
    return settings_.get(key);
}

void SettingsView::setValue(const std::string& key, double value) {
    for (auto* f : fields_) {
        if (f->def().key != key) continue;
        updating_ = true;
        f->setValue(value);
        updating_ = false;
        return;
    }
}
