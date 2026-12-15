#pragma once

#include "Params.h"

#include <algorithm>
#include <cmath>

namespace stepify {

// No-lookahead, soft-knee, RMS-level compressor.
// - Zero algorithmic latency: operates on the current sample/buffer only.
// - One envelope state per channel (stereo/multichannel safe).
// - Not real-time-allocating: caller owns the per-channel envelope array.
//
// This is the DSP core shared by the APO. It is intentionally simple and
// deterministic so it can run inside the audio engine.
class Compressor {
public:
    static constexpr int kMaxChannels = 8;

    void Reset() {
        for (int i = 0; i < kMaxChannels; ++i) m_env[i] = 0.0f;
        m_sampleRate = 0.0f;
        m_attackCoeff = 0.0f;
        m_releaseCoeff = 0.0f;
        m_cachedVersion = 0;
    }

    void Prepare(float sampleRate) {
        if (sampleRate <= 0.0f) sampleRate = 48000.0f;
        m_sampleRate = sampleRate;
        // Force coefficient recompute on next Process call.
        m_cachedVersion = 0;
    }

    // Process interleaved float32 samples in-place.
    // samples: interleaved buffer, frameCount * channelCount floats.
    // channelCount: 1..kMaxChannels (extra channels are passed through).
    void Process(float* samples, int frameCount, int channelCount, const Params& params) {
        if (!samples || frameCount <= 0 || channelCount <= 0) return;
        if (!params.enabled) return;

        UpdateCoeffs(params);

        const float makeup = DbToLin(params.makeupDb);
        const float thresholdDb = params.thresholdDb;
        const float ratio = (std::max)(params.ratio, 1.0f);
        const float kneeDb = (std::max)(params.kneeDb, 0.0f);
        const float halfKnee = kneeDb * 0.5f;
        const int channels = channelCount;

        for (int i = 0; i < frameCount; ++i) {
            for (int ch = 0; ch < channels; ++ch) {
                float* s = &samples[i * channels + ch];
                const float x = *s;
                const float level = std::fabs(x);

                // Envelope follower (peak/RMS-ish smoothing of level).
                const int envIdx = (ch < kMaxChannels) ? ch : (kMaxChannels - 1);
                float env = m_env[envIdx];
                const float coeff = (level > env) ? m_attackCoeff : m_releaseCoeff;
                env = coeff * env + (1.0f - coeff) * level;
                // Denormal guard
                if (env < 1e-20f) env = 0.0f;
                m_env[envIdx] = env;

                // Gain computer in dB domain.
                const float levelDb = LinToDb(env);
                const float overDb = levelDb - thresholdDb;

                float gainDb = 0.0f;
                if (kneeDb > 0.0f && overDb > -halfKnee && overDb < halfKnee) {
                    // Soft knee region.
                    const float xk = overDb + halfKnee;
                    gainDb = ((1.0f / ratio) - 1.0f) * (xk * xk) / (2.0f * kneeDb);
                } else if (overDb >= halfKnee) {
                    // Above knee: full compression.
                    const float compressedDb = thresholdDb + overDb / ratio;
                    gainDb = compressedDb - levelDb;
                } else {
                    // Below knee: no compression.
                    gainDb = 0.0f;
                }

                const float gain = DbToLin(gainDb) * makeup;
                *s = x * gain;
            }
        }
    }

private:
    void UpdateCoeffs(const Params& params) {
        // Recompute only when relevant params change or sample rate changes.
        // We key off version + sample rate; cheap check per buffer.
        const uint32_t key = params.version ^ static_cast<uint32_t>(m_sampleRate);
        if (key == m_cachedKey && m_sampleRate == m_cachedSampleRate) return;

        const float sr = (m_sampleRate > 0.0f) ? m_sampleRate : 48000.0f;
        m_attackCoeff = TimeToCoeff(params.attackMs, sr);
        m_releaseCoeff = TimeToCoeff(params.releaseMs, sr);
        m_cachedKey = key;
        m_cachedSampleRate = m_sampleRate;
        m_cachedVersion = params.version;
    }

    static float TimeToCoeff(float ms, float sampleRate) {
        const float t = (std::max)(ms, 0.1f) / 1000.0f;
        // Exponential smoothing coefficient for one-sample step.
        return std::exp(-1.0f / (t * sampleRate));
    }

    float m_env[kMaxChannels] = {0};
    float m_sampleRate = 48000.0f;
    float m_attackCoeff = 0.0f;
    float m_releaseCoeff = 0.0f;
    uint32_t m_cachedVersion = 0;
    uint32_t m_cachedKey = 0;
    float m_cachedSampleRate = 0.0f;
};

} // namespace stepify
