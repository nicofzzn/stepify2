#pragma once

#include "Params.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace stepify {

// Lock-free shared parameter store backed by a named file mapping.
// - Tray app: creates/opens mapping and writes params (Write).
// - APO: opens mapping (read-only) and reads params (Read).
// No locks on the audio path; a version counter provides a consistent snapshot.
class ParamStore {
public:
    ParamStore() = default;
    ~ParamStore() { Close(); }

    ParamStore(const ParamStore&) = delete;
    ParamStore& operator=(const ParamStore&) = delete;

    // Create or open for read/write (tray side).
    // Uses a permissive NULL-DACL so the audio engine (audiodg) can read it.
    // The data is only non-sensitive tuning parameters.
    bool OpenOrCreate() {
        Close();
        m_writable = true;

        SECURITY_DESCRIPTOR sd{};
        InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION);
        SetSecurityDescriptorDacl(&sd, TRUE, nullptr, FALSE); // NULL DACL = allow access
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = &sd;
        sa.bInheritHandle = FALSE;

        m_map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE,
                                   0, static_cast<DWORD>(sizeof(Storage)), kMappingName);
        if (!m_map) return false;
        const bool created = (GetLastError() != ERROR_ALREADY_EXISTS);
        void* view = MapViewOfFile(m_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Storage));
        if (!view) { Close(); return false; }
        m_view = static_cast<Storage*>(view);
        if (created) {
            Storage init{};
            init.magic = kMagic;
            init.size = static_cast<uint32_t>(sizeof(Params));
            init.params = Sanitize(Params{});
            *m_view = init;
        }
        m_event = CreateEventW(&sa, FALSE, FALSE, kEventName); // auto-reset
        return true;
    }

    // Open read-only (APO side). Returns false if not created yet; caller may
    // retry later or just run with defaults.
    bool OpenReadOnly() {
        Close();
        m_writable = false;
        m_map = OpenFileMappingW(FILE_MAP_READ, FALSE, kMappingName);
        if (!m_map) return false;
        void* view = MapViewOfFile(m_map, FILE_MAP_READ, 0, 0, sizeof(Storage));
        if (!view) { Close(); return false; }
        m_view = static_cast<Storage*>(view);
        m_event = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, kEventName);
        return IsValid();
    }

    void Close() {
        if (m_view) { UnmapViewOfFile(m_view); m_view = nullptr; }
        if (m_map) { CloseHandle(m_map); m_map = nullptr; }
        if (m_event) { CloseHandle(m_event); m_event = nullptr; }
        m_writable = false;
    }

    bool IsOpen() const { return m_view != nullptr; }

    // Read a consistent snapshot. Safe to call from the RT audio thread.
    Params Read() const {
        Params fallback{};
        if (!m_view || !IsValid()) return fallback;

        // Seqlock-style: read version before and after. Writer increments
        // version last with Release; we read with Acquire.
        for (int i = 0; i < 4; ++i) {
            const uint32_t v1 = ReadVersion();
            if (v1 == 0) return fallback;
            Params p = m_view->params;
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint32_t v2 = ReadVersion();
            if (v1 == v2 && (v2 & 1u) == 0u) {
                return Sanitize(p);
            }
            // Writer in progress or torn; retry. (Sleep 0 would be bad on RT;
            // just spin a few times then fall back to the last read.)
        }
        // Best-effort fallback: return whatever we last saw (sanitized).
        return Sanitize(m_view->params);
    }

    // Write params (tray side). Not used on the RT audio thread.
    bool Write(Params p) {
        if (!m_view || !m_writable || !IsValid()) return false;
        p = Sanitize(p);
        // Mark "writing" by making version odd, then publish even version.
        const uint32_t cur = ReadVersion();
        const uint32_t writing = (cur | 1u);
        WriteVersion(writing);
        std::atomic_thread_fence(std::memory_order_release);
        m_view->params = p;
        const uint32_t next = (writing + 1u) & ~1u; // even
        std::atomic_thread_fence(std::memory_order_release);
        WriteVersion(next == 0 ? 2u : next);
        if (m_event) SetEvent(m_event);
        return true;
    }

    // For the tray: wait until params change (or timeout). Returns true if signaled.
    bool WaitForChange(DWORD timeoutMs) const {
        if (!m_event) return false;
        return WaitForSingleObject(m_event, timeoutMs) == WAIT_OBJECT_0;
    }

    HANDLE ChangeEvent() const { return m_event; }

private:
    struct Storage {
        uint32_t magic = 0;
        uint32_t size = 0;
        Params params{};
    };

    static constexpr uint32_t kMagic = 0x53544659; // 'STFY'

    bool IsValid() const {
        return m_view && m_view->magic == kMagic && m_view->size == sizeof(Params);
    }

    uint32_t ReadVersion() const {
        // Volatile read through a pointer to avoid the compiler caching it.
        volatile const uint32_t* vp = &m_view->params.version;
        return *vp;
    }

    void WriteVersion(uint32_t v) {
        volatile uint32_t* vp = &m_view->params.version;
        *vp = v;
    }

    Storage* m_view = nullptr;
    HANDLE m_map = nullptr;
    HANDLE m_event = nullptr;
    bool m_writable = false;
};

} // namespace stepify
