#include "saeot_shared.h"
#include <sddl.h>

namespace saeot {

static bool CreateAppContainerReadableSD(PSECURITY_DESCRIPTOR* outSD, int saclLevel) {
    // Allow SYSTEM & Administrators full control, Authenticated Users read/write,
    // ALL APPLICATION PACKAGES (AC / S-1-15-2-1) read/write,
    // ALL RESTRICTED APPLICATION PACKAGES (LPAC / S-1-15-2-2, used by Chrome/Edge/WebView2) read,
    // and Everyone read.
    // Mandatory Label (S:(ML;;NW;;;S-1-16-0) or LW) lets Low/Untrusted/LPAC Chromium sandbox
    // processes read Global\SaeotSharedControl_v1 even when saeot_svc runs elevated (High IL),
    // while strictly blocking write-up (NW)!
    const wchar_t* sddl = nullptr;
    if (saclLevel == 0) {
        sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GR;;;S-1-15-2-2)(A;;GR;;;WD)S:(ML;;NW;;;S-1-16-0)";
    } else if (saclLevel == 1) {
        sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GR;;;S-1-15-2-2)(A;;GR;;;WD)S:(ML;;NW;;;LW)";
    } else {
        sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GR;;;S-1-15-2-2)(A;;GR;;;WD)";
    }
    return ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl, SDDL_REVISION_1, outSD, nullptr) != FALSE;
}

static HANDLE CreateMappingWithBestSD(const wchar_t* name, DWORD protect, DWORD size, bool& outCreatedNew) {
    outCreatedNew = false;
    for (int level = 0; level <= 2; ++level) {
        PSECURITY_DESCRIPTOR sd = nullptr;
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = FALSE;
        if (CreateAppContainerReadableSD(&sd, level)) {
            sa.lpSecurityDescriptor = sd;
        }
        HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, sd ? &sa : nullptr, protect, 0, size, name);
        DWORD err = GetLastError();
        if (sd) LocalFree(sd);
        if (h != nullptr) {
            outCreatedNew = (err != ERROR_ALREADY_EXISTS);
            return h;
        }
        if (err == ERROR_ACCESS_DENIED && level == 2) {
            break;
        }
    }
    return nullptr;
}

bool SharedControlHandle::CreateOrOpen(bool readOnly) {
    Close();

    DWORD protect = PAGE_READWRITE;
    DWORD access  = readOnly ? FILE_MAP_READ : (FILE_MAP_READ | FILE_MAP_WRITE);

    constexpr DWORD kMappingSize = 4096u;
    static_assert(sizeof(SaeotSharedControl) <= kMappingSize, "SaeotSharedControl exceeds 4KB mapping page");

    bool createdNew = false;
    m_mapping = CreateMappingWithBestSD(
        kSharedMemGlobalName, protect, kMappingSize, createdNew);

    if (m_mapping != nullptr) {
        m_isGlobal = true;
    } else {
        // If Global\SaeotSharedControl_v2 already exists (created by an elevated service with AU=GRGW),
        // standard users lack SeCreateGlobalPrivilege for CreateFileMappingW but CAN open it read-write!
        m_mapping = OpenFileMappingW(access, FALSE, kSharedMemGlobalName);
        if (m_mapping != nullptr) {
            m_isGlobal = true;
            createdNew = false;
        } else {
            // Fallback to session-local namespace if no Global mapping exists and caller lacks privilege
            m_mapping = CreateMappingWithBestSD(
                kSharedMemLocalName, protect, kMappingSize, createdNew);
            if (m_mapping != nullptr) {
                m_isGlobal = false;
            }
        }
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
