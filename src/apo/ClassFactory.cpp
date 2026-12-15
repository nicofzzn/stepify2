#include "StepifyApo.h"

#include "common/DebugLog.h"

#include <new>
#include <windows.h>
#include <objbase.h>

namespace stepify {

class StepifyApoClassFactory : public IClassFactory {
public:
    StepifyApoClassFactory() : m_ref(1) {}

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IClassFactory)) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }

    STDMETHODIMP_(ULONG) Release() override {
        const LONG ref = InterlockedDecrement(&m_ref);
        if (ref == 0) delete this;
        return static_cast<ULONG>(ref);
    }

    // IClassFactory
    STDMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;

        // This APO does not support COM aggregation. The audio engine may
        // request aggregation; return CLASS_E_NOAGGREGATION per COM rules.
        if (pUnkOuter != nullptr) {
            DebugLog("CreateInstance: rejected aggregation (outer=%p)", pUnkOuter);
            return CLASS_E_NOAGGREGATION;
        }

        auto* apo = new (std::nothrow) StepifyApo();
        if (!apo) {
            DebugLog("CreateInstance: out of memory");
            return E_OUTOFMEMORY;
        }

        HRESULT hr = apo->QueryInterface(riid, ppv);
        DebugLog("CreateInstance: QI hr=0x%08lx", static_cast<unsigned long>(hr));
        apo->Release();
        return hr;
    }

    STDMETHODIMP LockServer(BOOL fLock) override {
        extern void DllAddRef();
        extern void DllRelease();
        if (fLock) DllAddRef();
        else DllRelease();
        return S_OK;
    }

private:
    LONG m_ref;
};

HRESULT CreateStepifyApoClassFactory(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    auto* factory = new (std::nothrow) StepifyApoClassFactory();
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

} // namespace stepify
