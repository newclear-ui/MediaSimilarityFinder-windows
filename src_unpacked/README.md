# MediaSimilarityFinder

- [English](README.en.md) / [한국어](README.ko.md)
- Current development version: **0.9.4.190** (engine 1.5.2, DB 1.0.6, cache 11, benchmark schema 9; CPU 146/146, GPU 147/147 CTest; official baseline 0.9.2.32; TemporalAnchorV3 is experimental opt-in, LegacyV3 is the default; Modern UI is the default with Classic selectable in Settings; G2 exact sparse 4K H.264/HEVC/AV1 parity/fallback proof recorded, default remains RefuseAll/sequential pending Gate review; G2 test probes PATH for encoder-capable FFmpeg; remaining dataset/validation scripts now use Recycle Bin-safe removal and D:\Temp\OpenCodeWork, build scripts retry once with --parallel 1 on the known z-applocal MSB3075 parallel failure, test fixture ffmpeg calls use captureSilent via tests/test_support.h, and the G2 4K test covers rejection/cancel/beyond-EOF edge checks). Full history: `docs/build-history/` and `docs/version-index.md`; current state: `docs/state/current.en.md`.

> Session start: [`docs/llms.txt`](docs/llms.txt) → [`docs/state/current.en.md`](docs/state/current.en.md) · agent rules: [`../AGENTS.md`](../AGENTS.md), [`AGENTS.md`](AGENTS.md)
