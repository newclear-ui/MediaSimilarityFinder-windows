// GUI usability regression (0.9.4.63): display-settings round-trip, splitter
// middle-first policy, and filename selectability. Follows the offscreen
// patterns of scan_workflow_test (fresh settings dir, modal-dialog timers,
// widget lookup by automation objectName — no private-member access).
#include "mainwindow.h"
#include "theme.h"
#include "test_support.h"
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFont>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPalette>
#include <QPushButton>
#include <QProgressBar>
#include <QRect>
#include <QSettings>
#include <QSet>
#include <QSlider>
#include <QSplitter>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QSystemTrayIcon>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>

namespace {

int gChecks = 0;
bool gOk = true;

void check(bool cond, const char* what) {
    ++gChecks;
    if (!cond) { gOk = false; std::cerr << "  [FAIL] " << what << std::endl; }
    else       { std::cout << "  [ok] " << what << std::endl; }
}

// Minimal PGM (proven shape from search_engine_test). Two identical pairs.
void pgm(const std::filesystem::path& p, int high) {
    std::ofstream f(p, std::ios::binary);
    f << "P5\n64 64\n255\n";
    for (int i = 0; i < 4096; i++) f.put((char)((i % 64) < 32 ? high : 20));
}

void pumpUntil(std::function<bool()> done, int timeoutMs, const char* what) {
    QElapsedTimer t;
    t.start();
    while (!done()) {
        QApplication::processEvents();
        QThread::msleep(50);
        if (t.elapsed() > timeoutMs) {
            std::cerr << "  [FAIL] timeout: " << what << std::endl;
            gOk = false;
            ++gChecks;
            return;
        }
    }
    ++gChecks;
    std::cout << "  [ok] " << what << std::endl;
}

// Drives the modal settings dialog (general tab holds the Show Detailed
// Logs checkbox): polls until it appears, sets the checkbox, accepts. A fire
// cap quits the app instead of hanging forever if the dialog never opens
// (broken feature must fail, not hang CTest).
void driveSettingsDialog(MainWindow& w, bool show, int* fires) {
    QTimer poll;
    poll.setInterval(100);
    int n = 0;
    QObject::connect(&poll, &QTimer::timeout, [&]() {
        ++n;
        if (auto* dlg = w.findChild<QDialog*>("settingsDlg")) {
            if (auto* cb = dlg->findChild<QCheckBox*>("showDetailLogBox")) {
                cb->setChecked(show);
                dlg->accept();
            }
        }
        if (n > 200) QApplication::quit();
    });
    poll.start();
    if (auto* act = w.findChild<QAction*>("settingsAct")) act->trigger();
    poll.stop();
    if (fires) *fires = n;
    QApplication::processEvents();
}

// 0.9.4.201: drives the broken-file recovery option checkbox in Settings.
void driveRecoveryOption(MainWindow& w, bool checked, bool* sawBox) {
    QTimer poll;
    poll.setInterval(100);
    int n = 0;
    QObject::connect(&poll, &QTimer::timeout, [&]() {
        ++n;
        if (auto* dlg = w.findChild<QDialog*>("settingsDlg")) {
            if (auto* cb = dlg->findChild<QCheckBox*>("recoverBrokenBox")) {
                if (sawBox) *sawBox = true;
                cb->setChecked(checked);
                dlg->accept();
            }
        }
        if (n > 200) QApplication::quit();
    });
    poll.start();
    if (auto* act = w.findChild<QAction*>("settingsAct")) act->trigger();
    poll.stop();
    QApplication::processEvents();
}

// 0.9.4.201: structurally valid BMP header promising 64x64 pixels with no
// pixel data: deterministic decode failure for the recovery dialog test.
void brokenBmp(const std::filesystem::path& p) {
    const int w = 64, h = 64;
    std::ofstream f(p, std::ios::binary);
    const int row = ((w * 3 + 3) / 4) * 4, img = row * h, fs = 54 + img;
    unsigned char hd[54] = {0};
    hd[0] = 'B'; hd[1] = 'M';
    hd[2] = (unsigned char)(fs & 0xFF); hd[3] = (unsigned char)((fs >> 8) & 0xFF);
    hd[10] = 54; hd[14] = 40; hd[18] = (unsigned char)w; hd[22] = (unsigned char)h;
    hd[26] = 1; hd[28] = 24;
    hd[34] = (unsigned char)(img & 0xFF); hd[35] = (unsigned char)((img >> 8) & 0xFF);
    f.write((const char*)hd, 54);
}

// 0.9.4.186: drives the settings dialog's UI-style selector. Same bounded
// polling pattern as driveSettingsDialog so a missing dialog fails rather than
// hangs CTest.
void driveThemeChoice(MainWindow& w, int index, bool* sawBox, int* fires) {
    QTimer poll;
    poll.setInterval(100);
    int n = 0;
    QObject::connect(&poll, &QTimer::timeout, [&]() {
        ++n;
        if (auto* dlg = w.findChild<QDialog*>("settingsDlg")) {
            if (auto* box = dlg->findChild<QComboBox*>("themeBox")) {
                if (sawBox) *sawBox = true;
                box->setCurrentIndex(index);
                dlg->accept();
            }
        }
        if (n > 200) QApplication::quit();
    });
    poll.start();
    if (auto* act = w.findChild<QAction*>("settingsAct")) act->trigger();
    poll.stop();
    if (fires) *fires = n;
    QApplication::processEvents();
}

// 0.9.4.204: drives the settings dialog's Modern color-theme selector.
void driveColorThemeChoice(MainWindow& w, int index, bool* sawBox, int* fires = nullptr) {
    QTimer poll;
    poll.setInterval(100);
    int n = 0;
    QObject::connect(&poll, &QTimer::timeout, [&]() {
        ++n;
        if (auto* dlg = w.findChild<QDialog*>("settingsDlg")) {
            if (auto* box = dlg->findChild<QComboBox*>("colorThemeBox")) {
                if (sawBox) *sawBox = true;
                box->setCurrentIndex(index);
                dlg->accept();
            }
        }
        if (n > 200) QApplication::quit();
    });
    poll.start();
    if (auto* act = w.findChild<QAction*>("settingsAct")) act->trigger();
    poll.stop();
    if (fires) *fires = n;
    QApplication::processEvents();
}

int paneWidth(MainWindow& w, const char* name) {
    if (auto* p = w.findChild<QWidget*>(name)) return p->width();
    return -1;
}

// WCAG relative luminance / contrast ratio for the 0.9.4.199 color checks.
double relativeLuminance(const char* hex) {
    const QColor c(QString::fromLatin1(hex));
    auto lin = [](double v) {
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

double contrastRatio(const char* a, const char* b) {
    const double la = relativeLuminance(a), lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    namespace fs = std::filesystem;
    std::error_code ec;
    auto d = testWorkPath("msf_usability_test");
    removeTestPath(d, ec);
    fs::create_directories(d / "media", ec);
    fs::create_directories(d / "settings", ec);
    pgm(d / "media" / "a.jpg", 220); pgm(d / "media" / "a2.jpg", 220);
    pgm(d / "media" / "b.jpg", 200); pgm(d / "media" / "b2.jpg", 200);
    initAppSettings(QString::fromStdString((d / "settings").string()));
    QSettings().setValue("ui/lastFolder", QString::fromStdString((d / "media").string()));
    QSettings().sync();

    MainWindow w;
    w.show();
    QApplication::processEvents();
    QTimer closer;
    closer.setInterval(250);
    QObject::connect(&closer, &QTimer::timeout, [&]() {
        if (QWidget* m = QApplication::activeModalWidget()) m->close();
    });
    // NOTE: the closer is started only for the scan phase (Phase C). It
    // closes ANY active modal, so running it during Phase A races the
    // settings dialog the driver opens (flaky ON-round-trip failure).

    // ---- Phase A: Show Detailed Logs round-trip (no scan needed). ----
    auto* logTgl = w.findChild<QCheckBox*>("logTgl");
    if (!logTgl) { std::cerr << "no logTgl\n"; return 1; }
    check(!logTgl->isHidden(), "default ON: Detailed Logs checkbox visible");
    driveSettingsDialog(w, false, nullptr);
    check(QSettings().value("ui/showDetailLog", true).toBool() == false,
          "OFF persists to QSettings");
    check(logTgl->isHidden(), "OFF hides the checkbox");
    check(logTgl->isChecked(), "hidden checkbox keeps its checked state (telemetry untouched)");
    driveSettingsDialog(w, true, nullptr);
    check(QSettings().value("ui/showDetailLog", false).toBool() == true,
          "ON persists to QSettings");
    check(!logTgl->isHidden(), "ON shows the checkbox again");
    // 0.9.4.201: broken-file recovery option default ON + persistence.
    bool sawRecoverBox = false;
    check(QSettings().value("ui/recoverBroken", true).toBool(),
          "default ON: broken-file recovery recommendation enabled");
    driveRecoveryOption(w, false, &sawRecoverBox);
    check(sawRecoverBox, "settings dialog exposes broken-file recovery option");
    check(QSettings().value("ui/recoverBroken", true).toBool() == false,
          "recovery option OFF persists to QSettings");
    driveRecoveryOption(w, true, &sawRecoverBox);
    check(QSettings().value("ui/recoverBroken", false).toBool() == true,
          "recovery option ON persists to QSettings");
    {
        auto* tray = w.findChild<QSystemTrayIcon*>();
        const QIcon appIco(QStringLiteral(":/icons/app.ico"));
        check(tray && !tray->icon().isNull() &&
              !tray->icon().pixmap(32, 32).toImage().isNull() &&
              tray->icon().pixmap(32, 32).toImage() == appIco.pixmap(32, 32).toImage(),
              "notification-area tray icon uses the app icon");
    }

    // ---- Phase B: splitter middle-first growth across three widths. ----
    auto* mid = w.findChild<QWidget*>("middlePane");
    auto* right = w.findChild<QWidget*>("rightPane");
    auto* left = w.findChild<QWidget*>("leftPane");
    if (!mid || !right || !left) { std::cerr << "no panes\n"; return 2; }
    const int mid0 = mid->width(), right0 = right->width();
    std::cout << "  [info] default panes L/M/R=" << left->width()
              << "/" << mid0 << "/" << right0 << "\n";
    check(mid0 > right0, "default: middle pane wider than right pane");
    w.resize(1850, 880);
    QApplication::processEvents();
    const int mid1 = mid->width(), right1 = right->width();
    w.resize(2200, 880);
    QApplication::processEvents();
    const int mid2 = mid->width(), right2 = right->width();
    std::cout << "  [info] widths L/M/R: 1500=(" << paneWidth(w, "leftPane") << "/"
              << mid0 << "/" << right0 << ") 2200=(" << left->width() << "/"
              << mid2 << "/" << right2 << ")\n";
    const int dMid1 = mid1 - mid0, dRight1 = right1 - right0;
    const int dMid2 = mid2 - mid1, dRight2 = right2 - right1;
    check(dMid1 > dRight1 && dRight1 <= 8 && dMid1 >= 300,
          "1500->1850: middle absorbs the growth, right stays put");
    check(dMid2 > dRight2 && dRight2 <= 8 && dMid2 >= 300,
          "1850->2200: middle absorbs the growth, right stays put");
    check(mid2 > mid0, "middle pane strictly wider after growth");

    // ---- Phase C: filename selectable like full path (needs a scan). ----
    auto* scan = w.findChild<QPushButton*>("scan");
    if (!scan) { std::cerr << "no scan button\n"; return 3; }
    closer.start(); // benchmark summary dialog only from here on
    scan->click();
    QApplication::processEvents();
    pumpUntil([&] { return scan->isEnabled(); }, 180000, "fixture scan finished");
    closer.stop(); // the scan-phase modal closer must not race later settings dialogs
    if (!gOk) return 4;
    QApplication::processEvents();
    auto* tree = w.findChild<QTreeWidget*>("imgTree");
    auto* files = w.findChild<QListWidget*>("fileGrid");
    if (!tree || !files || tree->topLevelItemCount() < 1) {
        std::cerr << "no groups to select\n";
        return 5;
    }
    tree->setCurrentItem(tree->topLevelItem(0));
    QApplication::processEvents();
    if (files->count() < 1) { std::cerr << "no files in group\n"; return 6; }
    files->setCurrentRow(0);
    QApplication::processEvents();
    bool nameOk = false, pathOk = false;
    for (auto* lb : w.findChildren<QLabel*>()) {
        const QString t = lb->text();
        if (t.isEmpty() || t == "-") continue;
        const auto flags = lb->textInteractionFlags();
        const bool sel = (flags & Qt::TextSelectableByMouse) && (flags & Qt::TextSelectableByKeyboard);
        if (t.endsWith(".jpg", Qt::CaseInsensitive) && !t.contains('/') && !t.contains('\\')) {
            if (sel) nameOk = true;
            else std::cerr << "  [info] filename label not selectable: " << t.toStdString() << "\n";
        }
        if (t.contains("msf_usability_test")) {
            if (sel) pathOk = true;
        }
    }
    check(nameOk, "filename value selectable by mouse and keyboard");
    check(pathOk, "full-path value still selectable (existing behavior kept)");

    // ---- Phase D: Test Mode toggle next to Settings persists across launch. ----
    auto* testBtn = w.findChild<QPushButton*>("testBtn");
    if (!testBtn) { std::cerr << "no Test Mode button\n"; return 7; }
    check(testBtn->isCheckable(), "Test Mode is a checkable toggle");
    check(!testBtn->isChecked(), "Test Mode defaults to off");
    testBtn->setChecked(true);
    QApplication::processEvents();
    check(QSettings().value("ui/testMode", false).toBool() == true,
          "Test Mode ON persists to QSettings");
    check(!testBtn->styleSheet().isEmpty(), "Test Mode ON has checked-state highlight");
    check(!testBtn->icon().isNull(), "Test Mode has a modern icon");
    check(testBtn->styleSheet().contains("#4f46e5") && testBtn->styleSheet().contains(":hover") &&
          testBtn->styleSheet().contains(":focus"),
          "Test Mode ON keeps its solid accent fill across hover/focus");
    {
        MainWindow relaunched;
        relaunched.show();
        QApplication::processEvents();
        auto* relaunchedTest = relaunched.findChild<QPushButton*>("testBtn");
        check(relaunchedTest && relaunchedTest->isChecked(),
              "Test Mode ON is restored after relaunch");
    }
    testBtn->setChecked(false);
    QApplication::processEvents();

    // ---- Phase E: Modern UI default + Modern/Classic switch (0.9.4.186). ----
    // Modern is the new default appearance; Classic must restore the previous
    // native look (no app stylesheet, original pane margins, old blue
    // selection) and both choices must persist through QSettings.
    auto* split = w.findChild<QSplitter*>("mainSplit");
    auto* imgTree = w.findChild<QTreeWidget*>("imgTree");
    if (!split || !imgTree || !left->layout()) { std::cerr << "no theme surfaces\n"; return 8; }
    check(!qApp->styleSheet().isEmpty(), "default: Modern stylesheet active");
    check(left->layout()->contentsMargins().left() > 0, "default: Modern pane padding active");
    check(split->handleWidth() >= 8, "default: Modern splitter handle width");
    check(imgTree->styleSheet().contains("#4f46e5"), "default: Modern indigo selection");

    // ---- 0.9.4.199: Modern Phase 1 (tokens, contrast, focus, a11y, tnum) ----
    // Classic must keep the original appearance; these checks touch Modern only.
    check(qApp->styleSheet().contains("QPushButton:focus") &&
          qApp->styleSheet().contains("QToolButton:focus") &&
          qApp->styleSheet().contains("QLineEdit:focus"),
          "default: Modern controls expose keyboard focus states");
    check(!qApp->styleSheet().contains("@"), "Modern stylesheet tokens fully resolved");
    check(!qApp->styleSheet().contains("#a5b4fc"), "Modern drops low-contrast inactive selection background");
    check(imgTree->styleSheet().contains("#e0e7ff") && imgTree->styleSheet().contains("#312e81"),
          "Modern inactive selection uses tonal indigo pair");
    check(qApp->palette().color(QPalette::Inactive, QPalette::Highlight).name() == QLatin1String("#e0e7ff") &&
          qApp->palette().color(QPalette::Inactive, QPalette::HighlightedText).name() == QLatin1String("#312e81"),
          "Modern palette carries readable inactive highlight");
    check(contrastRatio(msf::theme::kSelectionInactiveBg, msf::theme::kSelectionInactiveText) >= 4.5,
          "Modern inactive selection contrast >= 4.5:1");
    check(contrastRatio(msf::theme::kAccent, msf::theme::kSurface) >= 4.5,
          "Modern active selection contrast >= 4.5:1");
    auto* viewGrid = w.findChild<QToolButton*>("viewGrid");
    auto* viewList = w.findChild<QToolButton*>("viewList");
    auto* utilBtn = w.findChild<QToolButton*>("utilBtn");
    auto* zoom = w.findChild<QSlider*>("zoomSlider");
    auto* sumValTotal = w.findChild<QLabel*>("sumValTotal");
    const QFont::Tag tnumTag("tnum");
    check(viewGrid && viewList && utilBtn && zoom, "icon-only controls discoverable by objectName");
    check(viewGrid && !viewGrid->accessibleName().isEmpty() && viewGrid->accessibleName() != viewGrid->text(),
          "view grid toggle has accessible name");
    check(viewList && !viewList->accessibleName().isEmpty() && viewList->accessibleName() != viewList->text(),
          "view list toggle has accessible name");
    check(utilBtn && !utilBtn->accessibleName().isEmpty() && utilBtn->accessibleName() != utilBtn->text(),
          "utility menu button has accessible name");
    check(zoom && !zoom->accessibleName().isEmpty(), "preview size slider has accessible name");
    check(sumValTotal && sumValTotal->font().isFeatureSet(tnumTag),
          "Modern summary value uses tabular numerals");

    // ---- 0.9.4.200: modern icons, toolbar spacing, toggle-state clarity ----
    auto* toolBar = w.findChild<QWidget*>("mainToolBar");
    auto* scanBtn = w.findChild<QPushButton*>("scan");
    auto* pauseBtn = w.findChild<QPushButton*>("pause");
    auto* cancelBtn = w.findChild<QPushButton*>("cancel");
    auto* monBtn = w.findChild<QPushButton*>("monBtn");
    auto* logBtn = w.findChild<QPushButton*>("logBtn");
    auto* testBtnNow = w.findChild<QPushButton*>("testBtn");
    auto* loadSplit = w.findChild<QToolButton*>("loadSplitBtn");
    check(toolBar && scanBtn && pauseBtn && cancelBtn && monBtn && logBtn && testBtnNow && loadSplit,
          "Modern toolbar controls discoverable");
    const QList<QAbstractButton*> modernIconButtons = {
        scanBtn, pauseBtn, cancelBtn, monBtn, logBtn, testBtnNow,
        static_cast<QAbstractButton*>(utilBtn), viewGrid, viewList, loadSplit};
    bool allIcons = true;
    for (QAbstractButton* b : modernIconButtons)
        if (!b || b->icon().isNull()) allIcons = false;
    check(allIcons, "Modern toolbar/view controls use the flat icon set");
    check(scanBtn && !scanBtn->text().contains(QString::fromUtf8("\xE2\x96\xB6")),
          "Modern Start label drops the old glyph prefix");
    check(qApp->styleSheet().contains("QPushButton:focus { border:2px solid #3730a3; padding:3px 9px; }"),
          "Modern button focus rule changes border only (no state fill)");
    check(qApp->styleSheet().contains("QToolButton:focus { border:2px solid #3730a3; padding:3px 7px; }"),
          "Modern tool-button focus rule changes border only");
    const QString monitorOn = msf::theme::modernToggleButtonStyle(true, true);
    check(monitorOn.contains("#047857") && monitorOn.contains("QPushButton:hover") &&
          monitorOn.contains("QPushButton:focus") && monitorOn.contains("color:#ffffff"),
          "Modern Monitor ON keeps green fill across hover/focus");
    check(msf::theme::modernToggleButtonStyle(false, true).isEmpty(),
          "Modern Monitor OFF uses the neutral button style");
    const QString testOn = msf::theme::modernToggleButtonStyle(true, false);
    check(testOn.contains("#4f46e5") && testOn.contains("QPushButton:hover") &&
          testOn.contains("QPushButton:focus"),
          "Modern Test Mode ON keeps indigo fill across hover/focus");
    const QString logReady = msf::theme::modernLogReadyStyle();
    check(logReady.contains("background:#ffffff") && logReady.contains("border:1px solid #c7d2fe"),
          "Modern Search Log ready style is an outlined action, not a filled purple pill");
    const QIcon appIcon(QStringLiteral(":/icons/app.ico"));
    check(!appIcon.isNull() && !appIcon.pixmap(256, 256).isNull(),
          "modern app icon resource is embedded");
    // 0.9.4.202: app and backend executable/asset icons are unified.
    {
        const auto readAll = [](const char* name) {
            QFile f(QString::fromUtf8(MSF_RESOURCE_DIR "/") + QString::fromLatin1(name));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QByteArray appIcoBytes = readAll("app.ico");
        const QByteArray backendIcoBytes = readAll("backend.ico");
        const QByteArray appPngBytes = readAll("app-icon-256.png");
        const QByteArray backendPngBytes = readAll("backend-icon-256.png");
        check(!appIcoBytes.isEmpty() && appIcoBytes == backendIcoBytes,
              "app.ico/backend.ico are byte-identical (unified Explorer/Task Manager icon)");
        check(!appPngBytes.isEmpty() && appPngBytes == backendPngBytes,
              "app/backend 256px PNG icons are byte-identical");
        // 0.9.4.203: size-adaptive hybrid ICO (7 PNG frames, exact size set).
        const auto u16 = [&appIcoBytes](int off) -> quint16 {
            return static_cast<quint16>(static_cast<quint8>(appIcoBytes[off])) |
                   (static_cast<quint16>(static_cast<quint8>(appIcoBytes[off + 1])) << 8);
        };
        const auto u32 = [&appIcoBytes](int off) -> quint32 {
            return static_cast<quint32>(static_cast<quint8>(appIcoBytes[off])) |
                   (static_cast<quint32>(static_cast<quint8>(appIcoBytes[off + 1])) << 8) |
                   (static_cast<quint32>(static_cast<quint8>(appIcoBytes[off + 2])) << 16) |
                   (static_cast<quint32>(static_cast<quint8>(appIcoBytes[off + 3])) << 24);
        };
        bool icoValid = appIcoBytes.size() >= 6 && u16(0) == 0 && u16(2) == 1 && u16(4) == 7;
        QList<int> icoSizes;
        if (icoValid) {
            for (int i = 0; i < 7; ++i) {
                const int off = 6 + 16 * i;
                const int frameDim = static_cast<quint8>(appIcoBytes[off]);
                icoSizes.append(frameDim == 0 ? 256 : frameDim);
                const quint32 len = u32(off + 8);
                const quint32 dataOff = u32(off + 12);
                if (len < 8 || dataOff + len > static_cast<quint32>(appIcoBytes.size()) ||
                    appIcoBytes.mid(static_cast<int>(dataOff), 4) != QByteArray("\x89PNG", 4)) {
                    icoValid = false;
                }
            }
        }
        check(icoValid, "app.ico is a 7-frame PNG-compressed icon");
        check(icoSizes == QList<int>({16, 24, 32, 48, 64, 128, 256}),
              "app.ico carries the exact 16/24/32/48/64/128/256 hybrid size set");
    }
    if (toolBar && scanBtn && pauseBtn && cancelBtn) {
        auto rectIn = [&](QWidget* c) -> QRect {
            return c ? QRect(c->mapTo(toolBar, QPoint(0, 0)), c->size()) : QRect();
        };
        const QRect rScan = rectIn(scanBtn), rPause = rectIn(pauseBtn), rCancel = rectIn(cancelBtn);
        const QRect rLogTgl = rectIn(logTgl), rLogBtn = rectIn(logBtn);
        const QRect rTest = rectIn(testBtnNow);
        const QRect rUtil = rectIn(utilBtn);
        check(rPause.left() - rScan.right() >= 3, "toolbar: Start/Pause have a breathing gap");
        check(rCancel.left() - rPause.right() >= 3, "toolbar: Pause/Stop have a breathing gap");
        check(rLogTgl.left() > rCancel.right(), "toolbar: Detailed Logs is separated from scan controls");
        check(rLogBtn.left() - rLogTgl.right() >= 6, "toolbar: Detailed Logs/Search Log have a breathing gap");
        check(rUtil.left() - rTest.right() >= 4, "toolbar: Test Mode/menu have a breathing gap");
        QList<QWidget*> barWidgets = {
            w.findChild<QWidget*>("folder"), loadSplit, scanBtn, pauseBtn, cancelBtn,
            logTgl, logBtn, w.findChild<QWidget*>("strategyBox"), w.findChild<QWidget*>("presetBox"),
            w.findChild<QWidget*>("kindBox"), monBtn, testBtnNow, utilBtn};
        bool anyOverlap = false;
        for (int a = 0; a < barWidgets.size(); ++a) {
            QWidget* wa = barWidgets.at(a);
            if (!wa || !wa->isVisible() || wa->width() <= 0) continue;
            for (int b = a + 1; b < barWidgets.size(); ++b) {
                QWidget* wb = barWidgets.at(b);
                if (!wb || !wb->isVisible() || wb->width() <= 0) continue;
                const QRect ia = rectIn(wa), ib = rectIn(wb);
                if (ia.intersects(ib) && !ia.intersected(ib).isEmpty()) anyOverlap = true;
            }
        }
        check(!anyOverlap, "toolbar: visible controls do not overlap");
    }
    bool sawThemeBox = false; int themeFires = 0;
    driveThemeChoice(w, 1, &sawThemeBox, &themeFires);
    check(sawThemeBox, "settings dialog exposes UI style selector");
    check(QSettings().value("ui/theme").toString() == "classic", "Classic choice persists to QSettings");
    check(qApp->styleSheet().isEmpty(), "Classic clears the Modern app stylesheet");
    check(left->layout()->contentsMargins().left() == 0, "Classic restores original pane margins");
    check(split->handleWidth() < 8, "Classic restores original splitter handle");
    check(imgTree->styleSheet().contains("#2b6cb0"), "Classic keeps original blue selection");
    check(imgTree->styleSheet().contains("#7aa7d9"), "Classic keeps original inactive selection color");
    check(!imgTree->styleSheet().contains("#e0e7ff"), "Classic selection is not touched by Modern tokens");
    check(sumValTotal && !sumValTotal->font().isFeatureSet(tnumTag),
          "Classic restores original numeric font (no tnum)");
    check(viewGrid && !viewGrid->accessibleName().isEmpty(), "accessible names survive Classic switch");
    check(scanBtn && scanBtn->icon().isNull() && viewGrid->icon().isNull() &&
          utilBtn->icon().isNull() && monBtn && monBtn->icon().isNull() &&
          logBtn && logBtn->icon().isNull() && loadSplit && loadSplit->icon().isNull(),
          "Classic clears Modern icons");
    check(scanBtn && scanBtn->text().contains(QString::fromUtf8("\xE2\x96\xB6")) &&
          viewGrid->text() == QString::fromUtf8("\xE2\x96\xA6") &&
          utilBtn->text() == QString::fromUtf8("\xE2\x98\xB0"),
          "Classic restores original glyph labels");
    check(monBtn && monBtn->text().startsWith(QString::fromUtf8("\xF0\x9F\x91\x81")),
          "Classic restores original Monitor emoji label");
    driveThemeChoice(w, 0, &sawThemeBox, &themeFires);
    check(QSettings().value("ui/theme").toString() == "modern", "Modern choice persists to QSettings");
    check(!qApp->styleSheet().isEmpty(), "Modern stylesheet reapplied at runtime");
    check(left->layout()->contentsMargins().left() > 0, "Modern pane padding reapplied");
    check(imgTree->styleSheet().contains("#4f46e5"), "Modern indigo selection reapplied");
    check(imgTree->styleSheet().contains("#e0e7ff"), "Modern tonal inactive selection reapplied");
    check(sumValTotal && sumValTotal->font().isFeatureSet(tnumTag),
          "Modern tnum reapplied at runtime");
    const QString startKo = trStr(UiLang::Ko, "start");
    const QString startEn = trStr(UiLang::En, "start");
    check(scanBtn && !scanBtn->icon().isNull() &&
          (scanBtn->text() == startKo || scanBtn->text() == startEn) &&
          !viewGrid->icon().isNull() && viewGrid->text().isEmpty() &&
          !utilBtn->icon().isNull() && utilBtn->text().isEmpty(),
          "Modern icons/labels reapplied at runtime");

    // ---- 0.9.4.204: Modern color themes (8 themes, System Sync, persistence) ----
    {
        const auto& themes = msf::theme::kAllColorThemes;
        const int themeCount = int(sizeof(msf::theme::kAllColorThemes) /
                                   sizeof(msf::theme::kAllColorThemes[0]));
        QSet<QString> accents;
        bool allContrast = true, allCss = true, allIds = true, allViewText = true;
        for (int i = 0; i < themeCount; ++i) {
            const msf::theme::Palette p = msf::theme::paletteFor(themes[i]);
            accents.insert(p.accent.name());
            const auto pass = [](const QColor& fg, const QColor& bg) {
                return msf::theme::contrastRatio(fg, bg) >= 4.5;
            };
            if (!(pass(p.text, p.surface) && pass(p.textBody, p.surface) &&
                  pass(p.textMuted, p.surface) && pass(p.text, p.surfaceMuted) &&
                  pass(p.onAccent, p.accent) && pass(p.onAccent, p.accentHover) &&
                  pass(p.onAccent, p.accentPressed) && pass(p.accentText, p.accentSoft) &&
                  pass(p.selectionInactiveText, p.selectionInactiveBg) &&
                  pass(p.onSuccess, p.success) && pass(p.error, p.errorSoft)))
                allContrast = false;
            const QString css = msf::theme::modernThemeStyleSheet(p);
            if (css.contains(QLatin1Char('@')) || !css.contains(p.accent.name()) ||
                !css.contains(p.checkIconPath()) || css.contains(QLatin1String("#a5b4fc")))
                allCss = false;
            // 0.9.4.205: explorer/file item views carry explicit palette text
            // color so dark themes cannot inherit a stale light-view palette.
            if (!css.contains(QStringLiteral("QTreeWidget, QListWidget, QTreeView, QListView, QTableView, QTableWidget {\n"
                                             "  background:%1; color:%2;")
                                  .arg(p.surface.name(), p.text.name())))
                allViewText = false;
            if (msf::theme::colorThemeId(themes[i]).isEmpty() ||
                msf::theme::colorThemeFromString(msf::theme::colorThemeId(themes[i])) != themes[i])
                allIds = false;
        }
        check(allContrast, "color themes: all 8 themes keep text/selection/button contrast >= 4.5:1");
        check(allCss, "color themes: stylesheets resolve tokens and embed accent + check icon");
        check(allViewText, "color themes: explorer/file item views set explicit palette text color");
        check(accents.size() == themeCount, "color themes: all 8 themes have distinct accent colors");
        check(msf::theme::isDarkPalette(msf::theme::paletteFor(msf::theme::ColorTheme::MidnightDark)) &&
              msf::theme::isDarkPalette(msf::theme::paletteFor(msf::theme::ColorTheme::GitHubDark)) &&
              !msf::theme::isDarkPalette(msf::theme::paletteFor(msf::theme::ColorTheme::Indigo)) &&
              !msf::theme::isDarkPalette(msf::theme::paletteFor(msf::theme::ColorTheme::Tangerine)) &&
              !msf::theme::isDarkPalette(msf::theme::paletteFor(msf::theme::ColorTheme::SystemSync)),
              "title bar theme: only Midnight/GitHub dark palettes enable the dark frame");
        check(allIds && msf::theme::colorThemeFromString("bogus") == msf::theme::ColorTheme::Indigo,
              "color themes: ids round-trip and unknown ids fall back to Indigo");
        check(msf::theme::paletteFor(msf::theme::ColorTheme::Tangerine).prefersDarkCheck() &&
              msf::theme::paletteFor(msf::theme::ColorTheme::MidnightDark).prefersDarkCheck() &&
              !msf::theme::paletteFor(msf::theme::ColorTheme::Indigo).prefersDarkCheck(),
              "color themes: bright accents switch the checkbox tick to dark");
        const msf::theme::Palette sysBlue = msf::theme::systemSyncPalette(QColor("#0078d4"));
        const msf::theme::Palette sysYellow = msf::theme::systemSyncPalette(QColor("#ffd600"));
        check(sysBlue.accent.name() == QLatin1String("#0078d4") && !sysBlue.prefersDarkCheck() &&
              msf::theme::contrastRatio(sysBlue.onAccent, sysBlue.accent) >= 4.5 &&
              msf::theme::contrastRatio(sysBlue.accentText, sysBlue.accentSoft) >= 4.5,
              "System Sync: #0078D4 derives white-on-accent and readable soft text");
        check(sysYellow.prefersDarkCheck() &&
              msf::theme::contrastRatio(sysYellow.onAccent, sysYellow.accent) >= 4.5 &&
              msf::theme::contrastRatio(sysYellow.accentText, sysYellow.accentSoft) >= 4.5,
              "System Sync: light accent switches to dark text/check with AA contrast");
        check(msf::theme::windowsSystemAccent().isValid(),
              "System Sync: live Windows accent color resolves");

        bool sawColorBox = false;
        driveColorThemeChoice(w, 6, &sawColorBox); // GitHub Dark
        check(sawColorBox, "settings dialog exposes Modern color theme selector");
        const msf::theme::Palette gh = msf::theme::paletteFor(msf::theme::ColorTheme::GitHubDark);
        check(QSettings().value("ui/colorTheme").toString() == "github",
              "color theme choice persists to QSettings");
        check(qApp->styleSheet().contains(gh.accent.name()) &&
              qApp->styleSheet().contains(gh.canvas.name()) &&
              qApp->palette().color(QPalette::Window).name() == gh.canvas.name() &&
              imgTree->styleSheet().contains(gh.accent.name()),
              "Modern color theme applies stylesheet, palette and selection at runtime");
        driveColorThemeChoice(w, 1, &sawColorBox); // System Sync
        const msf::theme::Palette sysP =
            msf::theme::paletteFor(msf::theme::ColorTheme::SystemSync);
        check(QSettings().value("ui/colorTheme").toString() == "system" &&
              qApp->styleSheet().contains(sysP.accent.name()) &&
              !qApp->styleSheet().contains(QLatin1Char('@')),
              "System Sync applies the live Windows accent stylesheet at runtime");
        driveColorThemeChoice(w, 3, &sawColorBox); // Tangerine
        const msf::theme::Palette tan = msf::theme::paletteFor(msf::theme::ColorTheme::Tangerine);
        check(QSettings().value("ui/colorTheme").toString() == "tangerine" &&
              qApp->styleSheet().contains(QStringLiteral(":/icons/check-dark.png")) &&
              qApp->styleSheet().contains(tan.accent.name()),
              "Tangerine theme uses the dark tick check icon and orange accent");
        driveColorThemeChoice(w, 0, &sawColorBox); // back to default Indigo
        check(QSettings().value("ui/colorTheme").toString() == "indigo" &&
              qApp->styleSheet().contains(QStringLiteral("#4f46e5")) &&
              qApp->styleSheet().contains(QStringLiteral(":/icons/check.png")),
              "Indigo restores the default Modern accent and white check icon");
    }

    // ---- 0.9.4.201: broken-file recovery dialog + handoff ----
    {
        const auto bdir = d / "broken_media";
        fs::create_directories(bdir, ec);
        brokenBmp(bdir / "broken.bmp");
        QSettings().setValue("ui/recoverBroken", true);
        QSettings().sync();
        MainWindow& rw = w;
        auto* rwScan = w.findChild<QPushButton*>("scan");
        auto* rwFolder = w.findChild<QLineEdit*>("folder");
        auto* rwStatus = w.findChild<QLabel*>("statusMsg");
        auto* rwLogTgl = logTgl;
        check(rwScan && rwFolder && rwStatus, "recovery flow: fresh window widgets available");
        if (rwFolder) rwFolder->setText(QString::fromStdString(bdir.string()));
        if (rwLogTgl) rwLogTgl->setChecked(false);
        const QString brokenPath = QString::fromStdString((bdir / "broken.bmp").string());
        // Recovery scan path (no dialog): finishes, reports 0 recovered / 1
        // still failing, and never re-prompts itself.
        rw.hide();
        QApplication::processEvents();
        // Detailed-log auto-popup can open modally even with the toolbar toggle
        // off when telemetry is present; close it like Phase C does.
        QTimer modalCloser;
        modalCloser.setInterval(150);
        QObject::connect(&modalCloser, &QTimer::timeout, [&]() {
            if (QWidget* m = QApplication::activeModalWidget()) m->close();
        });
        modalCloser.start();
        rw.testStartRecoveryScan();
        const QString expectedKo = trStr(UiLang::Ko, "recoveryDone").arg(0).arg(1);
        const QString expectedEn = trStr(UiLang::En, "recoveryDone").arg(0).arg(1);
        pumpUntil([&] {
            const QString t = rwStatus ? rwStatus->text() : QString();
            return t == expectedKo || t == expectedEn;
        }, 120000, "recovery scan completes and reports 0 recovered / 1 failing");
        modalCloser.stop();
        check(rw.findChild<QDialog*>("recoveryDialog") == nullptr,
              "recovery scan does not re-prompt itself");
        // Dialog-only checks run last (offscreen paint/timers are not pumped
        // after a top-level dialog widget is created).
        QSettings().setValue("ui/recoverBroken", false);
        QSettings().sync();
        rw.testMaybeRecommendRecovery(QStringList{brokenPath}, {});
        check(rw.findChild<QDialog*>("recoveryDialog") == nullptr,
              "recovery option OFF suppresses the recommendation dialog");
        QSettings().setValue("ui/recoverBroken", true);
        QSettings().sync();
        rw.testMaybeRecommendRecovery(QStringList{brokenPath}, {});
        auto* dlg = rw.findChild<QDialog*>("recoveryDialog");
        check(dlg != nullptr, "recovery option ON opens the recommendation dialog");
        auto* list = dlg ? dlg->findChild<QListWidget*>("recoveryList") : nullptr;
        bool listed = false;
        if (list) for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->text().contains("broken.bmp")) listed = true;
        check(listed, "recovery dialog lists the broken file");
        auto* skip = dlg ? dlg->findChild<QPushButton*>("recoverySkipButton") : nullptr;
        auto* rec = dlg ? dlg->findChild<QPushButton*>("recoveryNowButton") : nullptr;
        check(skip && rec, "recovery dialog exposes Skip/Recover buttons");
        if (skip) skip->click();
        check(rw.findChild<QDialog*>("recoveryDialog") == nullptr,
              "Skip closes the recovery dialog without a recovery scan");
        rw.testMaybeRecommendRecovery(QStringList{brokenPath}, {});
        dlg = rw.findChild<QDialog*>("recoveryDialog");
        rec = dlg ? dlg->findChild<QPushButton*>("recoveryNowButton") : nullptr;
        if (rec) rec->click();
        check(rw.testRecoveryTargetImages().contains(brokenPath),
              "Recover records the broken image as the recovery target");
        QSettings().setValue("ui/recoverBroken", true);
        QSettings().sync();
    }

    removeTestPath(d, ec);
    std::cout << "usability_selfcheck=" << (gOk ? "ok" : "FAILED")
              << " checks=" << gChecks << "\n";
    return gOk ? 0 : 1;
}
