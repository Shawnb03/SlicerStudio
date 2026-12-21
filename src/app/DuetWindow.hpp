// SlicerStudio - Duet 3 6HC (SBC mode) connection window
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QDialog>

#include <functional>
#include <memory>
#include <string>
#include <utility>

class QWidget;

// Talks to the Duet board over the RepRapFirmware HTTP API. The G-code is sliced and written
// to a temporary file first, then uploaded to 0:/gcodes.
class DuetWindow : public QDialog {
public:
    // prepareGcode returns (ok, gcodePathOrError).
    explicit DuetWindow(std::function<std::pair<bool, std::string>()> prepareGcode, QWidget* parent = nullptr);
    ~DuetWindow() override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
