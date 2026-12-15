#pragma once

#include "common/Compressor.h"
#include "common/ParamStore.h"

#include <atomic>
#include <cstdint>
#include <cstring>

#include <unknwn.h>
#include <objidl.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <audioenginebaseapo.h>
#include <audioapotypes.h>
#include <audiomediatype.h>

// IAudioSystemEffects2/3 may not be declared in older SDKs. Define minimal
// compatible interfaces so we can QI for them on Windows 11.
#ifndef __IAudioSystemEffects2_FWD_DEFINED__
MIDL_INTERFACE("BA0C718F-4DED-49B7-BDD3-FABE28661211")
IAudioSystemEffects2 : public IAudioSystemEffects {
public:
    virtual HRESULT STDMETHODCALLTYPE GetEffectsList(
        LPWSTR **ppEffectsIds,
        UINT *pcEffects,
        HANDLE Event) = 0;
};
#endif

#ifndef __IAudioSystemEffects3_FWD_DEFINED__
MIDL_INTERFACE("C58B31CD-FC6A-4255-BC1F-AD29BB0A4A17")
IAudioSystemEffects3 : public IAudioSystemEffects2 {
public:
};
#endif

namespace stepify {

// {D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}
extern "C" const GUID CLSID_StepifyApo;

class StepifyApo;

// Non-delegating IUnknown for COM aggregation support. The audio engine may
// create APOs as aggregated objects; in that case we must expose a
// non-delegating IUnknown and forward delegating QI/AddRef/Release to the outer.
class StepifyNonDelegatingUnknown : public IUnknown {
public:
    StepifyNonDelegatingUnknown() = default;
    explicit StepifyNonDelegatingUnknown(StepifyApo* owner) : m_owner(owner) {}
    void SetOwner(StepifyApo* owner) { m_owner = owner; }
    STDMETHOD(QueryInterface)(REFIID riid, void** ppv);
    STDMETHOD_(ULONG, AddRef)();
    STDMETHOD_(ULONG, Release)();
private:
    StepifyApo* m_owner = nullptr;
};

// Self-contained APO implementation.
// No-lookahead loudness-equalization compressor as a system effect (SFX).
// APOProcess touches only the current buffer -> no added algorithmic latency.
class StepifyApo : public IAudioProcessingObjectRT,
                   public IAudioProcessingObjectConfiguration,
                   public IAudioSystemEffects3 {
public:
    explicit StepifyApo(IUnknown* pUnkOuter);
    virtual ~StepifyApo();

    // IUnknown (delegating). When aggregated, these forward to the outer unknown.
    STDMETHOD(QueryInterface)(REFIID riid, void** ppv);
    STDMETHOD_(ULONG, AddRef)();
    STDMETHOD_(ULONG, Release)();

    // Non-delegating IUnknown (used when aggregated).
    HRESULT NonDelegatingQueryInterface(REFIID riid, void** ppv);
    ULONG NonDelegatingAddRef();
    ULONG NonDelegatingRelease();
    IUnknown* GetNonDelegatingUnknown() { return &m_ndUnknown; }

    // IAudioProcessingObject
    STDMETHOD(GetLatency)(HNSTIME* pTime);
    STDMETHOD(Initialize)(UINT32 cbDataSize, BYTE* pbyData);
    STDMETHOD(IsInputFormatSupported)(IAudioMediaType* pOppositeFormat,
                                      IAudioMediaType* pRequestedInputFormat,
                                      IAudioMediaType** ppSupportedInputFormat);
    STDMETHOD(IsOutputFormatSupported)(IAudioMediaType* pOppositeFormat,
                                       IAudioMediaType* pRequestedOutputFormat,
                                       IAudioMediaType** ppSupportedOutputFormat);
    STDMETHOD(GetInputChannelCount)(UINT32* pu32ChannelCount);

    // IAudioProcessingObjectRT
    STDMETHOD_(void, APOProcess)(UINT32 u32NumInputConnections,
                                 APO_CONNECTION_PROPERTY** ppInputConnections,
                                 UINT32 u32NumOutputConnections,
                                 APO_CONNECTION_PROPERTY** ppOutputConnections);
    STDMETHOD_(UINT32, CalcInputFrames)(UINT32 u32OutputFrameCount);
    STDMETHOD_(UINT32, CalcOutputFrames)(UINT32 u32InputFrameCount);
    STDMETHOD(GetRegistrationProperties)(APO_REG_PROPERTIES** ppRegProps);

    // IAudioProcessingObjectConfiguration
    STDMETHOD(LockForProcess)(UINT32 u32NumInputConnections,
                              APO_CONNECTION_DESCRIPTOR** ppInputConnections,
                              UINT32 u32NumOutputConnections,
                              APO_CONNECTION_DESCRIPTOR** ppOutputConnections);
    STDMETHOD(UnlockForProcess)(void);

    // IAudioProcessingObject also requires Reset() in some SDK versions.
    STDMETHOD(Reset)();

    // IAudioSystemEffects2
    STDMETHOD(GetEffectsList)(LPWSTR** ppEffectsIds, UINT* pcEffects, HANDLE Event);

private:
    void EnsureParamsOpen();
    void RefreshParamsIfDue();
    static bool IsFloat32Format(const UNCOMPRESSEDAUDIOFORMAT* fmt);
    static bool FormatsMatch(const UNCOMPRESSEDAUDIOFORMAT* a, const UNCOMPRESSEDAUDIOFORMAT* b);

    StepifyNonDelegatingUnknown m_ndUnknown;
    IUnknown* m_pUnkOuter = nullptr; // controlling unknown (self when not aggregated)
    LONG m_ref = 1;

    ParamStore m_store;
    Params m_params{};
    Compressor m_compressor;

    IAudioMediaType* m_inputFormat = nullptr;
    IAudioMediaType* m_outputFormat = nullptr;

    bool m_locked = false;
    bool m_isFloat = true;
    UINT32 m_channelCount = 2;
    UINT32 m_bytesPerSample = 4;
    float m_sampleRate = 48000.0f;

    uint32_t m_processCounter = 0;
};

} // namespace stepify
