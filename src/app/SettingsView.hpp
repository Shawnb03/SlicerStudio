// SlicerStudio - settings editor widget generated from the core settings table
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Settings.hpp"

#include <QWidget>

#include <functional>
#include <string>
#include <vector>

class QTabWidget;

// One editor control for a setting definition. Used by all settings dialogs.
class SettingEditor {
public:
    SettingEditor(const ss::SettingDef& def, double value, bool boolAsCombo = false, QWidget* parent = nullptr);

    const ss::SettingDef& def() const { return def_; }
    QWidget* control() const { return control_; }
    double value() const;
    void setValue(double v);

    // Called when the user changes the value.
    std::function<void()> valueChanged;

private:
    ss::SettingDef def_;
    QWidget* control_ = nullptr;
    std::function<double()> read_;
    std::function<void(double)> write_;
    bool updating_ = false;
};

// Tabbed editor for all settings, grouped as Printer, Quality, Infill, Support, Speed,
// Temperature, Cooling, Retraction.
class SettingsView : public QWidget {
public:
    explicit SettingsView(QWidget* parent = nullptr);

    void setSettings(const ss::Settings& s);
    ss::Settings getSettings() const;

    // Reads one setting value from its editor (used by quick controls).
    double getValue(const std::string& key) const;
    // Writes one setting value into its editor without raising changed.
    void setValue(const std::string& key, double value);

    std::function<void()> changed;

private:
    std::vector<SettingEditor*> fields_;
    ss::Settings settings_;
    bool updating_ = false;
    QTabWidget* tabs_ = nullptr;
};
