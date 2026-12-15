#pragma once

#include <windows.h>
#include <cstdarg>
#include <cstdio>

namespace stepify {

// Minimal debug logger for the APO (NON-RT paths only: Initialize/Lock/Unlock/etc).
// Writes to C:\ProgramData\Stepify\StepifyApo.log. Never call from APOProcess.
inline void DebugLog(const char* fmt, ...) {
#ifdef STEPIFY_ENABLE_LOG
    char msg[512] = {};
    va_list args;
    va_start(args, fmt);
    _vsnprintf_s(msg, sizeof(msg), _TRUNCATE, fmt, args);
    va_end(args);

    // Ensure directory exists (best-effort).
    CreateDirectoryA("C:\\ProgramData\\Stepify", nullptr);

    HANDLE h = CreateFileA("C:\\ProgramData\\Stepify\\StepifyApo.log",
                           FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char line[700] = {};
    DWORD pid = GetCurrentProcessId();
    DWORD tid = GetCurrentThreadId();
    int n = _snprintf_s(line, sizeof(line), _TRUNCATE,
                        "%04u-%02u-%02u %02u:%02u:%02u.%03u [pid=%lu tid=%lu] %s\r\n",
                        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                        pid, tid, msg);
    if (n > 0) {
        DWORD written = 0;
        SetFilePointer(h, 0, nullptr, FILE_END);
        WriteFile(h, line, static_cast<DWORD>(n), &written, nullptr);
    }
    CloseHandle(h);
#else
    (void)fmt;
#endif
}

} // namespace stepify
