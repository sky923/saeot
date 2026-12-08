#include "saeot_shared.h"
#include <sddl.h>

namespace saeot {

static bool CreateAppContainerReadableSD(PSECURITY_DESCRIPTOR* outSD) {
    // Allow SYSTEM & Administrators full control, Authenticated Users read/write,
    // and ALL APPLICATION PACKAGES (AC / S-1-15-2-1) read+write (telemetry counters) or read.
    // D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GR;;;WD)
    constexpr wchar_t kSddl[] = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GR;;;WD)";
    return ConvertStringSecurityDescriptorToSecurityDescriptorW(
        kSddl, SDDL_REVISION_1, outSD, nullptr) != FALSE;
}

bool SharedControlHandle::CreateOrOpen(bool readOnly) {
    Close();

    PSECURITY_DESCRIPTOR sd = nullptr;
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;
    if (CreateAppContainerReadableSD(&sd)) {
        sa.lpSecurityDescriptor = sd;
    }

    DWORD protect = PAGE_READWRITE;
    DWORD access  = readOnly ? FILE_MAP_READ : FILE_MAP_ALL_ACCESS;

    bool createdNew = false;
    m_mapping = CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        sd ? &sa : nullptr,
        protect,
        0,
        static_cast<DWORD>(sizeof(SaeotSharedControl)),
        kSharedMemGlobalName);

    if (m_mapping != nullptr) {
        m_isGlobal = true;
        createdNew = (GetLastError() != ERROR_ALREADY_EXISTS);
    } else {
        // Fallback to session-local namespace if caller lacks SeCreateGlobalPrivilege
        m_mapping = CreateFileMappingW(
            INVALID_HANDLE_VALUE,
            sd ? &sa : nullptr,
            protect,
            0,
            static_cast<DWORD>(sizeof(SaeotSharedControl)),
            kSharedMemLocalName);
        if (m_mapping != nullptr) {
            m_isGlobal = false;
            createdNew = (GetLastError() != ERROR_ALREADY_EXISTS);
        }
    }

    if (sd) {
        LocalFree(sd);
    }

    if (!m_mapping) {
        return false;
    }

    m_view = static_cast<SaeotSharedControl*>(
        MapViewOfFile(m_mapping, access, 0, 0, sizeof(SaeotSharedControl)));
    if (!m_view) {
        Close();
        return false;
    }
    m_readOnly = readOnly;

    if (createdNew && !readOnly) {
        ZeroMemory(m_view, sizeof(SaeotSharedControl));
        m_view->magic      = kSharedMagic;
        m_view->version    = kSharedVersion;
        m_view->enabled    = 1;
        m_view->generation = 1;
        m_view->config     = MakePresetConfig(kPresetMacOSSequoia);
    }

    return m_view->magic == kSharedMagic;
}

bool SharedControlHandle::OpenExisting(bool readOnly) {
    Close();

    DWORD access = readOnly ? FILE_MAP_READ : (FILE_MAP_READ | FILE_MAP_WRITE);
    bool actualReadOnly = readOnly;

    m_mapping = OpenFileMappingW(access, FALSE, kSharedMemGlobalName);
    if (m_mapping) {
        m_isGlobal = true;
    } else if (!readOnly) {
        // AppContainer or lower-integrity fallback to read-only global mapping
        m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kSharedMemGlobalName);
        if (m_mapping) {
            m_isGlobal = true;
            access = FILE_MAP_READ;
            actualReadOnly = true;
        }
    }

    if (!m_mapping) {
        m_mapping = OpenFileMappingW(access, FALSE, kSharedMemLocalName);
        if (!m_mapping && !readOnly) {
            m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kSharedMemLocalName);
            if (m_mapping) {
                access = FILE_MAP_READ;
                actualReadOnly = true;
            }
        }
        m_isGlobal = false;
    }

    if (!m_mapping) {
        return false;
    }

    m_view = static_cast<SaeotSharedControl*>(
        MapViewOfFile(m_mapping, access, 0, 0, sizeof(SaeotSharedControl)));
    if (!m_view || m_view->magic != kSharedMagic) {
        Close();
        return false;
    }
    m_readOnly = actualReadOnly;

    return true;
}

void SharedControlHandle::Close() {
    if (m_view) {
        UnmapViewOfFile(m_view);
        m_view = nullptr;
    }
    if (m_mapping) {
        CloseHandle(m_mapping);
        m_mapping = nullptr;
    }
    m_isGlobal = false;
    m_readOnly = true;
}

} // namespace saeot
