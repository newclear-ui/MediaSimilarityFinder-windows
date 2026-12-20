#include "dataset_fingerprint.h"
#include "path_utils.h"
#include "scanner.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <system_error>
#include <thread>

namespace msf {
namespace {

// --- SHA-256 (FIPS 180-4). Self-contained: msf_core links neither Qt nor a
// crypto library, so borrowing QCryptographicHash was not an option. ---

struct Sha256 {
    std::uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                          0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    unsigned char buf[64] = {};
    std::size_t bufLen = 0;
    std::uint64_t totalBits = 0;

    static std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void block(const unsigned char* p) {
        static const std::uint32_t k[64] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(p[i * 4]) << 24) | (std::uint32_t(p[i * 4 + 1]) << 16) |
                   (std::uint32_t(p[i * 4 + 2]) << 8) | std::uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        std::uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ (~e & g);
            const std::uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const unsigned char* p, std::size_t n) {
        totalBits += static_cast<std::uint64_t>(n) * 8u;
        while (n > 0) {
            const std::size_t take = std::min(n, std::size_t(64) - bufLen);
            std::memcpy(buf + bufLen, p, take);
            bufLen += take; p += take; n -= take;
            if (bufLen == 64) { block(buf); bufLen = 0; }
        }
    }

    std::string finish() {
        unsigned char pad[72] = {0x80};
        const std::size_t padLen = (bufLen < 56) ? (56 - bufLen) : (120 - bufLen);
        const std::uint64_t bits = totalBits;
        update(pad, padLen);
        unsigned char lenBe[8];
        for (int i = 0; i < 8; ++i) lenBe[i] = static_cast<unsigned char>(bits >> (56 - i * 8));
        update(lenBe, 8);
        static const char* hex = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (int i = 0; i < 8; ++i)
            for (int b = 3; b >= 0; --b) {
                const unsigned char v = static_cast<unsigned char>(h[i] >> (b * 8));
                out.push_back(hex[v >> 4]);
                out.push_back(hex[v & 0x0F]);
            }
        return out;
    }
};

// Reads the entire file. Partial reads are treated as a failure rather than
// silently hashing a prefix: a dataset identity must cover all the bytes.
// cancel is honored during the read so a multi-gigabyte file cannot pin a
// stop request for minutes; cancellation returns false immediately.
// abort is the internal pool stop signal (a sibling file failed or a cancel
// landed); either flag terminates the read without producing a partial hash.
bool hashWholeFile(const fs::path& p, std::string& outHex, std::uint64_t& sizeOut,
                   const std::atomic_bool* cancel = nullptr,
                   const std::atomic_bool* abort = nullptr) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    Sha256 s;
    std::vector<unsigned char> buf(1 << 16);
    std::uint64_t total = 0;
    while (f) {
        if ((cancel && cancel->load(std::memory_order_relaxed)) ||
            (abort && abort->load(std::memory_order_relaxed))) return false;
        f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = f.gcount();
        if (got > 0) { s.update(buf.data(), static_cast<std::size_t>(got)); total += static_cast<std::uint64_t>(got); }
    }
    if (f.bad()) return false;
    outHex = s.finish();
    sizeOut = total;
    return true;
}

// 0.9.4.181: whole-file hashing is embarrassingly parallel across files, and
// the single-threaded walk previously left the CPU idle on a multi-GB dataset.
// The cap stays at 8 because 16 workers regressed (disk seek/contention) on
// both the 1,000-sample (6.68 GB) and 18.48 GB field sets while 8 was fastest
// (5.19x / 4.15x vs single-thread). MSF_DATASET_FP_THREADS is a diagnostic
// override only; unset keeps the product default and never changes results.
unsigned datasetHashThreads(std::size_t pendingCount) {
    unsigned wanted = std::min<unsigned>(8u, std::max<unsigned>(1u, std::thread::hardware_concurrency()));
    if (const char* v = std::getenv("MSF_DATASET_FP_THREADS")) {
        char* end = nullptr;
        const long n = std::strtol(v, &end, 10);
        if (end && end != v && n >= 1 && n <= 64) wanted = static_cast<unsigned>(n);
    }
    if (pendingCount == 0) return 0;
    if (wanted > pendingCount) wanted = static_cast<unsigned>(pendingCount);
    return std::max<unsigned>(1u, wanted);
}

}

std::string sha256Hex(const unsigned char* data, std::size_t len) {
    Sha256 s;
    s.update(data, len);
    return s.finish();
}

bool sha256FileHex(const std::string& path, std::string& outHex) {
    std::uint64_t sizeOut = 0;
    return hashWholeFile(path_from_utf8(path), outHex, sizeOut, nullptr);
}

std::string canonicalRelativePath(const std::string& root, const std::string& file) {
    // Both inputs are UTF-8 by product convention. A narrow fs::path(string)
    // would reinterpret them as the ANSI code page and throw
    // "No mapping for the Unicode character..." for any non-ASCII name, so the
    // explicit UTF-8 construction is mandatory here, not stylistic.
    std::error_code ec;
    fs::path rel = fs::relative(path_from_utf8(file), path_from_utf8(root), ec);
    if (ec || rel.empty()) return std::string();
    std::string s = path_to_utf8(rel.lexically_normal());
    for (char& c : s) { if (c == '\\') c = '/'; if (c == '/') c = '/'; }
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    if (!s.empty() && s.front() == '/') s.erase(s.begin());
    return s;
}

DatasetFingerprint computeDatasetFingerprint(const std::string& root,
                                                const std::atomic_bool* cancel,
                                                std::function<void(std::size_t,std::uint64_t,const std::string&)> progress,
                                                bool scanImages,
                                                bool scanVideos,
                                                const DatasetHashCache& cache) {
    DatasetFingerprint out;
    const auto t0 = std::chrono::steady_clock::now();
    const auto cancelled = [&] {
        return cancel && cancel->load(std::memory_order_relaxed);
    };
    std::error_code ec;
    const fs::path rootPath = path_from_utf8(root);
    // Duration/bytes are stamped on every exit so "how long did the fingerprint
    // take" is answerable even for empty or missing roots.
    const auto stampEmpty = [&] {
        out.durationMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        out.bytesRead = 0;
    };
    if (!fs::is_directory(rootPath, ec)) { stampEmpty(); return out; }   // stays not_available

    struct Entry { std::string rel; std::uint64_t size = 0; std::string hash; };
    struct PendingFile {
        std::size_t entryIndex = 0;
        fs::path path;
        std::string rel;
        std::uint64_t size = 0;
        std::int64_t modified = 0;
        bool haveStat = false;
    };
    std::vector<Entry> entries;
    std::vector<PendingFile> pending;
    // bytesRead accumulates fully hashed files. On success it equals
    // totalBytes; on cancel/failure it is less. Partial chunk reads inside a
    // cancelled file are not counted: only complete file hashes are honest.
    std::uint64_t bytesRead = 0;
    std::size_t completedFiles = 0;
    const auto stampDuration = [&] {
        out.durationMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        out.bytesRead = bytesRead;
    };

    fs::recursive_directory_iterator it(rootPath, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    for (; it != end && !ec; it.increment(ec)) {
        if (cancelled()) { out.state = "cancelled"; stampDuration(); return out; }
        std::error_code fec;
        if (!it->is_regular_file(fec)) continue;
        // Scope filter uses the single media classifier (no duplicate rules).
        // Unrestricted scope keeps the historical all-files behavior exactly,
        // including non-media files. A restricted scope hashes only in-scope
        // media: an images-only scan must not hash videos first, which on a
        // video-heavy dataset is hundreds of gigabytes before any walk begins.
        if (!scanImages || !scanVideos) {
            const bool isVid = Scanner::isVideoPath(it->path());
            if (isVid) { if (!scanVideos) continue; }
            else if (!Scanner::isMediaPath(it->path()) || !scanImages) continue;
        }
        const std::string file = path_to_utf8(it->path());
        const std::string rel = canonicalRelativePath(root, file);
        if (rel.empty()) continue;                     // defensive: never hash a nameless entry
        Entry e;
        e.rel = rel;
        // 0.9.4.89: reuse a stored content hash when (size,modified) are
        // unchanged, so a rescan re-hashes only changed/new files instead of the
        // whole dataset. A cache miss (new/changed file) reads and stores.
        std::error_code sec;
        const auto stSize = fs::file_size(it->path(), sec);
        std::int64_t stMod = 0;
        if (!sec)
            stMod = std::chrono::duration_cast<std::chrono::milliseconds>(
                        fs::last_write_time(it->path(), sec).time_since_epoch()).count();
        const bool haveStat = !sec;
        if (haveStat && cache.get && cache.get(rel, (std::uint64_t)stSize, stMod, e.hash)) {
            e.size = (std::uint64_t)stSize;
            ++out.cachedFiles;
            bytesRead += e.size;
            entries.push_back(std::move(e));
            ++completedFiles;
            if (progress) progress(completedFiles, bytesRead, file);
        } else {
            PendingFile pf;
            pf.entryIndex = entries.size();
            pf.path = it->path();
            pf.rel = rel;
            pf.size = (std::uint64_t)stSize;
            pf.modified = stMod;
            pf.haveStat = haveStat;
            entries.push_back(std::move(e));
            pending.push_back(std::move(pf));
        }
    }
    if (ec) { out.state = "failed"; stampDuration(); return out; }
    if (cancelled()) { out.state = "cancelled"; stampDuration(); return out; }

    if (!pending.empty()) {
        struct HashResult { std::string hex; std::uint64_t size = 0; bool ok = false; };
        std::vector<HashResult> results(pending.size());
        const unsigned threadCount = datasetHashThreads(pending.size());
        std::atomic<std::size_t> nextIndex{0};
        std::atomic_bool abort{false};
        std::mutex doneMu;
        std::condition_variable doneCv;
        std::deque<std::size_t> doneQ;
        std::vector<std::thread> workers;
        workers.reserve(threadCount);
        for (unsigned t = 0; t < threadCount; ++t) {
            workers.emplace_back([&]() {
                for (;;) {
                    if (abort.load(std::memory_order_relaxed) || cancelled()) return;
                    const std::size_t idx = nextIndex.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= pending.size()) return;
                    HashResult r;
                    r.ok = hashWholeFile(pending[idx].path, r.hex, r.size, cancel, &abort);
                    results[idx] = std::move(r);
                    {
                        std::lock_guard<std::mutex> lk(doneMu);
                        doneQ.push_back(idx);
                    }
                    doneCv.notify_one();
                }
            });
        }
        std::size_t finished = 0;
        bool failed = false;
        bool wasCancelled = false;
        while (finished < pending.size()) {
            if (cancelled()) { wasCancelled = true; break; }
            std::size_t idx = 0;
            bool have = false;
            {
                std::unique_lock<std::mutex> lk(doneMu);
                if (doneCv.wait_for(lk, std::chrono::milliseconds(20),
                                    [&]() { return !doneQ.empty(); })) {
                    idx = doneQ.front();
                    doneQ.pop_front();
                    have = true;
                }
            }
            if (!have) continue;
            if (!results[idx].ok) {
                wasCancelled = cancelled();
                failed = true;
                break;
            }
            // Only the calling thread touches the cache callbacks, so SQLite
            // and UI-facing progress stay on their original thread. Workers
            // only read file bytes and return hashes.
            const PendingFile& pf = pending[idx];
            Entry& e = entries[pf.entryIndex];
            e.size = results[idx].size;
            e.hash = std::move(results[idx].hex);
            if (pf.haveStat && cache.put) cache.put(pf.rel, pf.size, pf.modified, e.hash);
            bytesRead += e.size;
            ++completedFiles;
            if (progress) progress(completedFiles, bytesRead, path_to_utf8(pf.path));
            ++finished;
        }
        if (failed || wasCancelled) abort.store(true, std::memory_order_relaxed);
        for (auto& w : workers) w.join();
        if (failed || wasCancelled || cancelled()) {
            // Cancellation and read failure are different outcomes. A cancelled
            // walk must not be reported as a corrupt dataset.
            out.state = (wasCancelled || cancelled()) ? "cancelled" : "failed";
            stampDuration();
            return out;
        }
    }

    // Byte-order sort on the canonical path: locale independent, and it is
    // what makes the fingerprint independent of walk order and of the worker
    // completion order.
    std::sort(entries.begin(), entries.end(),
              [](const Entry& a, const Entry& b) { return a.rel < b.rel; });

    out.fileCount = static_cast<std::uint64_t>(entries.size());
    for (const Entry& e : entries) out.totalBytes += e.size;

    if (entries.empty()) { stampDuration(); return out; }   // empty dataset stays not_available

    Sha256 manifest;
    for (const Entry& e : entries) {
        const std::string line = e.rel + ";" + std::to_string(e.size) + ";" + e.hash;
        manifest.update(reinterpret_cast<const unsigned char*>(line.data()), line.size());
        manifest.update(reinterpret_cast<const unsigned char*>("|"), 1);
    }
    out.fingerprint = manifest.finish();
    out.state = "measured";
    stampDuration();
    return out;
}

}
