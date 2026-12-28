// BackendSession (P3a: 0.9.4.69). The reusable backend engine-room: owns the
// scan QThread, ScanWorker, and MediaMonitor, and speaks the same signal set
// the GUI consumes. LoopbackBackendClient is a thin forwarder over it (same
// process); the P3 backend process drives it behind the IPC codec. One
// implementation, no drift between tested and shipped paths.
//
// Threading: the worker lives on its QThread, this object on the creating
// (GUI, or backend-main) thread. pause()/resume()/cancel() stay synchronous
// direct calls — a queued slot could never fire while run() occupies the
// worker thread. Types here are msf-core/QtCore only (no widgets), so this
// compiles into msf_core and the Qt6::Core-only backend executable.
#pragma once
#include <QObject>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QVector>
#include <memory>
#include <string>
#include <vector>

#include "monitor.h"
#include "scan_worker.h"
#include "file_meta.h"
#include "thumbnail_store.h"
#include "backend_thumb.h"


// Pushed engine snapshot (Type C).
struct SessionStatus {
    qulonglong analyzed = 0;
    qulonglong unchanged = 0; // P4: valid index reused without analysis
    bool gpuActive = false;
    bool gpuAvailable = false;
    qulonglong gpuDone = 0;
    // 0.9.4.170 (F-2): hardware decode state. hwAvailable = a HW device
    // could be created on the backend machine; hwBackend names it;
    // hwUsed counts HW-decoded video files this scan (0 = all software).
    bool hwAvailable = false;
    QString hwBackend;
    qulonglong hwUsed = 0;
    // 0.9.4.170 (F-2): comma-joined codec names confirmed on HW this scan.
    QString hwCodecs;
};

// Pushed monitor snapshot (Type C). Subset of msf::MonitorStatus actually
// shown; kept flat so the IPC codec stays trivial.
struct SessionMonitorStatus {
    bool running = false;
    int loadState = 0;
    double cpuPercent = 0.0;
    double memoryPercent = 0.0;
    double gpuPercent = -1.0;
    qulonglong analyzed = 0;
    qulonglong pending = 0;
};

Q_DECLARE_METATYPE(SessionStatus)
Q_DECLARE_METATYPE(SessionMonitorStatus)
Q_DECLARE_METATYPE(msf::MonitorEvent)

class BackendSession : public QObject {
    Q_OBJECT
public:
    explicit BackendSession(QObject* parent = nullptr);
    ~BackendSession() override;

    void startScan(const QString& root, const QString& appDir, int distance,
                   int cpu, int gpuPercent, bool gpuEnabled,
                   bool scanImages, bool scanVideos,
                   const QSet<QString>& ignored, bool detailedLog,
                   int cpuMode, int strategy, bool testMode = false,
                   int analyzeMode = 0, bool fastRescan = false,
                   const msf::VideoPolicy& videoPolicy = msf::VideoPolicy(),
                   bool recoverBroken = false);
    // Live policy refresh (P4): monitor applies immediately; the stored
    // engine policy applies to the next scan (worker pool sizing is only
    // safe at scan start). Reports through onPolicyApplied().
    void updateResourcePolicy(int cpuMode, int cpuPercent, int gpuPercent,
                              int strategy, bool gpuEnabled);
    // 0.9.4.93: load-only path. Opens the root's index, reads the stored files
    // and pairs, and reports them through results()/quickLoaded() without any
    // walk or analysis. Replaces the current view with the index content.
    void loadIndex(const QString& root, const QString& appDir);
    // 0.9.4.134: forced re-verification of stored-duplicate members. Re-reads
    // the 64 KiB quick hash of every member of the stored pair set, re-analyzes
    // the ones that changed (size/mtime-identical edits included) and updates
    // the index; then answers through results() exactly like a Load. Reports
    // the counters through reverifyFinished().
    void reverifyIndex(const QString& root, const QString& appDir);
    // 0.9.134/0.9.4.135: adopt the completed Test Mode result into the main
    // index (the GUI asks Yes/No after testModeDiff). Copies files, matches,
    // thumbs, content hashes and meta from the scratch database inside ONE
    // SQLite transaction via ATTACH -- the main index is either fully replaced
    // or untouched (cancel/crash rolls back). Refused while busy or when no
    // completed Test Mode result is pending.
    void applyTestResult();
    // 0.9.4.105 (F): immediate index reflection for user delete/move. Drops
    // the files/matches/thumbs rows for the given paths in one transaction on
    // the last scan/load root. Refused while a scan owns the index (the same
    // worker would race the writes); returns false when nothing was done.
    bool forgetPaths(const QStringList& paths);
    void pause();
    void resume();
    void cancel();
    void shutdown();
    void startMonitor(const QStringList& watchRoots, const QStringList& compareRoots,
                      const QString& appDir, double thresholdPercent,
                      int stableSeconds, int pollSeconds, bool gpuEnabled,
                      const msf::ResourcePolicy& policy);
    void stopMonitor();
    void setMonitorPolicy(const msf::ResourcePolicy& policy);
    void refreshMonitor();
    // Thumbnail serving through the store (JPEG end-to-end). Callers decode
    // (loopback via QImage) or forward bytes (backend_main base64) — never
    // re-encode. desiredMaxDim caps decode work, not the served size.
    msf::JpegThumb requestThumb(const QString& path, bool isVideo, int desiredMaxDim = 256);
    QVector<GuiFile> requestFiles();
    std::string telemetryJsonForTest() const;
    // Display metadata for the detail pane (P4): engine records first, then
    // one Backend-side decode chain (video info / dimensionsFast / ffprobe).
    // Synchronous here; the IPC boundary makes it async for the GUI.
    msf::FileMeta requestFileMeta(const std::string& path);
    // True while a scan worker exists and has not reported terminal state.
    // Used by the backend server's bounded shutdown wait.
    bool scanActive() const { return scanning_; }
    bool monitorRunning() const;
    SessionStatus lastStatus() const { return lastStatus_; }
    SessionMonitorStatus lastMonitorStatus() const { return lastMonStatus_; }

signals:
    void progress(int pct, QString path);
    void progressCount(qulonglong done, qulonglong total);
    void walkedCount(qulonglong n);
    void fingerprintProgress(qulonglong files, qulonglong bytes, QString path);
    void targetCount(qulonglong n);
    void listingProgress(std::size_t n);
    void matchesBatch(QVector<LiveMatch> batch);
    void quickLoaded(int n);
    // 0.9.4.134: forced duplicate re-verification counters (see reverifyIndex).
    void reverifyFinished(qulonglong members, qulonglong checked, qulonglong changed,
                          qulonglong reanalyzed, qulonglong pairsBefore, qulonglong pairsAfter);
    // 0.9.4.135: a completed Test Mode scan compared itself with the main index.
    // Non-zero change counts (or a non-empty pair-set difference) mean the user
    // should be asked whether to adopt the test result. Emitted with zeros when
    // the scan matches the main index.
    void testModeDiff(qulonglong changed, qulonglong added, qulonglong removed,
                      qulonglong pairDiff, qulonglong pairsMain, qulonglong pairsScratch);
    // 0.9.4.135: applyTestResult outcome (ok=false carries the reason).
    void testApplied(bool ok, QString detail);
    void revalidated(int kept, int dropped);
    void revalidateProgress(qulonglong done, qulonglong total);
    void results(QVector<GuiFile> files, QStringList matchRows);
    // 0.9.4.201: remaining broken files after a completed scan (by media kind).
    void brokenFilesFound(QStringList images, QStringList videos);
    void telemetryReady(QString json);
    void finished(QString msg);
    void failed(QString msg);
    void statusSnapshot(SessionStatus st);
    void monitorEvent(msf::MonitorEvent ev);
    void monitorSnapshot(SessionMonitorStatus st);
    // Session lifecycle for STATE events (READY/SCANNING/PAUSED/CANCELLING/
    // SHUTTING_DOWN). The loopback ignores it; the backend server forwards it.
    void stateChanged(QString state);
    // Policy application report (P4): partial=true means monitor-applied now,
    // engine side deferred to the next scan. Never silent.
    void policyApplied(bool partial, int mode, int cpuPercent, int gpuPercent,
                       int strategy, bool gpuEnabled);

private slots:
    void onMatchesArrived();
    void onResults(QVector<GuiFile> files, QStringList matchRows);
    void onFinished(QString msg);
    void onFailed(QString msg);

private:
    void drainToGui();
    void pushStatusSnapshot();
    void teardownWorker();
    // 0.9.4.115: the Load work (index open + stored matches, including the
    // badge confirmation that reads candidate files) must never run on the
    // IPC event thread. A >healthTimeout silence made the supervisor kill the
    // backend (exit code 0xf291) and loop on real datasets.
    void runLoadIndex(const QString& root, const QString& appDir);
    // 0.9.4.134: same worker-thread rule as runLoadIndex (re-verification reads
    // every duplicate member and can re-analyze a few files).
    void runReverifyIndex(const QString& root, const QString& appDir);
    // 0.9.4.135: Test Mode diff + adoption worker (comparison reads two
    // databases and the adoption copies ~dataset-sized tables).
    void publishTestDiff();
    void runApplyTestResult();
    // Shared finishing step: publish the engine's stored files+matches through
    // results() (used by Load and Re-verify). Returns the pair count (the
    // loadMatches call inside it does the badge confirmation once).
    int publishIndexContent(msf::MediaSearchEngine& engine);
    void stopLoad();
    static SessionMonitorStatus convertStatus(const msf::MonitorStatus& s);

    QThread* thread_ = nullptr;
    QThread* loadThread_ = nullptr;
    ScanWorker* worker_ = nullptr;
    std::unique_ptr<msf::MediaMonitor> monitor_;
    // 0.9.4.84: pushes the engine counters (analyzed/unchanged/gpu) on a timer
    // during a scan. Previously the snapshot was pushed only when matches
    // arrived, so an incremental rescan that finds no new matches left the live
    // "index complete" counter at 0.
    QTimer* statusTimer_ = nullptr;
    bool scanning_ = false;
    msf::ThumbnailStore thumbs_;
    QString lastAppDir_;
    QString lastRoot_;
    // 0.9.4.135: Test Mode diff/apply context captured at startScan.
    QString testScratchDir_;   // per-run scratch appDir (empty for production scans)
    QString testMainAppDir_;   // the production appDir of the same root
    QSet<QString> testIgnored_; // ignore list used by that scan (removed-detection)
    bool testScanImages_ = true;
    bool testScanVideos_ = true;
    bool testModePending_ = false; // completed Test Mode result awaiting Yes/No
    QThread* applyThread_ = nullptr;
    SessionStatus lastStatus_;
    SessionMonitorStatus lastMonStatus_;
};



