#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace msf {

// D8a: reproducible dataset identity.
//
// The fingerprint answers exactly one question: "is this the same input
// data?" It is deliberately NOT a location identity, so two copies of the
// same content under different absolute roots produce the same value.
//
// Design constraints that came out of the D8a investigation:
//  - msf_core links no Qt and no crypto library, so SHA-256 is implemented
//    here rather than borrowed from QCryptographicHash.
//  - Paths cross every boundary through path_from_utf8/path_to_utf8 because
//    narrow UTF-8 -> fs::path throws on Windows for non-ANSI names.
//  - The whole file is read for the content hash. The scanner's existing
//    quick() only reads the first 64 KiB, but that serves file identity,
//    not dataset identity, so it is not reused here.

// Raised whenever the algorithm's definition changes, independently of the
// dataset content. Precedent: PerformanceProfile::kProfileVersion.
inline constexpr int kDatasetFingerprintVersion = 1;

struct DatasetFingerprint {
    // "measured"     - fingerprint computed
    // "not_available"- root missing / not a directory / nothing to describe
    // "failed"       - the root exists but a file could not be read
    // "cancelled"    - cancellation was requested before completion. Telemetry
    //                  only: a cancelled fingerprint never influences scan
    //                  behavior, and no consumer branches on the state string.
    std::string state = "not_available";
    std::string fingerprint;  // 64 lowercase hex chars, empty unless measured
    std::uint64_t fileCount = 0;
    std::uint64_t totalBytes = 0;
    // Fingerprint-phase telemetry. durationMs measures the whole walk+hash;
    // bytesRead counts bytes actually hashed this run (equals totalBytes when
    // nothing was cached, less when unchanged files were served from the
    // content-hash cache). Lets a multi-GB fingerprint phase be diagnosed from
    // the log alone. Never part of the identity.
    double durationMs = 0;
    std::uint64_t bytesRead = 0;
    // 0.9.4.89: files whose content hash came from the cache (not re-read).
    std::uint64_t cachedFiles = 0;
};

// 0.9.4.89: optional per-file full-content hash cache so the fingerprint only
// re-reads changed/new files. get returns true and fills sha256 when a stored
// hash matches (rel, size, modified); put stores a freshly computed hash. Both
// are called from the calling thread and must not throw.
struct DatasetHashCache {
    std::function<bool(const std::string& rel, std::uint64_t size, std::int64_t modified, std::string& sha256)> get;
    std::function<void(const std::string& rel, std::uint64_t size, std::int64_t modified, const std::string& sha256)> put;
};

// Stable lowercase hex SHA-256 of a byte range. Exposed because the same
// primitive is the per-file content hash inside the manifest.
std::string sha256Hex(const unsigned char* data, std::size_t len);

// 0.9.4.113 (audit B1): streaming full-content SHA-256 of one file, exposed so
// the identical-content badge can confirm candidate pairs with a single read
// per file. Returns false (outHex untouched) on open/read failure; never throws.
bool sha256FileHex(const std::string& path, std::string& outHex);

// Canonical relative path form used inside the manifest: 'a/b/c.png' with
// forward slashes, no leading or trailing separator, no case folding.
// Case folding is omitted on purpose: it would merge genuinely distinct
// files on case-sensitive filesystems.
std::string canonicalRelativePath(const std::string& root, const std::string& file);

// Walks the root recursively and builds the manifest. Only regular files
// below the root participate; ordering of the walk does not matter because
// the manifest is sorted before hashing. Never throws: unreadable entries
// move the result to "failed" and stop the walk.
// cancel: when set, aborts promptly (checked before each file and during large
// file reads) and returns state="cancelled" instead of a partial fingerprint.
// A partial manifest would be a dishonest identity, so nothing is returned.
// Telemetry-only; scan behavior never depends on the result.
// progress: optional per-hashed-file reporter (files hashed so far, bytes
// hashed so far, current path). The fingerprint phase otherwise reports
// nothing for minutes on huge datasets. Called synchronously on the calling
// thread, no throttling inside; the UI throttles.
// 0.9.4.181: cache hits stay on the calling thread; misses are read/SHA-256
// hashed by up to min(8, hardware_concurrency) workers (MSF_DATASET_FP_THREADS
// 1..64 overrides for diagnostics only). Completion order never changes the
// sorted manifest, and cache callbacks/progress still run on the calling thread.
// scanImages/scanVideos: restrict hashing to the scan's media scope. An
// images-only scan must not hash hundreds of gigabytes of video before any
// walk begins. Defaults preserve the historical all-files behavior, so the
// common all-scope fingerprint value is unchanged. A restricted scope yields a
// different (scope-specific) fingerprint, which is correct: scope is already a
// separate S6 grouping axis, and no valid real-dataset fingerprints exist yet
// (cancelled runs record null).
DatasetFingerprint computeDatasetFingerprint(const std::string& root,
                                             const std::atomic_bool* cancel = nullptr,
                                             std::function<void(std::size_t,std::uint64_t,const std::string&)> progress = nullptr,
                                             bool scanImages = true,
                                             bool scanVideos = true,
                                             const DatasetHashCache& cache = {});

}
