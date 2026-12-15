#include <windows.h>
#include <objbase.h>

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
        return stepify::CreateStepifyApoClassFactory(riid, ppv);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllRegisterServer() {
    return stepify::RegisterApoModule();
}

STDAPI DllUnregisterServer() {
    return stepify::UnregisterApoModule();
}
