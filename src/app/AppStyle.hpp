// SlicerStudio - dark theme colours and application style sheet
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QColor>
#include <QString>

namespace ssgui {

struct AppColors {
    static QColor window() { return QColor(0x1f, 0x23, 0x2b); }
    static QColor panel() { return QColor(0x26, 0x2b, 0x34); }
    static QColor panelAlt() { return QColor(0x1c, 0x1f, 0x26); }
    static QColor border() { return QColor(0x34, 0x3b, 0x47); }
    static QColor text() { return QColor(0xe4, 0xe9, 0xf0); }
    static QColor textDim() { return QColor(0x9a, 0xa6, 0xb8); }
    static QColor accent() { return QColor(0x3a, 0x78, 0xd2); }
    static QColor accentHover() { return QColor(0x4a, 0x88, 0xe2); }
    static QColor button() { return QColor(0x34, 0x3a, 0x46); }
    static QColor buttonHover() { return QColor(0x3f, 0x47, 0x56); }
};

// Dark style sheet for the whole application.
QString appStyleSheet();

// Small helper for hint labels used in dialogs.
QString hintStyle();

} // namespace ssgui
