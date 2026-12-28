#pragma once
// 0.9.4.192: Modern UI appearance helpers extracted from mainwindow.cpp.
// Classic keeps the exact previous native layout/styles; Modern is a layered
// style-sheet + palette skin on the same widgets/behavior (no widget or action
// is removed). Header-only so every GUI test target that compiles
// mainwindow.cpp gets the helpers without another CMake source entry.
//
// 0.9.4.199: Modern Phase 1 accessibility pass (Classic unchanged, both kept):
//  - semantic color/shape tokens replace scattered QSS literals;
//  - inactive item selection uses a readable tonal pair (was white on
//    #a5b4fc, ~2.0:1) instead of failing WCAG AA;
//  - keyboard :focus states for buttons, tool buttons, inputs and checkboxes
//    with size-preserving border/padding swaps;
//  - tabular numeral helper for summary/status values (Modern only).
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QString>
#include <QWidget>

namespace msf::theme {
// Semantic color roles for the Modern theme. Classic never reads these: it
// keeps the captured native palette and the original blue selection.
inline constexpr char kCanvas[] = "#eef2f7";
inline constexpr char kSurface[] = "#ffffff";
inline constexpr char kSurfaceMuted[] = "#f8fafc";
inline constexpr char kSurfaceHover[] = "#f1f5f9";
inline constexpr char kSurfacePressed[] = "#eef2f7";
inline constexpr char kDivider[] = "#e2e8f0";
inline constexpr char kBorder[] = "#dfe5ee";
inline constexpr char kBorderStrong[] = "#d7dfeb";
inline constexpr char kBorderHover[] = "#c4cfdf";
inline constexpr char kBorderInput[] = "#cbd5e1";
inline constexpr char kText[] = "#1f2937";
inline constexpr char kTextBody[] = "#334155";
inline constexpr char kTextHeading[] = "#1e293b";
inline constexpr char kTextStrong[] = "#0f172a";
inline constexpr char kTextMuted[] = "#64748b";
inline constexpr char kTextDisabled[] = "#94a3b8";
inline constexpr char kAccent[] = "#4f46e5";
inline constexpr char kAccentHover[] = "#4338ca";
inline constexpr char kAccentPressed[] = "#3730a3";
inline constexpr char kAccentBorder[] = "#4338ca";
inline constexpr char kAccentSoft[] = "#eef2ff";
inline constexpr char kAccentSoftBorder[] = "#c7d2fe";
inline constexpr char kAccentText[] = "#3730a3";
inline constexpr char kSelectionInactiveBg[] = "#e0e7ff";
inline constexpr char kSelectionInactiveText[] = "#312e81";
inline constexpr char kFocus[] = "#3730a3";
inline constexpr char kFocusOnPrimary[] = "#f8fafc";
inline constexpr char kError[] = "#b91c1c";
inline constexpr char kErrorSoft[] = "#fef2f2";
inline constexpr char kErrorBorder[] = "#fecaca";
inline constexpr char kSuccess[] = "#059669";
inline constexpr char kSuccessBorder[] = "#047857";
inline constexpr char kSuccessPressed[] = "#065f46";
inline constexpr char kRadiusCard[] = "12px";
inline constexpr char kRadiusControl[] = "8px";
inline constexpr char kRadiusSmall[] = "6px";
inline constexpr char kRadiusPill[] = "16px";

inline QColor color(const char* hex) { return QColor(QString::fromLatin1(hex)); }
}  // namespace msf::theme

// 0.9.4.186: Modern UI appearance style sheet (tokenized in 0.9.4.199).
inline QString modernThemeStyleSheet() {
  QString css = QStringLiteral(R"MSF(
QMainWindow { background:@canvas; }
QWidget#mainCentral { background:@canvas; }
QWidget#leftPane, QWidget#middlePane, QWidget#rightPane {
  background:@surface; border:1px solid @border; border-radius:@radiusCard;
}
QWidget#leftPane QLabel, QWidget#middlePane QLabel, QWidget#rightPane QLabel { background:transparent; }
QSplitter#mainSplit::handle { background:transparent; }
QToolBar#mainToolBar {
  background:@surface; border:1px solid @border; border-radius:@radiusCard;
  spacing:6px; padding:4px 10px;
}
QToolBar#mainToolBar::separator { background:@divider; width:1px; margin:6px 4px; }
QToolBar#fileBar { background:transparent; border:none; border-top:1px solid @divider; spacing:4px; padding:4px 0 0 0; }
QToolBar#fileBar::separator { background:@divider; width:1px; margin:4px 6px; }
QPushButton {
  background:@surface; border:1px solid @borderStrong; border-radius:@radiusControl; padding:4px 10px;
  color:@text; font-weight:500; min-height:18px;
}
QPushButton:hover { background:@surfaceMuted; border-color:@borderHover; }
QPushButton:pressed { background:@surfacePressed; }
QPushButton:checked { background:@accentSoft; border-color:@accent; color:@accentText; font-weight:600; }
QPushButton:focus { border:2px solid @focus; padding:3px 9px; }
QPushButton:disabled { color:@textDisabled; background:@surfaceMuted; border-color:@divider; }
QPushButton#scan { background:@accent; color:@surface; border:1px solid @accentBorder; font-weight:600; padding:5px 14px; }
QPushButton#scan:hover { background:@accentHover; }
QPushButton#scan:pressed { background:@accentPressed; }
QPushButton#scan:focus { border:2px solid @focusOnPrimary; padding:4px 13px; background:@accentPressed; color:@surface; }
QPushButton#scan:disabled { background:@accentSoftBorder; border-color:@accentSoftBorder; color:@surface; }
QPushButton#cancel { color:@error; }
QPushButton#cancel:hover { background:@errorSoft; border-color:@errorBorder; }
QPushButton#cancel:focus { border:2px solid @error; padding:3px 9px; }
QToolButton { background:transparent; border:1px solid transparent; border-radius:7px; padding:4px 8px; color:@textBody; }
QToolButton:hover { background:@surfaceHover; border-color:@divider; }
QToolButton:checked { background:@accentSoft; border-color:@accentSoftBorder; color:@accentText; }
QToolButton:focus { border:2px solid @focus; padding:3px 7px; }
QToolButton#loadSplitBtn { padding:3px 8px; }
QToolButton#loadSplitBtn:focus { border:2px solid @focus; padding:2px 7px; }
QToolButton#utilBtn { background:@accentSoft; border:1px solid @accentSoftBorder; color:@accent; border-radius:@radiusPill; padding:1px 0 3px 2px; font-weight:700; }
QToolButton#utilBtn:hover { background:@accentSoftBorder; }
QToolButton#utilBtn:focus { border:1px solid @focus; background:@accentSoftBorder; }
QLabel { color:@textBody; background:transparent; }
QLineEdit, QComboBox, QSpinBox, QAbstractSpinBox {
  background:@surfaceMuted; border:1px solid @borderStrong; border-radius:@radiusControl; padding:3px 8px;
  color:@text; min-height:20px; selection-background-color:@accent; selection-color:@surface;
}
QLineEdit:hover, QComboBox:hover, QSpinBox:hover { border-color:@borderHover; background:@surface; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QAbstractSpinBox:focus { border:2px solid @focus; background:@surface; padding:2px 7px; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled { color:@textDisabled; background:@surfaceHover; }
QComboBox::drop-down { border:none; width:22px; subcontrol-origin:padding; subcontrol-position:center right; }
QComboBox::down-arrow { image:url(:/icons/chevron-down.png); width:12px; height:12px; }
QComboBox QAbstractItemView { background:@surface; border:1px solid @border; border-radius:@radiusControl; padding:4px; outline:0; selection-background-color:@accentSoft; selection-color:@selectionInactiveText; }
QCheckBox { color:@textBody; spacing:8px; }
QCheckBox:focus { color:@accentText; }
QCheckBox::indicator { width:18px; height:18px; border:1px solid @borderInput; border-radius:5px; background:@surface; }
QCheckBox::indicator:hover { border-color:@accent; }
QCheckBox::indicator:checked { background:@accent; border-color:@accent; image:url(:/icons/check.png); }
QTabWidget::pane { border:none; background:transparent; }
QTabBar::tab { background:transparent; color:@textMuted; padding:6px 12px; margin-right:3px; border-radius:@radiusControl; font-weight:500; }
QTabBar::tab:selected { background:@accentSoft; color:@accentText; font-weight:600; }
QTabBar::tab:hover:!selected { background:@surfaceHover; color:@textBody; }
QTreeWidget, QListWidget { background:@surface; border:none; outline:0; }
QTreeWidget::item:hover, QListWidget::item:hover { background:@surfaceMuted; }
QTreeWidget::item:selected, QListWidget::item:selected { background:@accent; color:@surface; }
QTreeWidget::item:selected:!active, QListWidget::item:selected:!active { background:@selectionInactiveBg; color:@selectionInactiveText; }
QHeaderView::section { background:@surfaceMuted; color:@textBody; border:none; border-bottom:1px solid @divider; padding:6px 8px; font-weight:600; }
QTableCornerButton::section { background:@surfaceMuted; border:none; }
QScrollBar:vertical { background:transparent; width:10px; margin:2px; }
QScrollBar::handle:vertical { background:@borderInput; border-radius:4px; min-height:28px; }
QScrollBar::handle:vertical:hover { background:@textDisabled; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
QScrollBar:horizontal { background:transparent; height:10px; margin:2px; }
QScrollBar::handle:horizontal { background:@borderInput; border-radius:4px; min-width:28px; }
QScrollBar::handle:horizontal:hover { background:@textDisabled; }
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width:0; }
QProgressBar { background:@divider; border:none; border-radius:5px; color:@textBody; text-align:center; font-size:8pt; }
QProgressBar::chunk { background:@accent; border-radius:5px; }
QStatusBar { background:transparent; color:@textMuted; }
QStatusBar::item { border:none; }
QMenu { background:@surface; border:1px solid @border; border-radius:@radiusControl; padding:5px; }
QMenu::item { padding:6px 20px 6px 10px; border-radius:5px; }
QMenu::item:selected { background:@accentSoft; color:@selectionInactiveText; }
QMenu::separator { height:1px; background:@divider; margin:4px 6px; }
QDialog { background:@surfaceMuted; }
QGroupBox { background:@surface; border:1px solid @border; border-radius:10px; margin-top:12px; padding:12px 10px 8px 10px; font-weight:600; color:@textBody; }
QGroupBox::title { subcontrol-origin:margin; subcontrol-position:top left; left:10px; padding:0 4px; }
QToolTip { background:@textHeading; color:@surfaceMuted; border:1px solid @textBody; padding:5px 8px; border-radius:@radiusSmall; }
)MSF");
  const struct { const char* key; const char* value; } tokens[] = {
      {"@canvas", msf::theme::kCanvas},
      {"@surfaceMuted", msf::theme::kSurfaceMuted},
      {"@surfaceHover", msf::theme::kSurfaceHover},
      {"@surfacePressed", msf::theme::kSurfacePressed},
      {"@surface", msf::theme::kSurface},
      {"@divider", msf::theme::kDivider},
      {"@borderStrong", msf::theme::kBorderStrong},
      {"@borderHover", msf::theme::kBorderHover},
      {"@borderInput", msf::theme::kBorderInput},
      {"@border", msf::theme::kBorder},
      {"@textDisabled", msf::theme::kTextDisabled},
      {"@textMuted", msf::theme::kTextMuted},
      {"@textHeading", msf::theme::kTextHeading},
      {"@textStrong", msf::theme::kTextStrong},
      {"@textBody", msf::theme::kTextBody},
      {"@text", msf::theme::kText},
      {"@accentSoftBorder", msf::theme::kAccentSoftBorder},
      {"@accentSoft", msf::theme::kAccentSoft},
      {"@accentHover", msf::theme::kAccentHover},
      {"@accentPressed", msf::theme::kAccentPressed},
      {"@accentBorder", msf::theme::kAccentBorder},
      {"@accentText", msf::theme::kAccentText},
      {"@accent", msf::theme::kAccent},
      {"@selectionInactiveBg", msf::theme::kSelectionInactiveBg},
      {"@selectionInactiveText", msf::theme::kSelectionInactiveText},
      {"@focusOnPrimary", msf::theme::kFocusOnPrimary},
      {"@focus", msf::theme::kFocus},
      {"@errorSoft", msf::theme::kErrorSoft},
      {"@errorBorder", msf::theme::kErrorBorder},
      {"@error", msf::theme::kError},
      {"@radiusCard", msf::theme::kRadiusCard},
      {"@radiusControl", msf::theme::kRadiusControl},
      {"@radiusSmall", msf::theme::kRadiusSmall},
      {"@radiusPill", msf::theme::kRadiusPill},
  };
  for (const auto& t : tokens)
    css.replace(QLatin1String(t.key), QLatin1String(t.value));
  return css;
}

inline QPalette modernThemePalette(const QPalette& classic) {
  using msf::theme::color;
  QPalette p = classic;
  p.setColor(QPalette::Window, color(msf::theme::kCanvas));
  p.setColor(QPalette::WindowText, color(msf::theme::kText));
  p.setColor(QPalette::Base, color(msf::theme::kSurface));
  p.setColor(QPalette::AlternateBase, color(msf::theme::kSurfaceMuted));
  p.setColor(QPalette::Text, color(msf::theme::kText));
  p.setColor(QPalette::Button, color(msf::theme::kSurface));
  p.setColor(QPalette::ButtonText, color(msf::theme::kText));
  p.setColor(QPalette::Highlight, color(msf::theme::kAccent));
  p.setColor(QPalette::HighlightedText, color(msf::theme::kSurface));
  p.setColor(QPalette::Inactive, QPalette::Highlight, color(msf::theme::kSelectionInactiveBg));
  p.setColor(QPalette::Inactive, QPalette::HighlightedText, color(msf::theme::kSelectionInactiveText));
  p.setColor(QPalette::ToolTipBase, color(msf::theme::kTextHeading));
  p.setColor(QPalette::ToolTipText, color(msf::theme::kSurfaceMuted));
  p.setColor(QPalette::Mid, color(msf::theme::kBorderInput));
  p.setColor(QPalette::Dark, color(msf::theme::kTextDisabled));
  p.setColor(QPalette::Light, color(msf::theme::kSurface));
  p.setColor(QPalette::Link, color(msf::theme::kAccent));
  p.setColor(QPalette::PlaceholderText, color(msf::theme::kTextDisabled));
  p.setColor(QPalette::Disabled, QPalette::Text, color(msf::theme::kTextDisabled));
  p.setColor(QPalette::Disabled, QPalette::WindowText, color(msf::theme::kTextDisabled));
  p.setColor(QPalette::Disabled, QPalette::ButtonText, color(msf::theme::kTextDisabled));
  return p;
}

// High-contrast selection for result/file views: the native theme highlight
// is too faint to tell which file is selected. Modern uses the indigo accent
// for active selection and a readable indigo tonal container for inactive
// selection (0.9.4.199: white on #a5b4fc was ~2.0:1); Classic keeps the
// original blue unchanged.
inline void applySelectionStyle(QWidget* w, bool modern) {
  if (!w) return;
  const QString activeBg = QString::fromLatin1(msf::theme::kAccent);
  const QString activeFg = QString::fromLatin1(msf::theme::kSurface);
  const QString inactiveBg = QString::fromLatin1(msf::theme::kSelectionInactiveBg);
  const QString inactiveFg = QString::fromLatin1(msf::theme::kSelectionInactiveText);
  w->setStyleSheet(modern
      ? QStringLiteral("QListWidget::item:selected { background:%1; color:%2; }"
                       "QListWidget::item:selected:!active { background:%3; color:%4; }"
                       "QTreeWidget::item:selected { background:%1; color:%2; }"
                       "QTreeWidget::item:selected:!active { background:%3; color:%4; }")
            .arg(activeBg, activeFg, inactiveBg, inactiveFg)
      : QStringLiteral("QListWidget::item:selected { background:#2b6cb0; color:#ffffff; }"
                       "QListWidget::item:selected:!active { background:#7aa7d9; color:#ffffff; }"
                       "QTreeWidget::item:selected { background:#2b6cb0; color:#ffffff; }"
                       "QTreeWidget::item:selected:!active { background:#7aa7d9; color:#ffffff; }"));
}

// 0.9.4.199: tabular numerals (OpenType 'tnum') keep summary/status counters
// from shifting width while scanning. Modern applies this to the application
// font token; Classic restores the captured original font (feature unset) so
// its appearance stays unchanged. Applying it at the application font level
// survives Qt style-sheet re-polish (a per-label setFont could be reset).
inline QFont withTabularNumerals(const QFont& base, bool modern) {
  QFont f = base;
  const QFont::Tag tnum("tnum");
  if (modern) f.setFeature(tnum, 1);
  else f.unsetFeature(tnum);
  return f;
}

namespace msf::theme {
// 0.9.4.200: stateful toggle buttons (Monitor = success/green, Test Mode =
// accent/indigo). ON is a solid filled button with explicit hover/pressed/focus
// rules, so hovering or keeping keyboard focus never replaces the ON colour
// with the neutral button's hover/focus tint. OFF returns an empty sheet: the
// normal Modern button style applies (neutral surface + focus ring only).
inline QString modernToggleButtonStyle(bool on, bool success) {
  if (!on) return QString();
  const char* bg = success ? kSuccess : kAccent;
  const char* hover = success ? kSuccessBorder : kAccentHover;
  const char* pressed = success ? kSuccessPressed : kAccentPressed;
  const char* border = success ? kSuccessBorder : kAccentBorder;
  return QStringLiteral(
      "QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:%4; font-weight:600; padding:4px 10px; }"
      "QPushButton:hover { background:%5; border-color:%3; color:%2; }"
      "QPushButton:pressed { background:%6; border-color:%3; color:%2; }"
      "QPushButton:focus { border:2px solid %7; padding:3px 9px; background:%1; color:%2; }")
      .arg(QString::fromLatin1(bg), QString::fromLatin1(kSurface), QString::fromLatin1(border),
           QString::fromLatin1(kRadiusControl), QString::fromLatin1(hover),
           QString::fromLatin1(pressed), QString::fromLatin1(kFocusOnPrimary));
}

// 0.9.4.200: Search Log is an ACTION (opens the report), not a toggle. Ready
// state uses a quiet accent outline/text on the normal surface instead of a
// filled purple pill, so it cannot be mistaken for an ON toggle.
inline QString modernLogReadyStyle() {
  return QStringLiteral(
      "QPushButton { background:%1; border:1px solid %2; color:%3; font-weight:600; border-radius:%4; padding:4px 10px; }"
      "QPushButton:hover { background:%5; border-color:%2; color:%3; }"
      "QPushButton:pressed { background:%6; border-color:%2; color:%3; }"
      "QPushButton:focus { border:2px solid %7; padding:3px 9px; background:%1; color:%3; }")
      .arg(QString::fromLatin1(kSurface), QString::fromLatin1(kAccentSoftBorder),
           QString::fromLatin1(kAccentText), QString::fromLatin1(kRadiusControl),
           QString::fromLatin1(kAccentSoft), QString::fromLatin1(kAccentSoftBorder),
           QString::fromLatin1(kFocus));
}
}  // namespace msf::theme
