// GUI similar-group scroll regression test (0.9.4.61).
//
// Root cause: thumbnail starvation drove a FULL widget-list rebuild
// (tree->clear()/grid->clear() + recreate + scroll restore) on nearly every
// 600ms tick, so scrolling a large group list was destroyed mid-gesture and
// the pane could jump back to the top. The fix splits thumbnail-only
// in-place catch-up (visible items, bounded by the per-tick budget, never
// recreating widgets) from data-change full rebuilds, and defers full
// rebuilds while the user holds a scrollbar or inside a short post-scroll
// cooldown. The 0.9.3.10 semantic anchor stays untouched as the fallback.
//
// What this proves (offscreen, deterministic, no timing races):
//   1. group data change -> at least one full rebuild (invariant kept);
//   2. N thumbnail catch-up ticks -> zero full rebuilds, in-place count grows;
//   3. scrolled position / selection / widget identity survive those ticks;
//   4. scrollbar drag (sliderPressed..Released) freezes rebuilds mid-gesture;
//   5. End key keeps the view at the bottom across ticks (tree and grid).
// Signal emission (sliderPressed/Released) and synthetic key events drive
// the same handlers as real input; only the rebuild is gated, never input.
#include "mainwindow.h"
#include "test_support.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSlider>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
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

// 8x8 24-bit BMP from a deterministic PRNG stream, so each pair is internally
// identical (distance 0 -> one group) but pairs are mutually distant: white
// noise has a flat spectrum, so perceptual hashes land far apart. (A smooth
// gradient family shares coarse DCT structure and cross-matches into a few
// mega-groups with thousands of matches - useless as a scroll fixture.)
void bmp(const std::filesystem::path& p, unsigned seed) {
    std::ofstream f(p, std::ios::binary);
    const int w = 8, h = 8, row = w * 3, img = row * h, fs = 54 + img;
    unsigned char hd[54] = {0};
    hd[0] = 'B'; hd[1] = 'M';
    hd[2] = (unsigned char)(fs & 0xFF); hd[3] = (unsigned char)((fs >> 8) & 0xFF);
    hd[10] = 54; hd[14] = 40; hd[18] = (unsigned char)w; hd[22] = (unsigned char)h;
    hd[26] = 1; hd[28] = 24;
    hd[34] = (unsigned char)(img & 0xFF); hd[35] = (unsigned char)((img >> 8) & 0xFF);
    f.write((const char*)hd, 54);
    unsigned s = seed * 2654435761u + 1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            s = s * 1103515245u + 12345u;
            const unsigned char v = (unsigned char)(((s >> 16) & 0xFF) > 127 ? 255 : 0);
            f.put((char)v); f.put((char)v); f.put((char)v);
        }
}

void pumpUntil(std::function<bool()> done, int timeoutMs, const char* what) {
    QElapsedTimer t;
    t.start();
    while (!done()) {
        QApplication::processEvents();
        QThread::msleep(50);
        if (t.elapsed() > timeoutMs) {
            std::cerr << "  [FAIL] timeout: " << what << "\n";
            gOk = false;
            ++gChecks;
            return;
        }
    }
    ++gChecks;
    std::cout << "  [ok] " << what << "\n";
}

int topGroupIndex(QTreeWidget* tree) {
    if (auto* top = tree->itemAt(QPoint(2, 2))) return top->data(0, Qt::UserRole).toInt();
    return -999;
}

int topGroupIndex(QListWidget* grid) {
    // Grid cells start past the left spacing (x=8 in this layout), so probe
    // mid-width instead of the (2,2) corner the tree uses. Returns a top-edge
    // item's group index, or -999 when nothing is laid out there.
    const QPoint p(grid->viewport()->width() / 2, 10);
    if (auto* top = grid->itemAt(p)) return top->data(Qt::UserRole).toInt();
    return -999;
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    // Unbuffered stdout: a crash must not eat the tail identifying its phase.
    std::cout << std::unitbuf;
    namespace fs = std::filesystem;
    std::error_code ec;
    auto d = testWorkPath("msf_scroll_test");
    removeTestPath(d, ec);
    fs::create_directories(d / "media", ec);
    fs::create_directories(d / "settings", ec);
    static constexpr int kGroups = 120;
    for (int i = 0; i < kGroups; ++i) {
        const unsigned seed = (unsigned)(i + 1);
        bmp(d / "media" / ("g" + std::to_string(i) + "_a.bmp"), seed);
        bmp(d / "media" / ("g" + std::to_string(i) + "_b.bmp"), seed);
    }
    initAppSettings(QString::fromStdString((d / "settings").string()));
    QSettings().setValue("ui/lastFolder", QString::fromStdString((d / "media").string()));
    QSettings().sync();

    MainWindow w;
    w.show();
    QApplication::processEvents();
    // Dismiss the end-of-scan benchmark summary like scan_workflow_test.
    QTimer closer;
    closer.setInterval(250);
    QObject::connect(&closer, &QTimer::timeout, [&]() {
        if (QWidget* m = QApplication::activeModalWidget()) m->close();
    });
    closer.start();

    auto* scan = w.findChild<QPushButton*>("scan");
    if (!scan) { std::cerr << "no scan button\n"; return 1; }
    std::cerr << "  [phase] starting scan" << std::endl;
    scan->click();
    QApplication::processEvents();
    // Phase 0b: while the scan streams, once the group grid has grown, scroll it
    // and click a visible row; the streamed refresh must not jump the list to the
    // top. This exercises the append-only fill path that post-scan ticks never do.
    {
        auto* liveGrid = w.findChild<QListWidget*>("imgGrid");
        QElapsedTimer t; t.start();
        while (liveGrid && liveGrid->count() < 60 && t.elapsed() < 60000) {
            QApplication::processEvents();
            QThread::msleep(20);
        }
        if (liveGrid && liveGrid->count() >= 60) {
            liveGrid->scrollToBottom();
            liveGrid->doItemsLayout();
            QApplication::processEvents();
            auto* bar = liveGrid->verticalScrollBar();
            const int before = bar ? bar->value() : -1;
            const QPoint mid(liveGrid->viewport()->width() / 2, liveGrid->viewport()->height() / 2);
            if (auto* it = liveGrid->itemAt(mid)) liveGrid->setCurrentItem(it);
            for (int i = 0; i < 3; ++i) { w.testUiTick(); QApplication::processEvents(); }
            std::cout << "  [info] during-scan select-scroll before=" << before
                      << " after=" << (bar ? bar->value() : -1) << "\n";
            check(bar && bar->value() == before, "during-scan click keeps the scroll position");
        } else {
            std::cout << "  [info] during-scan grid never reached 60 items; phase skipped\n";
            ++gChecks;
        }
    }
    pumpUntil([&] { return scan->isEnabled(); }, 240000, "scan finished (button re-enabled)");
    if (!gOk) return 2;
    QApplication::processEvents();

    auto* grid = w.findChild<QListWidget*>("imgGrid");
    auto* tree = w.findChild<QTreeWidget*>("imgTree");
    auto* viewBox = w.findChild<QComboBox*>("viewBox");
    if (!grid || !tree || !viewBox) { std::cerr << "no middle widgets\n"; return 3; }

    // Phase 1: group data change produced at least one full rebuild.
    std::cerr << "  [phase] scan done, phase 1" << std::endl;
    qulonglong f0 = w.testFullRebuildCount();
    check(f0 >= 1, "scan data change rebuilt the list at least once");
    const int n = grid->count();
    std::cout << "  [info] grid items=" << n << "\n";
    check(n >= 80, "enough groups for starvation and scrolling");
    check(tree->topLevelItemCount() == n, "tree and grid agree on group count");

    // 0.9.4.146 probe: the visible order must follow the sort combo across a
    // scan (field: the combo showed None but the previous order stayed).
    auto* sortBox = w.findChild<QComboBox*>("sortBox");
    auto* sortDir = w.findChild<QComboBox*>("sortDirBox");
    QString nameFirst, noneFirst;
    if (sortBox && sortDir && grid->count() > 0) {
        sortBox->setCurrentIndex(3); // Name
        sortDir->setCurrentIndex(1); // Ascending
        QApplication::processEvents();
        nameFirst = grid->item(0)->toolTip();
        sortBox->setCurrentIndex(0); // None
        QApplication::processEvents();
        noneFirst = grid->item(0)->toolTip();
        // 0.9.4.147: returning to None after a sorted view must restore the
        // loaded/scan order, not the last sorted order.
        sortBox->setCurrentIndex(3);
        QApplication::processEvents();
        sortBox->setCurrentIndex(0);
        QApplication::processEvents();
        check(!noneFirst.isEmpty() && grid->count() > 0 && grid->item(0)->toolTip() == noneFirst,
              "None returns to the loaded order after a sorted view");
        sortBox->setCurrentIndex(3);
        sortDir->setCurrentIndex(1);
        QApplication::processEvents();
    }
    // 0.9.4.142 probe (field report): pressing Search after Load must keep the
    // loaded group thumbnails, the selected group and the right file preview.
    {
        grid->setCurrentRow(0);
        QApplication::processEvents();
        for (int i = 0; i < 100; ++i) {
            w.testThumbCatchUp();
            QApplication::processEvents();
            QThread::msleep(30);
            if (grid->count() > 0 && !grid->item(0)->icon().isNull() && w.testPreviewHasPixmap()) break;
        }
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        if (fgrid && fgrid->count() > 0) { fgrid->setCurrentRow(0); QApplication::processEvents(); }
        const int selBefore = w.testCurrentGroupIndex();
        const bool iconBefore = grid->count() > 0 && !grid->item(0)->icon().isNull();
        const bool previewBefore = w.testPreviewHasPixmap();
        std::cout << "  [info] pre-rescan sel=" << selBefore << " icon=" << iconBefore
                  << " preview=" << previewBefore << "\n";
        scan->click();
        QApplication::processEvents();
        check(sortBox && sortBox->currentIndex() == 0, "scan start locks the sort to None");
        check(!noneFirst.isEmpty() && grid->count() > 0 && grid->item(0)->toolTip() == noneFirst,
              "scan start applies the None order");
        check(w.testCurrentGroupIndex() == selBefore, "scan start keeps the selected group");
        check((grid->count() > 0 && !grid->item(0)->icon().isNull()) == iconBefore,
              "scan start keeps group thumbnails");
        check(w.testPreviewHasPixmap() == previewBefore, "scan start keeps the file preview");
        pumpUntil([&] { return scan->isEnabled(); }, 240000, "unchanged rescan finished");
        QApplication::processEvents();
        check(sortBox && sortBox->currentIndex() == 3, "scan end restores the pre-scan sort");
        check(!nameFirst.isEmpty() && grid->count() > 0 && grid->item(0)->toolTip() == nameFirst,
              "scan end applies the restored sort order");
        if (sortBox) { sortBox->setCurrentIndex(0); QApplication::processEvents(); }
        std::cout << "  [info] post-rescan sel=" << w.testCurrentGroupIndex()
                  << " preview=" << w.testPreviewHasPixmap() << "\n";
        check(w.testCurrentGroupIndex() == selBefore, "unchanged rescan keeps the selected group");
        check(grid->count() > 0 && !grid->item(0)->icon().isNull(),
              "unchanged rescan keeps group thumbnails");
        check(w.testPreviewHasPixmap(), "unchanged rescan keeps the file preview");
        // Let the post-scan stream settle, so later phases start from an idle
        // list (the rebuild counter checks below assume no pending data).
        for (int i = 0; i < 20; ++i) { w.testUiTick(); QApplication::processEvents(); QThread::msleep(30); }
    }
    f0 = w.testFullRebuildCount(); // 0.9.4.142: baseline after the unchanged rescan

    // Phase 1b: selecting a visible group after scrolling must not move the
    // list. User-reported defect: scroll down, click a row, the list jumps to
    // the top. This pins that contract for the grid.
    {
        grid->scrollToBottom();
        grid->doItemsLayout();
        QApplication::processEvents();
        auto* bar = grid->verticalScrollBar();
        const int before = bar ? bar->value() : -1;
        const QPoint mid(grid->viewport()->width() / 2, grid->viewport()->height() / 2);
        if (auto* it = grid->itemAt(mid)) grid->setCurrentItem(it);
        QApplication::processEvents();
        std::cout << "  [info] select-scroll before=" << before
                  << " after=" << (bar ? bar->value() : -1) << "\n";
        check(bar && bar->value() == before, "clicking a visible group keeps the scroll position");
    }

    // Phase 2: thumbnail catch-up ticks rebuild nothing but fill icons.
    // P3 async model: catch-up requests misses, arrivals paint via
    // onThumbReady (queued through the event loop the ticks pump).
    grid->scrollToBottom();
    grid->doItemsLayout(); // Batched layout finishes asynchronously; force it so itemAt works
    QApplication::processEvents();
    const int topBefore = topGroupIndex(grid);
    auto* bar = grid->verticalScrollBar();
    const int barBefore = bar ? bar->value() : -1;
    const int curBefore = grid->currentRow();
    auto* itemBefore = grid->currentItem();
    check(topBefore >= 0, "bottom scroll shows a real top item");
    // Deterministic repaint: drop the memory cache so catch-up ticks
    // re-request through the backend and arrivals repaint (async model).
    w.testDropThumbCache();
    QApplication::processEvents();
    const qulonglong p0 = w.testThumbPaintedCount();
    for (int i = 0; i < 6; ++i) { w.testUiTick(); QApplication::processEvents(); }
    check(w.testFullRebuildCount() == f0, "6 catch-up ticks: zero full rebuilds");
    check(w.testThumbPaintedCount() > p0, "6 catch-up ticks: thumbnails painted on arrival");
    check(topGroupIndex(grid) == topBefore, "viewport top identity preserved");
    if (bar) check(bar->value() == barBefore, "scrollbar value preserved");
    check(grid->currentRow() == curBefore, "selection row preserved");
    check(grid->currentItem() == itemBefore, "selection widget identity preserved (no recreate)");

    // Phase 2b: repeated catch-up before backend arrivals must not duplicate
    // thumbnail work. The second tick revisits the same visible misses while
    // the first tick's requests are still in flight.
    w.testDropThumbCache();
    w.testUiTick();
    const qulonglong pending1 = w.testThumbPendingCount();
    w.testUiTick();
    check(w.testThumbPendingCount() == pending1, "repeat catch-up tick: no duplicate thumbnail requests");
    QApplication::processEvents();

    // Phase 3: scrollbar drag freezes rebuilds mid-gesture (starved state).
    const qulonglong f1 = w.testFullRebuildCount();
    if (bar) {
        // Settle to the held position before arming the synthetic press: a
        // pending coalesced layout may still adjust geometry once, but after
        // the press every tick must leave the dragged position alone.
        bar->setValue(bar->maximum() / 2);
        QApplication::processEvents();
        const int heldValue = bar->value();
        bar->sliderPressed(); // same handler as a real drag press (public signal)
        QApplication::processEvents();
        for (int i = 0; i < 3; ++i) { w.testUiTick(); QApplication::processEvents(); }
        check(w.testFullRebuildCount() == f1, "ticks during slider press: zero full rebuilds");
        check(bar->value() == heldValue, "dragged position kept during ticks");
        bar->sliderReleased(); // starts the short post-release cooldown
        QApplication::processEvents();
    } else {
        std::cout << "  [info] no scrollbar (all fits); drag phase skipped\n";
        ++gChecks;
    }

    // Phase 4: End key keeps the grid at the bottom across ticks.
    // Start from the top so the End event itself must do the moving.
    {
        grid->setCurrentRow(0);
        QApplication::processEvents();
        QKeyEvent endEv(QEvent::KeyPress, Qt::Key_End, Qt::NoModifier);
        QApplication::sendEvent(grid, &endEv);
        QApplication::processEvents();
        check(grid->currentRow() == grid->count() - 1, "End moves to the last row");
        auto* lastItem = grid->currentItem();
        const int barMax = bar ? bar->maximum() : 0;
        if (bar) check(bar->value() == barMax, "End scrolls to the maximum");
        for (int i = 0; i < 3; ++i) { w.testUiTick(); QApplication::processEvents(); }
        check(grid->currentItem() == lastItem, "End position survives ticks (same widget)");
        if (bar) check(bar->value() == barMax, "End scrollbar stays at maximum");
        check(w.testFullRebuildCount() == f1, "End-phase ticks: zero full rebuilds");
    }

    // Phase 5: tree view — same stability contract as the grid.
    viewBox->setCurrentIndex(4); // tree/details mode (0.9.4.206 index)
    QApplication::processEvents();
    const qulonglong f2 = w.testFullRebuildCount();
    tree->scrollToBottom();
    QApplication::processEvents();
    auto* treeBar = tree->verticalScrollBar();
    const int treeTop = topGroupIndex(tree);
    const int treeBarBefore = treeBar ? treeBar->value() : -1;
    auto* treeCur = tree->currentItem();
    check(treeTop >= 0, "tree bottom scroll shows a real top item");
    for (int i = 0; i < 4; ++i) { w.testUiTick(); QApplication::processEvents(); }
    check(topGroupIndex(tree) == treeTop, "tree viewport top preserved");
    if (treeBar) check(treeBar->value() == treeBarBefore, "tree scrollbar preserved");
    check(tree->currentItem() == treeCur, "tree selection widget preserved");
    // View switch itself refills once (legitimate structural change); the
    // catch-up ticks after it must not.
    check(w.testFullRebuildCount() <= f2 + 1, "at most the view-switch refill, no tick rebuilds");

    // Phase 6 (0.9.4.94): a deep full rebuild keeps the scroll position.
    // Batched grids used to restore against a still-small maximum, clamping a
    // deep offset toward the top ("past a depth, jumps to the top"). The
    // rebuild now lays out synchronously before restoring.
    {
        // Settle to a converged bottom first: the Batched maximum can still
        // grow right after scrollToBottom, leaving the value behind. Repeat
        // until the value matches the maximum.
        auto* gbar = grid->verticalScrollBar();
        for (int i = 0; i < 30 && gbar && gbar->value() != gbar->maximum(); ++i) {
            grid->scrollToBottom();
            grid->doItemsLayout();
            QApplication::processEvents();
        }
        const int deepMax = gbar ? gbar->maximum() : 0;
        const int deepVal = gbar ? gbar->value() : -1;
        std::cout << "  [info] deep-rebuild max=" << deepMax << " value=" << deepVal << "\n";
        check(gbar && deepMax > 0 && deepVal == deepMax, "deep scroll settled at a nonzero maximum");
        const qulonglong f6 = w.testFullRebuildCount();
        QMetaObject::invokeMethod(&w, "groupSearchChanged", Q_ARG(QString, QString()));
        // Let any post-rebuild batching settle WITHOUT touching the scrollbar:
        // layout growth must never move the restored value by itself.
        for (int i = 0; i < 10; ++i) QApplication::processEvents();
        check(w.testFullRebuildCount() == f6 + 1, "filter refresh ran one full rebuild");
        const int maxAfter = gbar ? gbar->maximum() : -1;
        const int valAfter = gbar ? gbar->value() : -1;
        std::cout << "  [info] after rebuild max=" << maxAfter << " value=" << valAfter << "\n";
        check(gbar && maxAfter > 0 && valAfter == maxAfter, "deep full rebuild stays at the bottom");
    }

    // Phase 7 (0.9.4.94): same-group right-pane refills keep the file scroll.
    // refreshFileViews() recreated every row with no restore, so any refill
    // (finish, streaming, zoom) threw the file list back to the top.
    {
        auto* fileGrid = w.findChild<QListWidget*>("fileGrid");
        check(fileGrid != nullptr, "right file grid found");
        if (fileGrid) {
            QMetaObject::invokeMethod(&w, "setViewMode", Q_ARG(int, 0)); // right grid mode
            QApplication::processEvents();
            // 0.9.4.136: the preview-size gauge is active only in icon-grid view.
            auto* zoomSlider = w.findChild<QSlider*>("zoomSlider");
            check(zoomSlider != nullptr && zoomSlider->isEnabled(), "zoom slider enabled in grid view");
            // 0.9.4.137: the gauge snaps to 0.05 x 128 (6.4 px) steps, so
            // 116 -> 115 px and 129 -> 128 px (the 1.0 reference), and the
            // file grid follows the snapped size.
            if (zoomSlider) {
                zoomSlider->setValue(116);
                QApplication::processEvents();
                check(zoomSlider->value() == 115 && fileGrid->iconSize().width() == 115,
                      "zoom slider snaps 116 -> 115 px");
                zoomSlider->setValue(129);
                QApplication::processEvents();
                check(zoomSlider->value() == 128 && fileGrid->iconSize().width() == 128,
                      "zoom slider snaps 129 -> 128 px (1.0)");
            }
            if (auto* first = grid->item(0)) grid->setCurrentItem(first);
            QApplication::processEvents();
            std::cout << "  [info] fileGrid items=" << fileGrid->count() << "\n";
            check(fileGrid->count() == 2, "selected group shows its two files");
            w.resize(300, 160);
            QApplication::processEvents();
            QMetaObject::invokeMethod(&w, "zoomChanged", Q_ARG(int, 256));
            QApplication::processEvents();
            auto* fbar = fileGrid->verticalScrollBar();
            const int fmax = fbar ? fbar->maximum() : 0;
            std::cout << "  [info] fileGrid max=" << fmax << "\n";
            check(fbar && fmax > 0, "zoomed file grid overflows (scrollable)");
            fileGrid->scrollToBottom();
            fileGrid->doItemsLayout();
            QApplication::processEvents();
            const int fbefore = fbar ? fbar->value() : -1;
            check(fbefore == fmax, "file grid at bottom before refill");
            QMetaObject::invokeMethod(&w, "zoomChanged", Q_ARG(int, 256));
            QApplication::processEvents();
            const int fafter = fbar ? fbar->value() : -1;
            std::cout << "  [info] fileGrid before=" << fbefore << " after=" << fafter << "\n";
            check(fafter == fmax, "same-group refill keeps the file scroll");
            // 0.9.4.138: the cell width follows the preview size (all text
            // lines are fitted to the icon width), so shrinking the preview
            // yields narrower cells and therefore more columns per row.
            QMetaObject::invokeMethod(&w, "zoomChanged", Q_ARG(int, 256));
            QApplication::processEvents();
            fileGrid->doItemsLayout();
            QApplication::processEvents();
            const int cellWide = fileGrid->visualItemRect(fileGrid->item(0)).width();
            QMetaObject::invokeMethod(&w, "zoomChanged", Q_ARG(int, 64));
            QApplication::processEvents();
            fileGrid->doItemsLayout();
            QApplication::processEvents();
            const int cellNarrow = fileGrid->visualItemRect(fileGrid->item(0)).width();
            std::cout << "  [info] file cell wide=" << cellWide << " narrow=" << cellNarrow << "\n";
            check(cellWide > cellNarrow, "file cell width follows the preview size");
        }
    }

    // Phase 8 (0.9.4.94): scanFinished skips the duplicate finish rebuild.
    // onResults already rebuilt everything for the same scan; repeating it in
    // scanFinished doubled the worst-case "writing report" stall with no new
    // data. Cancelled scans never pass through onResults and still rebuild.
    {
        const qulonglong f8 = w.testFullRebuildCount();
        QVector<BackendFile> noFiles;
        QStringList noRows;
        QMetaObject::invokeMethod(&w, "onResults",
            Q_ARG(QVector<BackendFile>, noFiles), Q_ARG(QStringList, noRows));
        QApplication::processEvents();
        check(w.testFullRebuildCount() == f8 + 1, "synthetic onResults rebuilt once");
        QMetaObject::invokeMethod(&w, "scanFinished",
            Q_ARG(QString, QStringLiteral("Scan complete: 0 files, 0 analyzed, 0 candidates, 0 groups|0|0|0|0|0")));
        QApplication::processEvents();
        check(w.testFullRebuildCount() == f8 + 1, "completed scanFinished adds no second rebuild");
        QMetaObject::invokeMethod(&w, "scanFinished",
            Q_ARG(QString, QStringLiteral("CANCELLED|10|5")));
        QApplication::processEvents();
        check(w.testFullRebuildCount() == f8 + 2, "cancelled scanFinished still rebuilds");
    }

    // Phase 9 (0.9.4.94): a damaged detailed-log record reports instead of
    // vanishing. The parse failure used to return silently (no dialog, no
    // message), which reads as "log generation never completes".
    {
        auto* status = w.findChild<QLabel*>("statusMsg");
        check(status != nullptr, "status message label found");
        QMetaObject::invokeMethod(&w, "showDetailedLogDialog",
            Q_ARG(QString, QStringLiteral("{damaged record")));
        QApplication::processEvents();
        const QString shown = status ? status->text() : QString();
        const bool msgOk = shown == trStr(UiLang::En, "detailLogParseFail") ||
                           shown == trStr(UiLang::Ko, "detailLogParseFail");
        std::cout << "  [info] parse-fail status=" << shown.toStdString() << "\n";
        check(msgOk, "damaged record shows a failure message, no silent return");
        check(QApplication::activeModalWidget() == nullptr, "no dialog opened for a damaged record");
    }

    // Phase 10 (0.9.4.95): the summary panel shows pair-verify totals.
    // total = candidates, verified = confirmed duplicate pairs
    // (result-oriented, per user decision), read from the same telemetry
    // record as the dialog — never dependent on opening or saving it.
    {
        auto* verifyVal = w.findChild<QLabel*>("sumValVerify");
        check(verifyVal != nullptr, "summary pair-verify value label found");
        const std::string tj = w.telemetryJsonForTest();
        check(!tj.empty(), "telemetry record available for the summary");
        if (verifyVal && !tj.empty()) {
            const QJsonDocument tdoc = QJsonDocument::fromJson(QByteArray::fromStdString(tj));
            const QJsonObject tobj = tdoc.object();
            const QJsonObject tmat = tobj["matches"].toObject();
            const qulonglong tc = (qulonglong)tmat["candidates"].toDouble();
            const qulonglong tp = (qulonglong)tmat["pairs"].toDouble();
            const QString expect = QString("%1 / %2").arg(tc).arg(tp);
            std::cout << "  [info] summary verify=" << verifyVal->text().toStdString()
                      << " expected=" << expect.toStdString() << "\n";
            check(tc > 0 && verifyVal->text() == expect, "summary shows total/confirmed pair counts");
        }
    }

    // Phase 11 (0.9.4.97): a fresh session's Load paints thumbnails.
    // Regression: the right file grid never painted on arrival (it healed
    // only on the next manual selection), so a Load with no clicks following
    // kept placeholders forever; requests at an unset iconSize burned backend
    // decodes for art that can never paint. Second MainWindow on the same
    // settings/index, no scan: drive loadIndex, pump catch-up ticks.
    {
        MainWindow w2;
        w2.show();
        QApplication::processEvents();
        auto* folder2 = w2.findChild<QLineEdit*>("folder");
        check(folder2 != nullptr, "second window folder field found");
        if (folder2) {
            // Deterministic grid view (not the inherited details mode).
            QMetaObject::invokeMethod(&w2, "groupViewChanged", Q_ARG(int, 0));
            QApplication::processEvents();
            folder2->setText(QString::fromStdString((d / "media").string()));
            QApplication::processEvents();
            const qulonglong phase11P0 = w2.testThumbPaintedCount();
            std::cout << "PHASE11-LOAD-START" << std::endl;
            QMetaObject::invokeMethod(&w2, "loadIndex");
            QApplication::processEvents();
            auto* g2 = w2.findChild<QListWidget*>("imgGrid");
            // 0.9.4.115: the Load answer is asynchronous now (the work runs on
            // a worker thread so the backend's IPC event thread never blocks);
            // wait boundedly for the stored groups to arrive.
            QElapsedTimer loadWait;
            loadWait.start();
            while ((!g2 || g2->count() < 80) && loadWait.elapsed() < 15000) {
                QApplication::processEvents();
                QThread::msleep(50);
            }
            std::cout << "  [info] load grid items=" << (g2 ? g2->count() : -1)
                      << " rebuilds=" << w2.testFullRebuildCount()
                      << " pendingRightAfterLoad=" << w2.testThumbPendingCount() << "\n";
            check(g2 && g2->count() >= 80, "load lists the stored groups");
            for (int i = 0; i < 12; ++i) {
                w2.testUiTick();
                QApplication::processEvents();
                QThread::msleep(100);
            }
            const qulonglong painted = w2.testThumbPaintedCount() - phase11P0;
            const qulonglong pending = w2.testThumbPendingCount();
            std::cout << "  [info] load final painted=" << painted
                      << " pending=" << pending << "\n";
            check(painted > 0 && pending == 0, "fresh-session Load paints thumbnails");
            // Right pane: selecting a group must show real art, not
            // placeholders (offscreen placeholders are null icons).
            auto* fileGrid2 = w2.findChild<QListWidget*>("fileGrid");
            check(fileGrid2 != nullptr, "second window file grid found");
            if (fileGrid2 && g2 && g2->count() > 0) {
                if (auto* first = g2->item(0)) g2->setCurrentItem(first);
                for (int i = 0; i < 8; ++i) {
                    w2.testUiTick();
                    QApplication::processEvents();
                    QThread::msleep(100);
                }
                std::cout << "  [info] fileGrid items=" << fileGrid2->count() << "\n";
                check(fileGrid2->count() == 2, "selected group shows its two files");
                bool artShown = false;
                for (int r = 0; r < fileGrid2->count(); ++r) {
                    if (!fileGrid2->item(r)->icon().isNull()) { artShown = true; break; }
                }
                check(artShown, "right pane shows decoded art after Load");
            }
        }
    }

    // Phase 12 (0.9.4.99): group checkbox marks every file except the
    // reference image, and check/uncheck-then-select keeps detail info.
    // Regression: refreshDetail() orphaned empty QFormLayout rows, pushing
    // live rows out of view after repeated cycles.
    {
        auto* mgrid = w.findChild<QListWidget*>("imgGrid");
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        check(mgrid && fgrid && mgrid->count() > 0, "group and file panes ready");
        if (mgrid && fgrid && mgrid->count() > 0) {
            if (auto* first = mgrid->item(0)) mgrid->setCurrentItem(first);
            QApplication::processEvents();
            auto* grow = mgrid->item(0);
            const QString refPath = grow->toolTip(); // representative (paths[0])
            grow->setCheckState(Qt::Checked);
            QApplication::processEvents();
            QStringList marked = w.testMarkedPaths();
            check(!marked.contains(refPath), "group check skips the reference image");
            // All group files except the reference are marked: the right pane
            // was refreshed by setGroupMarked itself, so compare directly.
            QSet<QString> fileSet;
            for (int r = 0; r < fgrid->count(); ++r)
                fileSet.insert(fgrid->item(r)->data(Qt::UserRole).toString());
            check(fileSet.size() >= 2, "group holds at least two files");
            check(marked.size() == fileSet.size() - 1, "group check marks all but one file");
            {
                QSet<QString> markedSet(marked.begin(), marked.end());
                check(markedSet == fileSet - QSet<QString>({refPath}),
                    "marked set is exactly the non-reference files");
            }
            check(grow->checkState() == Qt::Checked, "group box stays checked when all non-ref marked");
            grow->setCheckState(Qt::Unchecked);
            QApplication::processEvents();
            check(w.testMarkedPaths().isEmpty(), "group uncheck clears all marks");
            check(grow->checkState() == Qt::Unchecked, "group box returns to unchecked");
            // The reported defect: after this cycle, selecting a file must
            // still show its path/name/size in the detail pane.
            if (fgrid->count() > 0) {
                if (auto* f = fgrid->item(0)) fgrid->setCurrentItem(f);
                QApplication::processEvents();
            }
            const QString shown = w.testDetailFileName();
            const QString expect = fgrid->count() > 0
                ? QFileInfo(fgrid->item(0)->data(Qt::UserRole).toString()).fileName()
                : QString();
            std::cout << "  [info] detail shows=" << shown.toStdString()
                      << " expected=" << expect.toStdString()
                      << " installed=" << w.testDetailInstalled() << "\n";
            check(!expect.isEmpty() && shown == expect, "detail info survives check/uncheck/select");
            check(w.testDetailInstalled(), "detail form stays installed on its container");
            // Multi-cycle stress (user flow repeats select+check actions):
            // detail content and form row count must stay bounded.
            for (int cyc = 0; cyc < 30; ++cyc) {
                grow->setCheckState(Qt::Checked);
                QApplication::processEvents();
                grow->setCheckState(Qt::Unchecked);
                QApplication::processEvents();
                if (auto* f = fgrid->item(cyc % fgrid->count())) fgrid->setCurrentItem(f);
                QApplication::processEvents();
            }
            const QString shownN = w.testDetailFileName();
            const int rowsN = w.testDetailRowCount();
            std::cout << "  [info] after 30 cycles detail=" << shownN.toStdString()
                      << " rows=" << rowsN << "\n";
            check(rowsN >= 0 && rowsN < 30, "detail form rows stay bounded");
            check(!shownN.isEmpty() && shownN != QStringLiteral("-"), "detail survives repeated cycles");
        }
    }

    // Phase 13 (0.9.4.99x): right-pane file checkbox toggles, then
    // select — the detail pane must still show path/name/size.
    {
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        if (fgrid && fgrid->count() > 1) {
            auto* phase13Item0 = fgrid->item(0);
            phase13Item0->setCheckState(Qt::Checked);
            QApplication::processEvents();
            phase13Item0->setCheckState(Qt::Unchecked);
            QApplication::processEvents();
            if (auto* phase13Item1 = fgrid->item(1)) fgrid->setCurrentItem(phase13Item1);
            QApplication::processEvents();
            const QString shown = w.testDetailFileName();
            const QString expect = QFileInfo(fgrid->item(1)->data(Qt::UserRole).toString()).fileName();
            std::cout << "  [info] rightcheck detail shows=" << shown.toStdString()
                      << " expected=" << expect.toStdString() << "\n";
            check(!expect.isEmpty() && shown == expect, "detail survives file check/uncheck/select");
        }
    }

    // Phase 14 (0.9.4.99x): same check/uncheck/select cycle in
    // details/tree mode (middle tree + right list widgets).
    {
        auto* phase14ViewBox = w.findChild<QComboBox*>("viewBox");
        auto* mtree = w.findChild<QTreeWidget*>("imgTree");
        auto* rlist = w.findChild<QTreeWidget*>("fileList");
        if (phase14ViewBox && mtree && rlist && mtree->topLevelItemCount() > 0) {
            phase14ViewBox->setCurrentIndex(4); // tree/details mode (0.9.4.206 index)
            QApplication::processEvents();
            if (auto* t0 = mtree->topLevelItem(0)) mtree->setCurrentItem(t0);
            QApplication::processEvents();
            auto* grow = mtree->topLevelItem(0);
            grow->setCheckState(0, Qt::Checked);
            QApplication::processEvents();
            grow->setCheckState(0, Qt::Unchecked);
            QApplication::processEvents();
            QMetaObject::invokeMethod(&w, "setViewMode", Q_ARG(int, 1)); // right list
            QApplication::processEvents();
            // 0.9.4.136: list view disables (and grays) the preview-size gauge.
            auto* zoomSliderList = w.findChild<QSlider*>("zoomSlider");
            check(zoomSliderList != nullptr && !zoomSliderList->isEnabled(),
                  "zoom slider disabled in list view");
            if (rlist->topLevelItemCount() > 0) {
                if (auto* f = rlist->topLevelItem(0)) rlist->setCurrentItem(f);
                QApplication::processEvents();
            }
            const QString shown = w.testDetailFileName();
            const QString expect = rlist->topLevelItemCount() > 0
                ? QFileInfo(rlist->topLevelItem(0)->data(1, Qt::UserRole).toString()).fileName()
                : QString();
            std::cout << "  [info] tree-mode detail shows=" << shown.toStdString()
                      << " expected=" << expect.toStdString() << "\n";
            check(!expect.isEmpty() && shown == expect, "tree-mode detail survives check/uncheck/select");
        }
    }

    // Phase 15 (0.9.4.101): open-path selection (double-click) syncs detail
    // without any view selection change. fileActivated used to set
    // currentFile_ with no refreshDetail, leaving stale "-" rows while a
    // later thumbnail arrival painted the preview (blank text + live art).
    {
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        if (fgrid && fgrid->count() > 0) {
            const QString p = fgrid->item(0)->data(Qt::UserRole).toString();
            QMetaObject::invokeMethod(&w, "showFileDetails", Q_ARG(QString, p));
            QApplication::processEvents();
            const QString shown = w.testDetailFileName();
            const QString expect = QFileInfo(p).fileName();
            std::cout << "  [info] open-path detail shows=" << shown.toStdString()
                      << " expected=" << expect.toStdString() << "\n";
            check(!expect.isEmpty() && shown == expect, "open-path selection shows file detail");
        } else {
            std::cout << "  [info] no file grid items; phase skipped\n";
            ++gChecks;
        }
    }

    // Phase 16 (0.9.4.103): file actions prioritize checked files; the file
    // bar reads open/reveal/separator/copy/cut/paste/move/recycle.
    {
        auto* mgrid = w.findChild<QListWidget*>("imgGrid");
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        auto* fbar = w.findChild<QToolBar*>("fileBar");
        check(fbar != nullptr, "file action bar found");
        if (fbar) {
            const auto acts = fbar->actions();
            check(acts.size() == 8, "file bar holds 8 entries");
            check(acts.size() == 8 && acts[2]->isSeparator(), "separator sits between reveal and copy");
        }
        if (mgrid && fgrid && mgrid->count() > 0) {
            if (auto* first = mgrid->item(0)) mgrid->setCurrentItem(first);
            QApplication::processEvents();
            auto* grow = mgrid->item(0);
            const QString refPath = grow->toolTip();
            grow->setCheckState(Qt::Checked);
            QApplication::processEvents();
            QSet<QString> fileSet;
            for (int r = 0; r < fgrid->count(); ++r)
                fileSet.insert(fgrid->item(r)->data(Qt::UserRole).toString());
            // Named list: begin()/end() must come from ONE object. Calling
            // w.testActionFiles() twice (once per iterator) yields iterators
            // from two distinct temporaries — out-of-bounds reads (0xC0000005,
            // proven in-test). Never chain iterators off two temporaries.
            const QStringList actList = w.testActionFiles();
            QSet<QString> got(actList.begin(), actList.end());
            std::cout << "  [info] action files=" << got.size()
                      << " group files=" << fileSet.size() << "\n";
            check(fileSet.size() >= 2 && got == fileSet - QSet<QString>({refPath}),
                "checked files (minus reference) are the action target");
            grow->setCheckState(Qt::Unchecked);
            QApplication::processEvents();
            if (fgrid->count() > 0) {
                if (auto* f = fgrid->item(0)) fgrid->setCurrentItem(f);
                QApplication::processEvents();
            }
            const QStringList fallback = w.testActionFiles();
            const QString single = fgrid->count() > 0
                ? fgrid->item(0)->data(Qt::UserRole).toString() : QString();
            check(!single.isEmpty() && fallback.size() == 1 && fallback[0] == single,
                "no checks falls back to the highlighted file");
        }
    }

    // Phase 17 (0.9.4.105, D): a bulk middle-list refill must not issue one
    // backend thumbnail request per row. Regression: the full rebuild asked
    // for art of every row (thousands), overflowed the capped pending map and
    // dropped in-flight answers as "unknown" — permanent placeholder blanks
    // exactly where the user had scrolled. Only the visible viewport may be
    // requested (bulk fills serve cache hits/placeholders only).
    {
        auto* phase17Grid = w.findChild<QListWidget*>("imgGrid");
        check(phase17Grid != nullptr, "group grid found for bulk-fill phase");
        if (phase17Grid) {
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 0));
            QApplication::processEvents();
            w.testDropThumbCache();
            w.testRefreshGroupList();
            const qulonglong pending = w.testThumbPendingCount();
            std::cout << "  [info] bulk refill pending=" << pending
                      << " items=" << phase17Grid->count() << "\n";
            check(pending > 0, "rebuild asks for the visible viewport");
            check(pending < (qulonglong)phase17Grid->count(),
                  "bulk rebuild requests only visible rows (no storm)");
            // The visible requests paint on arrival; nothing stays stuck.
            const qulonglong phase17P0 = w.testThumbPaintedCount();
            for (int i = 0; i < 6; ++i) { w.testUiTick(); QApplication::processEvents(); QThread::msleep(30); }
            check(w.testThumbPaintedCount() > phase17P0, "visible rows fill after the bulk refill");
        }
    }

    // Phase 18 (0.9.4.105): selecting a file must issue exactly one metadata
    // request. Regression: a duration-less answer (any image) made the next
    // refreshDetail ask again — an endless request/rebuild ping-pong whose
    // widget churn blanked the detail text.
    {
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        if (fgrid && fgrid->count() > 0) {
            fgrid->setCurrentItem(nullptr);
            QApplication::processEvents();
            if (auto* f = fgrid->item(0)) fgrid->setCurrentItem(f);
            for (int i = 0; i < 6; ++i) { w.testUiTick(); QApplication::processEvents(); QThread::msleep(30); }
            const qulonglong m1 = w.testFileMetaRequestCount();
            for (int i = 0; i < 6; ++i) { w.testUiTick(); QApplication::processEvents(); QThread::msleep(30); }
            const qulonglong m2 = w.testFileMetaRequestCount();
            std::cout << "  [info] fileMeta requests settle m1=" << m1 << " m2=" << m2 << "\n";
            check(m2 == m1, "detail selection: metadata requests settle (no ping-pong)");
            check(w.testDetailInstalled(), "detail form still installed after selection");
            const QString shown = w.testDetailFileName();
            check(!shown.isEmpty() && shown != QStringLiteral("-"),
                  "detail text present and stable after selection");
        } else {
            std::cout << "  [info] no file grid items; metadata phase skipped\n";
            ++gChecks;
        }
    }

    // Phase 19 (0.9.4.106): byte-identical pairs carry the "identical content"
    // badge flag (bit 1), so a displayed 100.0% is no longer ambiguous. The
    // test fixtures are deterministic copies, so every group member qualifies.
    {
        auto* fgrid = w.findChild<QListWidget*>("fileGrid");
        if (fgrid && fgrid->count() > 0) {
            const QString p = fgrid->item(0)->data(Qt::UserRole).toString();
            const int flag = w.testContentFlag(p);
            std::cout << "  [info] contentFlag(" << QFileInfo(p).fileName().toStdString()
                      << ")=" << flag << "\n";
            check((flag & 1) != 0, "byte-identical test pair sets the identical-content badge");
            const QString shown = w.testDetailFileName();
            check(!shown.isEmpty() && shown != QStringLiteral("-"),
                  "detail text still present with the badge feature");
        } else {
            std::cout << "  [info] no file grid items; badge phase skipped\n";
            ++gChecks;
        }
    }

    // Phase 20 (0.9.4.108): the detailed-log summary opens with the matching-
    // verification mode and the scanned folder, both taken from the record
    // itself, so the user never has to annotate which of Stable/Fast/Auto
    // produced a run.
    {
        const std::string tj = w.telemetryJsonForTest();
        check(!tj.empty(), "telemetry record available for the summary header");
        if (!tj.empty()) {
            // The dialog is modal (exec()). Capture its text from inside the
            // event loop, then close it; the periodic modal-closer is paused so
            // it cannot close the dialog before the capture fires.
            closer.stop();
            QString captured;
            QTimer::singleShot(0, &w, [&]() {
                if (QWidget* modal = QApplication::activeModalWidget()) {
                    if (auto* tb = modal->findChild<QTextBrowser*>()) captured = tb->toPlainText();
                    modal->close();
                }
            });
            QMetaObject::invokeMethod(&w, "showDetailedLogDialog",
                                      Q_ARG(QString, QString::fromStdString(tj)));
            closer.start();
            QApplication::processEvents();
            const bool hasMode = captured.contains(trStr(UiLang::Ko, "summaryMode") + ":") ||
                                 captured.contains(trStr(UiLang::En, "summaryMode") + ":");
            const bool hasFolder = captured.contains(trStr(UiLang::Ko, "summaryFolder") + ":") ||
                                   captured.contains(trStr(UiLang::En, "summaryFolder") + ":");
            const bool modeShown = captured.contains(trStr(UiLang::Ko, "analyzeModeStable")) ||
                                   captured.contains(trStr(UiLang::En, "analyzeModeStable")) ||
                                   captured.contains(trStr(UiLang::Ko, "analyzeModeFast")) ||
                                   captured.contains(trStr(UiLang::En, "analyzeModeFast")) ||
                                   captured.contains(trStr(UiLang::Ko, "analyzeModeAuto")) ||
                                   captured.contains(trStr(UiLang::En, "analyzeModeAuto"));
            const QString folderStr = QString::fromStdString((d / "media").string());
            std::cout << "  [info] summary header mode=" << hasMode << " folder=" << hasFolder
                      << " modeValue=" << modeShown
                      << " folderPath=" << captured.contains(folderStr) << "\n";
            check(hasMode && modeShown, "summary shows the matching-verification mode");
            check(hasFolder && captured.contains(folderStr), "summary shows the scanned folder path");
        }
    }

    // Phase 20b (0.9.4.197): forced-recovered partial files are listed in the
    // detailed-log dialog when the telemetry record carries forcedPartialFiles.
    {
        const std::string tj = w.telemetryJsonForTest();
        QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(tj));
        QJsonObject root = doc.object();
        QJsonObject vids = root["videos"].toObject();
        QJsonArray forced;
        QJsonObject fo;
        fo[QStringLiteral("path")] = QStringLiteral("C:/media/forced-sample.mp4");
        forced.append(fo);
        vids[QStringLiteral("forcedPartialFiles")] = forced;
        root[QStringLiteral("videos")] = vids;
        doc.setObject(root);
        const QString injected = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
        closer.stop();
        QString captured;
        QTimer::singleShot(0, &w, [&]() {
            if (QWidget* modal = QApplication::activeModalWidget()) {
                if (auto* tb = modal->findChild<QTextBrowser*>()) captured = tb->toPlainText();
                modal->close();
            }
        });
        QMetaObject::invokeMethod(&w, "showDetailedLogDialog", Q_ARG(QString, injected));
        closer.start();
        QApplication::processEvents();
        const QString labelKo = trStr(UiLang::Ko, "detailLogForcedPartial");
        const QString labelEn = trStr(UiLang::En, "detailLogForcedPartial");
        check(captured.contains(QStringLiteral("forced-sample.mp4")) &&
              (captured.contains(labelKo) || captured.contains(labelEn)),
              "detailed-log report lists forced partial files");
    }

    // Phase 21 (0.9.4.109): a view-mode round trip with a WARM thumbnail cache
    // must still re-size every visible icon. The P3 migration made the
    // catch-up pump request-only; a cache hit produced no backend request and
    // therefore no arrival, so after XL -> L -> XL the items kept their 128px
    // pixmaps while the cells were recomputed — the 0.9.4.66 overlap ("art
    // paints outside its cell") re-opened for every warm-cache switch.
    {
        auto* phase21Grid = w.findChild<QListWidget*>("imgGrid");
        check(phase21Grid != nullptr && phase21Grid->count() > 0, "group grid ready for the warm-cache phase");
        if (phase21Grid && phase21Grid->count() > 0) {
            if (auto* first = phase21Grid->item(0)) phase21Grid->setCurrentItem(first); // anchor on group 1
            phase21Grid->scrollToTop();
            phase21Grid->doItemsLayout();
            QApplication::processEvents();
            const auto pump = [&](int n) {
                for (int i = 0; i < n; ++i) {
                    w.testThumbCatchUp();
                    QApplication::processEvents();
                    QThread::msleep(30);
                }
            };
            // Warm both sizes through the real async arrival path.
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 0)); // XL 200
            pump(8);
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 1)); // L 128
            pump(8);
            const QString rep = phase21Grid->item(0)->toolTip();
            const QIcon wantXL = w.testCachedThumb(rep, QSize(200, 200));
            const QIcon want128 = w.testCachedThumb(rep, QSize(128, 128));
            check(!wantXL.isNull() && !want128.isNull(), "both sizes cached after the warm visits");
            // Back to XL: the 200px pixmap must come from the warm cache even
            // though no backend request follows a cache hit.
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 0));
            pump(3);
            phase21Grid->scrollToTop();
            phase21Grid->doItemsLayout();
            QApplication::processEvents();
            pump(2);
            const bool xl = !wantXL.isNull() && phase21Grid->item(0)->icon().cacheKey() == wantXL.cacheKey();
            std::cout << "  [info] warm-cache XL icon restored=" << xl << "\n";
            check(xl, "warm-cache switch back to XL restores the cached 200px icon");
            // And back to L restores the 128px pixmap the same way.
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 1));
            pump(3);
            const bool l = !want128.isNull() && phase21Grid->item(0)->icon().cacheKey() == want128.cacheKey();
            std::cout << "  [info] warm-cache L icon restored=" << l << "\n";
            check(l, "warm-cache switch back to L restores the cached 128px icon");
        } else {
            ++gChecks;
        }
    }

    // Phase 22 (0.9.4.110): the wheel step must come back with the mode.
    // Qt's ListMode sets the vertical scrollbar's singleStep explicitly
    // (setSingleStep(1), scrolling in item units) and that public call latches
    // viewMayChangeSingleStep=false on the bar. The icon modes rely on the
    // view's automatic step (one cell per notch, pushed through
    // itemviewChangeSingleStep); once latched, the automatic update was
    // ignored, so after List -> XL the wheel kept stepping 1px * 3 lines —
    // "the wheel speed never returns". The fix re-enables the automatic step
    // (setSingleStep(-1)) before the mode-switch layout pass.
    {
        auto* phase22Grid = w.findChild<QListWidget*>("imgGrid");
        check(phase22Grid != nullptr && phase22Grid->count() > 0, "group grid ready for the wheel-step phase");
        if (phase22Grid && phase22Grid->count() > 0) {
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 0)); // XL 200
            QApplication::processEvents();
            const int xlStep = phase22Grid->verticalScrollBar()->singleStep();
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 3)); // List
            QApplication::processEvents();
            const int listStep = phase22Grid->verticalScrollBar()->singleStep();
            QMetaObject::invokeMethod(&w, "groupViewChanged", Q_ARG(int, 0)); // XL back
            QApplication::processEvents();
            const int backStep = phase22Grid->verticalScrollBar()->singleStep();
            std::cout << "  [info] wheel step xl=" << xlStep << " list=" << listStep
                      << " back=" << backStep << "\n";
            check(xlStep > 1, "XL wheel step is one cell, not one pixel");
            check(backStep == xlStep, "wheel step returns to the icon-mode value after List");
        } else {
            gChecks += 2;
        }
    }

    removeTestPath(d, ec);
    std::cout << "scroll_regression_selfcheck=" << (gOk ? "ok" : "FAILED")
              << " checks=" << gChecks << "\n";
    return gOk ? 0 : 1;
}




