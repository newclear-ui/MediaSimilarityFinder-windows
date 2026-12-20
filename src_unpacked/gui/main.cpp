#include "mainwindow.h"
#include "backend_supervisor.h"
#include "command_line.h"
#include "console_benchmark_cli.h"
#include "media_search_engine.h"
#include "msf_build_version.h"
#include "path_utils.h"
#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMessageBox>
#include <QString>
#include <QTimer>
#include <iostream>
#include <string>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#include <cstdio>
#include <io.h>
// The executable is built as WIN32_EXECUTABLE, so a console launch has no
// console of its own and a console-mode launch still inherits the caller's.
//
// Only reconfigure the standard streams when they are actually unusable.
// The previous implementation called freopen("CONOUT$") unconditionally, which
// destroyed any existing stdout/stderr redirection: piping or redirecting the
// output produced zero bytes. That silently broke scripted use of --version and
// --help, so redirection is now detected and left untouched.
//
// Returns false only when there is no console at all (double-click), where
// output is intentionally dropped and the GUI reports problems via MessageBox.
static bool attachParentConsole() {
    // Already running in a console: the inherited streams are already correct.
    if (GetConsoleWindow() != nullptr) return true;

    // A stream is "redirected" only when it is a real, usable redirection target.
    // An invalid descriptor, a missing OS handle, or FILE_TYPE_UNKNOWN means the
    // stream cannot carry output at all. That is the PowerShell/GUI-subsystem case:
    // reporting those as redirected skipped AttachConsole and left std::cout with
    // nowhere to write, so --version printed nothing. They must report false so
    // AttachConsole + CONOUT$ runs.
    const auto streamIsRedirected = [](FILE* f) {
        const int fd = _fileno(f);
        if (fd < 0) return false;  // no descriptor: unusable, not a redirection
        const intptr_t raw = _get_osfhandle(fd);
        if (raw == -1 || raw == 0) return false;  // no usable OS handle
        const DWORD t = GetFileType(reinterpret_cast<HANDLE>(raw));
        if (t == FILE_TYPE_UNKNOWN) return false;  // unusable handle
        return t == FILE_TYPE_DISK || t == FILE_TYPE_PIPE;
    };

    // A redirected stdout/stderr is a deliberate caller choice. Reopening it to
    // CONOUT$ would throw that away, so report success and leave it alone.
    const bool outRedirected = streamIsRedirected(stdout);
    const bool errRedirected = streamIsRedirected(stderr);
    if (outRedirected && errRedirected) return true;

    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        // No parent console. If nothing is redirected there is nowhere to write,
        // which is the double-click case and is handled by the GUI path.
        return outRedirected && errRedirected;
    }
    FILE* f = nullptr;
    if (!outRedirected) freopen_s(&f, "CONOUT$", "w", stdout);
    if (!errRedirected) freopen_s(&f, "CONOUT$", "w", stderr);
    return true;
}
#else
static bool attachParentConsole() { return true; }
#endif

// Single source of truth for the reported version. Previously this was a
// hardcoded literal that had drifted to 0.9.4.35 while the build was 0.9.4.43,
// so --version, --help and the window title disagreed with the real build.
namespace {
constexpr const char* kVersion = MSF_BUILD_VERSION;
}

// Only implemented options are listed, so help text can never advertise
// something unimplemented. (--resource/--cpu-percent remain unparsed and
// are intentionally absent for that reason.)
static void printUsage() {
    std::cout
        << "MediaSimilarity Finder " << kVersion << "\n"
        << "Usage:\n"
        << "  MediaSimilarityFinder.exe\n"
        << "  MediaSimilarityFinder.exe --help\n"
        << "  MediaSimilarityFinder.exe --version\n"
        << "  MediaSimilarityFinder.exe --smoke\n"
        << "  MediaSimilarityFinder.exe --scan <folder> [--media images|videos|all]\n"
  << "  MediaSimilarityFinder.exe --benchmark <folder> [--mode <list>]\n"
         << "                          [--suite <id>] [--log-dir <dir>] [--log <file>]\n"
         << "                          [--media images|videos|all]\n"
         << "  MediaSimilarityFinder.exe --benchmark-recover <log-dir> --suite <id>\n"
         << "                          [--run <id>]\n"
         << "\n"
         << "Benchmark options:\n"
         << "  --benchmark <folder>   Source root to benchmark (not a scan target).\n"
         << "  --mode <list>          Comma list; default: auto,cpu,gpu-max\n"
         << "                         Execution order: AUTO -> CPU -> GPU-max\n"
         << "  --suite <id>           Suite id. Default: generated as YYYYMMDD-HHMM-SS.\n"
         << "  --log-dir <dir>        Benchmark durable storage root override.\n"
         << "  --log <file>           Human-readable Console output file sink.\n"
         << "  --benchmark-recover <log-dir>\n"
         << "                         Replay a suite journal into summary.json.\n"
         << "                         No scan is performed.\n"
         << "  --run <id>             Recover only this run (default: every run in\n"
         << "                         the journal).\n";
}

#ifdef _WIN32
static bool platformPluginPresent() {
    wchar_t imagePath[32768];
    const DWORD imageLen = GetModuleFileNameW(nullptr, imagePath, 32768);
    if (imageLen == 0 || imageLen >= 32768) return false;
    const QString dir = QFileInfo(QString::fromWCharArray(imagePath, int(imageLen))).absolutePath();
    return QFile::exists(dir + QStringLiteral("/platforms/qwindows.dll"))
        || QFile::exists(dir + QStringLiteral("/Qt6/plugins/platforms/qwindows.dll"));
}
#endif

// S1 headless scan. Reuses the production engine, index, video cache and
// resource policy paths unchanged; no separate search engine is introduced, and
// no MainWindow is constructed on this path.
static int runHeadlessScan(const msf::CommandLineOptions& opt, int argc, char** argv) {
    attachParentConsole();

    // QCoreApplication is enough here: this path never creates a widget, and it
    // must not require the platform plugin.
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(kVersion);
    initAppSettings(QCoreApplication::applicationDirPath());
    installQtMessageLog(); // crash diagnostics: Qt warnings/fatals to %TEMP%/msf_qt.log

    const std::string rootUtf8 = msf::path_to_utf8(msf::path_from_utf8(opt.scanRoot));
    std::error_code ec;
    if (!std::filesystem::is_directory(msf::path_from_utf8(opt.scanRoot), ec)) {
        std::cerr << "Error: target folder does not exist: " << opt.scanRoot << "\n";
        return 1;
    }

    const std::string appDir = QCoreApplication::applicationDirPath().toStdString();

    msf::MediaSearchEngine engine;
    if (!engine.openIndexForRoot(rootUtf8, appDir)) {
        std::cerr << "Error: could not open the index for: " << opt.scanRoot << "\n";
        return 1;
    }

    msf::ScanControl control;
    control.scanImages = (opt.scope != msf::MediaScope::Videos);
    control.scanVideos = (opt.scope != msf::MediaScope::Images);
    control.buildVersion = kVersion;

    std::cout << "Target   : " << opt.scanRoot
              << " | Scope : " << msf::mediaScopeName(opt.scope) << "\n"
              << "Build    : " << kVersion << "\n"
              << "Scanning ...\n";

    const msf::SearchReport rep = engine.scan(rootUtf8, 8, &control);

    std::cout << "scanned=" << rep.scanned
              << " added=" << rep.added
              << " modified=" << rep.modified
              << " unchanged=" << rep.unchanged
              << " removed=" << rep.removed
              << " analyzed=" << rep.analyzed
              << " failed=" << rep.failed
              << " candidates=" << rep.candidates
              << " groups=" << rep.groups
              << " indexedVideos=" << rep.indexedVideos
              << " videoCandidatePairs=" << rep.videoCandidatePairs
              << "\n";
    if (engine.hasTelemetry()) {
        const std::string stageSummary = engine.stageSummary();
        if (!stageSummary.empty()) std::cout << stageSummary << "\n";
    }
    // Analysis failures are a settled state, not a silent skip: the row is kept so
    // the file is not re-queued forever, but it has no fingerprint and therefore
    // participates in no search. Say so instead of exiting 0 without a word.
    if (rep.failed) {
        std::cerr << "Warning: " << rep.failed
                  << " file(s) could not be analyzed (no fingerprint) and are excluded"
                     " from search until their content changes.\n";
    }
    return 0;
}

// S5 Console benchmark. Reuses S2's BenchmarkRunner/ProductionBenchmarkExecutor and
// S3's BenchmarkSession; this only supplies the environment
// those layers need. No MainWindow is constructed, and the platform plugin is not
// required, so a benchmark run never needs a display.
static int runConsoleBenchmark(const msf::CommandLineOptions& opt, int argc, char** argv) {
    attachParentConsole();

    // QCoreApplication, not QApplication: the benchmark path creates no widget, and
    // it must keep working on a machine with no Qt platform plugin.
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(kVersion);
    initAppSettings(QCoreApplication::applicationDirPath());
    installQtMessageLog(); // crash diagnostics: Qt warnings/fatals to %TEMP%/msf_qt.log

    msf::ConsoleBenchmarkOptions options;
    options.sourceRoot = msf::path_to_utf8(msf::path_from_utf8(opt.benchmarkRoot));
    options.applicationDirectory = QCoreApplication::applicationDirPath().toStdString();
    // S5: --log-dir is the durable storage root, --log is the renderer sink. They
    // are different things and are never crossed here.
    options.storageRootOverride = opt.logDir.empty()
        ? std::string()
        : msf::path_to_utf8(msf::path_from_utf8(opt.logDir));
    options.logFile = opt.logFile.empty()
        ? std::string()
        : msf::path_to_utf8(msf::path_from_utf8(opt.logFile));
    options.suiteId = opt.suiteId;
    options.mediaScope = opt.scope;
    // The parser already canonicalised this list; the execution layer must not
    // parse it again.
    options.modes = opt.benchModes;

    return msf::runConsoleBenchmark(options);
}

// 0.9.4.126 benchmark recovery. Replays an existing suite journal into
// summary.json without scanning anything. No MainWindow is constructed, and
// the platform plugin is not required, so recovery never needs a display.
static int runConsoleBenchmarkRecover(const msf::CommandLineOptions& opt, int argc, char** argv) {
    attachParentConsole();

    // QCoreApplication, not QApplication: recovery creates no widget.
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(kVersion);
    initAppSettings(QCoreApplication::applicationDirPath());

    msf::ConsoleBenchmarkRecoverOptions options;
    options.storageRoot = msf::path_to_utf8(msf::path_from_utf8(opt.logDir));
    options.suiteId = opt.suiteId;
    options.runId = opt.recoverRun;

    return msf::runConsoleBenchmarkRecover(options);
}

int main(int argc, char** argv) {
    const msf::CommandLineOptions opt = msf::parseCommandLine(argc, argv);

    switch (opt.mode) {
        case msf::CommandMode::Help:
            attachParentConsole();
            printUsage();
            return 0;
        case msf::CommandMode::Version:
            attachParentConsole();
            std::cout << "Media Similarity Finder " << kVersion << " (CUDA/CPU)\n";
            return 0;
        case msf::CommandMode::Error:
            // Errors go to stderr and always produce a non-zero exit code, so a
            // bad option is never silently ignored.
            attachParentConsole();
            printUsage();
            std::cerr << "Error: " << opt.errorMessage << "\n";
            return opt.exitCode;
        case msf::CommandMode::Scan:
            return runHeadlessScan(opt, argc, argv);
        case msf::CommandMode::Benchmark:
            // S5: the Console benchmark path. It builds no MainWindow, reaches the
            // product scan path only through S2/S3, and returns an exit code.
            return runConsoleBenchmark(opt, argc, argv);
        case msf::CommandMode::BenchmarkRecover:
            // 0.9.4.126: journal replay only. No scan, no MainWindow.
            return runConsoleBenchmarkRecover(opt, argc, argv);
        case msf::CommandMode::Smoke:
        case msf::CommandMode::Gui:
            break;
    }

#ifdef _WIN32
    if (!platformPluginPresent()) {
        if (attachParentConsole())
            std::cerr << "missing-platform-plugin\n";
        MessageBoxW(nullptr,
            L"Qt 플랫폼 플러그인(platforms/qwindows.dll)을 찾을 수 없습니다.\n"
            L"압축 파일은 끝까지 풀고, 폴더째로 복사한 뒤 실행하십시오.\n"
            L"zip 안에서 직접 실행하거나 exe만 복사한 경우에도 이 오류가 발생합니다.\n\n"
            L"Cannot find the Qt platform plugin (platforms/qwindows.dll).\n"
            L"Extract the entire package and run it from the extracted folder.",
            L"MediaSimilarityFinder", MB_ICONERROR | MB_OK);
        return 1;
    }
#endif
    QApplication app(argc, argv);
    // 0.9.4.139: window/taskbar icon from the embedded copy of resources/app.ico
    // (the exe carries the same art through resources/app_icon.rc).
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/app.ico")));
    QCoreApplication::setApplicationVersion(kVersion);
    initAppSettings(QCoreApplication::applicationDirPath());
    installQtMessageLog(); // crash diagnostics: Qt warnings/fatals to %TEMP%/msf_qt.log

    if (opt.mode == msf::CommandMode::Smoke) {
        // Headless CI smoke hook: build the full main window offscreen,
        // run the event loop briefly, then quit. Verifies GUI startup
        // without a display (QT_QPA_PLATFORM=offscreen).
        attachParentConsole();
        MainWindow w;
        w.show();
        QTimer::singleShot(3000, &app, &QApplication::quit);
        std::cout << "smoke: window created\n";
        const int rc = app.exec();
        std::cout << "smoke: event loop ok\n";
        return rc;
    }

    // P3: production runs behind a real supervisor (separate Backend OS
    // process). The smoke path above keeps the loopback default (no spawn).
    auto* supervisor = new BackendSupervisor(&app);
    // 0.9.4.146: single GUI instance per user session. A second launch would
    // also spawn a second backend and both would fight over the same index.
#ifdef _WIN32
    HANDLE guiMutex = CreateMutexW(nullptr, TRUE, L"Local\\MediaSimilarityFinder.Gui.SingleInstance");
    if (guiMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        QMessageBox::information(nullptr, QStringLiteral("Media Similarity Finder"),
            QStringLiteral("Media Similarity Finder is already running.\n"
                           "미디어 유사도 탐색기가 이미 실행 중입니다."));
        CloseHandle(guiMutex);
        return 0;
    }
#endif
    MainWindow w(nullptr, supervisor);
    w.show();
    return app.exec();
}


