// SlicerStudio - layout comparison view
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QDialog>

#include <memory>

class QWidget;

class LayoutCompareWindow : public QDialog {
public:
    explicit LayoutCompareWindow(QWidget* parent = nullptr);
    ~LayoutCompareWindow() override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
