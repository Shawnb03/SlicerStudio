// SlicerStudio - small vector icons drawn in code (no external assets)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace ssgui {

// Vector icons on a 48x48 grid, drawn with QPainter.
QPixmap iconPixmap(const QString& name, int size = 24, const QColor& color = QColor(0xe8, 0xee, 0xf8), double stroke = 2.6);
QIcon iconFor(const QString& name, int size = 24);

} // namespace ssgui
