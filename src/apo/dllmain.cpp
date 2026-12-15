#include <windows.h>
#include <objbase.h>

#include "common/DebugLog.h"

static LONG g_dllRefCount = 0;

namespace stepify {
HMODULE g_hModule = nullptr;
}

namespace stepify {
HRESULT CreateStepifyApoClassFactory(REFIID riid, void** ppv);
HRESULT RegisterApoModule();
HRESULT UnregisterApoModule();
extern "C" const GUID CLSID_StepifyApo;
}

void DllAddRef() { InterlockedIncrement(&g_dllRefCount); }
void DllRelease() { InterlockedDecrement(&g_dllRefCount); }

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        stepify::g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
        // Avoid file I/O under loader lock; OutputDebugString is safer here.
        OutputDebugStringA("StepifyApo: DLL_PROCESS_ATTACH\r\n");
    } else if (reason == DLL_PROCESS_DETACH) {
        OutputDebugStringA("StepifyApo: DLL_PROCESS_DETACH\r\n");
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() {
    return (g_dllRefCount == 0) ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (rclsid == stepify::CLSID_StepifyApo) {
        stepify::DebugLog("DllGetClassObject: StepifyApo requested");
        const HRESULT hr = stepify::CreateStepifyApoClassFactory(riid, ppv);
        stepify::DebugLog("DllGetClassObject: hr=0x%08lx", static_cast<unsigned long>(hr));
        return hr;
    }
    stepify::DebugLog("DllGetClassObject: unknown CLSID");
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllRegisterServer() {
    const HRESULT hr = stepify::RegisterApoModule();
    stepify::DebugLog("DllRegisterServer: hr=0x%08lx", static_cast<unsigned long>(hr));
    return hr;
}

STDAPI DllUnregisterServer() {
    const HRESULT hr = stepify::UnregisterApoModule();
    stepify::DebugLog("DllUnregisterServer: hr=0x%08lx", static_cast<unsigned long>(hr));
    return hr;
}
