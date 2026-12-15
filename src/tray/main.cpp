#include "common/ParamStore.h"
#include "resource.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <strsafe.h>

#include <string>
#include <cwchar>

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Shell32.lib")

using stepify::Params;
using stepify::ParamStore;

namespace {

HINSTANCE g_hInst = nullptr;
HWND g_hDlg = nullptr;
NOTIFYICONDATAW g_nid{};
ParamStore g_store;
Params g_params = stepify::Sanitize(Params{});
bool g_updatingUi = false;
const wchar_t kWindowClass[] = L"StepifyTrayHiddenWindow";
const wchar_t kAppName[] = L"Stepify Loudness Equalization";
const wchar_t kRunValue[] = L"StepifyLoudness";

void SaveToRegistry(const Params& p) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, stepify::kRegKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(h, stepify::kRegValue, 0, REG_BINARY,
                   reinterpret_cast<const BYTE*>(&p), static_cast<DWORD>(sizeof(p)));
    RegCloseKey(h);
}

bool LoadFromRegistry(Params& out) {
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, stepify::kRegKey, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) {
        return false;
    }
    Params p{};
    DWORD type = 0;
    DWORD cb = sizeof(p);
    LONG r = RegQueryValueExW(h, stepify::kRegValue, nullptr, &type,
                              reinterpret_cast<BYTE*>(&p), &cb);
    RegCloseKey(h);
    if (r != ERROR_SUCCESS || type != REG_BINARY || cb != sizeof(Params)) return false;
    out = stepify::Sanitize(p);
    return true;
}

void ApplyAndPersist() {
    g_params = stepify::Sanitize(g_params);
    g_store.Write(g_params);
    SaveToRegistry(g_params);
}

void ShowBalloon(const wchar_t* msg) {
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    StringCchCopyW(n.szInfoTitle, ARRAYSIZE(n.szInfoTitle), kAppName);
    StringCchCopyW(n.szInfo, ARRAYSIZE(n.szInfo), msg);
    n.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

void SetSliderRange(HWND dlg, int id, int minVal, int maxVal, int page) {
    HWND h = GetDlgItem(dlg, id);
    SendMessageW(h, TBM_SETRANGE, TRUE, MAKELPARAM(minVal, maxVal));
    SendMessageW(h, TBM_SETPAGESIZE, 0, page);
}

void UpdateLabel(HWND dlg, int labelId, const wchar_t* fmt, double value) {
    wchar_t buf[64];
    StringCchPrintfW(buf, ARRAYSIZE(buf), fmt, value);
    SetDlgItemTextW(dlg, labelId, buf);
}

void SyncUiFromParams(HWND dlg) {
    g_updatingUi = true;
    CheckDlgButton(dlg, IDC_ENABLE, g_params.enabled ? BST_CHECKED : BST_UNCHECKED);

    // Threshold: -80..0 dB (slider stores positive magnitude 0..80 -> -80..0)
    SendDlgItemMessageW(dlg, IDC_THRESHOLD_SLIDER, TBM_SETPOS, TRUE, static_cast<LPARAM>(-g_params.thresholdDb));
    UpdateLabel(dlg, IDC_THRESHOLD_LABEL, L"%.0f dB", g_params.thresholdDb);

    // Ratio: 10..200 representing 1.0..20.0
    SendDlgItemMessageW(dlg, IDC_RATIO_SLIDER, TBM_SETPOS, TRUE, static_cast<LPARAM>(g_params.ratio * 10.0f));
    UpdateLabel(dlg, IDC_RATIO_LABEL, L"%.1f:1", g_params.ratio);

    // Knee: 0..24 dB
    SendDlgItemMessageW(dlg, IDC_KNEE_SLIDER, TBM_SETPOS, TRUE, static_cast<LPARAM>(g_params.kneeDb));
    UpdateLabel(dlg, IDC_KNEE_LABEL, L"%.0f dB", g_params.kneeDb);

    // Attack: 1..500 ms
    SendDlgItemMessageW(dlg, IDC_ATTACK_SLIDER, TBM_SETPOS, TRUE, static_cast<LPARAM>(g_params.attackMs));
    UpdateLabel(dlg, IDC_ATTACK_LABEL, L"%.0f ms", g_params.attackMs);

    // Release: 10..2000 ms (scaled)
    int rel = static_cast<int>(g_params.releaseMs);
    if (rel < 10) rel = 10; if (rel > 2000) rel = 2000;
    SendDlgItemMessageW(dlg, IDC_RELEASE_SLIDER, TBM_SETPOS, TRUE, rel);
    UpdateLabel(dlg, IDC_RELEASE_LABEL, L"%.0f ms", g_params.releaseMs);

    // Makeup: -12..24 dB, slider 0..36 -> -12..24
    SendDlgItemMessageW(dlg, IDC_MAKEUP_SLIDER, TBM_SETPOS, TRUE, static_cast<LPARAM>(g_params.makeupDb + 12.0f));
    UpdateLabel(dlg, IDC_MAKEUP_LABEL, L"%.1f dB", g_params.makeupDb);

    SetDlgItemTextW(dlg, IDC_STATUS, g_params.enabled
        ? L"Enabled. System-wide (APO), no added delay."
        : L"Disabled (bypass).");
    g_updatingUi = false;
}

void ReadUiToParams(HWND dlg) {
    if (g_updatingUi) return;
    g_params.enabled = (IsDlgButtonChecked(dlg, IDC_ENABLE) == BST_CHECKED) ? 1u : 0u;

    int thr = static_cast<int>(SendDlgItemMessageW(dlg, IDC_THRESHOLD_SLIDER, TBM_GETPOS, 0, 0));
    g_params.thresholdDb = -static_cast<float>(thr);

    int ratio = static_cast<int>(SendDlgItemMessageW(dlg, IDC_RATIO_SLIDER, TBM_GETPOS, 0, 0));
    g_params.ratio = ratio / 10.0f;

    int knee = static_cast<int>(SendDlgItemMessageW(dlg, IDC_KNEE_SLIDER, TBM_GETPOS, 0, 0));
    g_params.kneeDb = static_cast<float>(knee);

    int atk = static_cast<int>(SendDlgItemMessageW(dlg, IDC_ATTACK_SLIDER, TBM_GETPOS, 0, 0));
    g_params.attackMs = static_cast<float>(atk);

    int rel = static_cast<int>(SendDlgItemMessageW(dlg, IDC_RELEASE_SLIDER, TBM_GETPOS, 0, 0));
    g_params.releaseMs = static_cast<float>(rel);

    int mk = static_cast<int>(SendDlgItemMessageW(dlg, IDC_MAKEUP_SLIDER, TBM_GETPOS, 0, 0));
    g_params.makeupDb = static_cast<float>(mk) - 12.0f;

    g_params = stepify::Sanitize(g_params);
    SyncUiFromParams(dlg); // refresh labels
    ApplyAndPersist();
}

void InitSliders(HWND dlg) {
    // Threshold: slider value is magnitude 0..80 meaning 0..-80 dB
    SetSliderRange(dlg, IDC_THRESHOLD_SLIDER, 0, 80, 5);   // 0 => 0 dB, 80 => -80 dB
    SetSliderRange(dlg, IDC_RATIO_SLIDER, 10, 200, 10);    // 1.0..20.0
    SetSliderRange(dlg, IDC_KNEE_SLIDER, 0, 24, 2);
    SetSliderRange(dlg, IDC_ATTACK_SLIDER, 1, 200, 10);    // 1..200 ms
    SetSliderRange(dlg, IDC_RELEASE_SLIDER, 10, 2000, 50); // 10..2000 ms
    SetSliderRange(dlg, IDC_MAKEUP_SLIDER, 0, 36, 2);      // -12..+24
}

void ShowMainDialog(HWND owner);

INT_PTR CALLBACK MainDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM /*lParam*/) {
    switch (msg) {
    case WM_INITDIALOG: {
        g_hDlg = dlg;
        SendMessageW(dlg, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(g_hInst, MAKEINTRESOURCEW(IDI_STEPIFY)));
        SendMessageW(dlg, WM_SETICON, ICON_SMALL, (LPARAM)LoadIconW(g_hInst, MAKEINTRESOURCEW(IDI_STEPIFY)));
        InitSliders(dlg);
        SyncUiFromParams(dlg);
        return TRUE;
    }
    case WM_HSCROLL:
        ReadUiToParams(dlg);
        return TRUE;
    case WM_COMMAND: {
        switch (LOWORD(wParam)) {
        case IDC_ENABLE:
            ReadUiToParams(dlg);
            return TRUE;
        case IDC_RESET:
            g_params = stepify::Sanitize(Params{});
            SyncUiFromParams(dlg);
            ApplyAndPersist();
            return TRUE;
        case IDCANCEL:
        case IDOK:
            ShowWindow(dlg, SW_HIDE);
            return TRUE;
        default:
            break;
        }
        break;
    }
    case WM_CLOSE:
        ShowWindow(dlg, SW_HIDE);
        return TRUE;
    case WM_DESTROY:
        g_hDlg = nullptr;
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

void EnsureDialog(HWND owner) {
    if (g_hDlg && IsWindow(g_hDlg)) {
        ShowWindow(g_hDlg, SW_SHOW);
        SetForegroundWindow(g_hDlg);
        return;
    }
    g_hDlg = CreateDialogParamW(g_hInst, MAKEINTRESOURCEW(IDD_MAIN), owner, MainDlgProc, 0);
    if (g_hDlg) {
        ShowWindow(g_hDlg, SW_SHOW);
    }
}

void ToggleEnabled() {
    g_params.enabled = g_params.enabled ? 0u : 1u;
    ApplyAndPersist();
    if (g_hDlg && IsWindow(g_hDlg)) SyncUiFromParams(g_hDlg);
}

void ShowContextMenu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_TRAY_OPEN, L"Open settings");
    AppendMenuW(menu, MF_STRING | (g_params.enabled ? MF_CHECKED : MF_UNCHECKED), IDM_TRAY_ENABLED, L"Enabled");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);

    switch (cmd) {
    case IDM_TRAY_OPEN:
        EnsureDialog(hwnd);
        break;
    case IDM_TRAY_ENABLED:
        ToggleEnabled();
        break;
    case IDM_TRAY_EXIT:
        DestroyWindow(hwnd);
        break;
    default:
        break;
    }
}

void AddTrayIcon(HWND hwnd) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(IDI_STEPIFY));
    StringCchCopyW(g_nid.szTip, ARRAYSIZE(g_nid.szTip), kAppName);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    // Use version 4 for reliability (optional)
    g_nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
}

void RemoveTrayIcon() {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        AddTrayIcon(hwnd);
        return 0;
    case WM_TRAYICON: {
        const UINT ev = LOWORD(lParam);
        if (ev == WM_LBUTTONDBLCLK || ev == NIN_SELECT || ev == NIN_KEYSELECT) {
            EnsureDialog(hwnd);
        } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            ShowContextMenu(hwnd);
        }
        return 0;
    }
    case WM_COMMAND:
        // no menu commands routed here (we use TPM_RETURNCMD)
        return 0;
    case WM_DESTROY:
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    g_hInst = hInstance;

    // Single instance.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\StepifyLoudnessTrayMutex");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Another instance is running; nothing to do.
        CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    // Load persisted params (if any), then publish to shared mapping.
    LoadFromRegistry(g_params);
    g_params = stepify::Sanitize(g_params);
    g_store.OpenOrCreate();
    g_store.Write(g_params);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kWindowClass;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_STEPIFY));
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, kWindowClass, kAppName, WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) return 1;

    // Show settings on first launch so the user sees it.
    EnsureDialog(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (g_hDlg && IsDialogMessageW(g_hDlg, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_store.Close();
    if (mutex) CloseHandle(mutex);
    return 0;
}
