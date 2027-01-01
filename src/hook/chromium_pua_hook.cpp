#include "chromium_pua_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_symbols_font.h"

#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <vector>

namespace saeot::hook {

namespace {

constexpr int32_t kIcuCategoryUppercaseLetter   = 1;  // U_UPPERCASE_LETTER (Lu)
constexpr int32_t kIcuCategoryLowercaseLetter   = 2;  // U_LOWERCASE_LETTER (Ll)
constexpr int32_t kIcuCategoryOtherLetter       = 5;  // U_OTHER_LETTER (Lo)
constexpr int32_t kIcuCategoryDecimalDigit      = 9;  // U_DECIMAL_DIGIT_NUMBER (Nd)
constexpr int32_t kIcuCategoryControlChar       = 15; // U_CONTROL_CHAR (Cc)
constexpr int32_t kIcuCategoryPrivateUseChar    = 17; // U_PRIVATE_USE_CHAR (Co)
constexpr int32_t kIcuCategoryOtherSymbol       = 27; // U_OTHER_SYMBOL (So)

constexpr const wchar_t* kRvaCacheRegPath = L"Software\\saeot\\ChromiumRvaCache";

constexpr const wchar_t* kChromiumBrowserDlls[] = {
    L"chrome.dll",
    L"msedge.dll",
    L"vivaldi.dll",
    L"opera_browser.dll",
    L"whale.dll",
    L"brave.dll",
    L"chromium.dll",
};

using FnIcuCharTypeCdecl    = int8_t(__cdecl*)(int32_t);
#if !defined(_WIN64)
using FnIcuCharTypeFastcall = int8_t(__fastcall*)(int32_t);
#endif

struct ChromiumPuaPatchState {
    std::mutex         mutex;
    bool               installed      = false;
    bool               workerQueued   = false;
    bool               isFastcallX86  = false;
    uint8_t*           callSiteAddr   = nullptr;
    int32_t            origRel32      = 0;
    void*              origTargetAddr = nullptr;
    uint8_t*           stubMem        = nullptr;
    size_t             stubSize       = 0;
    HMODULE            patchedMod     = nullptr;
};

ChromiumPuaPatchState  g_puaState;
std::atomic<bool>      g_puaInstalledFlag{ false };
std::atomic<bool>      g_puaShuttingDown{ false };
std::atomic<int>       g_puaWorkerActive{ 0 };
std::atomic<int>       g_puaInHookCount{ 0 };

// ============================================================================
// Hook callback invoked ONLY from the slow path (codepoint >= 0xE000) of our
// near-trampoline at the single `call u_charType` site inside Chromium's
// `ui/gfx/render_text.cc::ReplaceControlCharacter()`.
// ============================================================================
extern "C" int32_t __cdecl SaeotChromiumCharTypeHookCdecl(
    uint32_t codepoint,
    FnIcuCharTypeCdecl origFn) noexcept
{
    if (IsHookProcessTerminating()) {
        return origFn ? static_cast<int32_t>(static_cast<uint8_t>(origFn(static_cast<int32_t>(codepoint)))) : 0;
    }
    g_puaInHookCount.fetch_add(1, std::memory_order_acq_rel);
    int32_t res = 0;
    if (GetHookState().IsDWriteActive() &&
        codepoint >= 0xE000u &&
        codepoint <= 0x10FFFFu &&
        ClassifySaeotSymbol(codepoint) != SaeotSymbolCategory::None)
    {
        // Return U_OTHER_SYMBOL (28) ONLY for Saeot's explicit Apple/Nintendo/Linux PUA
        // symbols while saeot is active — mirroring Chromium's own macOS U+F8FF & Windows
        // Xbox PUA exemptions. All control chars and all other PUA chars use stock u_charType!
        res = kIcuCategoryOtherSymbol;
    } else if (origFn) {
        res = static_cast<int32_t>(static_cast<uint8_t>(origFn(static_cast<int32_t>(codepoint))));
    }
    g_puaInHookCount.fetch_sub(1, std::memory_order_acq_rel);
    return res;
}

#if !defined(_WIN64)
extern "C" int32_t __cdecl SaeotChromiumCharTypeHookFastcall(
    uint32_t codepoint,
    FnIcuCharTypeFastcall origFn) noexcept
{
    if (IsHookProcessTerminating()) {
        return origFn ? static_cast<int32_t>(static_cast<uint8_t>(origFn(static_cast<int32_t>(codepoint)))) : 0;
    }
    g_puaInHookCount.fetch_add(1, std::memory_order_acq_rel);
    int32_t res = 0;
    if (GetHookState().IsDWriteActive() &&
        codepoint >= 0xE000u &&
        codepoint <= 0x10FFFFu &&
        ClassifySaeotSymbol(codepoint) != SaeotSymbolCategory::None)
    {
        res = kIcuCategoryOtherSymbol;
    } else if (origFn) {
        res = static_cast<int32_t>(static_cast<uint8_t>(origFn(static_cast<int32_t>(codepoint))));
    }
    g_puaInHookCount.fetch_sub(1, std::memory_order_acq_rel);
    return res;
}
#endif

// ============================================================================
// Pure Bytecode Helpers (Compiler & Register-Allocation Agnostic)
// ============================================================================
inline uint32_t ReadLe32(const uint8_t* p) noexcept {
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

inline int32_t ReadLeS32(const uint8_t* p) noexcept {
    int32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

bool ContainsLe32(const uint8_t* buf, size_t len, uint32_t val) noexcept {
    if (!buf || len < 4) return false;
    const uint8_t b0 = static_cast<uint8_t>(val & 0xFFu);
    const uint8_t b1 = static_cast<uint8_t>((val >> 8) & 0xFFu);
    const uint8_t b2 = static_cast<uint8_t>((val >> 16) & 0xFFu);
    const uint8_t b3 = static_cast<uint8_t>((val >> 24) & 0xFFu);
    const size_t limit = len - 3;
    for (size_t i = 0; i < limit; ++i) {
        if (buf[i] == b0 && buf[i + 1] == b1 && buf[i + 2] == b2 && buf[i + 3] == b3) {
            return true;
        }
    }
    return false;
}

// Checks whether the 128-byte prologue of a candidate call target matches ICU `u_charType(UChar32)`.
bool LooksLikeIcuCharTypePrologue(const uint8_t* bytes, size_t len) noexcept {
    if (!bytes || len < 32) return false;
    // ICU u_charType always checks the BMP fast-path upper bound 0xD7FF (0x0000D7FF)
    // and masks the retrieved property byte with U_GC_MASK = 0x1F (`and al, 0x1F` = 24 1F,
    // `and eax, 0x1F` = 83 E0 1F, or `and r8b/dl/cl, 0x1F` = 80 E? 1F).
    if (!ContainsLe32(bytes, len, 0x0000D7FFu)) {
        return false;
    }
    bool hasMask1F = false;
    for (size_t i = 0; i + 2 <= len; ++i) {
        if (bytes[i] == 0x24u && bytes[i + 1] == 0x1Fu) {
            hasMask1F = true;
            break;
        }
        if (i + 3 <= len &&
            ((bytes[i] == 0x83u && (bytes[i + 1] & 0xF8u) == 0xE0u && bytes[i + 2] == 0x1Fu) ||
             (bytes[i] == 0x80u && (bytes[i + 1] & 0xF8u) == 0xE0u && bytes[i + 2] == 0x1Fu))) {
            hasMask1F = true;
            break;
        }
    }
    return hasMask1F;
}

// Checks whether the bytes immediately after `E8 <rel32>` inspect U_CONTROL_CHAR (0x0F) and
// U_PRIVATE_USE_CHAR (0x11) — either as separate cmp imm8 instructions or as a bitmask test.
bool HasControlAndPuaCategoryChecks(const uint8_t* postCall, size_t len) noexcept {
    if (!postCall || len < 8) return false;

    // Bitmask optimization: (1u << 15) | (1u << 17) = 0x00028000
    if (ContainsLe32(postCall, len, 0x00028000u)) {
        return true;
    }

    auto hasCmpImm = [&](uint8_t imm) -> bool {
        for (size_t i = 0; i + 2 <= len; ++i) {
            // cmp al, imm8 (3C imm8)
            if (postCall[i] == 0x3Cu && postCall[i + 1] == imm) {
                return true;
            }
            // cmp r/m32, imm8 (83 F8..FF imm8) or cmp r/m8, imm8 (80 F8..FF imm8)
            if (i + 3 <= len &&
                (postCall[i] == 0x83u || postCall[i] == 0x80u) &&
                postCall[i + 1] >= 0xF8u && postCall[i + 2] == imm) {
                return true;
            }
        }
        return false;
    };

    // Standard Clang emission: `cmp al, 0x0F` + `cmp eax, 0x11` (or vice versa)
    if (hasCmpImm(0x0Fu) && hasCmpImm(0x11u)) {
        return true;
    }
    // Alternative Clang emission: `sub/add al, -0x0F; test al, 0xFD` or `(cat - 15) <= 2 && cat != 16`
    // (`sub/add eax, -15` -> 83 C0 F1 / 83 E8 0F / 04 F1 / 2C 0F followed by `cmp ... 2` and `0xFD`)
    return false;
}

// Inspects a window around a `0x0000EECA` anchor and extracts the unique `E8 <rel32>` call to
// `u_charType` if all Chromium `ReplaceControlCharacter` invariants hold.
template <typename TargetBytesProvider>
bool TryMatchReplaceControlAtAnchor(
    const uint8_t* buf,
    size_t bufLen,
    size_t anchorIdx,
    uint32_t bufBaseRva,
    uint32_t textRva,
    uint32_t textSize,
    TargetBytesProvider&& readTargetBytes,
    uint32_t& outCallRva,
    uint32_t& outTargetRva) noexcept
{
    const size_t winStart = (anchorIdx > 128) ? (anchorIdx - 128) : 0;
    const size_t winEnd   = std::min(bufLen, anchorIdx + 224);
    const uint8_t* win    = buf + winStart;
    const size_t winLen   = winEnd - winStart;

    // 1. Must also contain Windows Segoe UI Symbol ButtonMenu (0x0000EDE3) nearby
    if (!ContainsLe32(win, winLen, 0x0000EDE3u)) {
        return false;
    }

    // 2. Must also contain kReplacementCodepoint (0x0000FFFD) nearby
    if (!ContainsLe32(win, winLen, 0x0000FFFDu)) {
        return false;
    }

    // 3. Must also contain at least one Xbox ButtonA..Dpad range immediate from ReplaceControlCharacter:
    //    0xF092, 0xF093, -0xF093 (0xFFFF0F6D), 0xF108, or -0xF108 (0xFFFF0EF8)
    const bool hasXboxRange =
        ContainsLe32(win, winLen, 0x0000F092u) ||
        ContainsLe32(win, winLen, 0x0000F093u) ||
        ContainsLe32(win, winLen, 0xFFFF0F6Du) ||
        ContainsLe32(win, winLen, 0x0000F108u) ||
        ContainsLe32(win, winLen, 0xFFFF0EF8u);
    if (!hasXboxRange) {
        return false;
    }

    // 4. Locate the `E8 <rel32>` call to `u_charType` after/near the switch block
    const size_t scanBegin = (anchorIdx > 32) ? (anchorIdx - 32) : 0;
    const size_t scanEnd   = std::min(bufLen, anchorIdx + 192);
    uint8_t targetPrologue[128]{};

    for (size_t i = scanBegin; i + 16 <= scanEnd; ++i) {
        if (buf[i] != 0xE8u) continue;

        const uint32_t callRva = bufBaseRva + static_cast<uint32_t>(i);
        const int32_t  rel32   = ReadLeS32(buf + i + 1);
        const int64_t  dstRva64 = static_cast<int64_t>(callRva) + 5LL + static_cast<int64_t>(rel32);
        if (dstRva64 < static_cast<int64_t>(textRva) ||
            dstRva64 + 32LL > static_cast<int64_t>(textRva) + static_cast<int64_t>(textSize)) {
            continue;
        }

        const size_t postAvail = std::min<size_t>(48, bufLen - (i + 5));
        if (!HasControlAndPuaCategoryChecks(buf + i + 5, postAvail)) {
            continue;
        }

        // Verify 0x0000FFFD sits within [-48, +48] of this call site
        const size_t fffdStart = (i > 48) ? (i - 48) : 0;
        const size_t fffdEnd   = std::min(bufLen, i + 52);
        if (!ContainsLe32(buf + fffdStart, fffdEnd - fffdStart, 0x0000FFFDu)) {
            continue;
        }

        const uint32_t targetRva = static_cast<uint32_t>(dstRva64);
        size_t readLen = readTargetBytes(targetRva, targetPrologue, sizeof(targetPrologue));
        if (readLen >= 32 && LooksLikeIcuCharTypePrologue(targetPrologue, readLen)) {
            outCallRva   = callRva;
            outTargetRva = targetRva;
            return true;
        }
    }

    return false;
}

// ============================================================================
// Live Runtime SEH Verification of Candidate ICU `u_charType`
// ============================================================================
struct CharTypeProbeCase {
    int32_t cp;
    int32_t expectedCat;
};

constexpr CharTypeProbeCase kProbeCases[] = {
    { static_cast<int32_t>('A'),     kIcuCategoryUppercaseLetter },
    { static_cast<int32_t>('a'),     kIcuCategoryLowercaseLetter },
    { static_cast<int32_t>('0'),     kIcuCategoryDecimalDigit    },
    { 0x0000,                        kIcuCategoryControlChar     },
    { 0x001F,                        kIcuCategoryControlChar     },
    { 0x2318,                        kIcuCategoryOtherSymbol     },
    { 0xAC00,                        kIcuCategoryOtherLetter     },
    { 0xE0E0,                        kIcuCategoryPrivateUseChar  },
    { 0xF17C,                        kIcuCategoryPrivateUseChar  },
    { 0xF8FF,                        kIcuCategoryPrivateUseChar  },
    { 0xF033D,                       kIcuCategoryPrivateUseChar  },
};

bool SafeVerifyIcuCharTypeCdecl(void* fnAddr) noexcept {
    if (!fnAddr) return false;
    auto fn = reinterpret_cast<FnIcuCharTypeCdecl>(fnAddr);
    __try {
        for (const auto& tc : kProbeCases) {
            const int32_t got = static_cast<int32_t>(static_cast<uint8_t>(fn(tc.cp)));
            if (got != tc.expectedCat) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

#if !defined(_WIN64)
bool SafeVerifyIcuCharTypeFastcall(void* fnAddr) noexcept {
    if (!fnAddr) return false;
    auto fn = reinterpret_cast<FnIcuCharTypeFastcall>(fnAddr);
    __try {
        for (const auto& tc : kProbeCases) {
            const int32_t got = static_cast<int32_t>(static_cast<uint8_t>(fn(tc.cp)));
            if (got != tc.expectedCat) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif

// ============================================================================
// PE Header Helpers & HKCU RVA Cache
// ============================================================================
struct LoadedPeTextInfo {
    bool     valid       = false;
    uint32_t timeStamp   = 0;
    uint32_t sizeOfImage = 0;
    uint32_t textRva     = 0;
    uint32_t textSize    = 0;
    uint32_t textFileOff = 0;
    uint32_t textFileSz  = 0;
};

bool ParseLoadedModuleTextSection(HMODULE hMod, LoadedPeTextInfo& out) noexcept {
    out = {};
    if (!hMod) return false;
    __try {
        const auto* base = reinterpret_cast<const uint8_t*>(hMod);
        const auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 16 * 1024 * 1024) {
            return false;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) {
            return false;
        }
        out.timeStamp   = nt->FileHeader.TimeDateStamp;
        out.sizeOfImage = nt->OptionalHeader.SizeOfImage;

        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            if (std::memcmp(sec[i].Name, ".text\0\0\0", 8) == 0) {
                out.textRva     = sec[i].VirtualAddress;
                out.textSize    = std::max(sec[i].Misc.VirtualSize, sec[i].SizeOfRawData);
                out.textFileOff = sec[i].PointerToRawData;
                out.textFileSz  = sec[i].SizeOfRawData;
                out.valid       = (out.textRva != 0 && out.textSize >= 256);
                return out.valid;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = {};
    }
    return false;
}

std::wstring BuildRvaCacheValueName(const std::wstring& modBaseLower, uint32_t timeStamp, uint32_t sizeOfImage) {
    wchar_t buf[160]{};
    swprintf_s(buf, L"%s_%08X_%08X", modBaseLower.c_str(), timeStamp, sizeOfImage);
    return buf;
}

bool LoadCachedRvas(
    const std::wstring& modBaseLower,
    uint32_t timeStamp,
    uint32_t sizeOfImage,
    uint32_t& outCallRva,
    uint32_t& outTargetRva)
{
    outCallRva   = 0;
    outTargetRva = 0;
    const std::wstring valName = BuildRvaCacheValueName(modBaseLower, timeStamp, sizeOfImage);
    wchar_t data[64]{};
    DWORD cb = sizeof(data);
    DWORD type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRvaCacheRegPath, valName.c_str(),
                     RRF_RT_REG_SZ, &type, data, &cb) != ERROR_SUCCESS) {
        return false;
    }
    unsigned int cRva = 0, tRva = 0;
    if (swscanf_s(data, L"%X:%X", &cRva, &tRva) == 2 && cRva != 0 && tRva != 0) {
        outCallRva   = cRva;
        outTargetRva = tRva;
        return true;
    }
    return false;
}

void SaveCachedRvas(
    const std::wstring& modBaseLower,
    uint32_t timeStamp,
    uint32_t sizeOfImage,
    uint32_t callRva,
    uint32_t targetRva)
{
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRvaCacheRegPath, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE | KEY_QUERY_VALUE,
                        nullptr, &hKey, nullptr) != ERROR_SUCCESS || !hKey) {
        return;
    }

    // Cap cache size to 24 entries so old browser builds don't accumulate unboundedly
    DWORD valueCount = 0;
    if (RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         &valueCount, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS &&
        valueCount >= 24) {
        wchar_t oldName[256]{};
        DWORD oldLen = _countof(oldName);
        if (RegEnumValueW(hKey, 0, oldName, &oldLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
            RegDeleteValueW(hKey, oldName);
        }
    }

    const std::wstring valName = BuildRvaCacheValueName(modBaseLower, timeStamp, sizeOfImage);
    wchar_t data[64]{};
    swprintf_s(data, L"%08X:%08X", callRva, targetRva);
    RegSetValueExW(hKey, valName.c_str(), 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(data),
                   static_cast<DWORD>((wcslen(data) + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
}

// ============================================================================
// W^X Near-Stub Allocation & Atomic Thread-Frozen 4-Byte `rel32` Patching
// ============================================================================
bool FitsSignedRel32(intptr_t fromNextIp, intptr_t toAddr, int32_t& outRel32) noexcept {
    const int64_t diff = static_cast<int64_t>(toAddr) - static_cast<int64_t>(fromNextIp);
    if (diff < -0x7FFFF000LL || diff > 0x7FFFF000LL) {
        return false;
    }
    outRel32 = static_cast<int32_t>(diff);
    return true;
}

uint8_t* AllocateNearStubPage(void* anchorA, void* anchorB) noexcept {
#if !defined(_WIN64)
    (void)anchorA;
    (void)anchorB;
    return static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
#else
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const uintptr_t gran   = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000u;
    const uintptr_t minApp = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
    const uintptr_t maxApp = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);

    const uintptr_t a = reinterpret_cast<uintptr_t>(anchorA);
    const uintptr_t b = reinterpret_cast<uintptr_t>(anchorB);
    const uintptr_t lo = std::min(a, b);
    const uintptr_t hi = std::max(a, b);
    const uintptr_t mid = lo + (hi - lo) / 2u;
    constexpr uintptr_t kMaxSpan = 0x50000000ULL; // ±1.25 GiB (well within ±2 GiB for both anchors)

    auto tryAt = [&](uintptr_t addr) -> uint8_t* {
        if (addr < minApp || addr + 4096 > maxApp) return nullptr;
        int32_t r1 = 0, r2 = 0;
        if (!FitsSignedRel32(static_cast<intptr_t>(a) + 5, static_cast<intptr_t>(addr), r1)) return nullptr;
        if (!FitsSignedRel32(static_cast<intptr_t>(addr) + 16, static_cast<intptr_t>(b), r2)) return nullptr;
        return static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(addr), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    };

    // Search upward and downward from the midpoint using VirtualQuery to jump past occupied regions quickly
    uintptr_t up = (mid + gran - 1u) & ~(gran - 1u);
    uintptr_t dn = mid & ~(gran - 1u);
    const uintptr_t upLimit = (mid + kMaxSpan > mid) ? std::min(maxApp, mid + kMaxSpan) : maxApp;
    const uintptr_t dnLimit = (mid > kMaxSpan) ? std::max(minApp, mid - kMaxSpan) : minApp;

    MEMORY_BASIC_INFORMATION mbi{};
    while (up < upLimit) {
        if (VirtualQuery(reinterpret_cast<void*>(up), &mbi, sizeof(mbi)) == 0) break;
        if (mbi.State == MEM_FREE && mbi.RegionSize >= 4096) {
            const uintptr_t aligned = (reinterpret_cast<uintptr_t>(mbi.BaseAddress) + gran - 1u) & ~(gran - 1u);
            if (aligned + 4096 <= reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize) {
                if (uint8_t* p = tryAt(aligned)) return p;
            }
        }
        const uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= up) break;
        up = (next + gran - 1u) & ~(gran - 1u);
    }

    while (dn > dnLimit) {
        if (VirtualQuery(reinterpret_cast<void*>(dn), &mbi, sizeof(mbi)) == 0) break;
        if (mbi.State == MEM_FREE && mbi.RegionSize >= 4096) {
            const uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
            const uintptr_t topSlot = (regionEnd >= gran) ? ((regionEnd - gran) & ~(gran - 1u)) : 0;
            if (topSlot >= reinterpret_cast<uintptr_t>(mbi.BaseAddress)) {
                if (uint8_t* p = tryAt(topSlot)) return p;
            }
        }
        const uintptr_t baseAddr = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        if (baseAddr <= gran || baseAddr <= dnLimit) break;
        dn = (baseAddr - gran) & ~(gran - 1u);
    }
    return nullptr;
#endif
}

bool BuildNearTrampolineStub(
    uint8_t* stubMem,
    void* origTargetAddr,
    bool isFastcallX86,
    size_t& outStubSize) noexcept
{
    outStubSize = 0;
    if (!stubMem || !origTargetAddr) return false;

    size_t pos = 0;
    auto emit = [&](uint8_t b) { stubMem[pos++] = b; };
    auto emit32 = [&](uint32_t v) { std::memcpy(stubMem + pos, &v, 4); pos += 4; };
#if defined(_WIN64)
    auto emit64 = [&](uint64_t v) { std::memcpy(stubMem + pos, &v, 8); pos += 8; };
    (void)isFastcallX86;

    // Fast path for 99.9999% of characters (< 0xE000): 2 instructions, direct tail-jump to orig u_charType!
    //   0x00: 81 F9 00 E0 00 00        cmp ecx, 0x0000E000
    //   0x06: 0F 82 <rel32_orig>       jb  origTargetAddr  (next IP = stubMem + 0x0C)
    emit(0x81); emit(0xF9); emit32(0x0000E000u);
    int32_t jbRel = 0;
    if (!FitsSignedRel32(reinterpret_cast<intptr_t>(stubMem + pos + 6),
                         reinterpret_cast<intptr_t>(origTargetAddr), jbRel)) {
        return false;
    }
    emit(0x0F); emit(0x82); emit32(static_cast<uint32_t>(jbRel));

    // Slow path (ONLY codepoints >= 0xE000): preserve volatile registers & 16-byte stack alignment
    // Entry RSP % 16 == 8 -> 5 pushes (40B) -> RSP % 16 == 0 -> sub rsp, 0x20 -> RSP % 16 == 0!
    emit(0x52);                   // push rdx
    emit(0x41); emit(0x50);       // push r8
    emit(0x41); emit(0x51);       // push r9
    emit(0x41); emit(0x52);       // push r10
    emit(0x41); emit(0x53);       // push r11
    emit(0x48); emit(0x83); emit(0xEC); emit(0x20); // sub rsp, 0x20
    emit(0x48); emit(0xBA); emit64(reinterpret_cast<uint64_t>(origTargetAddr)); // mov rdx, origFn
    emit(0x48); emit(0xB8); emit64(reinterpret_cast<uint64_t>(&SaeotChromiumCharTypeHookCdecl)); // mov rax, hookFn
    emit(0xFF); emit(0xD0);       // call rax
    emit(0x48); emit(0x83); emit(0xC4); emit(0x20); // add rsp, 0x20
    emit(0x41); emit(0x5B);       // pop r11
    emit(0x41); emit(0x5A);       // pop r10
    emit(0x41); emit(0x59);       // pop r9
    emit(0x41); emit(0x58);       // pop r8
    emit(0x5A);                   // pop rdx
    emit(0xC3);                   // ret
#else
    if (isFastcallX86) {
        // Fastcall x86: arg0 in ECX
        //   81 F9 00 E0 00 00        cmp ecx, 0x0000E000
        //   0F 82 <rel32_orig>       jb  origTargetAddr
        emit(0x81); emit(0xF9); emit32(0x0000E000u);
        int32_t jbRel = 0;
        if (!FitsSignedRel32(reinterpret_cast<intptr_t>(stubMem + pos + 6),
                             reinterpret_cast<intptr_t>(origTargetAddr), jbRel)) {
            return false;
        }
        emit(0x0F); emit(0x82); emit32(static_cast<uint32_t>(jbRel));
        emit(0x52);                                                          // push edx
        emit(0x68); emit32(reinterpret_cast<uint32_t>(origTargetAddr));      // push origFn
        emit(0x51);                                                          // push ecx (codepoint)
        int32_t hookRel = 0;
        if (!FitsSignedRel32(reinterpret_cast<intptr_t>(stubMem + pos + 5),
                             reinterpret_cast<intptr_t>(&SaeotChromiumCharTypeHookFastcall), hookRel)) {
            return false;
        }
        emit(0xE8); emit32(static_cast<uint32_t>(hookRel));                  // call hook
        emit(0x83); emit(0xC4); emit(0x08);                                  // add esp, 8
        emit(0x5A);                                                          // pop edx
        emit(0xC3);                                                          // ret
    } else {
        // Standard cdecl x86: arg0 at [esp+4]
        //   81 7C 24 04 00 E0 00 00  cmp dword ptr [esp+4], 0x0000E000
        //   0F 82 <rel32_orig>       jb  origTargetAddr
        emit(0x81); emit(0x7C); emit(0x24); emit(0x04); emit32(0x0000E000u);
        int32_t jbRel = 0;
        if (!FitsSignedRel32(reinterpret_cast<intptr_t>(stubMem + pos + 6),
                             reinterpret_cast<intptr_t>(origTargetAddr), jbRel)) {
            return false;
        }
        emit(0x0F); emit(0x82); emit32(static_cast<uint32_t>(jbRel));
        emit(0x52);                                                          // push edx  (cp at [esp+8])
        emit(0x51);                                                          // push ecx  (cp at [esp+0x0C])
        emit(0x68); emit32(reinterpret_cast<uint32_t>(origTargetAddr));      // push orig (cp at [esp+0x10])
        emit(0xFF); emit(0x74); emit(0x24); emit(0x10);                      // push dword ptr [esp+0x10]
        int32_t hookRel = 0;
        if (!FitsSignedRel32(reinterpret_cast<intptr_t>(stubMem + pos + 5),
                             reinterpret_cast<intptr_t>(&SaeotChromiumCharTypeHookCdecl), hookRel)) {
            return false;
        }
        emit(0xE8); emit32(static_cast<uint32_t>(hookRel));                  // call hook
        emit(0x83); emit(0xC4); emit(0x08);                                  // add esp, 8
        emit(0x59);                                                          // pop ecx
        emit(0x5A);                                                          // pop edx
        emit(0xC3);                                                          // ret
    }
#endif

    // Harden stub page to W^X PAGE_EXECUTE_READ (never leave RWX pages resident!)
    DWORD oldProt = 0;
    if (!VirtualProtect(stubMem, 4096, PAGE_EXECUTE_READ, &oldProt)) {
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), stubMem, pos);
    outStubSize = pos;
    return true;
}

// Atomically patches the 4-byte `rel32` operand of `E8 <rel32>` at `callSite` while briefly
// freezing sibling threads (zero heap allocations inside the freeze window to avoid heap-lock
// deadlocks) and verifying no sibling thread's IP lies inside `avoidStart..avoidEnd`.
bool AtomicPatchCallRel32(
    uint8_t* callSite,
    int32_t expectedOldRel32,
    int32_t newRel32,
    const uint8_t* avoidStart = nullptr,
    size_t avoidSize = 0) noexcept
{
    if (!callSite) return false;

    const DWORD selfPid = GetCurrentProcessId();
    const DWORD selfTid = GetCurrentThreadId();
    constexpr size_t kMaxThreads = 256;

    for (int attempt = 0; attempt < 6; ++attempt) {
        HANDLE handles[kMaxThreads]{};
        size_t count = 0;

        // Collect sibling thread handles BEFORE suspending any thread (zero allocations while frozen!)
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te{};
            te.dwSize = sizeof(te);
            if (Thread32First(snap, &te)) {
                do {
                    if (te.dwSize >= offsetof(THREADENTRY32, th32OwnerProcessID) + sizeof(DWORD) &&
                        te.th32OwnerProcessID == selfPid &&
                        te.th32ThreadID != selfTid &&
                        count < kMaxThreads) {
                        HANDLE ht = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
                        if (ht) {
                            handles[count++] = ht;
                        }
                    }
                    te.dwSize = sizeof(te);
                } while (Thread32Next(snap, &te));
            }
            CloseHandle(snap);
        }

        // Freeze all sibling threads
        size_t suspendedCount = 0;
        bool ipConflict = false;
        const uintptr_t siteLo = reinterpret_cast<uintptr_t>(callSite);
        const uintptr_t siteHi = siteLo + 5u;
        const uintptr_t avLo   = reinterpret_cast<uintptr_t>(avoidStart);
        const uintptr_t avHi   = avLo + avoidSize;

        for (size_t i = 0; i < count; ++i) {
            if (SuspendThread(handles[i]) != static_cast<DWORD>(-1)) {
                handles[suspendedCount++] = handles[i];
                CONTEXT ctx{};
                ctx.ContextFlags = CONTEXT_CONTROL;
                if (GetThreadContext(handles[i], &ctx)) {
#if defined(_M_ARM64) || defined(__aarch64__)
                    const uintptr_t ip = static_cast<uintptr_t>(ctx.Pc);
#elif defined(_WIN64)
                    const uintptr_t ip = static_cast<uintptr_t>(ctx.Rip);
#else
                    const uintptr_t ip = static_cast<uintptr_t>(ctx.Eip);
#endif
                    if ((ip >= siteLo && ip < siteHi) ||
                        (avoidStart && avoidSize > 0 && ip >= avLo && ip < avHi)) {
                        ipConflict = true;
                    }
                }
            } else {
                CloseHandle(handles[i]);
            }
        }

        bool patched = false;
        if (!ipConflict) {
            DWORD oldProt = 0;
            if (VirtualProtect(callSite, 5, PAGE_EXECUTE_READWRITE, &oldProt)) {
                if (callSite[0] == 0xE8u && ReadLeS32(callSite + 1) == expectedOldRel32) {
                    std::memcpy(callSite + 1, &newRel32, sizeof(newRel32));
                    FlushInstructionCache(GetCurrentProcess(), callSite, 5);
                    patched = true;
                }
                DWORD dummy = 0;
                VirtualProtect(callSite, 5, oldProt, &dummy);
            }
        }

        // Resume & close all handles
        for (size_t i = 0; i < suspendedCount; ++i) {
            ResumeThread(handles[i]);
            CloseHandle(handles[i]);
        }

        if (patched) return true;
        if (!ipConflict) return false; // Byte mismatch or VirtualProtect denied — do not retry
        SwitchToThread();
    }
    return false;
}

HMODULE FindLoadedChromiumBrowserModule(std::wstring* outBaseLower = nullptr) noexcept {
    for (const wchar_t* dll : kChromiumBrowserDlls) {
        if (HMODULE h = GetModuleHandleW(dll)) {
            if (outBaseLower) *outBaseLower = dll;
            return h;
        }
    }
    return nullptr;
}

bool SafeVerifyLiveCallSiteBytes(
    const uint8_t* base,
    uint32_t textRva,
    uint64_t textEnd,
    uint32_t callSiteRva,
    uint32_t targetRva,
    int32_t* outOrigRel32) noexcept
{
    if (!base || !outOrigRel32) return false;
    *outOrigRel32 = 0;
    const uint8_t* callSite   = base + callSiteRva;
    const uint8_t* targetAddr = base + targetRva;
    __try {
        if (callSite[0] != 0xE8u) return false;
        const int32_t origRel32 = ReadLeS32(callSite + 1);
        const int64_t resolvedRva = static_cast<int64_t>(callSiteRva) + 5LL + static_cast<int64_t>(origRel32);
        if (resolvedRva != static_cast<int64_t>(targetRva)) return false;

        const uint32_t checkStart = (callSiteRva > textRva + 128u) ? (callSiteRva - 128u) : textRva;
        const uint32_t checkEnd   = static_cast<uint32_t>(std::min<uint64_t>(textEnd, static_cast<uint64_t>(callSiteRva) + 64ULL));
        const uint8_t* win = base + checkStart;
        const size_t winLen = checkEnd - checkStart;
        if (!ContainsLe32(win, winLen, 0x0000EECAu) ||
            !ContainsLe32(win, winLen, 0x0000EDE3u) ||
            !ContainsLe32(win, winLen, 0x0000FFFDu) ||
            !HasControlAndPuaCategoryChecks(callSite + 5, 43) ||
            !LooksLikeIcuCharTypePrologue(targetAddr, 128)) {
            return false;
        }
        *outOrigRel32 = origRel32;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ValidateAndPatchResolvedSite(
    HMODULE hMod,
    const LoadedPeTextInfo& pe,
    const std::wstring& modBaseLower,
    uint32_t callSiteRva,
    uint32_t targetRva,
    bool saveToCache)
{
    if (!hMod || !pe.valid || callSiteRva < pe.textRva || targetRva < pe.textRva) {
        return false;
    }
    const uint64_t textEnd = static_cast<uint64_t>(pe.textRva) + static_cast<uint64_t>(pe.textSize);
    if (static_cast<uint64_t>(callSiteRva) + 48ULL > textEnd ||
        static_cast<uint64_t>(targetRva) + 32ULL > textEnd) {
        return false;
    }

    auto* base       = reinterpret_cast<uint8_t*>(hMod);
    auto* callSite   = base + callSiteRva;
    auto* targetAddr = base + targetRva;

    // 1. Verify live in-memory bytes at callSite and targetAddr (touches ONLY 2 pages!)
    int32_t origRel32 = 0;
    if (!SafeVerifyLiveCallSiteBytes(base, pe.textRva, textEnd, callSiteRva, targetRva, &origRel32)) {
        return false;
    }

    // 2. Mathematically verify targetAddr IS genuine ICU u_charType(UChar32) on 11 Unicode constants!
    bool isFastcallX86 = false;
    bool probeOk = SafeVerifyIcuCharTypeCdecl(targetAddr);
#if !defined(_WIN64)
    if (!probeOk) {
        if (SafeVerifyIcuCharTypeFastcall(targetAddr)) {
            probeOk = true;
            isFastcallX86 = true;
        }
    }
#endif
    if (!probeOk) {
        return false;
    }

    // 3. Allocate W^X near-trampoline & atomically patch the 4-byte `rel32`!
    std::lock_guard<std::mutex> lock(g_puaState.mutex);
    if (g_puaState.installed || g_puaShuttingDown.load(std::memory_order_acquire)) {
        return g_puaState.installed;
    }

    uint8_t* stubMem = AllocateNearStubPage(callSite, targetAddr);
    if (!stubMem) {
        return false;
    }

    size_t stubSize = 0;
    if (!BuildNearTrampolineStub(stubMem, targetAddr, isFastcallX86, stubSize)) {
        VirtualFree(stubMem, 0, MEM_RELEASE);
        return false;
    }

    int32_t newRel32 = 0;
    if (!FitsSignedRel32(reinterpret_cast<intptr_t>(callSite + 5),
                         reinterpret_cast<intptr_t>(stubMem), newRel32)) {
        VirtualFree(stubMem, 0, MEM_RELEASE);
        return false;
    }

    if (!AtomicPatchCallRel32(callSite, origRel32, newRel32)) {
        VirtualFree(stubMem, 0, MEM_RELEASE);
        return false;
    }

    g_puaState.installed      = true;
    g_puaState.isFastcallX86  = isFastcallX86;
    g_puaState.callSiteAddr   = callSite;
    g_puaState.origRel32      = origRel32;
    g_puaState.origTargetAddr = targetAddr;
    g_puaState.stubMem        = stubMem;
    g_puaState.stubSize       = stubSize;
    g_puaState.patchedMod     = hMod;
    g_puaInstalledFlag.store(true, std::memory_order_release);

    if (saveToCache && !modBaseLower.empty()) {
        SaveCachedRvas(modBaseLower, pe.timeStamp, pe.sizeOfImage, callSiteRva, targetRva);
    }

    DiagEvent ev{};
    ev.level    = DiagLevel::Info;
    ev.category = L"DWRITE";
    ev.event    = L"chromium_pua_hook_ok";
    ev.site     = L"InstallChromiumRenderTextPuaHook";
    wchar_t detailBuf[160]{};
    swprintf_s(detailBuf, L"Hooked Chromium RenderText PUA call site in %s (callRVA=0x%08X, u_charType=0x%08X)",
               modBaseLower.c_str(), callSiteRva, targetRva);
    ev.detail = detailBuf;
    LogDiagEvent(ev, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr);
    return true;
}

DWORD WINAPI ChromiumPuaScanWorker(LPVOID) {
    struct ActiveGuard {
        ActiveGuard() noexcept { g_puaWorkerActive.fetch_add(1, std::memory_order_acq_rel); }
        ~ActiveGuard() noexcept {
            {
                std::lock_guard<std::mutex> lock(g_puaState.mutex);
                g_puaState.workerQueued = false;
            }
            g_puaWorkerActive.fetch_sub(1, std::memory_order_acq_rel);
        }
    } activeGuard;

    if (g_puaShuttingDown.load(std::memory_order_acquire) ||
        g_puaInstalledFlag.load(std::memory_order_acquire)) {
        return 0;
    }

    std::wstring modBaseLower;
    HMODULE hMod = FindLoadedChromiumBrowserModule(&modBaseLower);
    if (!hMod) return 0;

    LoadedPeTextInfo pe{};
    if (!ParseLoadedModuleTextSection(hMod, pe)) return 0;

    wchar_t modPathBuf[MAX_PATH * 2]{};
    const DWORD pathLen = GetModuleFileNameW(hMod, modPathBuf, _countof(modPathBuf));
    if (pathLen == 0 || pathLen >= _countof(modPathBuf)) return 0;

    const ChromiumRenderTextCallSite site =
        FindChromiumRenderTextCharTypeCallSiteInPeFile(std::wstring(modPathBuf, pathLen), &g_puaShuttingDown);

    if (!site.found || site.matchCount != 1u || g_puaShuttingDown.load(std::memory_order_acquire)) {
        return 0;
    }

    ValidateAndPatchResolvedSite(hMod, pe, modBaseLower, site.callSiteRva, site.targetRva, /*saveToCache=*/true);
    return 0;
}

} // namespace

// ============================================================================
// Public Scanner & Lifecycle API
// ============================================================================
ChromiumRenderTextCallSite FindChromiumRenderTextCharTypeCallSiteInCode(
    const uint8_t* textBytes,
    size_t textSize,
    uint32_t textRva) noexcept
{
    ChromiumRenderTextCallSite result{};
    if (!textBytes || textSize < 64) return result;

    auto readTarget = [&](uint32_t targetRva, uint8_t* dst, size_t want) -> size_t {
        if (targetRva < textRva) return 0;
        const size_t off = static_cast<size_t>(targetRva - textRva);
        if (off >= textSize) return 0;
        const size_t avail = std::min(want, textSize - off);
        std::memcpy(dst, textBytes + off, avail);
        return avail;
    };

    const size_t limit = textSize - 3;
    for (size_t i = 0; i < limit; ) {
        const void* hit = std::memchr(textBytes + i, 0xCA, limit - i);
        if (!hit) break;
        const size_t idx = static_cast<size_t>(static_cast<const uint8_t*>(hit) - textBytes);
        if (textBytes[idx + 1] == 0xEEu && textBytes[idx + 2] == 0x00u && textBytes[idx + 3] == 0x00u) {
            uint32_t callRva = 0, targetRva = 0;
            if (TryMatchReplaceControlAtAnchor(textBytes, textSize, idx, textRva, textRva,
                                               static_cast<uint32_t>(textSize), readTarget,
                                               callRva, targetRva)) {
                if (!result.found || result.callSiteRva != callRva) {
                    ++result.matchCount;
                    if (result.matchCount == 1u) {
                        result.found       = true;
                        result.callSiteRva = callRva;
                        result.targetRva   = targetRva;
                    } else {
                        // Ambiguous (>1 match) -> refuse to guess!
                        result.found = false;
                        return result;
                    }
                }
            }
        }
        i = idx + 1;
    }

    return result;
}

ChromiumRenderTextCallSite FindChromiumRenderTextCharTypeCallSiteInPeFile(
    const std::wstring& modulePath,
    const std::atomic<bool>* cancelFlag)
{
    ChromiumRenderTextCallSite result{};
    if (modulePath.empty()) return result;

    HANDLE hFile = CreateFileW(
        modulePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return result;
    }

    // Parse DOS + NT + .text section header from disk
    uint32_t textRva = 0, textFileOff = 0, textFileSz = 0;
    {
        IMAGE_DOS_HEADER dos{};
        DWORD nRead = 0;
        if (ReadFile(hFile, &dos, sizeof(dos), &nRead, nullptr) &&
            nRead == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE &&
            dos.e_lfanew > 0 && dos.e_lfanew < 16 * 1024 * 1024) {
            LARGE_INTEGER pos{};
            pos.QuadPart = dos.e_lfanew;
            if (SetFilePointerEx(hFile, pos, nullptr, FILE_BEGIN)) {
                DWORD sig = 0;
                IMAGE_FILE_HEADER fh{};
                if (ReadFile(hFile, &sig, sizeof(sig), &nRead, nullptr) && nRead == sizeof(sig) &&
                    sig == IMAGE_NT_SIGNATURE &&
                    ReadFile(hFile, &fh, sizeof(fh), &nRead, nullptr) && nRead == sizeof(fh) &&
                    fh.NumberOfSections > 0 && fh.NumberOfSections <= 96) {
                    pos.QuadPart = static_cast<LONGLONG>(dos.e_lfanew) + 4LL +
                                   static_cast<LONGLONG>(sizeof(IMAGE_FILE_HEADER)) +
                                   static_cast<LONGLONG>(fh.SizeOfOptionalHeader);
                    if (SetFilePointerEx(hFile, pos, nullptr, FILE_BEGIN)) {
                        std::vector<IMAGE_SECTION_HEADER> secs(fh.NumberOfSections);
                        const DWORD secBytes = static_cast<DWORD>(secs.size() * sizeof(IMAGE_SECTION_HEADER));
                        if (ReadFile(hFile, secs.data(), secBytes, &nRead, nullptr) && nRead == secBytes) {
                            for (const auto& s : secs) {
                                if (std::memcmp(s.Name, ".text\0\0\0", 8) == 0) {
                                    textRva     = s.VirtualAddress;
                                    textFileOff = s.PointerToRawData;
                                    textFileSz  = s.SizeOfRawData;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if (textRva == 0 || textFileSz < 256) {
        CloseHandle(hFile);
        return result;
    }

    // Secondary handle for random-access target prologue reads without disturbing sequential read-ahead!
    HANDLE hTargetRead = CreateFileW(
        modulePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);

    auto readTargetFromDisk = [&](uint32_t targetRva, uint8_t* dst, size_t want) -> size_t {
        if (hTargetRead == INVALID_HANDLE_VALUE || targetRva < textRva) return 0;
        const uint32_t rel = targetRva - textRva;
        if (rel >= textFileSz) return 0;
        LARGE_INTEGER tp{};
        tp.QuadPart = static_cast<LONGLONG>(textFileOff) + static_cast<LONGLONG>(rel);
        if (!SetFilePointerEx(hTargetRead, tp, nullptr, FILE_BEGIN)) return 0;
        const DWORD toRead = static_cast<DWORD>(std::min<size_t>(want, textFileSz - rel));
        DWORD got = 0;
        return ReadFile(hTargetRead, dst, toRead, &got, nullptr) ? got : 0;
    };

    constexpr size_t kChunkBytes   = 1024u * 1024u;
    constexpr size_t kOverlapBytes = 512u;
    std::vector<uint8_t> buf(kChunkBytes + kOverlapBytes);

    LARGE_INTEGER startPos{};
    startPos.QuadPart = textFileOff;
    if (SetFilePointerEx(hFile, startPos, nullptr, FILE_BEGIN)) {
        size_t overlapHave = 0;
        uint32_t fileCursor = 0;

        while (fileCursor < textFileSz) {
            if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) {
                result = {};
                break;
            }
            const DWORD want = static_cast<DWORD>(std::min<size_t>(kChunkBytes, textFileSz - fileCursor));
            DWORD got = 0;
            if (!ReadFile(hFile, buf.data() + overlapHave, want, &got, nullptr) || got == 0) {
                break;
            }
            const size_t total = overlapHave + got;
            const uint32_t bufBaseRva = textRva + fileCursor - static_cast<uint32_t>(overlapHave);

            const size_t limit = (total >= 4) ? (total - 3) : 0;
            for (size_t i = 0; i < limit; ) {
                const void* hit = std::memchr(buf.data() + i, 0xCA, limit - i);
                if (!hit) break;
                const size_t idx = static_cast<size_t>(static_cast<const uint8_t*>(hit) - buf.data());
                if (buf[idx + 1] == 0xEEu && buf[idx + 2] == 0x00u && buf[idx + 3] == 0x00u) {
                    uint32_t callRva = 0, targetRva = 0;
                    if (TryMatchReplaceControlAtAnchor(buf.data(), total, idx, bufBaseRva,
                                                       textRva, textFileSz, readTargetFromDisk,
                                                       callRva, targetRva)) {
                        if (!result.found || result.callSiteRva != callRva) {
                            ++result.matchCount;
                            if (result.matchCount == 1u) {
                                result.found       = true;
                                result.callSiteRva = callRva;
                                result.targetRva   = targetRva;
                            } else {
                                result.found = false;
                                goto done;
                            }
                        }
                    }
                }
                i = idx + 1;
            }

            fileCursor += got;
            if (total >= kOverlapBytes) {
                std::memmove(buf.data(), buf.data() + (total - kOverlapBytes), kOverlapBytes);
                overlapHave = kOverlapBytes;
            } else {
                overlapHave = total;
            }
        }
    }

done:
    if (hTargetRead != INVALID_HANDLE_VALUE) CloseHandle(hTargetRead);
    CloseHandle(hFile);
    return result;
}

bool IsChromiumRenderTextPuaHookInstalled() noexcept {
    return g_puaInstalledFlag.load(std::memory_order_acquire);
}

bool IsChromiumRenderTextHostModuleLoaded() noexcept {
    return FindLoadedChromiumBrowserModule(nullptr) != nullptr;
}

bool InstallChromiumRenderTextPuaHook() {
#if defined(_M_ARM64) || defined(__aarch64__)
    return false;
#else
    if (g_puaInstalledFlag.load(std::memory_order_acquire) ||
        g_puaShuttingDown.load(std::memory_order_acquire)) {
        return g_puaInstalledFlag.load(std::memory_order_acquire);
    }

    // Only activate inside non-sandboxed Chromium browser UI processes (never WPF, Gecko,
    // sandboxed renderers, Chromium UtilWin dialog helpers, or non-rendering utility/GPU subprocesses).
    if (IsCurrentProcessSandboxed() ||
        IsCurrentProcessWpfRuntime() ||
        IsCurrentProcessGeckoBrowser() ||
        IsCurrentProcessInteractiveUiChromiumUtility()) {
        return false;
    }

    std::wstring modBaseLower;
    HMODULE hMod = FindLoadedChromiumBrowserModule(&modBaseLower);
    if (!hMod) {
        return false;
    }

    LoadedPeTextInfo pe{};
    if (!ParseLoadedModuleTextSection(hMod, pe)) {
        return false;
    }

    // Fast path (< 0.1 ms, touches ONLY 2 pages): check HKCU RVA cache for this exact browser build!
    uint32_t cachedCallRva = 0, cachedTargetRva = 0;
    if (LoadCachedRvas(modBaseLower, pe.timeStamp, pe.sizeOfImage, cachedCallRva, cachedTargetRva)) {
        if (ValidateAndPatchResolvedSite(hMod, pe, modBaseLower, cachedCallRva, cachedTargetRva, /*saveToCache=*/false)) {
            return true;
        }
    }

    // Cache miss (first run of a newly updated Chromium build): scan sequentially on a background
    // worker thread so browser startup latency stays 0 ms and mapped working set stays untouched!
    {
        std::lock_guard<std::mutex> lock(g_puaState.mutex);
        if (g_puaState.installed || g_puaState.workerQueued || g_puaShuttingDown.load(std::memory_order_acquire)) {
            return g_puaState.installed;
        }
        g_puaState.workerQueued = true;
    }
    if (!QueueUserWorkItem(ChromiumPuaScanWorker, nullptr, WT_EXECUTELONGFUNCTION)) {
        std::lock_guard<std::mutex> lock(g_puaState.mutex);
        g_puaState.workerQueued = false;
        return false;
    }
    return false;
#endif
}

bool InstallChromiumRenderTextPuaHookForTestSite(uint8_t* callSiteAddr, void* origCharTypeAddr) noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    (void)callSiteAddr;
    (void)origCharTypeAddr;
    return false;
#else
    if (!callSiteAddr || !origCharTypeAddr) return false;
    g_puaShuttingDown.store(false, std::memory_order_release);

    if (callSiteAddr[0] != 0xE8u) return false;
    const int32_t origRel32 = ReadLeS32(callSiteAddr + 1);
    const intptr_t resolved = reinterpret_cast<intptr_t>(callSiteAddr + 5) + static_cast<intptr_t>(origRel32);
    if (resolved != reinterpret_cast<intptr_t>(origCharTypeAddr)) {
        return false;
    }

    bool isFastcallX86 = false;
    bool probeOk = SafeVerifyIcuCharTypeCdecl(origCharTypeAddr);
#if !defined(_WIN64)
    if (!probeOk && SafeVerifyIcuCharTypeFastcall(origCharTypeAddr)) {
        probeOk = true;
        isFastcallX86 = true;
    }
#endif
    if (!probeOk) return false;

    std::lock_guard<std::mutex> lock(g_puaState.mutex);
    if (g_puaState.installed) return true;

    uint8_t* stubMem = AllocateNearStubPage(callSiteAddr, origCharTypeAddr);
    if (!stubMem) return false;

    size_t stubSize = 0;
    if (!BuildNearTrampolineStub(stubMem, origCharTypeAddr, isFastcallX86, stubSize)) {
        VirtualFree(stubMem, 0, MEM_RELEASE);
        return false;
    }

    int32_t newRel32 = 0;
    if (!FitsSignedRel32(reinterpret_cast<intptr_t>(callSiteAddr + 5),
                         reinterpret_cast<intptr_t>(stubMem), newRel32)) {
        VirtualFree(stubMem, 0, MEM_RELEASE);
        return false;
    }

    if (!AtomicPatchCallRel32(callSiteAddr, origRel32, newRel32)) {
        VirtualFree(stubMem, 0, MEM_RELEASE);
        return false;
    }

    g_puaState.installed      = true;
    g_puaState.isFastcallX86  = isFastcallX86;
    g_puaState.callSiteAddr   = callSiteAddr;
    g_puaState.origRel32      = origRel32;
    g_puaState.origTargetAddr = origCharTypeAddr;
    g_puaState.stubMem        = stubMem;
    g_puaState.stubSize       = stubSize;
    g_puaState.patchedMod     = nullptr;
    g_puaInstalledFlag.store(true, std::memory_order_release);
    return true;
#endif
}

void UninstallChromiumRenderTextPuaHook() {
    g_puaShuttingDown.store(true, std::memory_order_release);

    // Wait briefly for any in-progress background disk scanner to exit cleanly
    for (int i = 0; i < 100 && g_puaWorkerActive.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(5);
    }

    uint8_t* stubToFree = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_puaState.mutex);
        if (g_puaState.installed && g_puaState.callSiteAddr && g_puaState.stubMem) {
            int32_t currentRel32 = 0;
            if (FitsSignedRel32(reinterpret_cast<intptr_t>(g_puaState.callSiteAddr + 5),
                                reinterpret_cast<intptr_t>(g_puaState.stubMem), currentRel32)) {
                AtomicPatchCallRel32(g_puaState.callSiteAddr, currentRel32, g_puaState.origRel32,
                                     g_puaState.stubMem, g_puaState.stubSize);
            }
            stubToFree = g_puaState.stubMem;
        }
        g_puaState.installed      = false;
        g_puaState.workerQueued   = false;
        g_puaState.isFastcallX86  = false;
        g_puaState.callSiteAddr   = nullptr;
        g_puaState.origRel32      = 0;
        g_puaState.origTargetAddr = nullptr;
        g_puaState.stubMem        = nullptr;
        g_puaState.stubSize       = 0;
        g_puaState.patchedMod     = nullptr;
        g_puaInstalledFlag.store(false, std::memory_order_release);
    }

    // Drain any in-flight slow-path callback before releasing the stub page
    for (int i = 0; i < 50 && g_puaInHookCount.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(1);
    }
    if (stubToFree) {
        VirtualFree(stubToFree, 0, MEM_RELEASE);
    }
    g_puaShuttingDown.store(false, std::memory_order_release);
}

} // namespace saeot::hook
