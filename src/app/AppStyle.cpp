// SlicerStudio - dark theme colours and application style sheet
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AppStyle.hpp"

namespace ssgui {

QString appStyleSheet() {
    return QStringLiteral(R"QSS(
QWidget { background-color: #1f232b; color: #e4e9f0; font-size: 12px; }
QMainWindow, QDialog { background-color: #1f232b; }
QMenuBar { background-color: #262b34; color: #e4e9f0; border-bottom: 1px solid #343b47; padding: 2px 4px; }
QMenuBar::item { background: transparent; padding: 5px 12px; color: #e4e9f0; }
QMenuBar::item:selected { background: #3f4756; }
QMenu { background-color: #262b34; color: #e4e9f0; border: 1px solid #343b47; padding: 4px; }
QMenu::item { padding: 5px 24px 5px 18px; background: transparent; }
QMenu::item:selected { background: #3a78d2; color: #ffffff; }
QMenu::item:disabled { color: #6b7688; }
QMenu::separator { height: 1px; background: #343b47; margin: 4px 6px; }
QPushButton, QToolButton {
    background-color: #343a46; color: #e4e9f0; border: 1px solid #3d4553; border-radius: 4px;
    padding: 5px 8px;
}
QPushButton:hover, QToolButton:hover { background-color: #3f4756; border-color: #55617a; }
QPushButton:pressed, QToolButton:pressed { background-color: #2c323c; }
QPushButton:disabled, QToolButton:disabled { color: #6b7688; background-color: #2a2f38; border-color: #343b47; }
QToolButton:checked { background-color: #3a78d2; border-color: #4a88e2; color: #ffffff; }
QToolButton:checked:hover { background-color: #4a88e2; }
QListWidget { background-color: #1c1f26; border: 1px solid #343b47; border-radius: 3px; outline: none; }
QListWidget::item { padding: 4px 6px; color: #e4e9f0; }
QListWidget::item:selected { background-color: #3a78d2; color: #ffffff; }
QLineEdit, QPlainTextEdit, QTextEdit {
    background-color: #2a303a; color: #e4e9f0; border: 1px solid #3d4553; border-radius: 3px;
    padding: 4px; selection-background-color: #3a78d2;
}
QLineEdit:disabled, QPlainTextEdit:disabled { color: #6b7688; }
QComboBox, QAbstractSpinBox {
    background-color: #2a303a; color: #e4e9f0; border: 1px solid #3d4553; border-radius: 3px;
    padding: 3px 6px; min-height: 20px;
}
QComboBox:disabled, QAbstractSpinBox:disabled { color: #6b7688; }
QComboBox QAbstractItemView { background-color: #262b34; color: #e4e9f0; selection-background-color: #3a78d2; border: 1px solid #343b47; }
QComboBox::drop-down { border: none; width: 18px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { width: 14px; background: #343a46; border: none; }
QCheckBox { background: transparent; color: #e4e9f0; spacing: 6px; }
QCheckBox:disabled { color: #6b7688; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid #55617a; border-radius: 2px; background: #2a303a; }
QCheckBox::indicator:checked { background: #3a78d2; border-color: #4a88e2; }
QRadioButton { background: transparent; }
QSlider::groove:horizontal { height: 4px; background: #343b47; border-radius: 2px; }
QSlider::handle:horizontal { width: 12px; margin: -5px 0; background: #3a78d2; border-radius: 6px; }
QSlider::sub-page:horizontal { background: #3a78d2; border-radius: 2px; }
QTabWidget::pane { border: 1px solid #343b47; border-radius: 3px; top: -1px; }
QTabBar::tab { background: #262b34; color: #9aa6b8; border: 1px solid #343b47; padding: 6px 12px; border-bottom: none; }
QTabBar::tab:selected { background: #3a4256; color: #ffffff; }
QScrollArea { border: none; background: transparent; }
QScrollBar:vertical { background: #1c1f26; width: 12px; margin: 0; }
QScrollBar::handle:vertical { background: #3f4756; min-height: 24px; border-radius: 5px; margin: 2px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar:horizontal { background: #1c1f26; height: 12px; margin: 0; }
QScrollBar::handle:horizontal { background: #3f4756; min-width: 24px; border-radius: 5px; margin: 2px; }
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
QStatusBar { background-color: #22262e; color: #e4e9f0; border-top: 1px solid #343b47; }
QStatusBar::item { border: none; }
QToolTip { background-color: #262b34; color: #e4e9f0; border: 1px solid #55617a; padding: 3px; }
QLabel { background: transparent; }
)QSS");
}

QString hintStyle() {
    return QStringLiteral("color: #e4e9f0;");
}

} // namespace ssgui
