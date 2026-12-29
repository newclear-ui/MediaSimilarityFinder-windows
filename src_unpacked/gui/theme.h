#pragma once
// 0.9.4.192: Modern UI appearance helpers extracted from mainwindow.cpp.
// Classic keeps the exact previous native layout/styles; Modern is a layered
// style-sheet + palette skin on the same widgets/behavior (no widget or action
// is removed). Header-only so every GUI test target that compiles
// mainwindow.cpp gets the helpers without another CMake source entry.
//
// 0.9.4.199: Modern Phase 1 accessibility pass (Classic unchanged, both kept):
//  - semantic color/shape tokens replace scattered QSS literals;
//  - inactive item selection uses a readable tonal pair instead of failing AA;
//  - keyboard :focus states for buttons, tool buttons, inputs and checkboxes;
//  - tabular numeral helper for summary/status values (Modern only).
//
// 0.9.4.204: Modern color themes (Classic unchanged): Indigo (default), System
// Sync (Windows accent live), Midnight Dark (Material 3 Dark), Tangerine
// (Apple HIG systemOrange), Emerald (Material Green 800), Chili (Figma/Adobe
// red family), GitHub Dark (GitHub Primer Dark), VS Purple (Visual Studio).
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace msf::theme {
// Default Indigo semantic tokens (kept for existing callers/tests). Classic
// never reads these: it keeps the captured native palette and original blue
// selection.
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
// 0.9.4.204: light-theme success green deepened to #047857 so white text
// reaches WCAG AA (5.48:1); Emerald uses Teal 700 to stay distinct.
inline constexpr char kSuccess[] = "#047857";
inline constexpr char kSuccessBorder[] = "#065f46";
inline constexpr char kSuccessPressed[] = "#064e3b";
inline constexpr char kOnAccent[] = "#ffffff";
inline constexpr char kOnSuccess[] = "#ffffff";
inline constexpr char kRadiusCard[] = "12px";
inline constexpr char kRadiusControl[] = "8px";
inline constexpr char kRadiusSmall[] = "6px";
inline constexpr char kRadiusPill[] = "16px";

inline QColor color(const char* hex) { return QColor(QString::fromLatin1(hex)); }

// WCAG relative luminance / contrast helpers (shared by theme derivation and
// tests).
inline double relativeLuminance(const QColor& c) {
  auto lin = [](double v) {
    return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

inline double contrastRatio(const QColor& a, const QColor& b) {
  const double la = relativeLuminance(a), lb = relativeLuminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

inline QColor mixColor(const QColor& a, const QColor& b, double t) {
  t = std::max(0.0, std::min(1.0, t));
  return QColor(int(std::lround(a.red() * (1.0 - t) + b.red() * t)),
                int(std::lround(a.green() * (1.0 - t) + b.green() * t)),
                int(std::lround(a.blue() * (1.0 - t) + b.blue() * t)));
}

// Move fg toward black/white (away from the background luminance) until the
// required contrast is met. Used for derived accent/selection text tokens.
inline QColor ensureContrast(QColor fg, const QColor& bg, double minRatio = 4.5) {
  if (contrastRatio(fg, bg) >= minRatio) return fg;
  const QColor target = relativeLuminance(bg) > 0.5 ? QColor(0, 0, 0) : QColor(255, 255, 255);
  for (int i = 1; i <= 100; ++i) {
    const QColor c = mixColor(fg, target, i / 100.0);
    if (contrastRatio(c, bg) >= minRatio) return c;
  }
  return target;
}

// Move the background away from the foreground luminance until contrast meets
// the target (used when a System Sync accent is too mid-tone for AA text).
inline QColor adjustBackgroundForForeground(const QColor& bg, const QColor& fg, double minRatio) {
  if (contrastRatio(fg, bg) >= minRatio) return bg;
  const QColor toward = relativeLuminance(fg) > 0.5 ? QColor(0, 0, 0) : QColor(255, 255, 255);
  for (int i = 1; i <= 100; ++i) {
    const QColor c = mixColor(bg, toward, i / 100.0);
    if (contrastRatio(fg, c) >= minRatio) return c;
  }
  return toward;
}

enum class ColorTheme {
  Indigo,
  SystemSync,
  MidnightDark,
  Tangerine,
  Emerald,
  Chili,
  GitHubDark,
  VsPurple
};

struct Palette {
  QColor canvas = color(kCanvas);
  QColor surface = color(kSurface);
  QColor surfaceMuted = color(kSurfaceMuted);
  QColor surfaceHover = color(kSurfaceHover);
  QColor surfacePressed = color(kSurfacePressed);
  QColor divider = color(kDivider);
  QColor border = color(kBorder);
  QColor borderStrong = color(kBorderStrong);
  QColor borderHover = color(kBorderHover);
  QColor borderInput = color(kBorderInput);
  QColor text = color(kText);
  QColor textBody = color(kTextBody);
  QColor textHeading = color(kTextHeading);
  QColor textStrong = color(kTextStrong);
  QColor textMuted = color(kTextMuted);
  QColor textDisabled = color(kTextDisabled);
  QColor accent = color(kAccent);
  QColor accentHover = color(kAccentHover);
  QColor accentPressed = color(kAccentPressed);
  QColor accentBorder = color(kAccentBorder);
  QColor accentSoft = color(kAccentSoft);
  QColor accentSoftBorder = color(kAccentSoftBorder);
  QColor accentText = color(kAccentText);
  QColor selectionInactiveBg = color(kSelectionInactiveBg);
  QColor selectionInactiveText = color(kSelectionInactiveText);
  QColor focus = color(kFocus);
  QColor focusOnPrimary = color(kFocusOnPrimary);
  QColor error = color(kError);
  QColor errorSoft = color(kErrorSoft);
  QColor errorBorder = color(kErrorBorder);
  QColor success = color(kSuccess);
  QColor successBorder = color(kSuccessBorder);
  QColor successPressed = color(kSuccessPressed);
  QColor onAccent = color(kOnAccent);
  QColor onSuccess = color(kOnSuccess);

  bool prefersDarkCheck() const { return relativeLuminance(onAccent) < 0.5; }
  QString checkIconPath() const {
    return prefersDarkCheck() ? QStringLiteral(":/icons/check-dark.png")
                              : QStringLiteral(":/icons/check.png");
  }
};

// 0.9.4.204: Windows accent sync source. Reads the live Windows highlight
// color (Control Panel\Colors\Hilight, updated when the user changes the
// accent color), then falls back to DWM AccentColor and finally to the Windows
// default #0078D4.
inline QColor windowsSystemAccent() {
#ifdef Q_OS_WIN
  {
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Control Panel\\Colors"), QSettings::NativeFormat);
    const QString raw = reg.value(QStringLiteral("Hilight")).toString().trimmed();
    const QStringList parts = raw.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() >= 3) {
      bool okR = false, okG = false, okB = false;
      const int r = parts[0].toInt(&okR), g = parts[1].toInt(&okG), b = parts[2].toInt(&okB);
      if (okR && okG && okB && r >= 0 && r <= 255 && g >= 0 && g <= 255 && b >= 0 && b <= 255)
        return QColor(r, g, b);
    }
  }
  {
    QSettings dwm(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM"),
                  QSettings::NativeFormat);
    const QVariant v = dwm.value(QStringLiteral("AccentColor"));
    if (v.isValid()) {
      bool ok = false;
      const quint32 c = v.toUInt(&ok);
      if (ok) {
        const int r = int(c & 0xFF), g = int((c >> 8) & 0xFF), b = int((c >> 16) & 0xFF);
        if (r || g || b) return QColor(r, g, b);
      }
    }
  }
#endif
  return QColor(0, 120, 212);
}

// System Sync: derives a complete light palette from the Windows accent.
// Text/selection/primary-button pairs are kept >= 4.5:1 for arbitrary accents.
inline Palette systemSyncPalette(const QColor& source) {
  Palette p;
  QColor accent = source.isValid() ? source : QColor(0, 120, 212);
  const QColor white(255, 255, 255), ink(18, 22, 30);
  const bool whiteOn = contrastRatio(white, accent) >= contrastRatio(ink, accent);
  p.onAccent = whiteOn ? white : ink;
  accent = adjustBackgroundForForeground(accent, p.onAccent, 4.5);
  p.accent = accent;
  const QColor toward = whiteOn ? QColor(0, 0, 0) : white;
  p.accentHover = mixColor(accent, toward, 0.12);
  p.accentPressed = mixColor(accent, toward, 0.24);
  p.accentBorder = mixColor(accent, toward, 0.10);
  p.accentSoft = mixColor(accent, white, 0.92);
  p.accentSoftBorder = mixColor(accent, white, 0.65);
  p.accentText = ensureContrast(accent, p.accentSoft, 4.5);
  p.selectionInactiveBg = mixColor(accent, white, 0.84);
  p.selectionInactiveText = ensureContrast(accent, p.selectionInactiveBg, 4.5);
  p.focus = p.accentText;
  p.focusOnPrimary = p.onAccent;
  p.canvas = mixColor(accent, white, 0.93);
  p.surface = mixColor(accent, white, 0.985);
  p.surfaceMuted = mixColor(accent, white, 0.96);
  p.surfaceHover = mixColor(accent, white, 0.92);
  p.surfacePressed = mixColor(accent, white, 0.88);
  p.divider = mixColor(accent, white, 0.88);
  p.border = mixColor(accent, white, 0.86);
  p.borderStrong = mixColor(accent, white, 0.76);
  p.borderHover = mixColor(accent, white, 0.64);
  p.borderInput = mixColor(accent, white, 0.74);
  p.text = color("#17212e");
  p.textBody = color("#2e3c4e");
  p.textHeading = color("#14202e");
  p.textStrong = color("#0a1624");
  p.textMuted = color("#55677c");
  p.textDisabled = color("#93a4b7");
  p.error = color("#b91c1c");
  p.errorSoft = color("#fef2f2");
  p.errorBorder = color("#fecaca");
  p.success = color("#047857");
  p.successBorder = color("#065f46");
  p.successPressed = color("#064e3b");
  p.onSuccess = white;
  return p;
}

inline Palette paletteFor(ColorTheme theme) {
  switch (theme) {
  case ColorTheme::Indigo:
    return Palette{};
  case ColorTheme::SystemSync:
    return systemSyncPalette(windowsSystemAccent());
  case ColorTheme::MidnightDark: {
    // Material 3 Dark baseline roles + Apple dark systemGreen #30D158.
    Palette p;
    p.canvas = color("#141218");
    p.surface = color("#211f26");
    p.surfaceMuted = color("#1d1b20");
    p.surfaceHover = color("#2b2930");
    p.surfacePressed = color("#36343b");
    p.divider = color("#36343b");
    p.border = color("#3a3742");
    p.borderStrong = color("#49454f");
    p.borderHover = color("#625b71");
    p.borderInput = color("#4a4651");
    p.text = color("#e6e0e9");
    p.textBody = color("#cac4d0");
    p.textHeading = color("#f4eff4");
    p.textStrong = color("#ffffff");
    p.textMuted = color("#a9a3b2");
    p.textDisabled = color("#6f6a75");
    p.accent = color("#d0bcff");
    p.accentHover = color("#e1d4ff");
    p.accentPressed = color("#c4adf5");
    p.accentBorder = color("#d0bcff");
    p.accentSoft = color("#4f378b");
    p.accentSoftBorder = color("#65558f");
    p.accentText = color("#eaddff");
    p.selectionInactiveBg = color("#4f378b");
    p.selectionInactiveText = color("#eaddff");
    p.focus = color("#d0bcff");
    p.focusOnPrimary = color("#381e72");
    p.error = color("#f2b8b5");
    p.errorSoft = color("#3b1f23");
    p.errorBorder = color("#8c1d18");
    p.success = color("#30d158");
    p.successBorder = color("#30d158");
    p.successPressed = color("#248a3d");
    p.onAccent = color("#381e72");
    p.onSuccess = color("#08210f");
    return p;
  }
  case ColorTheme::Tangerine: {
    // Apple HIG light systemOrange #FF9500 with dark text + warm ivory surfaces.
    Palette p;
    p.canvas = color("#faf5ec");
    p.surface = color("#fffcf6");
    p.surfaceMuted = color("#fbf6ed");
    p.surfaceHover = color("#f5ede0");
    p.surfacePressed = color("#efe4d2");
    p.divider = color("#eadfcc");
    p.border = color("#e7d9c3");
    p.borderStrong = color("#dac8ae");
    p.borderHover = color("#c7b18f");
    p.borderInput = color("#d1bd9e");
    p.text = color("#2a2118");
    p.textBody = color("#4a3d2f");
    p.textHeading = color("#2c2015");
    p.textStrong = color("#1a130c");
    p.textMuted = color("#77664f");
    p.textDisabled = color("#a99b87");
    p.accent = color("#ff9500");
    p.accentHover = color("#ed8a00");
    p.accentPressed = color("#d97c00");
    p.accentBorder = color("#e08600");
    p.accentSoft = color("#fff4e0");
    p.accentSoftBorder = color("#ffd699");
    p.accentText = color("#8a4b00");
    p.selectionInactiveBg = color("#ffe4bf");
    p.selectionInactiveText = color("#7a3e00");
    p.focus = color("#b45309");
    p.focusOnPrimary = color("#1f1400");
    p.error = color("#b91c1c");
    p.errorSoft = color("#fef2f2");
    p.errorBorder = color("#fecaca");
    p.success = color("#047857");
    p.successBorder = color("#065f46");
    p.successPressed = color("#064e3b");
    p.onAccent = color("#1f1400");
    p.onSuccess = color("#ffffff");
    return p;
  }
  case ColorTheme::Emerald: {
    // Material Green 800 #2E7D32 + Green 50/100/200; Monitor ON uses Teal 700.
    Palette p;
    p.canvas = color("#f1f7f0");
    p.surface = color("#fbfefa");
    p.surfaceMuted = color("#f4faf4");
    p.surfaceHover = color("#eaf4ea");
    p.surfacePressed = color("#e0eee0");
    p.divider = color("#dcead9");
    p.border = color("#d8e7d6");
    p.borderStrong = color("#c6dbc3");
    p.borderHover = color("#aecba9");
    p.borderInput = color("#bed3ba");
    p.text = color("#17231a");
    p.textBody = color("#324237");
    p.textHeading = color("#162318");
    p.textStrong = color("#0b160d");
    p.textMuted = color("#5c6f61");
    p.textDisabled = color("#94a697");
    p.accent = color("#2e7d32");
    p.accentHover = color("#256a29");
    p.accentPressed = color("#1b5e20");
    p.accentBorder = color("#256a29");
    p.accentSoft = color("#e8f5e9");
    p.accentSoftBorder = color("#a5d6a7");
    p.accentText = color("#1b5e20");
    p.selectionInactiveBg = color("#c8e6c9");
    p.selectionInactiveText = color("#144a18");
    p.focus = color("#1b5e20");
    p.focusOnPrimary = color("#ffffff");
    p.error = color("#b91c1c");
    p.errorSoft = color("#fef2f2");
    p.errorBorder = color("#fecaca");
    p.success = color("#0f766e");
    p.successBorder = color("#115e59");
    p.successPressed = color("#134e4a");
    p.onAccent = color("#ffffff");
    p.onSuccess = color("#ffffff");
    return p;
  }
  case ColorTheme::Chili: {
    // Figma color-combinations "Chili Spice" / Adobe Color red family.
    Palette p;
    p.canvas = color("#fbf6f1");
    p.surface = color("#fffdfb");
    p.surfaceMuted = color("#fbf7f3");
    p.surfaceHover = color("#f6efe9");
    p.surfacePressed = color("#f0e5dc");
    p.divider = color("#ecdfd5");
    p.border = color("#eadcd0");
    p.borderStrong = color("#e0cdbd");
    p.borderHover = color("#cdb09a");
    p.borderInput = color("#d6bfab");
    p.text = color("#2c1f18");
    p.textBody = color("#4d3a2f");
    p.textHeading = color("#2f1f17");
    p.textStrong = color("#1c120c");
    p.textMuted = color("#7b6657");
    p.textDisabled = color("#ad9a8a");
    p.accent = color("#b91c1c");
    p.accentHover = color("#991b1b");
    p.accentPressed = color("#7f1d1d");
    p.accentBorder = color("#991b1b");
    p.accentSoft = color("#fdecec");
    p.accentSoftBorder = color("#f5b9b9");
    p.accentText = color("#991b1b");
    p.selectionInactiveBg = color("#fad4d4");
    p.selectionInactiveText = color("#7f1d1d");
    p.focus = color("#991b1b");
    p.focusOnPrimary = color("#fffdfb");
    p.error = color("#b91c1c");
    p.errorSoft = color("#fef2f2");
    p.errorBorder = color("#fecaca");
    p.success = color("#047857");
    p.successBorder = color("#065f46");
    p.successPressed = color("#064e3b");
    p.onAccent = color("#ffffff");
    p.onSuccess = color("#ffffff");
    return p;
  }
  case ColorTheme::GitHubDark: {
    // GitHub Primer Dark palette.
    Palette p;
    p.canvas = color("#0d1117");
    p.surface = color("#161b22");
    p.surfaceMuted = color("#0d1117");
    p.surfaceHover = color("#21262d");
    p.surfacePressed = color("#282e36");
    p.divider = color("#21262d");
    p.border = color("#30363d");
    p.borderStrong = color("#3d444d");
    p.borderHover = color("#484f58");
    p.borderInput = color("#30363d");
    p.text = color("#e6edf3");
    p.textBody = color("#c9d1d9");
    p.textHeading = color("#f0f6fc");
    p.textStrong = color("#ffffff");
    p.textMuted = color("#8b949e");
    p.textDisabled = color("#6e7681");
    p.accent = color("#1f6feb");
    p.accentHover = color("#1a5fcc");
    p.accentPressed = color("#164ba3");
    p.accentBorder = color("#2f81f7");
    p.accentSoft = color("#12263f");
    p.accentSoftBorder = color("#1f6feb");
    p.accentText = color("#58a6ff");
    p.selectionInactiveBg = color("#1a3454");
    p.selectionInactiveText = color("#79c0ff");
    p.focus = color("#58a6ff");
    p.focusOnPrimary = color("#f0f6fc");
    p.error = color("#f85149");
    p.errorSoft = color("#3b1a1a");
    p.errorBorder = color("#8b2c2c");
    p.success = color("#3fb950");
    p.successBorder = color("#2ea043");
    p.successPressed = color("#238636");
    p.onAccent = color("#ffffff");
    p.onSuccess = color("#0d1117");
    return p;
  }
  case ColorTheme::VsPurple: {
    // Microsoft Visual Studio brand purple #68217A with plum-tinted surfaces.
    Palette p;
    p.canvas = color("#f7f2f9");
    p.surface = color("#fefcff");
    p.surfaceMuted = color("#fbf7fc");
    p.surfaceHover = color("#f5eef7");
    p.surfacePressed = color("#efe4f2");
    p.divider = color("#eadfee");
    p.border = color("#e8dcec");
    p.borderStrong = color("#dccae2");
    p.borderHover = color("#c9b1d2");
    p.borderInput = color("#d4c0da");
    p.text = color("#241a29");
    p.textBody = color("#42334a");
    p.textHeading = color("#281c2e");
    p.textStrong = color("#170f1c");
    p.textMuted = color("#75627e");
    p.textDisabled = color("#a697ad");
    p.accent = color("#68217a");
    p.accentHover = color("#7a2b8f");
    p.accentPressed = color("#551a64");
    p.accentBorder = color("#68217a");
    p.accentSoft = color("#f5ecf8");
    p.accentSoftBorder = color("#d9b8e3");
    p.accentText = color("#5a1b6b");
    p.selectionInactiveBg = color("#ebd6f0");
    p.selectionInactiveText = color("#4a1658");
    p.focus = color("#5a1b6b");
    p.focusOnPrimary = color("#ffffff");
    p.error = color("#b91c1c");
    p.errorSoft = color("#fef2f2");
    p.errorBorder = color("#fecaca");
    p.success = color("#047857");
    p.successBorder = color("#065f46");
    p.successPressed = color("#064e3b");
    p.onAccent = color("#ffffff");
    p.onSuccess = color("#ffffff");
    return p;
  }
  default:
    return Palette{};
  }
}

inline bool isDarkPalette(const Palette& p) {
  return relativeLuminance(p.surface) < 0.4;
}

inline QString colorThemeId(ColorTheme theme) {
  switch (theme) {
  case ColorTheme::Indigo: return QStringLiteral("indigo");
  case ColorTheme::SystemSync: return QStringLiteral("system");
  case ColorTheme::MidnightDark: return QStringLiteral("midnight");
  case ColorTheme::Tangerine: return QStringLiteral("tangerine");
  case ColorTheme::Emerald: return QStringLiteral("emerald");
  case ColorTheme::Chili: return QStringLiteral("chili");
  case ColorTheme::GitHubDark: return QStringLiteral("github");
  case ColorTheme::VsPurple: return QStringLiteral("vs-purple");
  default: return QStringLiteral("indigo");
  }
}

inline ColorTheme colorThemeFromString(const QString& id) {
  if (id == QLatin1String("system")) return ColorTheme::SystemSync;
  if (id == QLatin1String("midnight")) return ColorTheme::MidnightDark;
  if (id == QLatin1String("tangerine")) return ColorTheme::Tangerine;
  if (id == QLatin1String("emerald")) return ColorTheme::Emerald;
  if (id == QLatin1String("chili")) return ColorTheme::Chili;
  if (id == QLatin1String("github")) return ColorTheme::GitHubDark;
  if (id == QLatin1String("vs-purple")) return ColorTheme::VsPurple;
  return ColorTheme::Indigo;
}

inline constexpr ColorTheme kAllColorThemes[] = {
    ColorTheme::Indigo, ColorTheme::SystemSync, ColorTheme::MidnightDark,
    ColorTheme::Tangerine, ColorTheme::Emerald, ColorTheme::Chili,
    ColorTheme::GitHubDark, ColorTheme::VsPurple};

inline QString modernThemeStyleSheet(const Palette& p) {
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
QPushButton#scan { background:@accent; color:@onAccent; border:1px solid @accentBorder; font-weight:600; padding:5px 14px; }
QPushButton#scan:hover { background:@accentHover; }
QPushButton#scan:pressed { background:@accentPressed; }
QPushButton#scan:focus { border:2px solid @focusOnPrimary; padding:4px 13px; background:@accentPressed; color:@onAccent; }
QPushButton#scan:disabled { background:@accentSoftBorder; border-color:@accentSoftBorder; color:@onAccent; }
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
  color:@text; min-height:20px; selection-background-color:@accent; selection-color:@onAccent;
}
QLineEdit:hover, QComboBox:hover, QSpinBox:hover { border-color:@borderHover; background:@surface; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QAbstractSpinBox:focus { border:2px solid @focus; background:@surface; padding:2px 7px; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled { color:@textDisabled; background:@surfaceHover; }
QComboBox::drop-down { border:none; width:22px; subcontrol-origin:padding; subcontrol-position:center right; }
QComboBox::down-arrow { image:url(:/icons/chevron-down.png); width:12px; height:12px; }
QComboBox QAbstractItemView { background:@surface; color:@text; border:1px solid @border; border-radius:@radiusControl; padding:4px; outline:0; selection-background-color:@accentSoft; selection-color:@selectionInactiveText; }
QCheckBox { color:@textBody; spacing:8px; }
QCheckBox:focus { color:@accentText; }
QCheckBox::indicator { width:18px; height:18px; border:1px solid @borderInput; border-radius:5px; background:@surface; }
QCheckBox::indicator:hover { border-color:@accent; }
QCheckBox::indicator:checked { background:@accent; border-color:@accent; image:url(@checkIcon); }
QTabWidget::pane { border:none; background:transparent; }
QTabBar::tab { background:transparent; color:@textMuted; padding:6px 12px; margin-right:3px; border-radius:@radiusControl; font-weight:500; }
QTabBar::tab:selected { background:@accentSoft; color:@accentText; font-weight:600; }
QTabBar::tab:hover:!selected { background:@surfaceHover; color:@textBody; }
QTreeWidget, QListWidget, QTreeView, QListView, QTableView, QTableWidget {
  background:@surface; color:@text; border:none; outline:0;
}
QTreeWidget::item, QListWidget::item { color:@text; }
QTreeWidget::item:hover, QListWidget::item:hover { background:@surfaceMuted; }
QTreeWidget::item:selected, QListWidget::item:selected { background:@accent; color:@onAccent; }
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
QMenu { background:@surface; color:@text; border:1px solid @border; border-radius:@radiusControl; padding:5px; }
QMenu::item { padding:6px 20px 6px 10px; border-radius:5px; }
QMenu::item:selected { background:@accentSoft; color:@selectionInactiveText; }
QMenu::separator { height:1px; background:@divider; margin:4px 6px; }
QDialog { background:@surfaceMuted; }
QGroupBox { background:@surface; border:1px solid @border; border-radius:10px; margin-top:12px; padding:12px 10px 8px 10px; font-weight:600; color:@textBody; }
QGroupBox::title { subcontrol-origin:margin; subcontrol-position:top left; left:10px; padding:0 4px; }
QToolTip { background:@textHeading; color:@surfaceMuted; border:1px solid @textBody; padding:5px 8px; border-radius:@radiusSmall; }
)MSF");
  const QString checkIcon = p.checkIconPath();
  const struct { const char* key; QString value; } tokens[] = {
      {"@canvas", p.canvas.name()},
      {"@surfaceMuted", p.surfaceMuted.name()},
      {"@surfaceHover", p.surfaceHover.name()},
      {"@surfacePressed", p.surfacePressed.name()},
      {"@surface", p.surface.name()},
      {"@divider", p.divider.name()},
      {"@borderStrong", p.borderStrong.name()},
      {"@borderHover", p.borderHover.name()},
      {"@borderInput", p.borderInput.name()},
      {"@border", p.border.name()},
      {"@textDisabled", p.textDisabled.name()},
      {"@textMuted", p.textMuted.name()},
      {"@textHeading", p.textHeading.name()},
      {"@textStrong", p.textStrong.name()},
      {"@textBody", p.textBody.name()},
      {"@text", p.text.name()},
      {"@accentSoftBorder", p.accentSoftBorder.name()},
      {"@accentSoft", p.accentSoft.name()},
      {"@accentHover", p.accentHover.name()},
      {"@accentPressed", p.accentPressed.name()},
      {"@accentBorder", p.accentBorder.name()},
      {"@accentText", p.accentText.name()},
      {"@accent", p.accent.name()},
      {"@selectionInactiveBg", p.selectionInactiveBg.name()},
      {"@selectionInactiveText", p.selectionInactiveText.name()},
      {"@focusOnPrimary", p.focusOnPrimary.name()},
      {"@focus", p.focus.name()},
      {"@errorSoft", p.errorSoft.name()},
      {"@errorBorder", p.errorBorder.name()},
      {"@error", p.error.name()},
      {"@successBorder", p.successBorder.name()},
      {"@successPressed", p.successPressed.name()},
      {"@success", p.success.name()},
      {"@onAccent", p.onAccent.name()},
      {"@onSuccess", p.onSuccess.name()},
      {"@checkIcon", checkIcon},
      {"@radiusCard", QString::fromLatin1(kRadiusCard)},
      {"@radiusControl", QString::fromLatin1(kRadiusControl)},
      {"@radiusSmall", QString::fromLatin1(kRadiusSmall)},
      {"@radiusPill", QString::fromLatin1(kRadiusPill)},
  };
  for (const auto& t : tokens)
    css.replace(QLatin1String(t.key), t.value);
  return css;
}

inline QString modernThemeStyleSheet() {
  return modernThemeStyleSheet(paletteFor(ColorTheme::Indigo));
}

inline QPalette modernThemePalette(const QPalette& classic, const Palette& p) {
  QPalette pal = classic;
  pal.setColor(QPalette::Window, p.canvas);
  pal.setColor(QPalette::WindowText, p.text);
  pal.setColor(QPalette::Base, p.surface);
  pal.setColor(QPalette::AlternateBase, p.surfaceMuted);
  pal.setColor(QPalette::Text, p.text);
  pal.setColor(QPalette::Button, p.surface);
  pal.setColor(QPalette::ButtonText, p.text);
  pal.setColor(QPalette::Highlight, p.accent);
  pal.setColor(QPalette::HighlightedText, p.onAccent);
  pal.setColor(QPalette::Inactive, QPalette::Highlight, p.selectionInactiveBg);
  pal.setColor(QPalette::Inactive, QPalette::HighlightedText, p.selectionInactiveText);
  pal.setColor(QPalette::ToolTipBase, p.textHeading);
  pal.setColor(QPalette::ToolTipText, p.surfaceMuted);
  pal.setColor(QPalette::Mid, p.borderInput);
  pal.setColor(QPalette::Dark, p.textDisabled);
  pal.setColor(QPalette::Light, p.surface);
  pal.setColor(QPalette::Link, p.accent);
  pal.setColor(QPalette::PlaceholderText, p.textDisabled);
  pal.setColor(QPalette::Disabled, QPalette::Text, p.textDisabled);
  pal.setColor(QPalette::Disabled, QPalette::WindowText, p.textDisabled);
  pal.setColor(QPalette::Disabled, QPalette::ButtonText, p.textDisabled);
  return pal;
}

inline QPalette modernThemePalette(const QPalette& classic) {
  return modernThemePalette(classic, paletteFor(ColorTheme::Indigo));
}

// High-contrast selection for result/file views: the native theme highlight
// is too faint to tell which file is selected. Modern uses the active theme
// accent for active selection and its readable tonal container for inactive
// selection; Classic keeps the original blue unchanged.
inline void applySelectionStyle(QWidget* w, bool modern, const Palette& p) {
  if (!w) return;
  w->setStyleSheet(modern
      ? QStringLiteral("QListWidget::item:selected { background:%1; color:%2; }"
                       "QListWidget::item:selected:!active { background:%3; color:%4; }"
                       "QTreeWidget::item:selected { background:%1; color:%2; }"
                       "QTreeWidget::item:selected:!active { background:%3; color:%4; }")
            .arg(p.accent.name(), p.onAccent.name(),
                 p.selectionInactiveBg.name(), p.selectionInactiveText.name())
      : QStringLiteral("QListWidget::item:selected { background:#2b6cb0; color:#ffffff; }"
                       "QListWidget::item:selected:!active { background:#7aa7d9; color:#ffffff; }"
                       "QTreeWidget::item:selected { background:#2b6cb0; color:#ffffff; }"
                       "QTreeWidget::item:selected:!active { background:#7aa7d9; color:#ffffff; }"));
}

inline void applySelectionStyle(QWidget* w, bool modern) {
  applySelectionStyle(w, modern, paletteFor(ColorTheme::Indigo));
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

// 0.9.4.200: stateful toggle buttons (Monitor = success/green, Test Mode =
// accent). ON is a solid filled button with explicit hover/pressed/focus
// rules, so hovering or keeping keyboard focus never replaces the ON colour
// with the neutral button's hover/focus tint. OFF returns an empty sheet.
inline QString modernToggleButtonStyle(bool on, bool success, const Palette& p) {
  if (!on) return QString();
  const QColor& bg = success ? p.success : p.accent;
  const QColor& hover = success ? p.successBorder : p.accentHover;
  const QColor& pressed = success ? p.successPressed : p.accentPressed;
  const QColor& border = success ? p.successBorder : p.accentBorder;
  const QColor& fg = success ? p.onSuccess : p.onAccent;
  return QStringLiteral(
      "QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:%4; font-weight:600; padding:4px 10px; }"
      "QPushButton:hover { background:%5; border-color:%3; color:%2; }"
      "QPushButton:pressed { background:%6; border-color:%3; color:%2; }"
      "QPushButton:focus { border:2px solid %7; padding:3px 9px; background:%1; color:%2; }")
      .arg(bg.name(), fg.name(), border.name(), QString::fromLatin1(kRadiusControl),
           hover.name(), pressed.name(), p.focusOnPrimary.name());
}

inline QString modernToggleButtonStyle(bool on, bool success) {
  return modernToggleButtonStyle(on, success, paletteFor(ColorTheme::Indigo));
}

// 0.9.4.200: Search Log is an ACTION (opens the report), not a toggle. Ready
// state uses a quiet accent outline/text on the normal surface instead of a
// filled pill, so it cannot be mistaken for an ON toggle.
inline QString modernLogReadyStyle(const Palette& p) {
  return QStringLiteral(
      "QPushButton { background:%1; border:1px solid %2; color:%3; font-weight:600; border-radius:%4; padding:4px 10px; }"
      "QPushButton:hover { background:%5; border-color:%2; color:%3; }"
      "QPushButton:pressed { background:%6; border-color:%2; color:%3; }"
      "QPushButton:focus { border:2px solid %7; padding:3px 9px; background:%1; color:%3; }")
      .arg(p.surface.name(), p.accentSoftBorder.name(), p.accentText.name(),
           QString::fromLatin1(kRadiusControl), p.accentSoft.name(),
           p.accentSoftBorder.name(), p.focus.name());
}

inline QString modernLogReadyStyle() {
  return modernLogReadyStyle(paletteFor(ColorTheme::Indigo));
}
}  // namespace msf::theme

// 0.9.4.204: pre-.204 helpers lived in the global namespace; keep thin global
// wrappers so existing call sites and tests keep compiling unchanged.
inline QString modernThemeStyleSheet() { return msf::theme::modernThemeStyleSheet(); }
inline QPalette modernThemePalette(const QPalette& classic) {
  return msf::theme::modernThemePalette(classic);
}
inline void applySelectionStyle(QWidget* w, bool modern) {
  msf::theme::applySelectionStyle(w, modern);
}
inline QFont withTabularNumerals(const QFont& base, bool modern) {
  return msf::theme::withTabularNumerals(base, modern);
}
