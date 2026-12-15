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
                   public IAudioSystemEffects3,
                   public IAudioProcessingObjectNotifications {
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
                                       IAudioMediaType* pRequestedInputFormat,
                                       IAudioMediaType** ppSupportedOutputFormat) override;
    STDMETHOD(GetInputChannelCount)(UINT32* pu32ChannelCount) override;

    // IAudioProcessingObjectRT
    STDMETHOD_(void, APOProcess)(UINT32 u32NumInputConnections,
                                 APO_CONNECTION_PROPERTY** ppInputConnections,
                                 UINT32 u32NumOutputConnections,
                                 APO_CONNECTION_PROPERTY** ppOutputConnections) override;
    STDMETHOD(GetRegistrationProperties)(APO_REG_PROPERTIES** ppRegProps) override;
    STDMETHOD(CalcInputFrames)(UINT32 u32OutputFrameCount, UINT32* pu32InputFrameCount) override;
    STDMETHOD(CalcOutputFrames)(UINT32 u32InputFrameCount, UINT32* pu32OutputFrameCount) override;
    STDMETHOD(Reset)() override;

    // IAudioProcessingObjectConfiguration
    STDMETHOD(LockForProcess)(UINT32 u32NumInputConnections,
                              APO_CONNECTION_DESCRIPTOR** ppInputConnections,
                              UINT32 u32NumOutputConnections,
                              APO_CONNECTION_DESCRIPTOR** ppOutputConnections) override;
    STDMETHOD(UnlockForProcess)(void) override;

    // IAudioSystemEffects3
    STDMETHOD(GetControllableSystemEffectsList)(AUDIO_SYSTEMEFFECT** effects, UINT* numEffects, HANDLE event) override;
    STDMETHOD(SetAudioSystemEffectState)(GUID effectId, AUDIO_SYSTEMEFFECT_STATE state) override;

    // IAudioProcessingObjectNotifications
    STDMETHOD(GetApoNotificationRegistrationInfo)(
        APO_NOTIFICATION_DESCRIPTOR** apoNotifications, DWORD* count) override;
    STDMETHOD_(void, HandleNotification)(APO_NOTIFICATION* apoNotification) override;

private:
    void EnsureParamsOpen();
    void RefreshParamsIfDue();
    static bool IsFloat32Format(const UNCOMPRESSEDAUDIOFORMAT* fmt);
    static HRESULT CloneFormat(const UNCOMPRESSEDAUDIOFORMAT* src, IAudioMediaType** ppDst);
    static bool FormatsMatch(const UNCOMPRESSEDAUDIOFORMAT* a, const UNCOMPRESSEDAUDIOFORMAT* b);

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
    bool m_effectEnabled = true; // via IAudioSystemEffects3 state

    uint32_t m_processCounter = 0;
};

} // namespace stepify
