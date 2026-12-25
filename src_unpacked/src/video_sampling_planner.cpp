#include "video_sampling_planner.h"

#include <cmath>

// E-3B planner implementation. Calibrated against the E-2A, E-2B and E-3A
// measurements; see docs/build-history/0.9.4.39, .40 and .41.
//
// Calibration facts this encodes, all measured rather than assumed:
//   * Exact sparse seek works and is byte-identical to the production sequential
//     sweep for h264 and mpeg4 (E-2B: pixel parity 13/14).
//   * It FAILS for hevc at 1080p: six seek strategies were measured and none
//     reached exactness (E-3A). hevc 1360x808 is exact, so the codec alone is
//     not the discriminator, but the only hevc evidence available at 1080p is a
//     failure, so hevc is treated conservatively rather than extrapolated.
//   * It fails whenever the GOP is not small relative to the sample spacing:
//     gop250 and a real gop225 file were both slower than sequential (E-2A).
//   * AV1 was undecodable when E-3A ran. dav1d support arrived later
//     (0.9.4.157); the planner/candidate codec gate remains conservative and
//     the G2 0.9.4.187 proof records explicit AV1 fallback telemetry.
//
// No filename, directory or personal path appears anywhere in this file. The
// rules read only codec, duration, fps, resolution and GOP confidence, which is
// what makes the result generalisable rather than fitted to one dataset.

namespace msf {

const char* samplingDecisionName(SamplingDecision d) {
    switch (d) {
        case SamplingDecision::SparseSeekCandidate: return "SparseSeekCandidate";
        case SamplingDecision::SparseSeekUnavailable: return "SparseSeekUnavailable";
        default: return "SequentialPreferred";
    }
}

const char* samplingReasonName(SamplingReason r) {
    switch (r) {
        case SamplingReason::ExactSparseVerified: return "ExactSparseVerified";
        case SamplingReason::CostNotAdvantageous: return "CostNotAdvantageous";
        case SamplingReason::ExactnessUnverified: return "ExactnessUnverified";
        case SamplingReason::GOPUnknown: return "GOPUnknown";
        case SamplingReason::HEVCFallback: return "HEVCFallback";
        case SamplingReason::SparseUnsupported: return "SparseUnsupported";
        case SamplingReason::PlannerDisabled: return "PlannerDisabled";
        default: return "SequentialSafe";
    }
}

const char* gopConfidenceName(GopConfidence c) {
    switch (c) {
        case GopConfidence::Known: return "GopKnown";
        case GopConfidence::Estimated: return "GopEstimated";
        default: return "GopUnavailable";
    }
}

namespace {

// E-3A: no seek strategy among av_seek_frame(BACKWARD), avformat_seek_file at
// three windows, AVSEEK_FLAG_ANY and avformat_flush reached exactness on the
// hevc 1080p sample. G2 (.187) records generated-4K executor parity, but the
// planner/candidate gate stays conservative until a separate Gate review.
bool codecExactnessBlocked(const std::string& codec) {
    return codec == "hevc" || codec == "av1" ||
           codec == "h265" || codec == "libdav1d" || codec == "av01";
}

// AV1 now decodes through libdav1d, but exact sparse has no adopted proof and
// remains gated. The historical SparseUnsupported reason label is retained for
// benchmark JSON compatibility until the Gate review.
bool codecUnsupported(const std::string& codec) {
    return codec == "av1" || codec == "libdav1d" || codec == "av01";
}

}  // namespace

namespace {
// Process-wide policy. Function-local so a static init order difference between
// translation units cannot change the default.
ExactnessPolicy& policyRef() {
    static ExactnessPolicy p = ExactnessPolicy::RefuseAll;
    return p;
}
}  // namespace

void setExactnessPolicy(ExactnessPolicy p) { policyRef() = p; }
ExactnessPolicy exactnessPolicy() { return policyRef(); }

SparseCandidateGate sparseCandidateGate(const std::string& codec) {
    SparseCandidateGate g;
    if (codec.empty()) return g;
    if (codecUnsupported(codec)) {
        g.decision = SamplingDecision::SparseSeekUnavailable;
        g.reason = SamplingReason::SparseUnsupported;
        return g;
    }
    // HEVC is blocked by measurement, not by preference; G2 generated-clip
    // executor parity is evidence for the Gate review, not a policy change.
    if (codecExactnessBlocked(codec)) {
        g.decision = SamplingDecision::SequentialPreferred;
        g.reason = SamplingReason::HEVCFallback;
        return g;
    }
    g.allowed = true;
    g.decision = SamplingDecision::SparseSeekCandidate;
    g.reason = SamplingReason::ExactnessUnverified;
    return g;
}

bool sparseCandidateCodecAllowed(const std::string& codec) {
    return sparseCandidateGate(codec).allowed;
}

bool canExactSparseSeek(const SamplingPlanInputs& in) {
    // E-3B: the whole capability gate is behind an explicit policy, and the
    // default refuses. Cost and confidence below are irrelevant until a codec
    // has a production-parity proof, because a fast inexact result is worth
    // nothing.
    if (exactnessPolicy() == ExactnessPolicy::RefuseAll) return false;
    if (!sparseCandidateCodecAllowed(in.codec)) return false;
    // Without a trustworthy GOP the seek cost cannot be estimated at all, and
    // the brief forbids estimating it from a guess.
    if (in.gopConfidence == GopConfidence::Unavailable) return false;
    if (in.gopConfidence == GopConfidence::Estimated) return false;
    if (!(in.gopFrames > 0.0)) return false;
    return true;
}

SamplingPlanResult planSampling(const SamplingPlanInputs& in) {
    SamplingPlanResult r;
    r.estimatedTotalFrames = (in.fps > 0.0) ? in.fps * in.durationSec : 0.0;
    r.estimatedSeekCount = (double)in.sampleCount;
    // Sequential decodes everything from the first sample to the last.
    r.estimatedSequentialWork = r.estimatedTotalFrames;
    // Sparse decodes roughly GOP/2 frames per sample, from the landing keyframe
    // to the target. GOP/2 is the standard expectation, not a measured constant.
    r.estimatedSparseWork = in.gopFrames > 0.0
                                ? (double)in.sampleCount * (in.gopFrames * 0.5)
                                : 0.0;

    // ---- gate 1: capability / correctness, before any cost reasoning ----
    if (codecUnsupported(in.codec)) {
        r.decision = SamplingDecision::SparseSeekUnavailable;
        r.reason = SamplingReason::SparseUnsupported;
        r.evidence = "EvidenceStrong";
        return r;
    }
    if (codecExactnessBlocked(in.codec)) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::HEVCFallback;
        r.evidence = "EvidenceStrong";
        return r;
    }

    // ---- gate 2: confidence ----
    if (in.gopConfidence == GopConfidence::Unavailable) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::GOPUnknown;
        r.evidence = "EvidenceMissing";
        return r;
    }
    if (in.gopConfidence == GopConfidence::Estimated) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::GOPUnknown;
        r.evidence = "EvidenceLimited";
        return r;
    }

    // ---- gate 3: cost ----
    // The cost model IS the comparison; there is deliberately no separate
    // GOP-versus-spacing threshold, because the brief forbids inventing one and
    // the measured data says a threshold contradicts the real boundary.
    //
    //   sequential work = total frames decoded by the sweep
    //   sparse work     = sampleCount * (GOP/2), landing keyframe to target
    //
    // Checked against the E-2A/E-2B measurements, all five resolve correctly:
    //   gop250 / 47 frames per sample  -> 2000 vs 750  -> sequential (measured loss)
    //   gop225 / 53 frames per sample  -> 1912 vs 902  -> sequential (measured loss)
    //   gop60  / 47 frames per sample  ->  480 vs 750  -> sparse    (measured win)
    //   gop30  / 56 frames per sample  ->  240 vs 900  -> sparse    (measured win)
    //   gop11  / 21 frames per sample  ->   33 vs 125  -> sparse    (measured win)
    const bool exactnessVerifiable = canExactSparseSeek(in);
    if (!exactnessVerifiable) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::ExactnessUnverified;
        r.evidence = "EvidenceLimited";
        return r;
    }
    if (r.estimatedTotalFrames <= 0.0 || r.estimatedSequentialWork <= 0.0) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::CostNotAdvantageous;
        r.evidence = "EvidenceMissing";
        return r;
    }
    // A plan with no samples has nothing to seek for, and an empty sparse work
    // estimate would otherwise compare as "free" and pass the cost test. That
    // is a real defect the selfcheck caught, not a theoretical one.
    if (in.sampleCount == 0) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::CostNotAdvantageous;
        r.evidence = "EvidenceMissing";
        return r;
    }
    if (r.estimatedSparseWork >= r.estimatedSequentialWork) {
        r.decision = SamplingDecision::SequentialPreferred;
        r.reason = SamplingReason::CostNotAdvantageous;
        r.evidence = "EvidenceStrong";
        return r;
    }

    // ---- gate 4: selection ----
    r.decision = SamplingDecision::SparseSeekCandidate;
    r.reason = SamplingReason::ExactSparseVerified;
    r.evidence = "EvidenceStrong";
    return r;
}

}  // namespace msf
