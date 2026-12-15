#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace stepify {

// Shared parameter block. Stored in a named file mapping so the tray app can
// update it and the APO can read it without registry access on the RT path.
// The struct is POD and versioned; writers increment `version` last (with
// Release semantics) and readers read it first (Acquire) to get a consistent
// snapshot. A torn read is harmless (next buffer fixes it) but we avoid it.
struct Params {
    uint32_t version = 1;      // bumped on every write
    uint32_t enabled = 1;      // 0 = bypass

    // Compressor parameters (user-editable)
    float thresholdDb = -24.0f; // dBFS, level above which compression starts
    float ratio = 4.0f;         // 1.0 = off, 20.0 = limiter-ish
    float kneeDb = 6.0f;        // soft knee width in dB (0 = hard knee)
    float attackMs = 10.0f;     // envelope attack
    float releaseMs = 150.0f;   // envelope release
    float makeupDb = 0.0f;      // output gain in dB

    // Reserved for future use / alignment
    float reserved[4] = {0, 0, 0, 0};
};

static_assert(sizeof(Params) == 48, "Params size/layout changed; keep it POD and stable");

// Use Global namespace so the APO (running in audiodg.exe, session 0) can
// see the mapping created by the tray app (user session).
inline constexpr wchar_t kMappingName[] = L"Global\\StepifyLoudnessParams_v1";
inline constexpr wchar_t kEventName[] = L"Global\\StepifyLoudnessParamsEvent_v1";
inline constexpr wchar_t kRegKey[] = L"Software\\StepifyLoudness";
inline constexpr wchar_t kRegValue[] = L"Params";

inline float Clamp(float v, float lo, float hi) {
    return (std::max)(lo, (std::min)(v, hi));
}

inline Params Sanitize(Params p) {
    p.enabled = p.enabled ? 1u : 0u;
    p.thresholdDb = Clamp(p.thresholdDb, -80.0f, 0.0f);
    p.ratio = Clamp(p.ratio, 1.0f, 20.0f);
    p.kneeDb = Clamp(p.kneeDb, 0.0f, 24.0f);
    p.attackMs = Clamp(p.attackMs, 0.1f, 500.0f);
    p.releaseMs = Clamp(p.releaseMs, 10.0f, 5000.0f);
    p.makeupDb = Clamp(p.makeupDb, -12.0f, 24.0f);
    return p;
}

inline float DbToLin(float db) {
    return std::pow(10.0f, db / 20.0f);
}

inline float LinToDb(float lin) {
    constexpr float kEps = 1e-9f;
    return 20.0f * std::log10((std::max)(lin, kEps));
}

} // namespace stepify
