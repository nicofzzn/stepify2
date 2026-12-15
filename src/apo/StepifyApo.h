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

namespace stepify {

// {D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}
extern "C" const GUID CLSID_StepifyApo;

// Self-contained APO implementation (no dependency on the SDK sample base class).
// Implements a no-lookahead loudness-equalization compressor as a system effect.
// APOProcess touches only the current buffer -> no added algorithmic latency.
class StepifyApo : public IAudioProcessingObjectRT,
                   public IAudioProcessingObjectConfiguration,
                   public IAudioSystemEffects {
public:
    StepifyApo();
    virtual ~StepifyApo();

    // IUnknown
    STDMETHOD(QueryInterface)(REFIID riid, void** ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;

    // IAudioProcessingObject
    STDMETHOD(GetLatency)(HNSTIME* pTime) override;
    STDMETHOD(Initialize)(UINT32 cbDataSize, BYTE* pbyData) override;
    STDMETHOD(IsInputFormatSupported)(IAudioMediaType* pOppositeFormat,
                                      IAudioMediaType* pRequestedInputFormat,
                                      IAudioMediaType** ppSupportedInputFormat) override;
    STDMETHOD(IsOutputFormatSupported)(IAudioMediaType* pOppositeFormat,
                                       IAudioMediaType* pRequestedOutputFormat,
                                       IAudioMediaType** ppSupportedOutputFormat) override;
    STDMETHOD(GetInputChannelCount)(UINT32* pu32ChannelCount) override;

    // IAudioProcessingObjectRT
    STDMETHOD_(void, APOProcess)(UINT32 u32NumInputConnections,
                                 APO_CONNECTION_PROPERTY** ppInputConnections,
                                 UINT32 u32NumOutputConnections,
                                 APO_CONNECTION_PROPERTY** ppOutputConnections) override;
    STDMETHOD_(UINT32, CalcInputFrames)(UINT32 u32OutputFrameCount) override;
    STDMETHOD_(UINT32, CalcOutputFrames)(UINT32 u32InputFrameCount) override;
    STDMETHOD(GetRegistrationProperties)(APO_REG_PROPERTIES** ppRegProps) override;

    // IAudioProcessingObjectConfiguration
    STDMETHOD(LockForProcess)(UINT32 u32NumInputConnections,
                              APO_CONNECTION_DESCRIPTOR** ppInputConnections,
                              UINT32 u32NumOutputConnections,
                              APO_CONNECTION_DESCRIPTOR** ppOutputConnections) override;
    STDMETHOD(UnlockForProcess)(void) override;

private:
    void EnsureParamsOpen();
    void RefreshParamsIfDue();
    static bool IsFloat32Format(const UNCOMPRESSEDAUDIOFORMAT* fmt);
    static HRESULT CloneFormat(const UNCOMPRESSEDAUDIOFORMAT* src, IAudioMediaType** ppDst);
    static bool FormatsMatch(const UNCOMPRESSEDAUDIOFORMAT* a, const UNCOMPRESSEDAUDIOFORMAT* b);
    static void CopyBuffer(const APO_CONNECTION_PROPERTY* inProp, APO_CONNECTION_PROPERTY* outProp,
                           UINT32 frameCount, UINT32 bytesPerFrame);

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
