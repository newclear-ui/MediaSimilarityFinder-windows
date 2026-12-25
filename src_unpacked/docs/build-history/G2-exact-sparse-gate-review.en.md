# G2 Exact Sparse Gate / Policy Review

- Date: 2026-12-26
- Base version: `0.9.4.193` (docs-only decision record; no product code, policy, engine, DB, schema, cache, or verdict change)
- Review ID: `G2-GATE-193`
- Evidence origin: `0.9.4.183`, `0.9.4.187`, `0.9.4.193` build-history and the `.193` 5-run cold re-measurement
- Scope: G2 follow-up Gate/policy review requested by `0.9.4.187`

## 1. Decision summary

| Question from `.187` | Decision |
|---|---|
| (a) Lift the HEVC/AV1 codec gates? | **NO — retained.** HEVC stays `SequentialPreferred` / `HEVCFallback`; AV1 stays `SparseSeekUnavailable` / `SparseUnsupported`. |
| (b) Wire H.264/all candidate validation into the production planner/cost gate? | **NO — validation-only opt-in retained.** `MSF_VIDEO_SAMPLING=sparse-candidate` remains an explicit validation switch; the default planner path stays off/sequential. |
| (c) Promote the default `ExactnessPolicy::RefuseAll` / sequential policy? | **NO — retained.** Default production scanning remains sequential. |
| Default policy after review | `ExactnessPolicy::RefuseAll` / sequential; production sparse seek stays refused (`NOT ACCEPTED` verdict unchanged). |
| Gate review status | **COMPLETE — no promotion; default and HEVC/AV1 gates retained.** |

This review does **not** promote any existing verdict or policy. It records a completed
policy decision after the G2 proof and closes the "separate Gate/policy review pending"
queue item. No source code changed with this record.

## 2. Evidence reviewed

### 2.1 G2 4K proof (0.9.4.187, re-verified in 0.9.4.193 CPU/GPU CTest)

- `video_sparse_4k_test` generates 4K 30 fps 4 s H.264 (8-bit), HEVC (10-bit, open-GOP), and
  AV1 (10-bit) clips and verifies 157 checks (149 from `.187` plus 8 rejection/cancel/EOF
  edge checks from `.190`): executor 96x96/32x32 pixel + timestamp parity against sequential
  (default HW-first and forced SW), fingerprint-engine and real `MediaSearchEngine::scan`
  fingerprint/anchor equality, explicit HEVC/AV1 fallback telemetry (`HEVCFallback`,
  `SparseUnsupported`), and cleared-output rejection paths.
- `.193` CPU/GPU full CTest passed 146/146 and 147/147, including `video_sparse_4k_test`
  (50.38 s CPU, 46.73 s GPU; no local SKIP).
- Existing `.187` 219-sample and 1,000-sample sparse-candidate runs were field-identical to
  the default/previous DBs (all `size`, fingerprint, mirror, six crops, kind, duration,
  `analysis_failed` fields differ 0; same candidate/group/failure counters).

### 2.2 5-run cold re-measurement (0.9.4.193, this review)

- Dataset: historical 219-sample set `D:\Temp\OpenCodeWork\msf_hist_eval\media`
  (18,476,954,712 B, fingerprint `7b5dbc93082dfb96513a3e2fedc0c070ef395fe1016ca014e4b3953e0588600c`).
- Method: fresh portable copy per run (`.193` stage), fresh index, `--scan <dataset> --media videos`,
  default environment versus `MSF_VIDEO_SAMPLING=sparse-candidate`, 5 runs each in alternating
  ABBA-style order (D/S, S/D, D/S, S/D, D/S). External wall is measured around the process;
  telemetry is parsed from the `stages ...` line.
- Results:

| Metric (ms unless noted) | Default: median (min–max; range) | Sparse-candidate: median (min–max; range) | Ratio / note |
|---|---:|---:|---|
| External wall | 348,793.966 (346,001.110–367,750.659; 21,749.549) | 96,222.982 (95,274.712–97,047.916; 1,773.204) | 3.6249×; saving 252,570.984 ms (72.41%) |
| External mean | 352,177.492 | 96,198.130 | — |
| Telemetry `wallMs` | 348,090.833 (345,305.150–365,478.190; 20,173.040) | 95,470.488 (94,569.000–96,267.721; 1,698.721) | — |
| `walkMs` | 331,057.747 (328,283.482–348,501.641; 20,218.159) | 78,268.178 (76,888.518–78,382.506; 1,493.988) | — |
| `videoStageMs` | 322,301.202 (318,547.657–337,607.010; 19,059.353) | 68,298.787 (66,436.699–69,741.840; 3,305.141) | — |
| `videoBuildMs` (sum) | 2,683,717.957 (2,618,272.539–2,863,275.267; 245,002.728) | 611,487.003 (594,772.882–624,780.538; 30,007.656) | — |
| `videoDecodeMs` | 2,682,144.732 (2,616,701.998–2,861,360.737; 244,658.739) | 610,108.181 (593,296.896–621,542.389; 28,245.493) | — |
| `videoDecodedFrames` | 1,365,605 (all 5 runs; range 0) | 111,974 (all 5 runs; range 0) | 12.1957× fewer |
| `videoSampledFrames` / `videoKeptFrames` | 6,149 / 1,621 (all 5) | 6,149 / 1,621 (all 5) | identical |
| `videoHwFiles` | 52 (min 42, max 52; one run 42) | 52 (all 5) | one default run had SW probe variation; all fields/counters identical |
| `datasetFingerprintMs` | 17,027.805 (16,967.337–17,450.624; 483.287) | 17,690.585 (17,208.592–17,925.649; 717.057) | — |

- All 10 runs exited 0 with `scanned=219 added=219 analyzed=219 failed=0 candidates=169 groups=132 indexedVideos=219 videoCandidatePairs=169`.
- Parity: all 219 `files` rows (all 15 columns) have the same SHA-256 row digest
  `579e5263179e42aa290de4625ebc133ecbadbb057283ff0d1fc7d0e2350c37bc` across all 10
  runs, and that digest is identical to the `.187` sparse reference DB `g2_187_hist_run` (219 rows).
- Default-run external variation (range 21.7 s) is dominated by `walkMs` variation
  (range 20.2 s); sparse-candidate external range was 1.77 s. The measured 3.6249×
  ratio is validation-mode evidence only, not a production default performance claim.
  One default run recorded `videoHwFiles=42` instead of 52 with identical fingerprints
  and counters (per-type probe variation), which does not affect parity.

### 2.3 Code/policy inspection

- `sparseCandidateGate(codec)` allows only non-HEVC/non-AV1 codecs (H.264/MPEG-4/other known
  codecs) in validation mode; HEVC returns `SequentialPreferred`/`HEVCFallback` and AV1
  returns `SparseSeekUnavailable`/`SparseUnsupported`.
- `planSampling()` refuses sparse when `codecUnsupported`/`codecExactnessBlocked` applies,
  when GOP confidence is not `Known`, and when `canExactSparseSeek()` is false.
  `canExactSparseSeek()` requires `ExactnessPolicy::AllowVerified` (default is `RefuseAll`).
- Production `VideoFingerprintEngine::build()` enters the candidate branch only when
  `MSF_VIDEO_SAMPLING` is exactly `sparse-candidate`; with the variable unset, the planner
  is disabled and the sequential sweep runs. With `adaptive`/`forced-sparse`, the default
  `RefuseAll` policy still blocks sparse selection.
- The production scan path currently supplies `GopConfidence::Estimated` (or `Unavailable`)
  from the container index, never `Known`. Therefore even setting `AllowVerified` alone
  would not make the planner select sparse; a validated cost gate / `Known` evidence path
  does not exist yet. Candidate mode intentionally bypasses the planner cost decision for
  validation measurement from all eligible files.

### 2.4 E-3B and G2 limits still in force

- The original E-3B real-world 4K H.264 counterexample file was not preserved and could not
  be retested; G2's 4K evidence is synthetic `testsrc2` clips.
- HEVC has an earlier 1080p exactness failure (E-3A); the synthetic 4K open-GOP clip parity
  does not prove general real-library HEVC landing/seek exactness.
- AV1 sparse exactness has generated-clip parity only; no production proof exists.
- Candidate mode shares cache identity with the default path and remains validation-only;
  mixing it into a production index is not allowed.
- Integrated/low-end GPU validation remains DEFERRED (no additional GPU, user decision
  2026-12-21); NVDEC production adoption remains **NO** (F-1 CONDITIONAL).

## 3. Policy decision and rationale

1. **HEVC/AV1 gates retained** — G2's generated clips prove the executor/gate mechanics and
   explicit fallback telemetry, not codec-general production parity; lifting these gates
   would contradict the recorded E-3A HEVC failure and the absence of AV1 proof.
2. **H.264 candidate validation stays opt-in** — the G2 proof supports the opt-in validation
   path (and 219/1,000 parity), but the production planner has no `GopConfidence::Known`
   evidence or validated cost gate; candidate mode intentionally bypasses cost selection.
   Promoting it to default would remove a conservative gate without satisfying its contract.
3. **Default `ExactnessPolicy::RefuseAll`/sequential retained** — default promotion requires
   real-library 4K parity (including the original E-3B case if recovered), cost-gate wiring,
   5-run cold statistics across acceptance datasets, and a cache identity/exposure decision.
   The current evidence does not satisfy these conditions.
4. **No verdict changed** — Node E closure and `NOT ACCEPTED` sparse-seek verdict stand;
   `sparse-candidate` validation-mode PASS (`.183`/`.187`) stands; G2 proof status stands.

## 4. Revisit conditions (required before any promotion)

1. Recover/re-test real-library 4K H.264 (original E-3B file if available) plus real-library
   4K HEVC/AV1, with sequential-vs-sparse pixel/timestamp/fingerprint parity.
2. Produce `GopConfidence::Known` (packet key flags corroborated with decoded I-frames) or
   another measured cost gate, and prove sequential fallback on long-GOP/small-sample files
   where sparse is not cheaper.
3. Complete 5-run cold statistics (median/min/max/range) on the acceptance datasets,
   including real-library 4K and mixed codec files, with parity checks each run.
4. Define cache identity/exposure: ensure sparse and sequential fingerprints cannot silently
   mix; decide whether candidate mode remains diagnostic or becomes a production mode, and
   record engine/cache version implications if fingerprints ever differ.
5. HEVC/AV1 gates require codec-specific real-library exactness proofs and executor landing/
   EOF/cancel checks beyond the current generated-clip proof.
6. Run a new Gate/policy review with that evidence; the default stays `RefuseAll`/sequential
   until then.

## 5. Verification / record

- Five-run cold results: default external median 348,793.966 ms (min 346,001.110, max 367,750.659, range 21,749.549, mean 352,177.492) vs sparse-candidate median 96,222.982 ms (min 95,274.712, max 97,047.916, range 1,773.204, mean 96,198.130); median ratio 3.6249× (saving 252,570.984 ms, 72.41%); decoded frames 1,365,605 vs 111,974 (12.1957× fewer); sampled/kept 6,149/1,621 identical; all 10 runs exit 0.
- Parity comparison: all 10 runs had `scanned=219 added=219 analyzed=219 failed=0 candidates=169 groups=132 indexedVideos=219 videoCandidatePairs=169`; all 219 DB `files` rows (15 columns) hashed to `579e5263179e42aa290de4625ebc133ecbadbb057283ff0d1fc7d0e2350c37bc` in every run, identical to the `.187` sparse reference DB `g2_187_hist_run` (219 rows). One default run had `videoHwFiles=42` vs 52 (probe variation) with zero field/counter differences.
- `.193` baseline verification: CPU CTest 146/146, GPU CTest 147/147, CPU/GPU `/W4` project
  warnings 0, 4 binaries `0.9.4.193`, `scripts/check_docs.ps1` OK.
- No product source change in this review; engine 1.5.2 / DB 1.0.6 / schema 9 / cache 11 /
  protocol 1 unchanged.

## 6. References

- `docs/build-history/0.9.4.183.en.md` — exact sparse/sample-only candidate validation (opt-in)
- `docs/build-history/0.9.4.187.en.md` — G2 4K H.264/HEVC/AV1 parity/fallback proof
- `docs/build-history/0.9.4.193.en.md` — MSVC `/W4` baseline build/test
- `docs/worklog/0.9.4-part4.en.md` — session record
- `docs/development-roadmap.en.md` — Node E closure/update
- `docs/architecture/video-similarity-search.en.md` — sparse-seek policy reference
