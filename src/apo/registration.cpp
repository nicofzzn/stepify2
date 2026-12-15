#include "StepifyApo.h"

#include <string>
#include <windows.h>
#include <strsafe.h>

namespace stepify {

extern "C" const GUID CLSID_StepifyApo;

// Friendly names
static const wchar_t kApoFriendlyName[] = L"Stepify Loudness Equalization APO";
static const wchar_t kApoCompanyName[] = L"Stepify";

// Registry helpers
static HRESULT SetKeyString(HKEY root, const wchar_t* key, const wchar_t* name,
                            const wchar_t* value) {
    HKEY h = nullptr;
    LONG r = RegCreateKeyExW(root, key, 0, nullptr, REG_OPTION_NON_VOLATILE,
                             KEY_SET_VALUE, nullptr, &h, nullptr);
    if (r != ERROR_SUCCESS) return HRESULT_FROM_WIN32(r);
    r = RegSetValueExW(h, name, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(value),
                       static_cast<DWORD>((wcslen(value) + 1) * sizeof(wchar_t)));
    RegCloseKey(h);
    return (r == ERROR_SUCCESS) ? S_OK : HRESULT_FROM_WIN32(r);
}

static HRESULT SetKeyDword(HKEY root, const wchar_t* key, const wchar_t* name,
                            DWORD value) {
    HKEY h = nullptr;
    LONG r = RegCreateKeyExW(root, key, 0, nullptr, REG_OPTION_NON_VOLATILE,
                             KEY_SET_VALUE, nullptr, &h, nullptr);
    if (r != ERROR_SUCCESS) return HRESULT_FROM_WIN32(r);
    r = RegSetValueExW(h, name, 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&value),
                       static_cast<DWORD>(sizeof(value)));
    RegCloseKey(h);
    return (r == ERROR_SUCCESS) ? S_OK : HRESULT_FROM_WIN32(r);
}

static HRESULT DeleteTree(HKEY root, const wchar_t* key) {
    LONG r = RegDeleteTreeW(root, key);
    if (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) return S_OK;
    return HRESULT_FROM_WIN32(r);
}

static std::wstring GuidString(const GUID& g) {
    wchar_t buf[64] = {};
    StringFromGUID2(g, buf, 64);
    return std::wstring(buf);
}

std::wstring ApoClsidString() {
    return GuidString(CLSID_StepifyApo);
}

std::wstring ApoDllPath() {
    extern HMODULE g_hModule; // defined in dllmain.cpp (namespace stepify)
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(g_hModule, path, MAX_PATH);
    return std::wstring(path);
}

HRESULT RegisterApoModule() {
    const std::wstring clsid = ApoClsidString();
    const std::wstring dll = ApoDllPath();

    // CLSID registration
    const std::wstring clsidKey = L"SOFTWARE\\Classes\\CLSID\\" + clsid;
    HRESULT hr = SetKeyString(HKEY_LOCAL_MACHINE, clsidKey.c_str(), nullptr, kApoFriendlyName);
    if (FAILED(hr)) return hr;

    const std::wstring inproc = clsidKey + L"\\InprocServer32";
    hr = SetKeyString(HKEY_LOCAL_MACHINE, inproc.c_str(), nullptr, dll.c_str());
    if (FAILED(hr)) return hr;
    hr = SetKeyString(HKEY_LOCAL_MACHINE, inproc.c_str(), L"ThreadingModel", L"Both");
    if (FAILED(hr)) return hr;

    // AudioEngine\\AudioProcessingObjects registration (what the audio engine enumerates)
    const std::wstring apoKey = L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\" + clsid;
    hr = SetKeyString(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"FriendlyName", kApoFriendlyName);
    if (FAILED(hr)) return hr;
    hr = SetKeyString(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"Copyright", L"Stepify");
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MajorVersion", 1);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MinorVersion", 0);
    if (FAILED(hr)) return hr;
    // 15 = APO_FLAG_INPLACE | APO_FLAG_SAMPLESPERFRAME_MUST_MATCH | APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"Flags", 15);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MinInputConnections", 1);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MaxInputConnections", 1);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MinOutputConnections", 1);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MaxOutputConnections", 1);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"MaxInstances", 0xffffffffu);
    if (FAILED(hr)) return hr;
    hr = SetKeyDword(HKEY_LOCAL_MACHINE, apoKey.c_str(), L"NumAPOInterfaces", 1);
    if (FAILED(hr)) return hr;
    hr = SetKeyString(HKEY_LOCAL_MACHINE, (apoKey + L"\\0").c_str(), L"APOInterface0", L"{FD7F2B29-24D0-4B5C-B177-592C39F9CA10}"); // IID_IAudioProcessingObject
    return hr;
}

HRESULT UnregisterApoModule() {
    const std::wstring clsid = ApoClsidString();
    const std::wstring clsidKey = L"SOFTWARE\\Classes\\CLSID\\" + clsid;
    const std::wstring apoKey = L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\" + clsid;

    HRESULT hr1 = DeleteTree(HKEY_LOCAL_MACHINE, apoKey.c_str());
    HRESULT hr2 = DeleteTree(HKEY_LOCAL_MACHINE, clsidKey.c_str());
    if (FAILED(hr1)) return hr1;
    return hr2;
}

} // namespace stepify
