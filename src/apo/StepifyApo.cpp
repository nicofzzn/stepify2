#include "StepifyApo.h"

#include "common/DebugLog.h"

#include <algorithm>
#include <new>
#include <objbase.h>
#include <propidl.h>

using namespace stepify;

namespace {
// Local GUID to avoid ksmedia.lib/initguid linkage issues.
const GUID KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_LOCAL = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
const GUID KSDATAFORMAT_SUBTYPE_PCM_LOCAL = {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
}

namespace stepify {
// {D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}
extern "C" const GUID CLSID_StepifyApo = {
    0xd3a8f9b2, 0x6c1e, 0x4a5d, {0x9e, 0x7f, 0x2b, 0x8c, 0x4d, 0x1a, 0xf, 0x3e}};
}



StepifyApo::StepifyApo(IUnknown* pUnkOuter) : m_pUnkOuter(pUnkOuter) {
    m_params = Sanitize(Params{});
    m_ndUnknown.SetOwner(this);
    // If not aggregated, delegate IUnknown to our own non-delegating implementation.
    if (!m_pUnkOuter) {
        m_pUnkOuter = &m_ndUnknown;
    }
    DebugLog("StepifyApo ctor (aggregated=%d)", pUnkOuter ? 1 : 0);
}

StepifyApo::~StepifyApo() {
    DebugLog("StepifyApo dtor");
    if (m_inputFormat) { m_inputFormat->Release(); m_inputFormat = nullptr; }
    if (m_outputFormat) { m_outputFormat->Release(); m_outputFormat = nullptr; }
    m_store.Close();
}

// Delegating IUnknown: forward to the controlling unknown (outer when aggregated).
HRESULT StepifyApo::QueryInterface(REFIID riid, void** ppv) {
    return m_pUnkOuter->QueryInterface(riid, ppv);
}

ULONG StepifyApo::AddRef() {
    return m_pUnkOuter->AddRef();
}

ULONG StepifyApo::Release() {
    return m_pUnkOuter->Release();
}

HRESULT StepifyNonDelegatingUnknown::QueryInterface(REFIID riid, void** ppv) {
    return m_owner->NonDelegatingQueryInterface(riid, ppv);
}

ULONG StepifyNonDelegatingUnknown::AddRef() {
    return m_owner->NonDelegatingAddRef();
}

ULONG StepifyNonDelegatingUnknown::Release() {
    return m_owner->NonDelegatingRelease();
}

static void LogGuid(const char* label, REFIID riid) {
    wchar_t wbuf[64] = {};
    StringFromGUID2(riid, wbuf, 64);
    char buf[64] = {};
    WideCharToMultiByte(CP_ACP, 0, wbuf, -1, buf, sizeof(buf), nullptr, nullptr);
    DebugLog("%s %s", label, buf);
}

// Non-delegating IUnknown: real implementation.
HRESULT StepifyApo::NonDelegatingQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;

    if (riid == __uuidof(IUnknown)) {
        *ppv = static_cast<IUnknown*>(&m_ndUnknown);
    } else if (riid == __uuidof(IAudioProcessingObject)) {
        DebugLog("QI: IAudioProcessingObject");
        *ppv = static_cast<IAudioProcessingObjectRT*>(this);
    } else if (riid == __uuidof(IAudioProcessingObjectRT)) {
        DebugLog("QI: IAudioProcessingObjectRT");
        *ppv = static_cast<IAudioProcessingObjectRT*>(this);
    } else if (riid == __uuidof(IAudioProcessingObjectConfiguration)) {
        DebugLog("QI: IAudioProcessingObjectConfiguration");
        *ppv = static_cast<IAudioProcessingObjectConfiguration*>(this);
    } else if (riid == __uuidof(IAudioSystemEffects3)) {
        DebugLog("QI: IAudioSystemEffects3");
        *ppv = static_cast<IAudioSystemEffects3*>(this);
    } else if (riid == __uuidof(IAudioSystemEffects2)) {
        DebugLog("QI: IAudioSystemEffects2");
        *ppv = static_cast<IAudioSystemEffects2*>(this);
    } else if (riid == __uuidof(IAudioSystemEffects)) {
        DebugLog("QI: IAudioSystemEffects");
        *ppv = static_cast<IAudioSystemEffects*>(this);
    } else if (riid == __uuidof(IAudioProcessingObjectNotifications)) {
        DebugLog("QI: IAudioProcessingObjectNotifications");
        *ppv = static_cast<IAudioProcessingObjectNotifications*>(this);
    } else {
        LogGuid("QI: unsupported", riid);
        return E_NOINTERFACE;
    }

    NonDelegatingAddRef();
    return S_OK;
}

ULONG StepifyApo::NonDelegatingAddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&m_ref));
}

ULONG StepifyApo::NonDelegatingRelease() {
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
    DebugLog("GetLatency -> 0");
    return S_OK;
}

HRESULT StepifyApo::GetEffectsList(LPGUID* ppEffectsIds, UINT* pcEffects, HANDLE Event) {
    UNREFERENCED_PARAMETER(Event);
    DebugLog("GetEffectsList called");
    if (pcEffects) *pcEffects = 0;
    if (ppEffectsIds) *ppEffectsIds = nullptr;
    // No APO effect list (not a mode-effect with discoverable sub-effects).
    // Returning S_OK with an empty list is safe.
    return S_OK;
}

HRESULT StepifyApo::GetControllableSystemEffectsList(AUDIO_SYSTEMEFFECT** effects, UINT* numEffects, HANDLE event) {
    UNREFERENCED_PARAMETER(event);
    DebugLog("GetControllableSystemEffectsList called");
    if (numEffects) *numEffects = 0;
    if (effects) *effects = nullptr;
    // No controllable system effects exposed.
    return S_OK;
}

HRESULT StepifyApo::SetAudioSystemEffectState(GUID effectId, AUDIO_SYSTEMEFFECT_STATE state) {
    UNREFERENCED_PARAMETER(effectId);
    UNREFERENCED_PARAMETER(state);
    DebugLog("SetAudioSystemEffectState called");
    return S_OK;
}

HRESULT StepifyApo::GetApoNotificationRegistrationInfo(APO_NOTIFICATION_DESCRIPTOR** apoNotifications, DWORD* count) {
    DebugLog("GetApoNotificationRegistrationInfo called");
    if (count) *count = 0;
    if (apoNotifications) *apoNotifications = nullptr;
    // No notifications requested. We read params via shared-memory polling.
    return S_OK;
}

void StepifyApo::HandleNotification(APO_NOTIFICATION* apoNotification) {
    UNREFERENCED_PARAMETER(apoNotification);
    // No-op: we registered for no notifications.
}

HRESULT StepifyApo::Initialize(UINT32 cbDataSize, BYTE* pbyData) {
    UNREFERENCED_PARAMETER(cbDataSize);
    UNREFERENCED_PARAMETER(pbyData);
    DebugLog("Initialize called cbDataSize=%u", cbDataSize);
    EnsureParamsOpen();
    m_params = m_store.IsOpen() ? m_store.Read() : Sanitize(Params{});
    DebugLog("Initialize: storeOpen=%d enabled=%u thr=%.1f ratio=%.2f makeup=%.1f",
             m_store.IsOpen() ? 1 : 0, m_params.enabled, m_params.thresholdDb, m_params.ratio, m_params.makeupDb);
    return S_OK;
}

void StepifyApo::EnsureParamsOpen() {
    if (!m_store.IsOpen()) {
        m_store.OpenReadOnly();
    }
}

void StepifyApo::RefreshParamsIfDue() {
    // Called on the RT thread. Poll every 64 buffers.
    if ((m_processCounter++ & 63u) != 0u) return;
    EnsureParamsOpen();
    if (m_store.IsOpen()) {
        m_params = m_store.Read();
    }
}

bool StepifyApo::IsFloat32Format(const UNCOMPRESSEDAUDIOFORMAT* fmt) {
    if (!fmt) return false;
    return IsEqualGUID(fmt->guidFormatType, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_LOCAL) &&
           fmt->dwBytesPerSampleContainer == 4;
}


bool StepifyApo::FormatsMatch(const UNCOMPRESSEDAUDIOFORMAT* a, const UNCOMPRESSEDAUDIOFORMAT* b) {
    if (!a || !b) return false;
    return IsEqualGUID(a->guidFormatType, b->guidFormatType) &&
           a->fFramesPerSecond == b->fFramesPerSecond &&
           a->dwSamplesPerFrame == b->dwSamplesPerFrame &&
           a->dwBytesPerSampleContainer == b->dwBytesPerSampleContainer &&
           a->dwValidBitsPerSample == b->dwValidBitsPerSample &&
           a->dwChannelMask == b->dwChannelMask;
}

HRESULT StepifyApo::IsInputFormatSupported(IAudioMediaType* pOppositeFormat,
                                           IAudioMediaType* pRequestedInputFormat,
                                           IAudioMediaType** ppSupportedInputFormat) {
    UNREFERENCED_PARAMETER(pOppositeFormat);
    if (!pRequestedInputFormat) return E_POINTER;
    if (ppSupportedInputFormat) *ppSupportedInputFormat = nullptr;

    UNCOMPRESSEDAUDIOFORMAT in{};
    HRESULT hr = pRequestedInputFormat->GetUncompressedAudioFormat(&in);
    if (FAILED(hr)) {
        DebugLog("IsInputFormatSupported: GetUncompressedAudioFormat hr=0x%08lx", static_cast<unsigned long>(hr));
        return hr;
    }

    DebugLog("IsInputFormatSupported: tag=%08x ch=%u rate=%u bits=%u container=%u",
             in.guidFormatType.Data1, in.dwSamplesPerFrame, in.fFramesPerSecond, in.dwValidBitsPerSample, in.dwBytesPerSampleContainer);

    // We operate on the Windows audio engine mix format: IEEE float32.
    if (IsFloat32Format(&in)) {
        if (ppSupportedInputFormat) {
            *ppSupportedInputFormat = pRequestedInputFormat;
            (*ppSupportedInputFormat)->AddRef();
        }
        DebugLog("IsInputFormatSupported: accepted (float32)");
        return S_OK;
    }

    // We can't construct a suggested media type without audiomediatype helpers.
    // Returning S_FALSE with no suggestion is acceptable; the engine will
    // typically propose float32 (the system mix format) which we accept.
    DebugLog("IsInputFormatSupported: rejected (not float32), returning S_FALSE");
    return S_FALSE;
}

HRESULT StepifyApo::IsOutputFormatSupported(IAudioMediaType* pOppositeFormat,
                                            IAudioMediaType* pRequestedOutputFormat,
                                            IAudioMediaType** ppSupportedOutputFormat) {
    // We do not change format: output must match input (opposite).
    if (!pOppositeFormat || !pRequestedOutputFormat) return E_POINTER;
    if (ppSupportedOutputFormat) *ppSupportedOutputFormat = nullptr;

    UNCOMPRESSEDAUDIOFORMAT opposite{};
    UNCOMPRESSEDAUDIOFORMAT requested{};
    HRESULT hr = pOppositeFormat->GetUncompressedAudioFormat(&opposite);
    if (FAILED(hr)) {
        DebugLog("IsOutputFormatSupported: opposite GetUncompressedAudioFormat hr=0x%08lx", static_cast<unsigned long>(hr));
        return hr;
    }
    hr = pRequestedOutputFormat->GetUncompressedAudioFormat(&requested);
    if (FAILED(hr)) {
        DebugLog("IsOutputFormatSupported: requested GetUncompressedAudioFormat hr=0x%08lx", static_cast<unsigned long>(hr));
        return hr;
    }

    DebugLog("IsOutputFormatSupported: opp(tag=%08x ch=%u rate=%u) req(tag=%08x ch=%u rate=%u)",
             opposite.guidFormatType.Data1, opposite.dwSamplesPerFrame, opposite.fFramesPerSecond,
             requested.guidFormatType.Data1, requested.dwSamplesPerFrame, requested.fFramesPerSecond);

    // Require float32 (mix format) and matching layout.
    if (IsFloat32Format(&opposite) && FormatsMatch(&opposite, &requested)) {
        if (ppSupportedOutputFormat) {
            *ppSupportedOutputFormat = pRequestedOutputFormat;
            (*ppSupportedOutputFormat)->AddRef();
        }
        DebugLog("IsOutputFormatSupported: accepted");
        return S_OK;
    }

    // Suggest the opposite (input) format by returning it.
    if (ppSupportedOutputFormat) {
        *ppSupportedOutputFormat = pOppositeFormat;
        (*ppSupportedOutputFormat)->AddRef();
    }
    DebugLog("IsOutputFormatSupported: suggesting opposite (S_FALSE)");
    return S_FALSE;
}

HRESULT StepifyApo::GetInputChannelCount(UINT32* pu32ChannelCount) {
    if (!pu32ChannelCount) return E_POINTER;
    // 0 = no constraint; we follow the endpoint mix format.
    *pu32ChannelCount = 0;
    DebugLog("GetInputChannelCount -> 0");
    return S_OK;
}

HRESULT StepifyApo::GetRegistrationProperties(APO_REG_PROPERTIES** ppRegProps) {
    DebugLog("GetRegistrationProperties called");
    if (!ppRegProps) return E_POINTER;
    // Return registration properties consistent with our registry entries.
    const size_t size = sizeof(APO_REG_PROPERTIES);
    auto* props = static_cast<APO_REG_PROPERTIES*>(CoTaskMemAlloc(size));
    if (!props) return E_OUTOFMEMORY;
    std::memset(props, 0, size);
    props->clsid = CLSID_StepifyApo;
    props->Flags = static_cast<APO_FLAG>(
        APO_FLAG_INPLACE |
        APO_FLAG_SAMPLESPERFRAME_MUST_MATCH |
        APO_FLAG_FRAMESPERSECOND_MUST_MATCH |
        APO_FLAG_BITSPERSAMPLE_MUST_MATCH);
    // Friendly name / copyright (best-effort; fixed-size buffers in struct).
    // APO_REG_PROPERTIES.szFriendlyName/szCopyrightInfo are wchar_t[256] in the SDK.
    const wchar_t* name = L"Stepify Loudness Equalization APO";
    const wchar_t* copyright = L"Stepify";
    wcsncpy_s(props->szFriendlyName, name, _TRUNCATE);
    wcsncpy_s(props->szCopyrightInfo, copyright, _TRUNCATE);
    props->u32MajorVersion = 1;
    props->u32MinorVersion = 0;
    props->u32MinInputConnections = 1;
    props->u32MaxInputConnections = 1;
    props->u32MinOutputConnections = 1;
    props->u32MaxOutputConnections = 1;
    props->u32MaxInstances = 0xffffffffu;
    props->u32NumAPOInterfaces = 1;
    props->iidAPOInterfaceList[0] = __uuidof(IAudioProcessingObject);
    *ppRegProps = props;
    return S_OK;
}

HRESULT StepifyApo::Reset() {
    m_compressor.Reset();
    m_compressor.Prepare(m_sampleRate);
    m_processCounter = 0;
    return S_OK;
}

UINT32 StepifyApo::CalcInputFrames(UINT32 u32OutputFrameCount) {
    // 1:1, no lookahead / no latency.
    return u32OutputFrameCount;
}

UINT32 StepifyApo::CalcOutputFrames(UINT32 u32InputFrameCount) {
    return u32InputFrameCount;
}

HRESULT StepifyApo::LockForProcess(UINT32 u32NumInputConnections,
                                   APO_CONNECTION_DESCRIPTOR** ppInputConnections,
                                   UINT32 u32NumOutputConnections,
                                   APO_CONNECTION_DESCRIPTOR** ppOutputConnections) {
    DebugLog("LockForProcess called: inConn=%u outConn=%u", u32NumInputConnections, u32NumOutputConnections);
    if (m_locked) { DebugLog("LockForProcess: already locked"); return E_FAIL; }
    if (u32NumInputConnections != 1 || u32NumOutputConnections != 1) {
        DebugLog("LockForProcess: bad connection counts");
        return E_INVALIDARG;
    }
    if (!ppInputConnections || !ppOutputConnections || !ppInputConnections[0] || !ppOutputConnections[0]) {
        return E_POINTER;
    }

    auto* inConn = ppInputConnections[0];
    auto* outConn = ppOutputConnections[0];
    if (!inConn->pFormat || !outConn->pFormat) return E_POINTER;

    UNCOMPRESSEDAUDIOFORMAT inFmt{};
    UNCOMPRESSEDAUDIOFORMAT outFmt{};
    HRESULT hr = inConn->pFormat->GetUncompressedAudioFormat(&inFmt);
    if (FAILED(hr)) return hr;
    hr = outConn->pFormat->GetUncompressedAudioFormat(&outFmt);
    if (FAILED(hr)) return hr;

    if (!IsFloat32Format(&inFmt) || !FormatsMatch(&inFmt, &outFmt)) {
        DebugLog("LockForProcess: format reject float=%d match=%d tag=%08x ch=%u rate=%u bits=%u",
                 IsFloat32Format(&inFmt) ? 1 : 0, FormatsMatch(&inFmt, &outFmt) ? 1 : 0,
                 inFmt.guidFormatType.Data1, inFmt.dwSamplesPerFrame, inFmt.fFramesPerSecond, inFmt.dwValidBitsPerSample);
        return E_INVALIDARG;
    }

    // Cache format.
    m_channelCount = inFmt.dwSamplesPerFrame;
    m_sampleRate = static_cast<float>(inFmt.fFramesPerSecond);
    m_bytesPerSample = inFmt.dwBytesPerSampleContainer;
    m_isFloat = IsFloat32Format(&inFmt);

    m_compressor.Reset();
    m_compressor.Prepare(m_sampleRate);

    EnsureParamsOpen();
    m_params = m_store.IsOpen() ? m_store.Read() : Sanitize(Params{});

    // Hold references to formats.
    if (m_inputFormat) { m_inputFormat->Release(); m_inputFormat = nullptr; }
    if (m_outputFormat) { m_outputFormat->Release(); m_outputFormat = nullptr; }
    m_inputFormat = inConn->pFormat;
    m_inputFormat->AddRef();
    m_outputFormat = outConn->pFormat;
    m_outputFormat->AddRef();

    m_locked = true;
    DebugLog("LockForProcess: ch=%u rate=%.0f float=%d bytes=%u storeOpen=%d enabled=%u thr=%.1f ratio=%.2f makeup=%.1f",
             m_channelCount, m_sampleRate, m_isFloat ? 1 : 0, m_bytesPerSample,
             m_store.IsOpen() ? 1 : 0, m_params.enabled, m_params.thresholdDb, m_params.ratio, m_params.makeupDb);
    return S_OK;
}

HRESULT StepifyApo::UnlockForProcess(void) {
    DebugLog("UnlockForProcess");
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
    outProp->u32BufferFlags = static_cast<APO_BUFFER_FLAGS>(bufferFlags);

    if (bufferFlags & BUFFER_INVALID) {
        return;
    }

    const UINT32 bytesPerFrame = m_channelCount * m_bytesPerSample;

    if (bufferFlags & BUFFER_SILENT) {
        // Silence in, silence out. If out-of-place, zero the output.
        if (outProp->pBuffer != inProp->pBuffer) {
            void* dst = reinterpret_cast<void*>(static_cast<uintptr_t>(outProp->pBuffer));
            std::memset(dst, 0, static_cast<size_t>(validFrames) * bytesPerFrame);
        }
        return;
    }

    RefreshParamsIfDue();

    const bool bypass = (!m_params.enabled) || (!m_isFloat) || (m_bytesPerSample != 4);
    float* outSamples = reinterpret_cast<float*>(static_cast<uintptr_t>(outProp->pBuffer));
    const float* inSamples = reinterpret_cast<const float*>(static_cast<uintptr_t>(inProp->pBuffer));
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
