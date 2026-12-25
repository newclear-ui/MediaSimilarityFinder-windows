#pragma once
// 0.9.4.192: Modern UI appearance helpers extracted from mainwindow.cpp.
// Classic keeps the exact previous native layout/styles; Modern is a layered
// style-sheet + palette skin on the same widgets/behavior (no widget or action
// is removed). Header-only so every GUI test target that compiles
// mainwindow.cpp gets the helpers without another CMake source entry.
#include <QColor>
#include <QPalette>
#include <QString>
#include <QWidget>

// 0.9.4.186: Modern UI appearance style sheet.
inline QString modernThemeStyleSheet() {
  return QStringLiteral(R"MSF(
QMainWindow { background:#eef2f7; }
QWidget#mainCentral { background:#eef2f7; }
QWidget#leftPane, QWidget#middlePane, QWidget#rightPane {
  background:#ffffff; border:1px solid #dfe5ee; border-radius:12px;
}
QWidget#leftPane QLabel, QWidget#middlePane QLabel, QWidget#rightPane QLabel { background:transparent; }
QSplitter#mainSplit::handle { background:transparent; }
QToolBar#mainToolBar {
  background:#ffffff; border:1px solid #dfe5ee; border-radius:12px;
  spacing:6px; padding:4px 10px;
}
QToolBar#mainToolBar::separator { background:#e2e8f0; width:1px; margin:6px 4px; }
QToolBar#fileBar { background:transparent; border:none; border-top:1px solid #e2e8f0; spacing:4px; padding:4px 0 0 0; }
QToolBar#fileBar::separator { background:#e2e8f0; width:1px; margin:4px 6px; }
QPushButton {
  background:#ffffff; border:1px solid #d7dfeb; border-radius:8px; padding:4px 10px;
  color:#1f2937; font-weight:500; min-height:18px;
}
QPushButton:hover { background:#f8fafc; border-color:#c4cfdf; }
QPushButton:pressed { background:#eef2f7; }
QPushButton:checked { background:#eef2ff; border-color:#4f46e5; color:#3730a3; font-weight:600; }
QPushButton:disabled { color:#94a3b8; background:#f8fafc; border-color:#e2e8f0; }
QPushButton#scan { background:#4f46e5; color:#ffffff; border:1px solid #4338ca; font-weight:600; padding:5px 14px; }
QPushButton#scan:hover { background:#4338ca; }
QPushButton#scan:pressed { background:#3730a3; }
QPushButton#scan:disabled { background:#c7d2fe; border-color:#c7d2fe; color:#ffffff; }
QPushButton#cancel { color:#b91c1c; }
QPushButton#cancel:hover { background:#fef2f2; border-color:#fecaca; }
QToolButton { background:transparent; border:1px solid transparent; border-radius:7px; padding:4px 8px; color:#334155; }
QToolButton:hover { background:#f1f5f9; border-color:#e2e8f0; }
QToolButton:checked { background:#eef2ff; border-color:#c7d2fe; color:#3730a3; }
QToolButton#utilBtn { background:#eef2ff; border:1px solid #c7d2fe; color:#4f46e5; border-radius:16px; padding:1px 0 3px 2px; font-weight:700; }
QToolButton#utilBtn:hover { background:#e0e7ff; }
QLabel { color:#334155; background:transparent; }
QLineEdit, QComboBox, QSpinBox, QAbstractSpinBox {
  background:#f8fafc; border:1px solid #d7dfeb; border-radius:8px; padding:3px 8px;
  color:#1f2937; min-height:20px; selection-background-color:#4f46e5; selection-color:#ffffff;
}
QLineEdit:hover, QComboBox:hover, QSpinBox:hover { border-color:#c4cfdf; background:#ffffff; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border:1px solid #4f46e5; background:#ffffff; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled { color:#94a3b8; background:#f1f5f9; }
QComboBox::drop-down { border:none; width:22px; subcontrol-origin:padding; subcontrol-position:center right; }
QComboBox::down-arrow { image:url(:/icons/chevron-down.png); width:12px; height:12px; }
QComboBox QAbstractItemView { background:#ffffff; border:1px solid #dfe5ee; border-radius:8px; padding:4px; outline:0; selection-background-color:#eef2ff; selection-color:#312e81; }
QCheckBox { color:#334155; spacing:8px; }
QCheckBox::indicator { width:18px; height:18px; border:1px solid #cbd5e1; border-radius:5px; background:#ffffff; }
QCheckBox::indicator:hover { border-color:#4f46e5; }
QCheckBox::indicator:checked { background:#4f46e5; border-color:#4f46e5; image:url(:/icons/check.png); }
QTabWidget::pane { border:none; background:transparent; }
QTabBar::tab { background:transparent; color:#64748b; padding:6px 12px; margin-right:3px; border-radius:8px; font-weight:500; }
QTabBar::tab:selected { background:#eef2ff; color:#3730a3; font-weight:600; }
QTabBar::tab:hover:!selected { background:#f1f5f9; color:#334155; }
QTreeWidget, QListWidget { background:#ffffff; border:none; outline:0; }
QTreeWidget::item:hover, QListWidget::item:hover { background:#f8fafc; }
QTreeWidget::item:selected, QListWidget::item:selected { background:#4f46e5; color:#ffffff; }
QTreeWidget::item:selected:!active, QListWidget::item:selected:!active { background:#a5b4fc; color:#ffffff; }
QHeaderView::section { background:#f8fafc; color:#475569; border:none; border-bottom:1px solid #e2e8f0; padding:6px 8px; font-weight:600; }
QTableCornerButton::section { background:#f8fafc; border:none; }
QScrollBar:vertical { background:transparent; width:10px; margin:2px; }
QScrollBar::handle:vertical { background:#cbd5e1; border-radius:4px; min-height:28px; }
QScrollBar::handle:vertical:hover { background:#94a3b8; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
QScrollBar:horizontal { background:transparent; height:10px; margin:2px; }
QScrollBar::handle:horizontal { background:#cbd5e1; border-radius:4px; min-width:28px; }
QScrollBar::handle:horizontal:hover { background:#94a3b8; }
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width:0; }
QProgressBar { background:#e2e8f0; border:none; border-radius:5px; color:#334155; text-align:center; font-size:8pt; }
QProgressBar::chunk { background:#4f46e5; border-radius:5px; }
QStatusBar { background:transparent; color:#64748b; }
QStatusBar::item { border:none; }
QMenu { background:#ffffff; border:1px solid #dfe5ee; border-radius:8px; padding:5px; }
QMenu::item { padding:6px 20px 6px 10px; border-radius:5px; }
QMenu::item:selected { background:#eef2ff; color:#312e81; }
QMenu::separator { height:1px; background:#e2e8f0; margin:4px 6px; }
QDialog { background:#f6f8fb; }
QGroupBox { background:#ffffff; border:1px solid #dfe5ee; border-radius:10px; margin-top:12px; padding:12px 10px 8px 10px; font-weight:600; color:#475569; }
QGroupBox::title { subcontrol-origin:margin; subcontrol-position:top left; left:10px; padding:0 4px; }
QToolTip { background:#1e293b; color:#f8fafc; border:1px solid #334155; padding:5px 8px; border-radius:6px; }
)MSF");
}

inline QPalette modernThemePalette(const QPalette& classic) {
  QPalette p = classic;
  p.setColor(QPalette::Window, QColor("#eef2f7"));
  p.setColor(QPalette::WindowText, QColor("#1f2937"));
  p.setColor(QPalette::Base, QColor("#ffffff"));
  p.setColor(QPalette::AlternateBase, QColor("#f8fafc"));
  p.setColor(QPalette::Text, QColor("#1f2937"));
  p.setColor(QPalette::Button, QColor("#ffffff"));
  p.setColor(QPalette::ButtonText, QColor("#1f2937"));
  p.setColor(QPalette::Highlight, QColor("#4f46e5"));
  p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
  p.setColor(QPalette::ToolTipBase, QColor("#1e293b"));
  p.setColor(QPalette::ToolTipText, QColor("#f8fafc"));
  p.setColor(QPalette::Mid, QColor("#cbd5e1"));
  p.setColor(QPalette::Dark, QColor("#94a3b8"));
  p.setColor(QPalette::Light, QColor("#ffffff"));
  p.setColor(QPalette::Link, QColor("#4f46e5"));
  p.setColor(QPalette::PlaceholderText, QColor("#94a3b8"));
  p.setColor(QPalette::Disabled, QPalette::Text, QColor("#94a3b8"));
  p.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#94a3b8"));
  p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#94a3b8"));
  return p;
}

// High-contrast selection for result/file views: the native theme highlight
// is too faint to tell which file is selected. One shared blue for active
// selection, a lighter blue when the view is inactive. Modern uses the
// indigo accent from the theme sheet; Classic keeps the original blue.
inline void applySelectionStyle(QWidget* w, bool modern) {
  w->setStyleSheet(modern
      ? QStringLiteral("QListWidget::item:selected { background:#4f46e5; color:#ffffff; }"
                       "QListWidget::item:selected:!active { background:#a5b4fc; color:#ffffff; }"
                       "QTreeWidget::item:selected { background:#4f46e5; color:#ffffff; }"
                       "QTreeWidget::item:selected:!active { background:#a5b4fc; color:#ffffff; }")
      : QStringLiteral("QListWidget::item:selected { background:#2b6cb0; color:#ffffff; }"
                       "QListWidget::item:selected:!active { background:#7aa7d9; color:#ffffff; }"
                       "QTreeWidget::item:selected { background:#2b6cb0; color:#ffffff; }"
                       "QTreeWidget::item:selected:!active { background:#7aa7d9; color:#ffffff; }"));
}
