#include "StepifyApo.h"

#include <algorithm>
#include <new>
#include <propidl.h>
#include <functiondiscoverykeys_devpkey.h>

using namespace stepify;

namespace stepify {
// {D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}
extern "C" const GUID CLSID_StepifyApo = {
    0xd3a8f9b2, 0x6c1e, 0x4a5d, {0x9e, 0x7f, 0x2b, 0x8c, 0x4d, 0x1a, 0xf, 0x3e}};
}

namespace {
const GUID kEffectId = stepify::CLSID_StepifyApo;

static float FrameRate(const UNCOMPRESSEDAUDIOFORMAT* f) {
    return f ? static_cast<float>(f->dwSamplesPerSec) : 48000.0f;
}

} // namespace

StepifyApo::StepifyApo() {
    m_params = Sanitize(Params{});
}

StepifyApo::~StepifyApo() {
    if (m_inputFormat) { m_inputFormat->Release(); m_inputFormat = nullptr; }
    if (m_outputFormat) { m_outputFormat->Release(); m_outputFormat = nullptr; }
    m_store.Close();
}

HRESULT StepifyApo::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;

    if (riid == __uuidof(IUnknown) ||
        riid == __uuidof(IAudioProcessingObject) ||
        riid == __uuidof(IAudioProcessingObjectRT)) {
        *ppv = static_cast<IAudioProcessingObjectRT*>(this);
    } else if (riid == __uuidof(IAudioProcessingObjectConfiguration)) {
        *ppv = static_cast<IAudioProcessingObjectConfiguration*>(this);
    } else if (riid == __uuidof(IAudioSystemEffects)) {
        *ppv = static_cast<IAudioSystemEffects*>(this);
    } else if (riid == __uuidof(IAudioSystemEffects2)) {
        *ppv = static_cast<IAudioSystemEffects2*>(this);
    } else if (riid == __uuidof(IAudioSystemEffects3)) {
        *ppv = static_cast<IAudioSystemEffects3*>(this);
    } else if (riid == __uuidof(IAudioProcessingObjectNotifications)) {
        *ppv = static_cast<IAudioProcessingObjectNotifications*>(this);
    } else {
        return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
}

ULONG StepifyApo::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&m_ref));
}

ULONG StepifyApo::Release() {
    const ULONG ref = static_cast<ULONG>(InterlockedDecrement(&m_ref));
    if (ref == 0) {
        delete this;
    }
    return ref;
}

HRESULT StepifyApo::GetLatency(HNSTIME* pTime) {
    if (!pTime) return E_POINTER;
    // No lookahead, no extra buffering: zero added latency.
    *pTime = 0;
    return S_OK;
}

HRESULT StepifyApo::Initialize(UINT32 cbDataSize, BYTE* pbyData) {
    UNREFERENCED_PARAMETER(cbDataSize);
    UNREFERENCED_PARAMETER(pbyData);
    // Best-effort param store open (defaults are fine if this fails).
    EnsureParamsOpen();
    m_params = m_store.IsOpen() ? m_store.Read() : Sanitize(Params{});
    return S_OK;
}

void StepifyApo::EnsureParamsOpen() {
    if (!m_store.IsOpen()) {
        m_store.OpenReadOnly();
    }
}

void StepifyApo::RefreshParamsIfDue() {
    // Called on the RT thread. Poll every 64 buffers (~typical 10ms buffers => ~640ms).
    if ((m_processCounter++ & 63u) != 0u) return;
    EnsureParamsOpen();
    if (m_store.IsOpen()) {
        m_params = m_store.Read();
    }
}

bool StepifyApo::IsFloat32Format(const UNCOMPRESSEDAUDIOFORMAT* fmt) {
    if (!fmt) return false;
    return (fmt->guidFormatType == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && fmt->dwBytesPerSample == 4 && fmt->wValidBitsPerSample == 32)
        || (fmt->guidFormatType == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && fmt->wBitsPerSample == 32);
}

HRESULT StepifyApo::CloneFormat(const UNCOMPRESSEDAUDIOFORMAT* src, IAudioMediaType** ppDst) {
    if (!src || !ppDst) return E_POINTER;
    *ppDst = nullptr;

    // Build a WAVEFORMATEXTENSIBLE from the uncompressed format and create an
    // IAudioMediaType from it. This avoids depending on sample-only helpers.
    WAVEFORMATEXTENSIBLE wfx{};
    wfx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wfx.Format.nChannels = static_cast<WORD>(src->dwChannels);
    wfx.Format.nSamplesPerSec = src->dwSamplesPerSec;
    wfx.Format.wBitsPerSample = static_cast<WORD>(src->dwBytesPerSampleContainer * 8);
    wfx.Format.nBlockAlign = static_cast<WORD>(src->dwSamplesPerFrame * src->dwBytesPerSample);
    wfx.Format.nAvgBytesPerSec = src->dwSamplesPerSec * wfx.Format.nBlockAlign;
    wfx.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    wfx.Samples.wValidBitsPerSample = src->wValidBitsPerSample;
    wfx.dwChannelMask = src->dwChannelMask;
    wfx.SubFormat = src->guidFormatType;

    return CreateAudioMediaType(reinterpret_cast<const WAVEFORMATEX*>(&wfx), sizeof(WAVEFORMATEXTENSIBLE),
                                reinterpret_cast<IAudioMediaType**>(ppDst));
}

bool StepifyApo::FormatsMatch(const UNCOMPRESSEDAUDIOFORMAT* a, const UNCOMPRESSEDAUDIOFORMAT* b) {
    if (!a || !b) return false;
    return a->guidFormatType == b->guidFormatType &&
           a->dwSamplesPerSec == b->dwSamplesPerSec &&
           a->dwChannels == b->dwChannels &&
           a->dwBytesPerSample == b->dwBytesPerSample &&
           a->wBitsPerSample == b->wBitsPerSample &&
           a->dwSamplesPerFrame == b->dwSamplesPerFrame;
}

HRESULT StepifyApo::IsInputFormatSupported(IAudioMediaType* pOppositeFormat,
                                           IAudioMediaType* pRequestedInputFormat,
                                           IAudioMediaType** ppSupportedInputFormat) {
    UNREFERENCED_PARAMETER(pOppositeFormat);
    if (!pRequestedInputFormat) return E_POINTER;
    if (ppSupportedInputFormat) *ppSupportedInputFormat = nullptr;

    const UNCOMPRESSEDAUDIOFORMAT* in = pRequestedInputFormat->GetUncompressedAudioFormat();
    if (!in) return E_INVALIDARG;

    // We operate on the Windows audio engine mix format: IEEE float32.
    if (IsFloat32Format(in)) {
        if (ppSupportedInputFormat) {
            return CloneFormat(in, ppSupportedInputFormat);
        }
        return S_OK;
    }

    // Suggest float32 with the same channel/rate layout.
    if (ppSupportedInputFormat) {
        UNCOMPRESSEDAUDIOFORMAT suggested = *in;
        suggested.guidFormatType = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        suggested.wBitsPerSample = 32;
        suggested.wValidBitsPerSample = 32;
        suggested.dwBytesPerSample = 4;
        suggested.dwBytesPerSampleContainer = 4;
        suggested.dwSamplesPerFrame = suggested.dwChannels;
        suggested.dwAvgBytesPerSec = suggested.dwSamplesPerSec * suggested.dwSamplesPerFrame * 4;
        return CloneFormat(&suggested, ppSupportedInputFormat);
    }
    return S_FALSE;
}

HRESULT StepifyApo::IsOutputFormatSupported(IAudioMediaType* pOppositeFormat,
                                            IAudioMediaType* pRequestedOutputFormat,
                                            IAudioMediaType** ppSupportedOutputFormat) {
    // We do not change format: output must match input (opposite).
    if (!pOppositeFormat || !pRequestedOutputFormat) return E_POINTER;
    if (ppSupportedOutputFormat) *ppSupportedOutputFormat = nullptr;

    const UNCOMPRESSEDAUDIOFORMAT* opposite = pOppositeFormat->GetUncompressedAudioFormat();
    const UNCOMPRESSEDAUDIOFORMAT* requested = pRequestedOutputFormat->GetUncompressedAudioFormat();
    if (!opposite || !requested) return E_INVALIDARG;

    // Require float32 (mix format) and matching layout.
    if (IsFloat32Format(opposite) && FormatsMatch(opposite, requested)) {
        if (ppSupportedOutputFormat) {
            return CloneFormat(requested, ppSupportedOutputFormat);
        }
        return S_OK;
    }

    // Suggest the opposite (input) format.
    if (ppSupportedOutputFormat) {
        return CloneFormat(opposite, ppSupportedOutputFormat);
    }
    return S_FALSE;
}

HRESULT StepifyApo::GetInputChannelCount(UINT32* pu32ChannelCount) {
    if (!pu32ChannelCount) return E_POINTER;
    // 0 = no constraint; we follow the endpoint mix format.
    *pu32ChannelCount = 0;
    return S_OK;
}

HRESULT StepifyApo::GetRegistrationProperties(APO_REG_PROPERTIES** ppRegProps) {
    if (!ppRegProps) return E_POINTER;
    *ppRegProps = nullptr;
    // The audio engine uses registry properties; returning none is acceptable
    // when registration is done via registry. Keep this minimal.
    return E_NOTIMPL;
}

HRESULT StepifyApo::CalcInputFrames(UINT32 u32OutputFrameCount, UINT32* pu32InputFrameCount) {
    if (!pu32InputFrameCount) return E_POINTER;
    // 1:1, no lookahead / no latency.
    *pu32InputFrameCount = u32OutputFrameCount;
    return S_OK;
}

HRESULT StepifyApo::CalcOutputFrames(UINT32 u32InputFrameCount, UINT32* pu32OutputFrameCount) {
    if (!pu32OutputFrameCount) return E_POINTER;
    *pu32OutputFrameCount = u32InputFrameCount;
    return S_OK;
}

HRESULT StepifyApo::Reset() {
    m_compressor.Reset();
    m_compressor.Prepare(m_sampleRate);
    return S_OK;
}

HRESULT StepifyApo::LockForProcess(UINT32 u32NumInputConnections,
                                   APO_CONNECTION_DESCRIPTOR** ppInputConnections,
                                   UINT32 u32NumOutputConnections,
                                   APO_CONNECTION_DESCRIPTOR** ppOutputConnections) {
    if (m_locked) return APOERR_ALREADY_LOCKED;
    if (u32NumInputConnections != 1 || u32NumOutputConnections != 1) return E_INVALIDARG;
    if (!ppInputConnections || !ppOutputConnections || !ppInputConnections[0] || !ppOutputConnections[0]) {
        return E_POINTER;
    }

    auto* inConn = ppInputConnections[0];
    auto* outConn = ppOutputConnections[0];
    if (!inConn->pFormat || !outConn->pFormat) return E_POINTER;

    const UNCOMPRESSEDAUDIOFORMAT* inFmt = inConn->pFormat->GetUncompressedAudioFormat();
    const UNCOMPRESSEDAUDIOFORMAT* outFmt = outConn->pFormat->GetUncompressedAudioFormat();
    if (!inFmt || !outFmt) return E_INVALIDARG;
    if (!IsFloat32Format(inFmt) || !FormatsMatch(inFmt, outFmt)) return APOERR_FORMAT_NOT_SUPPORTED;

    // Cache format.
    m_channelCount = inFmt->dwChannels;
    m_sampleRate = FrameRate(inFmt);
    m_bytesPerSample = inFmt->dwBytesPerSample;
    m_isFloat = IsFloat32Format(inFmt);

    m_compressor.Reset();
    m_compressor.Prepare(m_sampleRate);

    EnsureParamsOpen();
    m_params = m_store.IsOpen() ? m_store.Read() : Sanitize(Params{});

    // Hold references to formats (optional, but tidy).
    if (m_inputFormat) { m_inputFormat->Release(); m_inputFormat = nullptr; }
    if (m_outputFormat) { m_outputFormat->Release(); m_outputFormat = nullptr; }
    m_inputFormat = inConn->pFormat;
    m_inputFormat->AddRef();
    m_outputFormat = outConn->pFormat;
    m_outputFormat->AddRef();

    m_locked = true;
    return S_OK;
}

HRESULT StepifyApo::UnlockForProcess(void) {
    m_locked = false;
    if (m_inputFormat) { m_inputFormat->Release(); m_inputFormat = nullptr; }
    if (m_outputFormat) { m_outputFormat->Release(); m_outputFormat = nullptr; }
    return S_OK;
}

void StepifyApo::APOProcess(UINT32 u32NumInputConnections,
                            APO_CONNECTION_PROPERTY** ppInputConnections,
                            UINT32 u32NumOutputConnections,
                            APO_CONNECTION_PROPERTY** ppOutputConnections) {
    // Real-time audio thread: NO allocations, NO locks, NO I/O, NO registry.
    if (u32NumInputConnections < 1 || u32NumOutputConnections < 1 ||
        !ppInputConnections || !ppOutputConnections) {
        return;
    }

    APO_CONNECTION_PROPERTY* inProp = ppInputConnections[0];
    APO_CONNECTION_PROPERTY* outProp = ppOutputConnections[0];
    if (!inProp || !outProp) return;

    const UINT32 validFrames = inProp->u32ValidFrameCount;
    const UINT32 bufferFlags = inProp->u32BufferFlags;

    // Propagate buffer state.
    outProp->u32ValidFrameCount = validFrames;
    outProp->u32BufferFlags = bufferFlags;

    if (bufferFlags & BUFFER_INVALID) {
        return;
    }
    if (bufferFlags & BUFFER_SILENT) {
        // Silence in, silence out. If out-of-place, zero the output.
        if (outProp->pBuffer != inProp->pBuffer) {
            std::memset(outProp->pBuffer, 0,
                        static_cast<size_t>(validFrames) * m_channelCount * m_bytesPerSample);
        }
        return;
    }

    RefreshParamsIfDue();

    const bool bypass = (!m_effectEnabled) || (!m_params.enabled) || (!m_isFloat) || (m_bytesPerSample != 4);
    float* outSamples = reinterpret_cast<float*>(outProp->pBuffer);
    const float* inSamples = reinterpret_cast<const float*>(inProp->pBuffer);
    const size_t sampleCount = static_cast<size_t>(validFrames) * m_channelCount;

    if (bypass) {
        if (outSamples != inSamples) {
            std::memcpy(outSamples, inSamples, sampleCount * sizeof(float));
        }
        return;
    }

    // In-place processing when possible (zero-copy). If not in-place, copy then process.
    if (outSamples != inSamples) {
        std::memcpy(outSamples, inSamples, sampleCount * sizeof(float));
    }

    m_compressor.Process(outSamples, static_cast<int>(validFrames), static_cast<int>(m_channelCount), m_params);
}

HRESULT StepifyApo::GetControllableSystemEffectsList(AUDIO_SYSTEMEFFECT** effects, UINT* numEffects, HANDLE event) {
    UNREFERENCED_PARAMETER(event);
    if (!effects || !numEffects) return E_POINTER;
    *effects = nullptr;
    *numEffects = 0;

    // Expose a single controllable effect so Windows 11 can show/toggle it.
    auto* list = static_cast<AUDIO_SYSTEMEFFECT*>(CoTaskMemAlloc(sizeof(AUDIO_SYSTEMEFFECT)));
    if (!list) return E_OUTOFMEMORY;
    std::memset(list, 0, sizeof(AUDIO_SYSTEMEFFECT));
    list->id = kEffectId;
    list->canSetState = TRUE;
    list->state = m_effectEnabled ? AUDIO_SYSTEMEFFECT_STATE_ON : AUDIO_SYSTEMEFFECT_STATE_OFF;

    // Set a friendly display name.
    // AUDIO_SYSTEMEFFECT in recent SDKs has a 'displayName' (PWSTR) or similar.
    // To remain tolerant across SDK variants, we only set required fields above.

    *effects = list;
    *numEffects = 1;
    return S_OK;
}

HRESULT StepifyApo::SetAudioSystemEffectState(GUID effectId, AUDIO_SYSTEMEFFECT_STATE state) {
    if (effectId != kEffectId) return E_NOTFOUND;
    m_effectEnabled = (state == AUDIO_SYSTEMEFFECT_STATE_ON);
    return S_OK;
}

HRESULT StepifyApo::GetApoNotificationRegistrationInfo(
    APO_NOTIFICATION_DESCRIPTOR** apoNotifications, DWORD* count) {
    // No endpoint/property notifications. We poll the shared mapping.
    if (!apoNotifications || !count) return E_POINTER;
    *apoNotifications = nullptr;
    *count = 0;
    return S_OK;
}

void StepifyApo::HandleNotification(APO_NOTIFICATION* apoNotification) {
    UNREFERENCED_PARAMETER(apoNotification);
    // No-op.
}
