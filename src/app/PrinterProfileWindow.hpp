// SlicerStudio - printer and filament settings window with profile save / load
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "GCode.hpp"

#include <QDialog>

#include <memory>
#include <string>

class QWidget;

class PrinterProfileWindow : public QDialog {
public:
    explicit PrinterProfileWindow(const ss::PrinterProfile& profile, QWidget* parent = nullptr,
        const std::string& profileDirectory = std::string());
    ~PrinterProfileWindow() override;
    ss::PrinterProfile profile() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
