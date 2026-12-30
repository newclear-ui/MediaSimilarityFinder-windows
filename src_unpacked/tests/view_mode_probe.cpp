// Bisect probe: which half of the Tiles -> Icons round-trip breaks grid items?
// Case GRID: setGridSize(320,76) then setGridSize(QSize()), no delegate calls.
// Case DELEGATE: setItemDelegate(custom) then setItemDelegate(nullptr), no grid calls.
// Exit 0 only if both round-trips keep items visible.
//
// View-mode transition regression (0.9.4.63 manual acceptance): switching the
// middle similar-group grid away from Extra Large (256 Icon) and back leaves
// images overlapped. The REAL path below drives MainWindow::groupViewChanged
// through the viewBox combo (the exact user action) on a real scan fixture
// with production grid settings, measuring visualItemRect geometry after the
// layout settles. No explicit doItemsLayout() calls: they would mask a
// layout that never completes on its own.
#include "mainwindow.h"
#include "test_support.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <climits>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <vector>
static void fill(QListWidget& grid) {
  grid.setViewMode(QListView::IconMode);
  grid.setResizeMode(QListView::Adjust);
  grid.setIconSize(QSize(128, 128));
  for (int i = 0; i < 3; ++i) {
    QPixmap pm(64, 64); pm.fill(Qt::red);
    grid.addItem(new QListWidgetItem(QIcon(pm), QString("group %1\n3 files").arg(i + 1)));
  }
  grid.show();
  QApplication::processEvents();
}
static QRect cell(QListWidget& grid) {
  QApplication::processEvents();
  return grid.visualItemRect(grid.item(0));
}

namespace {

int gChecks = 0;
bool gOk = true;

void check(bool cond, const char* what) {
    ++gChecks;
    if (!cond) { gOk = false; std::cerr << "  [FAIL] " << what << std::endl; }
    else       { std::cout << "  [ok] " << what << std::endl; }
}

// Seeded 8x8 black/white noise BMP (proven shape from
// ui_scroll_regression_test): identical seeds pair up, different seeds
// separate into their own groups.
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
            std::cerr << "  [FAIL] timeout: " << what << std::endl;
            gOk = false;
            ++gChecks;
            return;
        }
    }
    ++gChecks;
    std::cout << "  [ok] " << what << std::endl;
}

struct Snap {
    int count = 0;
    QSize iconSize;
    QSize gridSize;
    int spacing = 0;
    int viewMode = -1; // 0 ListMode, 1 IconMode
    int vMin = 0, vMax = 0;
    int vpW = 0, vpH = 0;
    std::vector<QRect> rects;
    int overlapPairs = 0; // pairs with positive-area intersection
    int minW = INT_MAX, minH = INT_MAX;
};

// Pumps the event loop until item 0's rect stops changing (Batched layout
// finishes on its own) or the budget runs out. Never calls doItemsLayout:
// a layout that only completes on manual nudges is itself the bug.
bool settle(QListWidget* grid, const char* tag) {
    QRect prev;
    int stable = 0;
    for (int i = 0; i < 60; ++i) {
        QApplication::processEvents();
        QThread::msleep(10);
        if (grid->count() < 1) continue;
        const QRect cur = grid->visualItemRect(grid->item(0));
        if (cur == prev) { if (++stable >= 3) return true; }
        else { stable = 0; prev = cur; }
    }
    std::cerr << "  [info] layout never settles after " << tag << std::endl;
    return false;
}

Snap snapshot(QListWidget* grid) {
    Snap s;
    QApplication::processEvents();
    s.count = grid->count();
    s.iconSize = grid->iconSize();
    s.gridSize = grid->gridSize();
    s.spacing = grid->spacing();
    s.viewMode = (int)grid->viewMode();
    if (auto* vb = grid->verticalScrollBar()) { s.vMin = vb->minimum(); s.vMax = vb->maximum(); }
    s.vpW = grid->viewport()->width(); s.vpH = grid->viewport()->height();
    for (int i = 0; i < s.count; ++i) {
        const QRect r = grid->visualItemRect(grid->item(i));
        s.rects.push_back(r);
        if (r.isValid()) { s.minW = std::min(s.minW, r.width()); s.minH = std::min(s.minH, r.height()); }
    }
    for (int i = 0; i < s.count; ++i)
        for (int j = i + 1; j < s.count; ++j) {
            const QRect inter = s.rects[i].intersected(s.rects[j]);
            if (!inter.isNull() && inter.width() > 0 && inter.height() > 0)
                ++s.overlapPairs;
        }
    return s;
}

void printSnap(const char* tag, const Snap& s) {
    std::cout << "  [info] " << tag << ": n=" << s.count
              << " icon=" << s.iconSize.width() << "x" << s.iconSize.height()
              << " grid=" << (s.gridSize.isEmpty() ? "auto" : (std::to_string(s.gridSize.width()) + "x" + std::to_string(s.gridSize.height())).c_str())
              << " view=" << (s.viewMode == 1 ? "icon" : "list")
              << " minRect=" << (s.minW == INT_MAX ? -1 : s.minW) << "x" << (s.minH == INT_MAX ? -1 : s.minH)
              << " overlap=" << s.overlapPairs << " vbar=[" << s.vMin << "," << s.vMax << "]"
              << " vp=" << s.vpW << "x" << s.vpH << "\n";
    for (size_t i = 0; i < s.rects.size() && i < 6; ++i)
        std::cout << "    item" << i << ": x=" << s.rects[i].x() << " y=" << s.rects[i].y()
                  << " w=" << s.rects[i].width() << " h=" << s.rects[i].height() << "\n";
}

// (sizeSane absolute thresholds removed: background ticks may legitimately
// change delivered thumbnails, so only convergence/count/overlap are stable
// signals. Absolute icon-size expectations live in the real-GUI checklist.)

} // namespace

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  int rc = 0;
  { // GRID-only round-trip
    QListWidget grid; fill(grid);
    const QRect r0 = cell(grid);
    grid.setGridSize(QSize(320, 76)); QApplication::processEvents();
    grid.setGridSize(QSize()); QApplication::processEvents();
    const QRect r1 = cell(grid);
    std::cerr << "GRID: base=" << r0.width() << "x" << r0.height()
              << " after=" << r1.width() << "x" << r1.height()
              << " valid=" << r1.isValid() << "\n";
    if (!r0.isValid() || !r1.isValid() || r1.height() <= 0) { std::cerr << "GRID BROKEN\n"; rc |= 1; }
  }
  { // DELEGATE-only round-trip (fixed: restore a real default instance, never nullptr)
    QListWidget grid; fill(grid);
    QStyledItemDelegate custom, plain;
    const QRect r0 = cell(grid);
    grid.setItemDelegate(&custom); QApplication::processEvents();
    grid.setItemDelegate(&plain); QApplication::processEvents();
    const QRect r1 = cell(grid);
    std::cerr << "DELEGATE: base=" << r0.width() << "x" << r0.height()
              << " after=" << r1.width() << "x" << r1.height()
              << " valid=" << r1.isValid() << "\n";
    if (!r0.isValid() || !r1.isValid() || r1.height() <= 0) { std::cerr << "DELEGATE BROKEN\n"; rc |= 2; }
  }

  // ---- REAL path: MainWindow + fixture scan, viewBox-driven transitions ----
  namespace fs = std::filesystem;
  std::error_code ec;
  const auto d = testWorkPath("msf_viewmode_probe");
  removeTestPath(d, ec);
  fs::create_directories(d / "media", ec);
  fs::create_directories(d / "settings", ec);
  for (int i = 0; i < 40; ++i) {
      bmp(d / "media" / ("g" + std::to_string(i) + "_a.bmp"), (unsigned)(i + 1));
      bmp(d / "media" / ("g" + std::to_string(i) + "_b.bmp"), (unsigned)(i + 1));
  }
  initAppSettings(QString::fromStdString((d / "settings").string()));
  QSettings().setValue("ui/lastFolder", QString::fromStdString((d / "media").string()));
  QSettings().sync();

  MainWindow w;
  std::cerr << "stage: constructed" << std::endl;
  w.show();
  QApplication::processEvents();
  std::cerr << "stage: shown" << std::endl;
  auto* grid = w.findChild<QListWidget*>("imgGrid");
  auto* viewBox = w.findChild<QComboBox*>("viewBox");
  auto* scan = w.findChild<QPushButton*>("scan");
  if (!grid || !viewBox || !scan) { std::cerr << "no grid/viewBox/scan\n"; return 16; }
  check(viewBox->count() == 6, "viewBox offers three photo sizes plus list/details/tiles");
  // End-of-scan benchmark summary dialog is modal: close it like the other
  // GUI tests do. Scoped to the scan phase only (never around dialog
  // driving; see the 0.9.4.64 closer race).
  QTimer scanCloser;
  scanCloser.setInterval(250);
  QObject::connect(&scanCloser, &QTimer::timeout, [&]() {
      if (QWidget* m = QApplication::activeModalWidget()) m->close();
  });
  scanCloser.start();
  scan->click();
  std::cerr << "stage: scan clicked" << std::endl;
  QApplication::processEvents();
  pumpUntil([&] { return scan->isEnabled(); }, 180000, "fixture scan finished");
  scanCloser.stop();
  std::cerr << "stage: scan done" << std::endl;
  // Deterministic geometry: stop the UI/monitor timers. Background ticks
  // would otherwise run catch-up asynchronously mid-measurement (replacing
  // icons and moving the layout under the probe). Everything below is
  // driven synchronously (direct calls + event pumps).
  for (auto* t : w.findChildren<QTimer*>()) t->stop();
  if (!gOk) return 17;
  {
      auto* tree = w.findChild<QTreeWidget*>("imgTree");
      std::cerr << "stage: tree=" << (tree ? tree->topLevelItemCount() : -1)
                << " grid=" << grid->count() << std::endl;
  }
  if (grid->count() < 2) { std::cerr << "need >=2 groups, got " << grid->count() << "\n"; return 18; }

  // Icon-driven geometry like the real GUI: production items carry 256px
  // thumbnails (fileThumb fails headless, leaving null icons and text-only
  // geometry that cannot overlap). Synthetic 256px pixmaps restore the size
  // class without changing any production path.
  {
      QPixmap pm(256, 256); pm.fill(Qt::darkGreen);
      for (int i = 0; i < grid->count(); ++i) grid->item(i)->setIcon(QIcon(pm));
  }
  // Scroll to the bottom first: Batched layout only computes visible items
  // plus a buffer, so stale geometry hides off-viewport. The real report
  // comes from a large scrolled list.
  grid->scrollToItem(grid->item(grid->count() - 1));
  QApplication::processEvents();

  // Baseline: fresh Extra Large (index 0) as the constructor left it.
  check(settle(grid, "baseline"), "baseline layout settles on its own");
  const Snap base = snapshot(grid);
  printSnap("base 256icon", base);
  if (grid->count() > 0) {
      auto* it0 = grid->item(0);
      std::cout << "  [info] item0 iconNull=" << it0->icon().isNull()
                << " iconSizes=" << (it0->icon().availableSizes().isEmpty() ? -1 : it0->icon().availableSizes().first().width())
                << " sizeHint=" << it0->sizeHint().width() << "x" << it0->sizeHint().height()
                << " fontH=" << grid->fontMetrics().height() << "\n";
  }
  check(base.count >= 2, "baseline has groups");
  check(base.overlapPairs == 0, "baseline has no overlap");
  // A forced layout pass can still catch Batched layout mid-flight, and a
  // coalesced singleShot pass can land between the two pumps - so one
  // re-snapshot is not proof of convergence. Under post-build load that
  // single comparison flakes (field: 0.9.4.118/0.9.4.121 runs). Repeat the
  // forced pass until two consecutive snapshots agree (bounded: a genuinely
  // oscillating layout still fails after 10 attempts).
  {
      Snap prev = base;
      Snap forced;
      bool same = false;
      for (int attempt = 0; attempt < 10 && !same; ++attempt) {
          grid->doItemsLayout();
          QApplication::processEvents();
          forced = snapshot(grid);
          same = (forced.rects.size() == prev.rects.size());
          for (size_t k = 0; same && k < forced.rects.size(); ++k)
              same = (forced.rects[k] == prev.rects[k]);
          prev = forced;
      }
      check(same, "baseline geometry converged");
  }

  const std::vector<std::pair<std::string, std::vector<int>>> scenarios = {
      {"200->list->200", {0, 3, 0}},
      {"200->list->128->list->200", {0, 3, 1, 3, 0}},
      {"200->128->200", {0, 1, 0}},
      {"200->64->200", {0, 2, 0}},
      {"200->tiles->200", {0, 5, 0}},
      {"200->list->tiles->200", {0, 3, 5, 0}},
      {"200->details->200", {0, 4, 0}},
  };
  // mode: 0 = settle between steps (patient user), 1 = rapid switching with
  // a single event pump between steps (fast clicking while Batched layout is
  // still in flight), 2 = catch-up-driven: prime non-null icons, then run
  // the REAL product catch-up (testThumbCatchUp) so thumbnail delivery goes
  // through production code including its layout guarantee. Direct setIcon
  // alone is deliberately never asserted: no production path sets grid icons
  // outside catch-up/fillPair, and Qt does not owe those a layout pass.
  for (int mode = 0; mode <= 2; ++mode) {
  const char* modeName = mode == 0 ? "settled" : (mode == 1 ? "rapid" : "catchup");
  for (const auto& sc : scenarios) {
      std::string name = sc.first + std::string("/") + modeName;
      std::cout << "--- scenario " << name << " ---\n";
      bool settled = true;
      Snap last;
      for (int idx : sc.second) {
          viewBox->setCurrentIndex(idx); // the exact user action
          if (mode == 1) {
              QApplication::processEvents(); // one pump only: layout in flight
          } else if (mode == 2) {
              // Catch-up-driven contract (0.9.4.66 geometry guarantee, P3 async
              // delivery): prime non-null icons to force misses everywhere,
              // then walk the whole list running the REAL product catch-up
              // (requests fire), pump for the queued answers, and assert the
              // arrivals converged: pending empty, paints happened, geometry
              // matches a forced layout, vbar shrank at 256 (large art out,
              // small art in). Every item is visited (fixed strides proved
              // layout-dependent).
              if (grid->isVisible()) {
                  // Cold cache so every step genuinely requests through the
                  // backend (otherwise earlier arrivals satisfy fileThumb
                  // from memory and nothing paints — correct behavior, but
                  // a vacuous assertion).
                  w.testDropThumbCache();
                  QApplication::processEvents();
                  // Prime with SMALL art: arrivals carry large engine art, so
                  // a layout pass must GROW the cells. Frozen small cells are
                  // exactly the user-visible overlap (large art in small
                  // cells). Priming large would make growth unobservable.
                  QPixmap prime(32, 32); prime.fill(Qt::darkRed);
                  const QIcon primeIcon(prime);
                  for (int i = 0; i < grid->count(); ++i) grid->item(i)->setIcon(primeIcon);
                  grid->doItemsLayout(); // reference only: all-prime maximum
                  QApplication::processEvents();
                  const int maxPrime = grid->verticalScrollBar()->maximum();
                  const qulonglong paintedBefore = w.testThumbPaintedCount();
                  for (int pos = 0; pos < grid->count(); ++pos) {
                      grid->scrollToItem(grid->item(pos));
                      QApplication::processEvents();
                      w.testThumbCatchUp(); // production path: requests fire
                  }
                  if (!settle(grid, name.c_str())) settled = false;
                  QApplication::processEvents(); // drain queued arrivals
                  last = snapshot(grid);
                  printSnap(("step idx=" + std::to_string(idx)).c_str(), last);
                  const int maxAfter = grid->verticalScrollBar()->maximum();
                  const qulonglong pendingLeft = w.testThumbPendingCount();
                  const bool painted = w.testThumbPaintedCount() > paintedBefore;
                  int pxMin = INT_MAX, pxMax = 0;
                  for (int i = 0; i < grid->count(); ++i) {
                      const auto sizes = grid->item(i)->icon().availableSizes();
                      if (!sizes.isEmpty()) { pxMin = std::min(pxMin, sizes.first().width()); pxMax = std::max(pxMax, sizes.first().width()); }
                  }
                  std::cout << "  [info] catchup vbarMax prime=" << maxPrime
                            << " after=" << maxAfter << " painted=" << painted
                            << " pending=" << pendingLeft
                            << " pxMin=" << (pxMin == INT_MAX ? -1 : pxMin)
                            << " pxMax=" << pxMax << std::endl;
                  check(pendingLeft == 0, "every thumbnail request answered");
                  check(painted, "arrivals painted through the product path");
                  // 0.9.4.198: cells follow the requested icon size, not the
                  // currently-held thumbnail, so arrivals must not resize the
                  // grid (prime small art == large delivery geometry).
                  check(maxAfter == maxPrime, ("grid geometry stable across arrivals at idx=" + std::to_string(idx)).c_str());
              } else {
                  if (!settle(grid, name.c_str())) settled = false;
              }
          } else {
              if (!settle(grid, name.c_str())) settled = false;
          }
          last = snapshot(grid);
          printSnap(("step idx=" + std::to_string(idx)).c_str(), last);
          // Universal staleness discriminator (all modes): the settled
          // geometry must match a forced layout. A mismatch means no layout
          // pass ran since the last change (frozen rects). Absolute sizes
          // are deliberately NOT asserted: background ticks may legitimately
          // deliver different thumbnails, changing sizes without any bug.
          // Only meaningful while the grid is visible.
          if (grid->isVisible() && mode != 1) {
              grid->doItemsLayout();
              QApplication::processEvents();
              const Snap forced = snapshot(grid);
              bool same = (forced.rects.size() == last.rects.size());
              for (size_t k = 0; same && k < forced.rects.size(); ++k)
                  same = (forced.rects[k] == last.rects[k]);
              check(same, ("geometry converged at idx=" + std::to_string(idx)).c_str());
          }
          // 0.9.4.198: cells must fit the requested icon size. The stock
          // QStyledItemDelegate clamps to each row's current icon actualSize
          // and uniformItemSizes samples the LAST row, so a stale 32px icon
          // shrank every cell to text height while 256px art painted over
          // neighbouring items (user report: List -> Large / Extra Large).
          if (grid->isVisible() && mode != 1) {
              check(last.iconSize.height() <= 0 || last.minH >= last.iconSize.height(),
                    ("cells fit requested icon at idx=" + std::to_string(idx)).c_str());
          }
          if (mode == 2) {
              check(last.count == base.count, ("count kept at idx=" + std::to_string(idx)).c_str());
              check(last.overlapPairs == 0, ("no overlap at idx=" + std::to_string(idx)).c_str());
          } else if (mode != 1) { // rapid mode only asserts the final settled state
          check(last.count == base.count, ("count kept at idx=" + std::to_string(idx)).c_str());
          check(last.overlapPairs == 0, ("no overlap at idx=" + std::to_string(idx)).c_str());
          }
      }
      if (mode == 1) {
          if (!settle(grid, name.c_str())) settled = false;
          last = snapshot(grid);
          printSnap("final settled", last);
          check(last.count == base.count, "rapid: count kept after settling");
          check(last.overlapPairs == 0, "rapid: no overlap after settling");
          if (grid->isVisible())
              check(last.iconSize.height() <= 0 || last.minH >= last.iconSize.height(),
                    "rapid: cells fit requested icon after settling");
          grid->doItemsLayout();
          QApplication::processEvents();
          const Snap forced = snapshot(grid);
          bool same = (forced.rects.size() == last.rects.size());
          for (size_t k = 0; same && k < forced.rects.size(); ++k)
              same = (forced.rects[k] == last.rects[k]);
          check(same, "rapid: geometry converged after settling");
      }
      check(settled, (name + ": layout settles at every step").c_str());
      if (!gOk) rc |= 4;
  }
  }

  // 0.9.4.206: three photo sizes (200/128/64) must each change the grid cell
  // width so smaller levels fit more columns, and extra-large must allow 3
  // tiles per row on a QHD display (2560x1440 @150% -> ~860 logical px pane).
  {
    Snap cells[3];
    for (int i = 0; i < 3; ++i) {
      viewBox->setCurrentIndex(i);
      if (!settle(grid, "photo size")) { /* recorded via checks below */ }
      cells[i] = snapshot(grid);
      printSnap(("photo size idx=" + std::to_string(i)).c_str(), cells[i]);
    }
    check(cells[0].iconSize.width() == 200 && cells[1].iconSize.width() == 128 &&
          cells[2].iconSize.width() == 64, "three photo sizes map to 200/128/64");
    check(cells[0].minW > cells[1].minW && cells[1].minW > cells[2].minW,
          "group cell width follows photo size (smaller sizes fit more columns)");
    const int xlStride = cells[0].minW + 2 * cells[0].spacing;
    check(3 * xlStride <= 862, "extra-large cells fit 3 tiles per row at QHD (150% scaling)");
    check(cells[0].overlapPairs == 0 && cells[1].overlapPairs == 0 && cells[2].overlapPairs == 0,
          "photo sizes have no overlap");
    viewBox->setCurrentIndex(0);
    settle(grid, "photo size restore");
  }

  // 0.9.4.198: mixed-size / null icons must not shrink uniform cells. This is
  // the real failure state: visible rows already hold 128/200px art while the
  // sampled last row still holds a 32px list thumbnail or a null placeholder.
  {
    viewBox->setCurrentIndex(3);
    QApplication::processEvents();
    viewBox->setCurrentIndex(0);
    if (!settle(grid, "mixed-icon setup")) { /* recorded below via checks */ }
    if (grid->count() > 0) {
      QListWidgetItem* lastItem = grid->item(grid->count() - 1);
      const QIcon saved = lastItem->icon();
      QPixmap smallIcon(32, 32); smallIcon.fill(Qt::blue);
      lastItem->setIcon(QIcon(smallIcon));
      grid->doItemsLayout();
      QApplication::processEvents();
      const Snap mixed = snapshot(grid);
      printSnap("mixed-size icons", mixed);
      check(mixed.minH >= mixed.iconSize.height(), "mixed icon sizes keep requested cell height");
      check(mixed.overlapPairs == 0, "mixed icon sizes no overlap");
      lastItem->setIcon(QIcon());
      grid->doItemsLayout();
      QApplication::processEvents();
      const Snap nullIcon = snapshot(grid);
      printSnap("null icon", nullIcon);
      check(nullIcon.minH >= nullIcon.iconSize.height(), "null icon keeps requested cell height");
      check(nullIcon.overlapPairs == 0, "null icon no overlap");
      lastItem->setIcon(saved);
      grid->doItemsLayout();
      QApplication::processEvents();
    } else {
      check(false, "mixed-icon setup kept groups");
    }
  }

  // 0.9.4.198: right-pane file grid shares uniformItemSizes(true) and the
  // async thumbnail pipeline. Zooming changes its iconSize while member icons
  // are placeholders/cached; cells must follow the requested size, not the
  // currently held placeholder.
  {
    auto* fileGrid = w.findChild<QListWidget*>("fileGrid");
    auto* zoomSlider = w.findChild<QSlider*>("zoomSlider");
    check(fileGrid != nullptr && zoomSlider != nullptr, "right file grid/zoom hooks present");
    if (fileGrid && zoomSlider) {
      grid->setCurrentRow(0);
      QApplication::processEvents();
      check(fileGrid->count() > 0, "right file grid populated for selected group");
      for (int z : {256, 128, 48}) {
        zoomSlider->setValue(z);
        QApplication::processEvents();
        if (!settle(fileGrid, "file grid zoom")) { /* settle check below */ }
        const Snap fs = snapshot(fileGrid);
        printSnap(("fileGrid zoom " + std::to_string(z)).c_str(), fs);
        check(fs.count > 0, "file grid keeps items after zoom");
        check(fs.iconSize.height() <= 0 || fs.minH >= fs.iconSize.height(),
              ("file grid cells fit requested icon at zoom=" + std::to_string(z)).c_str());
        check(fs.overlapPairs == 0, ("file grid no overlap at zoom=" + std::to_string(z)).c_str());
      }
      zoomSlider->setValue(128);
      QApplication::processEvents();
    }
  }

  // 0.9.4.206: a legacy saved group view (old index 6 = Tiles) migrates once
  // to the new index 5 and the schema marker prevents a second remap.
  {
    QSettings().setValue("ui/groupView", 6);
    QSettings().setValue("ui/groupViewSchema", 1);
    QSettings().sync();
    MainWindow w2;
    auto* vb2 = w2.findChild<QComboBox*>("viewBox");
    check(vb2 && vb2->currentIndex() == 5, "legacy tiles view migrates to index 5");
    check(QSettings().value("ui/groupView", -1).toInt() == 5 &&
          QSettings().value("ui/groupViewSchema", 0).toInt() == 2,
          "legacy group view setting rewritten with schema 2");
    QSettings().setValue("ui/groupView", 0);
  }

  removeTestPath(d, ec);
  std::cout << "viewmode_selfcheck=" << (gOk ? "ok" : "FAILED")
            << " checks=" << gChecks << "\n";
  if (rc == 0 && gOk) std::cout << "viewmode_roundtrip=ok\n";
  return (rc == 0 && gOk) ? 0 : 1;
}
