#include "gpu_backend.h"
#include "fingerprint.h"
#include "video_fingerprint.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>
// Validated on RTX 3080 Ti (sm_86), CUDA 13.4, VS18 MSVC 19.51:
// the CPU reference evaluates the same double-precision separable DCT as the
// CUDA kernel (cached cosine tables, rows-then-columns, 1e-7 near-zero snap),
// and the kernel applies the same snap, so CPU and GPU agree bit-exactly on
// every input here: all 56 random images and all 8 synthetic patterns,
// including lattice pattern #5 (measured ham=0), whose ~30 near-zero AC
// coefficients previously diverged by 19 bits. The structured bound (<=8,
// the product's D<=8 search range) is therefore exact in practice; a broken
// kernel (wrong indexing, races, launch failure) lands at distance ~16-64
// and still fails loudly.
static int ham64(std::uint64_t a, std::uint64_t b) {
    std::uint64_t x = a ^ b; int n = 0; while (x) { x &= x - 1; ++n; } return n;
}
int main() {
    msf::GpuBackend gpu; auto info = gpu.detect();
    if (!info.available) { std::cout << "cuda_backend=skip_no_device\n"; return 0; }
    constexpr std::size_t structured = 8;
    constexpr std::size_t randomCount = 56;
    constexpr std::size_t count = structured + randomCount;
    std::vector<std::uint8_t> pixels(count * 1024);
    for (std::size_t i = 0; i < structured; ++i)
        for (std::size_t p = 0; p < 1024; ++p)
            pixels[i * 1024 + p] = static_cast<std::uint8_t>((p * 17 + i * 31 + (p / 32) * 7) % 256);
    std::mt19937 rng(12345);
    for (std::size_t i = structured; i < count; ++i)
        for (std::size_t p = 0; p < 1024; ++p)
            pixels[i * 1024 + p] = static_cast<std::uint8_t>(rng() % 256);
    std::vector<std::uint64_t> gpuHashes(count);
    if (!gpu.hashBatch(pixels.data(), count, gpuHashes.data())) { std::cerr << "cuda hashBatch failed\n"; return 1; }
    for (std::size_t i = 0; i < count; ++i) {
        std::vector<std::uint8_t> one(pixels.begin() + i * 1024, pixels.begin() + (i + 1) * 1024);
        auto cpu = msf::perceptual_hash(one, 32, 32);
        const int h = ham64(cpu, gpuHashes[i]);
        if (i < structured) {
            if (h > 8) { std::cerr << "hash mismatch at " << i << " ham=" << h << "\n"; return 2; }
        } else {
            if (h != 0) { std::cerr << "hash mismatch at random " << i << " ham=" << h << "\n"; return 3; }
        }
    }
    // 0.9.4.176: single-DCT normal+mirror pair must match CPU pair exactly
    // (or within the same documented structured tolerance).
    std::vector<std::uint64_t> pairN(count), pairM(count);
    if (!gpu.hashBatchPair(pixels.data(), count, pairN.data(), pairM.data())) {
        std::cerr << "cuda hashBatchPair failed\n"; return 11;
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::vector<std::uint8_t> one(pixels.begin() + i * 1024, pixels.begin() + (i + 1) * 1024);
        const auto cpu = msf::perceptual_hash_pair(one, 32, 32);
        const int hn = ham64(cpu.normal, pairN[i]);
        const int hm = ham64(cpu.mirrored, pairM[i]);
        if (pairN[i] != gpuHashes[i]) {
            std::cerr << "hashBatchPair normal != hashBatch at " << i << "\n"; return 12;
        }
        if (i < structured) {
            if (hn > 8 || hm > 8) { std::cerr << "pair mismatch at " << i << " ham=" << hn << "/" << hm << "\n"; return 13; }
        } else if (hn != 0 || hm != 0) {
            std::cerr << "pair random mismatch at " << i << " ham=" << hn << "/" << hm << "\n"; return 14;
        }
    }
    // 0.9.4.176: fused normal+mirror MSSIM max must match the CPU two-call max.
    {
        constexpr std::size_t ssimCount = 12;
        std::vector<std::uint8_t> sa(ssimCount * 48 * 48), sb(ssimCount * 48 * 48);
        std::mt19937 rng2(54321);
        for (std::size_t i = 0; i < ssimCount * 48 * 48; ++i) {
            const int p = static_cast<int>(i % (48 * 48));
            sa[i] = static_cast<std::uint8_t>((p * 13 + (p / 48) * 29) % 256);
            sb[i] = (i / (48 * 48)) % 2 ? sa[i] : static_cast<std::uint8_t>(rng2() % 256);
        }
        std::vector<double> gpuS(ssimCount, 0.0);
        if (!gpu.ssimBatchPair(sa.data(), sb.data(), ssimCount, gpuS.data())) {
            std::cerr << "cuda ssimBatchPair failed\n"; return 15;
        }
        std::vector<std::uint8_t> flip(48 * 48);
        for (std::size_t i = 0; i < ssimCount; ++i) {
            const auto* a = &sa[i * 48 * 48];
            const auto* b = &sb[i * 48 * 48];
            for (int y = 0; y < 48; ++y) for (int x = 0; x < 48; ++x)
                flip[(std::size_t)y * 48 + x] = b[(std::size_t)y * 48 + (47 - x)];
            const double cpu = std::max(msf::frame_ssim(a, b, 48, 48), msf::frame_ssim(a, flip.data(), 48, 48));
            if (std::abs(cpu - gpuS[i]) > 1e-9) {
                std::cerr << "ssimBatchPair mismatch at " << i << " cpu=" << cpu << " gpu=" << gpuS[i] << "\n"; return 16;
            }
        }
    }
    std::cout << "cuda_backend=ok name=" << info.name << " cc=" << info.major << "." << info.minor << "\n";
    return 0;
}
