// SlicerStudio - dialogs: process settings, variable settings, per-object overrides,
// Z-axis contour profile, cut plane, message boxes
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "GCode.hpp"
#include "Geometry.hpp"
#include "Scene.hpp"
#include "Settings.hpp"

#include <QDialog>
#include <QString>

#include <memory>

class QWidget;

namespace ssgui {

// Simple message and question boxes.
void infoBox(QWidget* parent, const QString& title, const QString& text);
bool confirmBox(QWidget* parent, const QString& title, const QString& text, const QString& okText = QStringLiteral("OK"));

// Editor for a settings delta (per-object settings, variable settings, settings modifier).
class OverrideEditorWindow : public QDialog {
public:
    OverrideEditorWindow(const QString& title, const QString& hint, const ss::Settings& baseSettings,
        const ss::SettingsDelta& current, QWidget* parent = nullptr);
    ~OverrideEditorWindow() override;
    ss::SettingsDelta delta() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// Process settings: name, quick layer height, all settings tabs, variable settings (Z ranges), scripts.
class ProcessSettingsWindow : public QDialog {
public:
    explicit ProcessSettingsWindow(const ss::Process& process, QWidget* parent = nullptr);
    ~ProcessSettingsWindow() override;
    ss::Process result() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// Z-axis contouring: enable, mode, limits and the manual layer-height profile along Z.
class ZContourWindow : public QDialog {
public:
    explicit ZContourWindow(const ss::Settings& settings, QWidget* parent = nullptr);
    ~ZContourWindow() override;
    ss::Settings result() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// Cut a model with a plane along X, Y or Z.
class CutWindow : public QDialog {
public:
    CutWindow(ss::Vec3 worldMin, ss::Vec3 worldMax, QWidget* parent = nullptr);
    ~CutWindow() override;
    // 0 = X, 1 = Y, 2 = Z.
    int axis() const;
    double offset() const;
    bool keepPositive() const;
    bool keepBoth() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace ssgui
