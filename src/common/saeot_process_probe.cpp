#include "saeot_process_probe.h"
#include "saeot_config.h"

#include <tlhelp32.h>
#include <winternl.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace saeot {

namespace {

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

bool StartsWith(const std::wstring& s, const wchar_t* prefix) noexcept {
    size_t n = wcslen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

bool Contains(const std::wstring& s, const wchar_t* sub) noexcept {
    return s.find(sub) != std::wstring::npos;
}

std::mutex g_peCacheMutex;
std::unordered_map<std::wstring, PeExecInfo> g_peInfoCache;

std::atomic<int> g_skiaRuntimeState{ -1 };     // -1 = unknown, 0 = not detected yet, 1 = confirmed Chromium/Skia
std::atomic<int> g_wpfRuntimeState{ -1 };      // -1 = unknown, 0 = not detected yet, 1 = confirmed WPF runtime
std::atomic<int> g_safeFontOnlyState{ -1 };    // -1 = unknown, 0 = normal, 1 = Safe Font-Only Mode (GPU overlay / CEF)
std::atomic<int> g_winShellXamlState{ -1 };    // -1 = unknown, 0 = normal, 1 = Windows 11 XAML/UWP Settings & Shell host
std::atomic<int> g_officeC2rState{ -1 };       // -1 = unknown, 0 = normal, 1 = Office Click-to-Run / App-V / Detours
std::atomic<int> g_interactiveUiChromiumUtilState{ -1 }; // -1 = unknown, 0 = normal, 1 = Chromium UtilWin/ShellHandler UI dialog helper

bool SectionNameEqualsI(const BYTE name[IMAGE_SIZEOF_SHORT_NAME], const char* target) noexcept {
    const size_t tLen = std::strlen(target);
    if (tLen > IMAGE_SIZEOF_SHORT_NAME) return false;
    for (size_t i = 0; i < tLen; ++i) {
        unsigned char a = name[i];
        unsigned char b = static_cast<unsigned char>(target[i]);
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    if (tLen < IMAGE_SIZEOF_SHORT_NAME && name[tLen] != 0) {
        return false;
    }
    return true;
}

void ClassifyPeSectionHeader(const IMAGE_SECTION_HEADER& sh, PeExecInfo& info) noexcept {
    if (SectionNameEqualsI(sh.Name, ".c2r")) {
        info.hasC2rSection = true;
    } else if (SectionNameEqualsI(sh.Name, ".detourc") ||
               SectionNameEqualsI(sh.Name, ".detourd")) {
        info.hasDetoursSection = true;
    }
}

bool ProbePeHeadersFromFile(const std::wstring& exePath, PeExecInfo& outInfo) {
    outInfo = {};
    if (exePath.empty()) return false;

    HANDLE hFile = CreateFileW(
        exePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    IMAGE_DOS_HEADER dos{};
    DWORD bytesRead = 0;
    bool ok = false;
    if (ReadFile(hFile, &dos, sizeof(dos), &bytesRead, nullptr) &&
        bytesRead == sizeof(dos) &&
        dos.e_magic == IMAGE_DOS_SIGNATURE &&
        dos.e_lfanew >= static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) &&
        dos.e_lfanew < 16 * 1024 * 1024) {
        LARGE_INTEGER off{};
        off.QuadPart = dos.e_lfanew;
        if (SetFilePointerEx(hFile, off, nullptr, FILE_BEGIN)) {
            uint8_t ntBuf[sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + sizeof(IMAGE_OPTIONAL_HEADER64)]{};
            DWORD ntRead = 0;
            if (ReadFile(hFile, ntBuf, sizeof(ntBuf), &ntRead, nullptr) &&
                ntRead >= sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem) + sizeof(WORD)) {
                DWORD sig = 0;
                std::memcpy(&sig, ntBuf, sizeof(sig));
                if (sig == IMAGE_NT_SIGNATURE) {
                    IMAGE_FILE_HEADER fh{};
                    std::memcpy(&fh, ntBuf + sizeof(DWORD), sizeof(fh));

                    const uint8_t* opt = ntBuf + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
                    const size_t optAvail = ntRead - (sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER));
                    WORD optMagic = 0;
                    if (optAvail >= sizeof(WORD)) {
                        std::memcpy(&optMagic, opt, sizeof(optMagic));
                    }
                    if (optMagic == IMAGE_NT_OPTIONAL_HDR32_MAGIC &&
                        optAvail >= offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem) + sizeof(WORD)) {
                        WORD sub = 0;
                        std::memcpy(&sub, opt + offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem), sizeof(sub));
                        outInfo.valid     = true;
                        outInfo.machine   = fh.Machine;
                        outInfo.subsystem = sub;
                        ok = true;
                    } else if (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
                               optAvail >= offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem) + sizeof(WORD)) {
                        WORD sub = 0;
                        std::memcpy(&sub, opt + offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem), sizeof(sub));
                        outInfo.valid     = true;
                        outInfo.machine   = fh.Machine;
                        outInfo.subsystem = sub;
                        ok = true;
                    }

                    // Scan PE section headers for Click-to-Run (".c2r") & Microsoft Detours (".detourc"/".detourd")
                    if (ok && fh.NumberOfSections > 0 && fh.SizeOfOptionalHeader >= sizeof(WORD)) {
                        const uint32_t secCount = std::min<uint32_t>(fh.NumberOfSections, 64u);
                        LARGE_INTEGER secOff{};
                        secOff.QuadPart = static_cast<LONGLONG>(dos.e_lfanew) +
                                          static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER)) +
                                          static_cast<LONGLONG>(fh.SizeOfOptionalHeader);
                        if (SetFilePointerEx(hFile, secOff, nullptr, FILE_BEGIN)) {
                            IMAGE_SECTION_HEADER secs[64]{};
                            const DWORD wantBytes = static_cast<DWORD>(secCount * sizeof(IMAGE_SECTION_HEADER));
                            DWORD secRead = 0;
                            if (ReadFile(hFile, secs, wantBytes, &secRead, nullptr)) {
                                const uint32_t gotSecs = secRead / static_cast<DWORD>(sizeof(IMAGE_SECTION_HEADER));
                                for (uint32_t i = 0; i < gotSecs; ++i) {
                                    ClassifyPeSectionHeader(secs[i], outInfo);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    CloseHandle(hFile);
    return ok;
}

} // namespace

bool ParsePeExecInfoFromBytes(const uint8_t* data, size_t size, PeExecInfo& outInfo) noexcept {
    outInfo = {};
    if (!data || size < sizeof(IMAGE_DOS_HEADER)) return false;

    IMAGE_DOS_HEADER dos{};
    std::memcpy(&dos, data, sizeof(dos));
    if (dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
        dos.e_lfanew >= 16 * 1024 * 1024) {
        return false;
    }

    const size_t ntOff = static_cast<size_t>(dos.e_lfanew);
    if (ntOff > size || size - ntOff < sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + sizeof(WORD)) {
        return false;
    }

    DWORD sig = 0;
    std::memcpy(&sig, data + ntOff, sizeof(sig));
    if (sig != IMAGE_NT_SIGNATURE) return false;

    IMAGE_FILE_HEADER fh{};
    std::memcpy(&fh, data + ntOff + sizeof(DWORD), sizeof(fh));

    const size_t optOff   = ntOff + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
    const size_t optAvail = size - optOff;
    WORD optMagic = 0;
    std::memcpy(&optMagic, data + optOff, sizeof(optMagic));

    if (optMagic == IMAGE_NT_OPTIONAL_HDR32_MAGIC &&
        optAvail >= offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem) + sizeof(WORD)) {
        WORD sub = 0;
        std::memcpy(&sub, data + optOff + offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem), sizeof(sub));
        outInfo.valid     = true;
        outInfo.machine   = fh.Machine;
        outInfo.subsystem = sub;
    } else if (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
               optAvail >= offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem) + sizeof(WORD)) {
        WORD sub = 0;
        std::memcpy(&sub, data + optOff + offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem), sizeof(sub));
        outInfo.valid     = true;
        outInfo.machine   = fh.Machine;
        outInfo.subsystem = sub;
    } else {
        return false;
    }

    const size_t secOff = optOff + fh.SizeOfOptionalHeader;
    if (fh.NumberOfSections > 0 && secOff < size) {
        const uint32_t maxFit = static_cast<uint32_t>((size - secOff) / sizeof(IMAGE_SECTION_HEADER));
        const uint32_t secCount = std::min<uint32_t>(std::min<uint32_t>(fh.NumberOfSections, 64u), maxFit);
        for (uint32_t i = 0; i < secCount; ++i) {
            IMAGE_SECTION_HEADER sh{};
            std::memcpy(&sh, data + secOff + static_cast<size_t>(i) * sizeof(IMAGE_SECTION_HEADER), sizeof(sh));
            ClassifyPeSectionHeader(sh, outInfo);
        }
    }
    return true;
}

uint16_t GetCurrentBinaryMachine() noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    return IMAGE_FILE_MACHINE_ARM64;
#elif defined(_WIN64)
    return IMAGE_FILE_MACHINE_AMD64;
#else
    return IMAGE_FILE_MACHINE_I386;
#endif
}

const wchar_t* MachineTypeToArchName(uint16_t machine) noexcept {
    switch (machine) {
        case IMAGE_FILE_MACHINE_AMD64:   return L"x64";
        case IMAGE_FILE_MACHINE_I386:    return L"x86";
        case IMAGE_FILE_MACHINE_ARM64:   return L"arm64";
        case 0xA641u: /* IMAGE_FILE_MACHINE_ARM64EC */ return L"arm64ec";
        case IMAGE_FILE_MACHINE_ARMNT:   return L"arm32";
        default:                         return L"unknown";
    }
}

TargetHookStrategy ClassifyTargetHookStrategy(uint16_t hostMachine, uint16_t targetMachine) noexcept {
    if (targetMachine == IMAGE_FILE_MACHINE_UNKNOWN) {
        return TargetHookStrategy::UnsupportedCrossArch;
    }
    if (targetMachine == hostMachine) {
        return TargetHookStrategy::SameArch;
    }
    if (targetMachine == IMAGE_FILE_MACHINE_I386 &&
        (hostMachine == IMAGE_FILE_MACHINE_AMD64 || hostMachine == IMAGE_FILE_MACHINE_ARM64)) {
        return TargetHookStrategy::Wow64Helper32;
    }
    return TargetHookStrategy::UnsupportedCrossArch;
}

bool QueryProcessRuntimeMachine(HANDLE hProcess, const std::wstring& exePath, uint16_t& outMachine) noexcept {
    outMachine = IMAGE_FILE_MACHINE_UNKNOWN;
    if (!hProcess) return false;

    // 1. Preferred Windows 11 API: GetProcessInformation(ProcessMachineTypeInfo = 9).
    //    Accurately distinguishes native ARM64 (0xAA64) from x64 Prism & ARM64EC (0x8664)
    //    and 32-bit x86 WoW64 (0x014C) where IsWow64Process2 returns UNKNOWN for all 64-bit processes!
    static std::atomic<void*> s_pGetProcessInfo{ nullptr };
    static std::atomic<bool>  s_getProcessInfoResolved{ false };
    using FnGetProcessInformation = BOOL(WINAPI*)(HANDLE, PROCESS_INFORMATION_CLASS, LPVOID, DWORD);
    if (!s_getProcessInfoResolved.load(std::memory_order_acquire)) {
        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        void* fn = hK32 ? reinterpret_cast<void*>(GetProcAddress(hK32, "GetProcessInformation")) : nullptr;
        s_pGetProcessInfo.store(fn, std::memory_order_relaxed);
        s_getProcessInfoResolved.store(true, std::memory_order_release);
    }
    if (auto pGetProcessInfo = reinterpret_cast<FnGetProcessInformation>(s_pGetProcessInfo.load(std::memory_order_relaxed))) {
        struct SaeotProcessMachineInfo {
            USHORT ProcessMachine;
            USHORT Res0;
            DWORD  MachineAttributes;
        } pmi{};
        constexpr PROCESS_INFORMATION_CLASS kProcessMachineTypeInfo = static_cast<PROCESS_INFORMATION_CLASS>(9);
        if (pGetProcessInfo(hProcess, kProcessMachineTypeInfo, &pmi, sizeof(pmi)) &&
            pmi.ProcessMachine != IMAGE_FILE_MACHINE_UNKNOWN) {
            outMachine = pmi.ProcessMachine;
            return true;
        }
    }

    // 2. Fallback: IsWow64Process2 + PE header disambiguation for x64-on-ARM64
    static std::atomic<void*> s_pIsWow64Process2{ nullptr };
    static std::atomic<bool>  s_isWow64Process2Resolved{ false };
    using FnIsWow64Process2 = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    if (!s_isWow64Process2Resolved.load(std::memory_order_acquire)) {
        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        void* fn = hK32 ? reinterpret_cast<void*>(GetProcAddress(hK32, "IsWow64Process2")) : nullptr;
        s_pIsWow64Process2.store(fn, std::memory_order_relaxed);
        s_isWow64Process2Resolved.store(true, std::memory_order_release);
    }
    if (auto pIsWow64Process2 = reinterpret_cast<FnIsWow64Process2>(s_pIsWow64Process2.load(std::memory_order_relaxed))) {
        USHORT procMachine = IMAGE_FILE_MACHINE_UNKNOWN;
        USHORT nativeMachine = IMAGE_FILE_MACHINE_UNKNOWN;
        if (pIsWow64Process2(hProcess, &procMachine, &nativeMachine)) {
            if (procMachine != IMAGE_FILE_MACHINE_UNKNOWN) {
                outMachine = procMachine;
                return true;
            }
            if (nativeMachine == IMAGE_FILE_MACHINE_ARM64 && !exePath.empty()) {
                PeExecInfo pe{};
                if (QueryExecutablePeInfo(exePath, pe) &&
                    (pe.machine == IMAGE_FILE_MACHINE_AMD64 || pe.machine == 0xA641u)) {
                    outMachine = IMAGE_FILE_MACHINE_AMD64;
                    return true;
                }
            }
            if (nativeMachine != IMAGE_FILE_MACHINE_UNKNOWN) {
                outMachine = nativeMachine;
                return true;
            }
        }
    }

    // 3. Legacy fallback: IsWow64Process
    BOOL wow64 = FALSE;
    if (IsWow64Process(hProcess, &wow64)) {
        outMachine = (wow64 != FALSE) ? IMAGE_FILE_MACHINE_I386 : GetCurrentBinaryMachine();
        return true;
    }
    return false;
}

bool QueryExecutablePeInfo(const std::wstring& exePath, PeExecInfo& outInfo) {
    outInfo = {};
    if (exePath.empty()) return false;

    std::wstring key = ToLowerW(exePath);
    {
        std::lock_guard<std::mutex> lock(g_peCacheMutex);
        auto it = g_peInfoCache.find(key);
        if (it != g_peInfoCache.end()) {
            outInfo = it->second;
            return outInfo.valid;
        }
    }

    PeExecInfo probed{};
    ProbePeHeadersFromFile(exePath, probed);

    {
        std::lock_guard<std::mutex> lock(g_peCacheMutex);
        if (g_peInfoCache.size() > 512) {
            g_peInfoCache.clear();
        }
        g_peInfoCache[std::move(key)] = probed;
    }

    outInfo = probed;
    return outInfo.valid;
}

bool GetProcessFullImagePath(DWORD pid, std::wstring& outFullPath, std::wstring* outBaseNameLower) {
    outFullPath.clear();
    if (outBaseNameLower) outBaseNameLower->clear();
    if (pid <= 4) return false;

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return false;

    wchar_t path[MAX_PATH * 4]{};
    DWORD len = _countof(path);
    bool ok = (QueryFullProcessImageNameW(hProc, 0, path, &len) != FALSE && len > 0);
    CloseHandle(hProc);
    if (!ok) return false;

    outFullPath.assign(path, len);
    if (outBaseNameLower) {
        size_t pos = outFullPath.find_last_of(L"\\/");
        *outBaseNameLower = ToLowerW(pos == std::wstring::npos ? outFullPath : outFullPath.substr(pos + 1));
    }
    return true;
}

static std::atomic<int> g_sandboxedState{ -1 }; // -1 = unknown, 0 = normal, 1 = sandboxed
static std::atomic<void*> g_pGetProcessMitigationPolicy{ nullptr };
static std::atomic<bool>  g_pGetProcessMitigationPolicyResolved{ false };
static std::atomic<void*> g_pNtQueryInfoProc{ nullptr };
static std::atomic<bool>  g_ntQueryInfoResolved{ false };
static std::atomic<void*> g_pNtQueryObject{ nullptr };
static std::atomic<bool>  g_ntQueryObjectResolved{ false };

bool HasCodeIntegrityGuard(HANDLE hProcess) noexcept {
    if (!hProcess) return false;
    using FnGetProcessMitigationPolicy = BOOL(WINAPI*)(HANDLE, PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
    if (!g_pGetProcessMitigationPolicyResolved.load(std::memory_order_acquire)) {
        void* fn = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcessMitigationPolicy"));
        g_pGetProcessMitigationPolicy.store(fn, std::memory_order_relaxed);
        g_pGetProcessMitigationPolicyResolved.store(true, std::memory_order_release);
    }
    auto pGetPolicy = reinterpret_cast<FnGetProcessMitigationPolicy>(g_pGetProcessMitigationPolicy.load(std::memory_order_relaxed));
    if (!pGetPolicy) return false;

    PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY sig{};
    if (pGetPolicy(hProcess, ProcessSignaturePolicy, &sig, sizeof(sig))) {
        return (sig.MicrosoftSignedOnly != 0) ||
               (sig.StoreSignedOnly != 0) ||
               (sig.MitigationOptIn != 0);
    }
    return false;
}

bool HasDynamicCodeProhibition(HANDLE hProcess) noexcept {
    if (!hProcess) return false;
    using FnGetProcessMitigationPolicy = BOOL(WINAPI*)(HANDLE, PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
    if (!g_pGetProcessMitigationPolicyResolved.load(std::memory_order_acquire)) {
        void* fn = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcessMitigationPolicy"));
        g_pGetProcessMitigationPolicy.store(fn, std::memory_order_relaxed);
        g_pGetProcessMitigationPolicyResolved.store(true, std::memory_order_release);
    }
    auto pGetPolicy = reinterpret_cast<FnGetProcessMitigationPolicy>(g_pGetProcessMitigationPolicy.load(std::memory_order_relaxed));
    if (!pGetPolicy) return false;

    PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dynPol{};
    if (pGetPolicy(hProcess, ProcessDynamicCodePolicy, &dynPol, sizeof(dynPol))) {
        return dynPol.ProhibitDynamicCode != 0;
    }
    return false;
}

bool QueryProcessTokenContainerFlags(HANDLE hProcess, bool& outIsAppContainer, bool& outIsLpac) noexcept {
    outIsAppContainer = false;
    outIsLpac = false;
    if (!hProcess) return false;

    HANDLE hTok = nullptr;
    if (!OpenProcessToken(hProcess, TOKEN_QUERY, &hTok)) {
        return false;
    }

    DWORD val = 0;
    DWORD retLen = 0;
    if (GetTokenInformation(hTok, TokenIsAppContainer, &val, sizeof(val), &retLen)) {
        outIsAppContainer = (val != 0);
    }

    // TokenIsLessPrivilegedAppContainer = 46 (Windows 10 RS1+ / Windows 11)
    DWORD lpacVal = 0;
    retLen = 0;
    constexpr TOKEN_INFORMATION_CLASS kTokenIsLpac = static_cast<TOKEN_INFORMATION_CLASS>(46);
    if (GetTokenInformation(hTok, kTokenIsLpac, &lpacVal, sizeof(lpacVal), &retLen)) {
        outIsLpac = (lpacVal != 0);
    }

    CloseHandle(hTok);
    return true;
}

std::wstring FormatProcessMitigationDiagSummary(HANDLE hProcess, uint16_t targetMachine) {
    DWORD sigFlags = 0, dynFlags = 0, imgFlags = 0, sysFlags = 0;
    bool isAc = false, isLpac = false;

    if (hProcess) {
        using FnGetProcessMitigationPolicy = BOOL(WINAPI*)(HANDLE, PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
        if (!g_pGetProcessMitigationPolicyResolved.load(std::memory_order_acquire)) {
            void* fn = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcessMitigationPolicy"));
            g_pGetProcessMitigationPolicy.store(fn, std::memory_order_relaxed);
            g_pGetProcessMitigationPolicyResolved.store(true, std::memory_order_release);
        }
        if (auto pGetPolicy = reinterpret_cast<FnGetProcessMitigationPolicy>(g_pGetProcessMitigationPolicy.load(std::memory_order_relaxed))) {
            PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY sig{};
            if (pGetPolicy(hProcess, ProcessSignaturePolicy, &sig, sizeof(sig))) sigFlags = sig.Flags;
            PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dyn{};
            if (pGetPolicy(hProcess, ProcessDynamicCodePolicy, &dyn, sizeof(dyn))) dynFlags = dyn.Flags;
            PROCESS_MITIGATION_IMAGE_LOAD_POLICY img{};
            if (pGetPolicy(hProcess, ProcessImageLoadPolicy, &img, sizeof(img))) imgFlags = img.Flags;
            PROCESS_MITIGATION_SYSTEM_CALL_DISABLE_POLICY sys{};
            if (pGetPolicy(hProcess, ProcessSystemCallDisablePolicy, &sys, sizeof(sys))) sysFlags = sys.Flags;
        }
        QueryProcessTokenContainerFlags(hProcess, isAc, isLpac);
    }

    wchar_t buf[160]{};
    swprintf_s(buf, L"mach=0x%04X(%s),ac=%d,lpac=%d,sig=0x%lX,dyn=0x%lX,img=0x%lX,sys=0x%lX",
        static_cast<unsigned int>(targetMachine),
        MachineTypeToArchName(targetMachine),
        isAc ? 1 : 0,
        isLpac ? 1 : 0,
        static_cast<unsigned long>(sigFlags),
        static_cast<unsigned long>(dynFlags),
        static_cast<unsigned long>(imgFlags),
        static_cast<unsigned long>(sysFlags));
    return buf;
}

KernelSandboxBlockReason QueryProcessKernelSandboxBlock(HANDLE hProcess) noexcept {
    if (!hProcess) return KernelSandboxBlockReason::None;

    if (HasCodeIntegrityGuard(hProcess)) {
        return KernelSandboxBlockReason::CodeIntegrity;
    }

    using FnGetProcessMitigationPolicy = BOOL(WINAPI*)(HANDLE, PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
    auto pGetPolicy = reinterpret_cast<FnGetProcessMitigationPolicy>(
        g_pGetProcessMitigationPolicy.load(std::memory_order_relaxed));
    if (pGetPolicy) {
        PROCESS_MITIGATION_SYSTEM_CALL_DISABLE_POLICY sysPol{};
        if (pGetPolicy(hProcess, ProcessSystemCallDisablePolicy, &sysPol, sizeof(sysPol)) &&
            sysPol.DisallowWin32kSystemCalls != 0) {
            return KernelSandboxBlockReason::Win32kLockdown;
        }
        PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dynPol{};
        if (pGetPolicy(hProcess, ProcessDynamicCodePolicy, &dynPol, sizeof(dynPol)) &&
            dynPol.ProhibitDynamicCode != 0) {
            return KernelSandboxBlockReason::DynamicCodeProhibited;
        }
    }

    HANDLE hTok = nullptr;
    if (OpenProcessToken(hProcess, TOKEN_QUERY, &hTok)) {
        uint8_t ilBuf[256]{};
        DWORD len = sizeof(ilBuf);
        bool isUntrusted = false;
        if (GetTokenInformation(hTok, TokenIntegrityLevel, ilBuf, len, &len)) {
            auto* til = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(ilBuf);
            if (til->Label.Sid) {
                UCHAR* subCount = GetSidSubAuthorityCount(til->Label.Sid);
                if (subCount && *subCount > 0) {
                    DWORD rid = *GetSidSubAuthority(til->Label.Sid, static_cast<DWORD>(*subCount - 1));
                    if (rid == SECURITY_MANDATORY_UNTRUSTED_RID) {
                        isUntrusted = true;
                    }
                }
            }
        }
        CloseHandle(hTok);
        if (isUntrusted) {
            return KernelSandboxBlockReason::UntrustedToken;
        }
    }

    // Detect Protected Process / Protected Process Light (PP / PPL, ProcessProtectionInformation = 61).
    // Works with PROCESS_QUERY_LIMITED_INFORMATION so PPL processes are skipped cleanly before OpenProcess(VM_WRITE).
    {
        using FnNtQueryInfoProc = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
        if (!g_ntQueryInfoResolved.load(std::memory_order_acquire)) {
            HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
            void* fn = hNt ? reinterpret_cast<void*>(GetProcAddress(hNt, "NtQueryInformationProcess")) : nullptr;
            g_pNtQueryInfoProc.store(fn, std::memory_order_relaxed);
            g_ntQueryInfoResolved.store(true, std::memory_order_release);
        }
        auto pNtQuery = reinterpret_cast<FnNtQueryInfoProc>(g_pNtQueryInfoProc.load(std::memory_order_relaxed));
        if (pNtQuery) {
            constexpr ULONG kProcessProtectionInformation = 61u; // ProcessProtectionInformation
            uint8_t protectionLevel = 0; // PS_PROTECTION (1 byte: Type:3, Audit:1, Signer:4)
            ULONG retLen = 0;
            LONG status = pNtQuery(hProcess, kProcessProtectionInformation, &protectionLevel, sizeof(protectionLevel), &retLen);
            if (status >= 0 && (protectionLevel & 0x07u) != 0u) {
                return KernelSandboxBlockReason::ProtectedProcess;
            }
        }
    }

    return KernelSandboxBlockReason::None;
}

bool HasHandleAccessRights(HANDLE hObject, ACCESS_MASK requiredRights, ACCESS_MASK* outGranted) noexcept {
    if (outGranted) *outGranted = 0;
    if (!hObject || hObject == INVALID_HANDLE_VALUE) return false;

    using FnNtQueryObject = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    if (!g_ntQueryObjectResolved.load(std::memory_order_acquire)) {
        HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
        void* fn = hNt ? reinterpret_cast<void*>(GetProcAddress(hNt, "NtQueryObject")) : nullptr;
        g_pNtQueryObject.store(fn, std::memory_order_relaxed);
        g_ntQueryObjectResolved.store(true, std::memory_order_release);
    }
    auto pNtQueryObject = reinterpret_cast<FnNtQueryObject>(g_pNtQueryObject.load(std::memory_order_relaxed));
    if (!pNtQueryObject) {
        return true; // Cannot query; let caller proceed normally
    }

    struct ObjectBasicInfo {
        ULONG       Attributes;
        ACCESS_MASK GrantedAccess;
        ULONG       HandleCount;
        ULONG       PointerCount;
        ULONG       Reserved[10];
    };
    static_assert(sizeof(ObjectBasicInfo) == 56, "PUBLIC_OBJECT_BASIC_INFORMATION must be 56 bytes");

    ObjectBasicInfo obi{};
    ULONG retLen = 0;
    constexpr ULONG kObjectBasicInformation = 0u;
    LONG status = pNtQueryObject(hObject, kObjectBasicInformation, &obi, sizeof(obi), &retLen);
    if (status < 0) {
        return true; // Query unsupported; fall back to normal check
    }
    if (outGranted) *outGranted = obi.GrantedAccess;
    return (obi.GrantedAccess & requiredRights) == requiredRights;
}

DWORD GetParentProcessId(DWORD pid) noexcept {
    if (pid <= 4) return 0;
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return 0;

    using FnNtQueryInfoProc = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    if (!g_ntQueryInfoResolved.load(std::memory_order_acquire)) {
        HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
        void* fn = hNt ? reinterpret_cast<void*>(GetProcAddress(hNt, "NtQueryInformationProcess")) : nullptr;
        g_pNtQueryInfoProc.store(fn, std::memory_order_relaxed);
        g_ntQueryInfoResolved.store(true, std::memory_order_release);
    }
    auto pNtQuery = reinterpret_cast<FnNtQueryInfoProc>(g_pNtQueryInfoProc.load(std::memory_order_relaxed));
    DWORD parentPid = 0;
    if (pNtQuery) {
        PROCESS_BASIC_INFORMATION pbi{};
        ULONG retLen = 0;
        if (pNtQuery(hProc, ProcessBasicInformation, &pbi, sizeof(pbi), &retLen) >= 0) {
            // In winternl.h, PROCESS_BASIC_INFORMATION::Reserved3 holds InheritedFromUniqueProcessId
            parentPid = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(pbi.Reserved3));
        }
    }
    CloseHandle(hProc);
    return parentPid;
}

bool IsProcessSuspendedOrUninitialized(DWORD pid) noexcept {
    if (pid <= 4) return true;

    // 1. Inspect live thread states via NtQuerySystemInformation(SystemProcessInformation):
    //    If EVERY thread in the process is Waiting with WaitReason == Suspended (5), the process is
    //    CREATE_SUSPENDED, AppCompat-held (e.g. dotnetfx35.exe Fondue hold), or UWP-frozen.
    static std::atomic<void*> s_pNtQuerySysInfo{ nullptr };
    static std::atomic<bool>  s_ntQuerySysInfoResolved{ false };
    using FnNtQuerySystemInformation = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
    if (!s_ntQuerySysInfoResolved.load(std::memory_order_acquire)) {
        HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
        void* fn = hNt ? reinterpret_cast<void*>(GetProcAddress(hNt, "NtQuerySystemInformation")) : nullptr;
        s_pNtQuerySysInfo.store(fn, std::memory_order_relaxed);
        s_ntQuerySysInfoResolved.store(true, std::memory_order_release);
    }
    auto pNtQuerySysInfo = reinterpret_cast<FnNtQuerySystemInformation>(s_pNtQuerySysInfo.load(std::memory_order_relaxed));
    if (pNtQuerySysInfo) {
        constexpr LONG kStatusInfoLengthMismatch = static_cast<LONG>(0xC0000004L);
        constexpr ULONG kThreadStateWaiting = 5u;
        constexpr ULONG kWaitReasonSuspended = 5u;

        ULONG bufSize = 256u * 1024u;
        std::vector<uint8_t> buf;
        LONG status = kStatusInfoLengthMismatch;
        for (int tries = 0; tries < 6 && status == kStatusInfoLengthMismatch && bufSize <= 16u * 1024u * 1024u; ++tries) {
            buf.resize(bufSize);
            ULONG retLen = 0;
            status = pNtQuerySysInfo(static_cast<ULONG>(SystemProcessInformation), buf.data(), bufSize, &retLen);
            if (status == kStatusInfoLengthMismatch) {
                bufSize = (retLen > bufSize) ? (retLen + 64u * 1024u) : (bufSize * 2u);
            }
        }
        if (status >= 0 && buf.size() >= sizeof(SYSTEM_PROCESS_INFORMATION)) {
            size_t offset = 0;
            while (offset + sizeof(SYSTEM_PROCESS_INFORMATION) <= buf.size()) {
                const auto* spi = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(buf.data() + offset);
                const size_t entryLimit = (spi->NextEntryOffset != 0 && offset + spi->NextEntryOffset <= buf.size())
                    ? (offset + spi->NextEntryOffset)
                    : buf.size();
                if (reinterpret_cast<ULONG_PTR>(spi->UniqueProcessId) == static_cast<ULONG_PTR>(pid)) {
                    if (spi->NumberOfThreads == 0) {
                        return true;
                    }
                    const size_t threadsOffset = offset + sizeof(SYSTEM_PROCESS_INFORMATION);
                    const size_t threadsBytes  = static_cast<size_t>(spi->NumberOfThreads) * sizeof(SYSTEM_THREAD_INFORMATION);
                    if (threadsOffset + threadsBytes <= entryLimit) {
                        const auto* threads = reinterpret_cast<const SYSTEM_THREAD_INFORMATION*>(buf.data() + threadsOffset);
                        ULONG suspendedCount = 0;
                        for (ULONG i = 0; i < spi->NumberOfThreads; ++i) {
                            if (threads[i].ThreadState == kThreadStateWaiting &&
                                threads[i].WaitReason == kWaitReasonSuspended) {
                                ++suspendedCount;
                            }
                        }
                        if (suspendedCount == spi->NumberOfThreads) {
                            return true;
                        }
                    }
                    break;
                }
                if (spi->NextEntryOffset == 0) break;
                offset += spi->NextEntryOffset;
            }
        }
    }

    // 2. Verify PEB.Ldr has finished initial DLL mapping (kernel32.dll present).
    //    Do NOT treat ERROR_ACCESS_DENIED as uninitialized (that indicates PPL/kernel protection).
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_PARTIAL_COPY || err == ERROR_BAD_LENGTH) {
            return true;
        }
        return false;
    }

    bool hasKernel32 = false;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, L"kernel32.dll") == 0) {
                hasKernel32 = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return !hasKernel32;
}

const wchar_t* KernelSandboxBlockReasonName(KernelSandboxBlockReason reason) noexcept {
    switch (reason) {
        case KernelSandboxBlockReason::CodeIntegrity:          return L"CIG/MicrosoftSignedOnly";
        case KernelSandboxBlockReason::Win32kLockdown:         return L"Win32kLockdown";
        case KernelSandboxBlockReason::UntrustedToken:         return L"UntrustedLockdown";
        case KernelSandboxBlockReason::ProtectedProcess:       return L"ProtectedProcess/PPL";
        case KernelSandboxBlockReason::KernelHandleProtection: return L"KernelHandleProtection/AntiCheatOrEDR";
        case KernelSandboxBlockReason::DynamicCodeProhibited:  return L"ACG/ProhibitDynamicCode";
        default:                                               return L"None";
    }
}

bool IsCurrentProcessSandboxed() noexcept {
    int st = g_sandboxedState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }

    bool sandboxed = false;
    HANDLE hTok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hTok)) {
        sandboxed = true; // Fail safe: treat unknown token as restricted
    } else {
        BOOL isAppContainer = FALSE;
        DWORD len = 0;
        if (GetTokenInformation(hTok, TokenIsAppContainer, &isAppContainer, sizeof(isAppContainer), &len) &&
            isAppContainer) {
            sandboxed = true;
        } else {
            // Check mandatory integrity level (< Medium means Low / Untrusted sandbox)
            uint8_t ilBuf[256]{};
            len = sizeof(ilBuf);
            if (GetTokenInformation(hTok, TokenIntegrityLevel, ilBuf, len, &len)) {
                auto* til = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(ilBuf);
                if (til->Label.Sid) {
                    UCHAR* subCount = GetSidSubAuthorityCount(til->Label.Sid);
                    if (subCount && *subCount > 0) {
                        DWORD rid = *GetSidSubAuthority(til->Label.Sid, static_cast<DWORD>(*subCount - 1));
                        if (rid < SECURITY_MANDATORY_MEDIUM_RID) {
                            sandboxed = true;
                        }
                    }
                }
            }
        }
        CloseHandle(hTok);
    }
    g_sandboxedState.store(sandboxed ? 1 : 0, std::memory_order_release);
    return sandboxed;
}

uint32_t ClassifyModuleName(const std::wstring& modLower) noexcept {
    if (modLower.empty()) return kFontModNone;
    uint32_t f = kFontModNone;

    if (modLower == L"saeot_hook64.dll" || modLower == L"saeot_hook32.dll" || modLower == L"saeot_hookarm64.dll") {
        return kFontModSaeotHook;
    }

    if (modLower == L"gdi32.dll" || modLower == L"gdi32full.dll" || modLower == L"usp10.dll") {
        f |= kFontModGdi;
    }
    if (modLower == L"dwrite.dll" || modLower == L"dwritecore.dll") {
        f |= kFontModDirectWrite;
    }
    if (modLower == L"d2d1.dll") {
        f |= kFontModDirect2D;
    }
    if (modLower == L"gdiplus.dll") {
        f |= kFontModGdiPlus;
    }
    if (modLower == L"uxtheme.dll" || modLower == L"dwmapi.dll" || modLower == L"comctl32.dll") {
        f |= kFontModShellUi;
    }

    // Qt 5 / Qt 6 (including debug 'd' suffix, custom builds, qwindows platform plugin, QtWebEngine)
    if (StartsWith(modLower, L"qt5gui") || StartsWith(modLower, L"qt6gui") ||
        StartsWith(modLower, L"qt5widgets") || StartsWith(modLower, L"qt6widgets") ||
        StartsWith(modLower, L"qwindows") ||
        StartsWith(modLower, L"qt5webengine") || StartsWith(modLower, L"qt6webengine")) {
        f |= kFontModQt;
    }

    // Chromium / Edge / Brave / Vivaldi / Opera / Whale / Electron / CEF / WebView2 / QtWebEngine / NW.js / Skia
    if (modLower == L"chrome.dll" || modLower == L"chrome_elf.dll" ||
        modLower == L"msedge.dll" || modLower == L"msedge_elf.dll" ||
        modLower == L"vivaldi.dll" || modLower == L"opera_browser.dll" || modLower == L"opera_elf.dll" ||
        modLower == L"whale.dll" || modLower == L"whale_elf.dll" ||
        modLower == L"brave.dll" || modLower == L"chromium.dll" ||
        modLower == L"libcef.dll" || modLower == L"nw.dll" ||
        modLower == L"webview2loader.dll" || modLower == L"embeddedbrowserwebview.dll" ||
        StartsWith(modLower, L"qt5webenginecore") || StartsWith(modLower, L"qt6webenginecore") ||
        modLower == L"skia.dll" || modLower == L"libskia.dll") {
        f |= kFontModChromiumSkia;
    }

    // WPF / .NET PresentationCore
    if (StartsWith(modLower, L"wpfgfx") || StartsWith(modLower, L"presentationnative")) {
        f |= kFontModWpf;
    }

    // Java AWT / Swing / JavaFX / JetBrains JBR
    if (modLower == L"awt.dll" || modLower == L"fontmanager.dll" || modLower == L"prism_d3d.dll" || modLower == L"glass.dll") {
        f |= kFontModJava;
    }

    // External bundled FreeType
    if (StartsWith(modLower, L"freetype") || StartsWith(modLower, L"libfreetype")) {
        f |= kFontModExternalFreeType;
    }

    // Other cross-platform GUI/rendering toolkits (GTK/Cairo/Pango, wxWidgets, Flutter, SDL)
    if (StartsWith(modLower, L"libcairo") || modLower == L"cairo.dll" ||
        StartsWith(modLower, L"libpango") || StartsWith(modLower, L"libgtk") ||
        StartsWith(modLower, L"wxmsw") || modLower == L"flutter_windows.dll" ||
        modLower == L"sdl2.dll" || modLower == L"sdl3.dll" || modLower == L"sdl2_ttf.dll") {
        f |= kFontModToolkitOther;
    }

    return f;
}

uint32_t ClassifyProcessRenderingModules(DWORD pid) {
    if (pid <= 4) return kFontModNone;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return kFontModNone;

    uint32_t flags = kFontModNone;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (Module32FirstW(snap, &me)) {
        do {
            flags |= ClassifyModuleName(ToLowerW(me.szModule));
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return flags;
}

std::wstring FormatRenderingModulesSummary(uint32_t flags) {
    std::wstring out;
    auto add = [&](uint32_t bit, const wchar_t* label) {
        if ((flags & bit) == 0) return;
        if (!out.empty()) out += L", ";
        out += label;
    };
    add(kFontModGdi,              L"GDI");
    add(kFontModDirectWrite,      L"DirectWrite");
    add(kFontModDirect2D,         L"Direct2D");
    add(kFontModGdiPlus,          L"GDI+");
    add(kFontModQt,               L"Qt");
    add(kFontModChromiumSkia,     L"Chromium/Skia");
    add(kFontModWpf,              L"WPF");
    add(kFontModJava,             L"Java/AWT");
    add(kFontModExternalFreeType, L"FreeType");
    add(kFontModToolkitOther,     L"GTK/SDL/Flutter");
    return out.empty() ? L"-" : out;
}

void InvalidateRuntimeEngineCache() noexcept {
    // Only invalidate if not yet confirmed true (once Chromium/Skia, WPF, Safe Font-Only, or Office C2R is loaded, it stays loaded)
    int expectedSkia = 0;
    g_skiaRuntimeState.compare_exchange_strong(expectedSkia, -1, std::memory_order_release);
    int expectedWpf = 0;
    g_wpfRuntimeState.compare_exchange_strong(expectedWpf, -1, std::memory_order_release);
    int expectedSafeFont = 0;
    g_safeFontOnlyState.compare_exchange_strong(expectedSafeFont, -1, std::memory_order_release);
    int expectedShellXaml = 0;
    g_winShellXamlState.compare_exchange_strong(expectedShellXaml, -1, std::memory_order_release);
    int expectedOfficeC2r = 0;
    g_officeC2rState.compare_exchange_strong(expectedOfficeC2r, -1, std::memory_order_release);
}

bool IsCurrentProcessWpfRuntime() noexcept {
    int st = g_wpfRuntimeState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }

    static const wchar_t* kWpfMods[] = {
        L"wpfgfx_cor3.dll",
        L"wpfgfx_v0400.dll",
        L"wpfgfx_v0300.dll",
        L"PresentationNative_cor3.dll",
        L"PresentationNative_v0400.dll",
        L"DirectWriteForwarder.dll",
        L"PresentationCore.ni.dll"
    };
    bool detected = false;
    for (const wchar_t* mod : kWpfMods) {
        if (GetModuleHandleW(mod) != nullptr) {
            detected = true;
            break;
        }
    }
    g_wpfRuntimeState.store(detected ? 1 : 0, std::memory_order_release);
    return detected;
}

static bool IsGeckoFirefoxRuntime() noexcept {
    // Firefox/Gecko embeds Chromium's sandbox/win (exporting GetHandleVerifier & IsSandboxedProcess),
    // so always identify Gecko/Mozilla runtimes explicitly!
    if (GetModuleHandleW(L"mozglue.dll") != nullptr ||
        GetModuleHandleW(L"xul.dll") != nullptr) {
        return true;
    }
    wchar_t exePath[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, _countof(exePath));
    if (len > 0 && len < _countof(exePath)) {
        const wchar_t* base = wcsrchr(exePath, L'\\');
        base = base ? (base + 1) : exePath;
        if (_wcsicmp(base, L"firefox.exe") == 0 ||
            _wcsicmp(base, L"waterfox.exe") == 0 ||
            _wcsicmp(base, L"librewolf.exe") == 0 ||
            _wcsicmp(base, L"floorp.exe") == 0 ||
            _wcsicmp(base, L"zen.exe") == 0 ||
            _wcsicmp(base, L"thunderbird.exe") == 0) {
            return true;
        }
    }
    return false;
}

bool IsCurrentProcessGeckoBrowser() noexcept {
    return IsGeckoFirefoxRuntime();
}

static bool HasChromiumCoreModuleLoaded() noexcept {
    // NOTE: Deliberately excludes EmbeddedBrowserWebView.dll (the WebView2 COM host shim loaded
    // inside WPF / WinUI / WinForms apps such as RaiDrive). WebView2's actual Chromium browser &
    // renderer processes run inside msedgewebview2.exe (msedge.dll / msedge_elf.dll)!
    static const wchar_t* kChromiumMods[] = {
        L"chrome.dll",
        L"chrome_elf.dll",
        L"msedge.dll",
        L"msedge_elf.dll",
        L"vivaldi.dll",
        L"opera_browser.dll",
        L"opera_elf.dll",
        L"whale.dll",
        L"whale_elf.dll",
        L"brave.dll",
        L"chromium.dll",
        L"libcef.dll",
        L"qt6webenginecore.dll",
        L"qt5webenginecore.dll",
        L"nw.dll",
        L"skia.dll",
        L"libskia.dll"
    };
    for (const wchar_t* mod : kChromiumMods) {
        if (GetModuleHandleW(mod) != nullptr) {
            return true;
        }
    }
    return false;
}

static bool HasElectronOrSingleBinaryChromiumMarkers() noexcept {
    HMODULE hSelf = GetModuleHandleW(nullptr);
    if (!hSelf) return false;
    if (GetProcAddress(hSelf, "GetHandleVerifier") == nullptr) {
        return false;
    }
    // Single-binary Electron / Chromium apps always ship alongside Chromium runtime assets/DLLs
    // (whereas Firefox exports GetHandleVerifier from sandbox/win without Chromium assets).
    if (GetModuleHandleW(L"ffmpeg.dll") != nullptr ||
        GetModuleHandleW(L"vk_swiftshader.dll") != nullptr ||
        GetModuleHandleW(L"libGLESv2.dll") != nullptr) {
        return true;
    }
    wchar_t exePath[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(nullptr, exePath, _countof(exePath));
    if (len > 0 && len < _countof(exePath)) {
        std::wstring dir(exePath, len);
        size_t sl = dir.find_last_of(L"\\/");
        if (sl != std::wstring::npos) {
            dir.resize(sl + 1);
            if (GetFileAttributesW((dir + L"icudtl.dat").c_str()) != INVALID_FILE_ATTRIBUTES ||
                GetFileAttributesW((dir + L"v8_context_snapshot.bin").c_str()) != INVALID_FILE_ATTRIBUTES ||
                GetFileAttributesW((dir + L"chrome_100_percent.pak").c_str()) != INVALID_FILE_ATTRIBUTES) {
                return true;
            }
        }
    }
    return false;
}

bool IsCurrentProcessSkiaChromiumRuntime() noexcept {
    int st = g_skiaRuntimeState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }

    if (IsGeckoFirefoxRuntime() || IsCurrentProcessInteractiveUiChromiumUtility()) {
        g_skiaRuntimeState.store(0, std::memory_order_release);
        return false;
    }

    const bool detected = HasChromiumCoreModuleLoaded() || HasElectronOrSingleBinaryChromiumMarkers();
    g_skiaRuntimeState.store(detected ? 1 : 0, std::memory_order_release);
    return detected;
}

bool IsCurrentProcessChromiumBrowserForEbdtRedirect() noexcept {
    // CRITICAL SAFETY: Restrict IDWriteLocalFontFileLoader EBDT/unhint mirror path redirection
    // strictly to non-sandboxed CIG Chromium browsers (chrome.dll / chrome_elf.dll / msedge.dll /
    // msedge_elf.dll — Chrome, Edge, Brave, Vivaldi, Opera, Whale, msedgewebview2.exe) whose
    // web renderers enforce CIG and therefore rely on browser-side font proxy paths.
    // Non-CIG CEF (libcef.dll: NVIDIA App, Steam, Spotify), Electron, QtWebEngine, Firefox/Gecko,
    // and WPF hosts (RaiDrive) have their renderers hooked directly by saeot_hook*.dll (FreeType
    // SaeotGlyphRunAnalysis + TagTryGetFontTable('EBDT')), so they NEVER need LocalFontFileLoader
    // path hijacking (which breaks CEF sandbox / WPF font URI validation!).
    return IsCurrentProcessCigChromiumBrowser();
}

bool IsCigChromiumBrowserContext(
    bool isSandboxed,
    bool isGecko,
    bool isWpf,
    bool isInteractiveUiUtil,
    bool hasLibcef,
    bool isGpuOverlayOrCefUi,
    bool hasCigBrowserMod) noexcept
{
    if (isSandboxed || isGecko || isWpf || isInteractiveUiUtil || hasLibcef || isGpuOverlayOrCefUi) {
        return false;
    }
    return hasCigBrowserMod;
}

bool IsCurrentProcessCigChromiumBrowser() noexcept {
    // Non-sandboxed Chromium/Edge/Brave/Vivaldi/Opera/Whale/WebView2 browser processes whose
    // web renderers run under Code Integrity Guard (CIG) and read text gamma/contrast via
    // ui/gfx/font_util_win.cc -> IDWriteFactory::CreateRenderingParams().
    // Single-binary Electron apps (VS Code, Discord, etc.) do NOT ship chrome_elf/msedge_elf,
    // and Non-CIG CEF apps (libcef.dll: NVIDIA App, Steam, Spotify) statically import chrome_elf.dll
    // alongside libcef.dll — explicitly exclude libcef.dll and GPU/CEF companion suites so CEF
    // sandbox font proxies NEVER receive redirected LocalFontFileLoader paths, while keeping real
    // Chrome/Edge/Brave/Vivaldi/Opera/Whale/WebView2 browsers enabled even if nvspcap64/rtsshooks load!
    const bool hasLibcef = (GetModuleHandleW(L"libcef.dll") != nullptr);
    bool isGpuCefUi = IsGpuOverlayOrCefUiProcessName(GetCurrentProcessNameLower());
    if (!isGpuCefUi) {
        wchar_t exeBuf[MAX_PATH * 2]{};
        DWORD len = GetModuleFileNameW(nullptr, exeBuf, _countof(exeBuf));
        if (len > 0 && len < _countof(exeBuf)) {
            isGpuCefUi = IsGpuOverlayOrCefUiImagePath(std::wstring(exeBuf, len));
        }
    }
    static const wchar_t* kCigBrowserMods[] = {
        L"chrome.dll",
        L"chrome_elf.dll",
        L"msedge.dll",
        L"msedge_elf.dll",
        L"vivaldi.dll",
        L"opera_browser.dll",
        L"opera_elf.dll",
        L"whale.dll",
        L"whale_elf.dll",
        L"brave.dll",
        L"chromium.dll"
    };
    bool hasCigMod = false;
    for (const wchar_t* mod : kCigBrowserMods) {
        if (GetModuleHandleW(mod) != nullptr) {
            hasCigMod = true;
            break;
        }
    }
    return IsCigChromiumBrowserContext(
        IsCurrentProcessSandboxed(),
        IsGeckoFirefoxRuntime(),
        IsCurrentProcessWpfRuntime(),
        IsCurrentProcessInteractiveUiChromiumUtility(),
        hasLibcef,
        isGpuCefUi,
        hasCigMod);
}

bool IsCurrentProcessSafeFontOnlyUi() noexcept {
    int st = g_safeFontOnlyState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }

    bool safeOnly = false;
    std::wstring procLower = GetCurrentProcessNameLower();
    if (IsGpuOverlayOrCefUiProcessName(procLower)) {
        safeOnly = true;
    }
    if (!safeOnly) {
        wchar_t exeBuf[MAX_PATH * 2]{};
        DWORD len = GetModuleFileNameW(nullptr, exeBuf, _countof(exeBuf));
        if (len > 0 && len < _countof(exeBuf) &&
            IsGpuOverlayOrCefUiImagePath(std::wstring(exeBuf, len))) {
            safeOnly = true;
        }
    }
    if (!safeOnly) {
        // Generalized module-based detection: CEF (NVIDIA App, Steam, Spotify, etc.) and injected
        // DXGI/Vulkan frame overlays (ShadowPlay/NVIDIA Overlay, RTSS, Steam Overlay).
        // Keeping GDI + DirectWrite + GDI+ hooks ACTIVE while skipping D2D/CreateProcess/Titlebar
        // hooks delivers full macOS FreeType font rendering with zero DXGI/CEF/overlay conflict!
        static const wchar_t* kSafeFontOnlyMods[] = {
            L"libcef.dll",
            L"nvspcap64.dll",
            L"nvspcap.dll",
            L"rtsshooks64.dll",
            L"rtsshooks.dll",
            L"gameoverlayrenderer64.dll",
            L"gameoverlayrenderer.dll"
        };
        for (const wchar_t* mod : kSafeFontOnlyMods) {
            if (GetModuleHandleW(mod) != nullptr) {
                safeOnly = true;
                break;
            }
        }
    }
    g_safeFontOnlyState.store(safeOnly ? 1 : 0, std::memory_order_release);
    return safeOnly;
}

bool IsWindowsShellXamlSystemAppName(const std::wstring& procNameLower) noexcept {
    if (procNameLower.empty()) return false;
    static const wchar_t* kShellXamlApps[] = {
        L"systemsettings.exe",
        L"applicationframehost.exe",
        L"shellhost.exe",
        L"shellexperiencehost.exe",
        L"startmenuexperiencehost.exe",
        L"searchhost.exe",
        L"textinputhost.exe",
        L"widgets.exe",
        L"widgetservice.exe"
    };
    for (const wchar_t* name : kShellXamlApps) {
        if (_wcsicmp(procNameLower.c_str(), name) == 0) return true;
    }
    return false;
}

bool IsCurrentProcessWindowsShellXamlHost() noexcept {
    int st = g_winShellXamlState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }

    const std::wstring procLower = GetCurrentProcessNameLower();
    bool isHost = IsWindowsShellXamlSystemAppName(procLower);
    if (!isHost && procLower != L"saeot_tray.exe" && procLower != L"saeot_tests.exe" &&
        IsCurrentProcessSandboxed()) {
        if (GetModuleHandleW(L"Windows.UI.Xaml.dll") != nullptr ||
            GetModuleHandleW(L"Microsoft.UI.Xaml.dll") != nullptr) {
            isHost = true;
        }
    }
    g_winShellXamlState.store(isHost ? 1 : 0, std::memory_order_release);
    return isHost;
}

bool IsCurrentProcessOfficeClickToRun() noexcept {
    int st = g_officeC2rState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }

    bool isC2r = false;
    static const wchar_t* kOfficeC2rMods[] = {
        L"AppVIsvSubsystems64.dll",
        L"AppVIsvSubsystems32.dll",
        L"C2R64.dll",
        L"C2R32.dll",
        L"mso20win32client.dll",
        L"mso30win32client.dll",
        L"mso.dll"
    };
    for (const wchar_t* mod : kOfficeC2rMods) {
        if (GetModuleHandleW(mod) != nullptr) {
            isC2r = true;
            break;
        }
    }

    if (!isC2r) {
        const std::wstring procLower = GetCurrentProcessNameLower();
        if (IsOfficeClickToRunAppProcessName(procLower)) {
            isC2r = true;
        }
    }

    if (!isC2r) {
        wchar_t exeBuf[MAX_PATH * 2]{};
        DWORD len = GetModuleFileNameW(nullptr, exeBuf, _countof(exeBuf));
        if (len > 0 && len < _countof(exeBuf)) {
            PeExecInfo pe{};
            if (QueryExecutablePeInfo(std::wstring(exeBuf, len), pe) &&
                pe.IsClickToRunOrDetoursInstrumented()) {
                isC2r = true;
            }
        }
    }

    g_officeC2rState.store(isC2r ? 1 : 0, std::memory_order_release);
    return isC2r;
}

bool IsOfficeMainFrameWindowClass(const wchar_t* cls) noexcept {
    if (!cls || !cls[0]) return false;
    // Strictly genuine Office document/workspace main frames — NEVER MsoSplash, NUIDialog,
    // Safe Mode prompts, Activation/Sign-in dialogs, or modal "Opening..." dialogs!
    static const wchar_t* kMainClasses[] = {
        L"XLMAIN",
        L"XLMAINPV",
        L"OpusApp",
        L"PPTFrameClass",
        L"rctrl_renwnd32",
        L"Framework::CFrame",
        L"OMain",
        L"MSWinPub",
        L"VISIOA",
        L"JWinProjMainClass"
    };
    for (const wchar_t* c : kMainClasses) {
        if (_wcsicmp(cls, c) == 0) return true;
    }
    return false;
}

namespace {

struct ClickToRunWinProbeCtx {
    DWORD pid = 0;
    bool  isKnownOfficeApp = false;
    bool  hasMainFrameWindow = false;
    bool  hasVisibleMainFrame = false;
    bool  hasProtectedViewFrame = false;
    bool  hasVisibleSplash = false;
    HWND  visibleMainFrameHwnd = nullptr;
};

// Trivially-initialized POD table (zero static constructors / zero PE .tls!) tracking how long
// each Office PID has continuously shown a visible, WM_NULL-responsive main frame without splash.
struct C2rVisibleSettleEntry {
    DWORD     pid             = 0;
    uint64_t  createTime100ns = 0ULL;
    ULONGLONG firstReadyTick  = 0ULL;
    ULONGLONG lastSeenTick    = 0ULL;
};
SRWLOCK g_c2rSettleLock = SRWLOCK_INIT;
C2rVisibleSettleEntry g_c2rSettleEntries[64]{};

uint64_t UpdateC2rVisibleSettleMs(DWORD pid, uint64_t createTime100ns, bool currentlyReady) noexcept {
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_c2rSettleLock);
    int matchIdx = -1;
    int freeIdx  = -1;
    int oldestIdx = 0;
    ULONGLONG oldestTick = ULLONG_MAX;

    for (int i = 0; i < 64; ++i) {
        auto& e = g_c2rSettleEntries[i];
        if (e.pid == pid) {
            matchIdx = i;
            break;
        }
        if (e.pid == 0 && freeIdx < 0) {
            freeIdx = i;
        }
        if (e.lastSeenTick < oldestTick) {
            oldestTick = e.lastSeenTick;
            oldestIdx  = i;
        }
    }

    uint64_t settledMs = 0ULL;
    if (!currentlyReady) {
        if (matchIdx >= 0) {
            g_c2rSettleEntries[matchIdx].firstReadyTick = 0ULL;
            g_c2rSettleEntries[matchIdx].lastSeenTick   = now;
        }
    } else {
        const int idx = (matchIdx >= 0) ? matchIdx : ((freeIdx >= 0) ? freeIdx : oldestIdx);
        auto& e = g_c2rSettleEntries[idx];
        const bool sameInstance =
            (e.pid == pid) &&
            (createTime100ns == 0ULL || e.createTime100ns == 0ULL || e.createTime100ns == createTime100ns);
        if (!sameInstance || e.firstReadyTick == 0ULL || now < e.firstReadyTick) {
            e.pid             = pid;
            e.createTime100ns = createTime100ns;
            e.firstReadyTick  = now;
            e.lastSeenTick    = now;
            settledMs         = 0ULL;
        } else {
            e.lastSeenTick = now;
            settledMs      = now - e.firstReadyTick;
        }
    }

    ReleaseSRWLockExclusive(&g_c2rSettleLock);
    return settledMs;
}

BOOL CALLBACK CheckClickToRunWinForPidProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ClickToRunWinProbeCtx*>(lParam);
    DWORD winPid = 0;
    GetWindowThreadProcessId(hwnd, &winPid);
    if (winPid != ctx->pid) return TRUE;

    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, _countof(cls));

    const bool visible = (IsWindowVisible(hwnd) != FALSE);
    if (_wcsicmp(cls, L"MsoSplash") == 0) {
        if (visible) {
            ctx->hasVisibleSplash = true;
        }
        return TRUE;
    }
    if (_wcsicmp(cls, L"MSO_BORDEREFFECT_WINDOW_CLASS") == 0 ||
        _wcsicmp(cls, L"NUIDialog") == 0) {
        return TRUE;
    }

    if (IsOfficeMainFrameWindowClass(cls)) {
        ctx->hasMainFrameWindow = true;
        if (_wcsicmp(cls, L"XLMAINPV") == 0) {
            ctx->hasProtectedViewFrame = true;
        }
    }

    if (!visible) return TRUE;

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return TRUE;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return TRUE;

    if (IsOfficeMainFrameWindowClass(cls)) {
        ctx->hasVisibleMainFrame = true;
        if (!ctx->visibleMainFrameHwnd) {
            ctx->visibleMainFrameHwnd = hwnd;
        }
        return TRUE;
    }

    // For non-Office third-party Detours/C2R binaries only (never for known Office apps where
    // modal Safe Mode / License / "Opening..." dialogs carry WS_CAPTION!), allow a real captioned window.
    if (!ctx->isKnownOfficeApp) {
        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        if ((style & WS_CAPTION) != 0 && w >= 200 && h >= 120) {
            ctx->hasVisibleMainFrame = true;
            if (!ctx->visibleMainFrameHwnd) {
                ctx->visibleMainFrameHwnd = hwnd;
            }
        }
    }
    return TRUE;
}

uint64_t QueryProcessUptimeAndCreateTime(DWORD pid, uint64_t* outCreateTime100ns = nullptr) noexcept {
    if (outCreateTime100ns) *outCreateTime100ns = 0ULL;
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return 0ULL;
    FILETIME ftCreate{}, ftExit{}, ftKernel{}, ftUser{};
    uint64_t uptimeMs = 0ULL;
    if (GetProcessTimes(hProc, &ftCreate, &ftExit, &ftKernel, &ftUser)) {
        FILETIME ftNow{};
        GetSystemTimeAsFileTime(&ftNow);
        ULARGE_INTEGER c{}, n{};
        c.LowPart = ftCreate.dwLowDateTime;
        c.HighPart = ftCreate.dwHighDateTime;
        n.LowPart = ftNow.dwLowDateTime;
        n.HighPart = ftNow.dwHighDateTime;
        if (outCreateTime100ns) *outCreateTime100ns = c.QuadPart;
        if (n.QuadPart >= c.QuadPart) {
            uptimeMs = (n.QuadPart - c.QuadPart) / 10000ULL;
        }
    }
    CloseHandle(hProc);
    return uptimeMs;
}

bool HasStandaloneCmdSwitch(const std::wstring& cmdLine, const wchar_t* const* switches, size_t count) noexcept {
    if (cmdLine.empty()) return false;
    size_t i = 0;
    const size_t n = cmdLine.size();
    bool firstToken = true;
    while (i < n) {
        while (i < n && (cmdLine[i] == L' ' || cmdLine[i] == L'\t')) ++i;
        if (i >= n) break;
        std::wstring tok;
        bool inQuotes = false;
        while (i < n) {
            wchar_t ch = cmdLine[i++];
            if (ch == L'"') {
                inQuotes = !inQuotes;
            } else if (!inQuotes && (ch == L' ' || ch == L'\t')) {
                break;
            } else {
                tok.push_back(static_cast<wchar_t>(std::towlower(ch)));
            }
        }
        if (firstToken) {
            firstToken = false;
            continue;
        }
        if (tok.size() >= 2u && (tok[0] == L'/' || tok[0] == L'-')) {
            const wchar_t* sw = tok.c_str() + 1;
            for (size_t k = 0; k < count; ++k) {
                if (wcscmp(sw, switches[k]) == 0) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool IsOfficeStartupBoostParentProcess(DWORD pid) noexcept {
    const DWORD parentPid = GetParentProcessId(pid);
    if (parentPid <= 4) return false;
    std::wstring parentPath, parentBaseLower;
    if (!GetProcessFullImagePath(parentPid, parentPath, &parentBaseLower) || parentBaseLower.empty()) {
        return false;
    }
    // Office Startup Boost scheduled tasks launch via sdxhelper.exe / OfficeClickToRun.exe / taskeng.exe
    // (never explorer.exe or normal user shells).
    return parentBaseLower == L"sdxhelper.exe" ||
           parentBaseLower == L"officeclicktorun.exe" ||
           parentBaseLower == L"taskeng.exe";
}

bool DoesOfficeAppPreloadOart(const std::wstring& baseLower) noexcept {
    return baseLower == L"excel.exe" ||
           baseLower == L"winword.exe" ||
           baseLower == L"powerpnt.exe" ||
           baseLower == L"outlook.exe" ||
           baseLower == L"mspub.exe" ||
           baseLower == L"visio.exe" ||
           baseLower == L"winproj.exe";
}

// Inspects whether another live, active (non-/Embedding, non-AppContainer, non-Suspended,
// non-Startup-Boost) process with the exact same executable basename exists in this session.
// Used ONLY during hidden Pre-Frame-1 probing to avoid injecting into a transient 300ms
// single-instance handoff stub or colliding with a closing/lingering prior instance!
void QueryOtherMainSameAppProcess(DWORD pid, bool& outFoundOther, bool& outOtherVisible) noexcept {
    outFoundOther   = false;
    outOtherVisible = false;

    std::wstring targetPath, targetBaseLower;
    if (!GetProcessFullImagePath(pid, targetPath, &targetBaseLower) || targetBaseLower.empty()) {
        return;
    }
    DWORD targetSession = 0;
    if (!ProcessIdToSessionId(pid, &targetSession) || targetSession == 0) {
        return;
    }

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const DWORD otherPid = pe.th32ProcessID;
            if (otherPid <= 4 || otherPid == pid) continue;
            if (_wcsicmp(pe.szExeFile, targetBaseLower.c_str()) != 0) continue;

            DWORD otherSession = 0;
            if (!ProcessIdToSessionId(otherPid, &otherSession) || otherSession != targetSession) {
                continue;
            }

            HANDLE hOther = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, otherPid);
            if (!hOther) continue;

            DWORD exitCode = STILL_ACTIVE;
            const bool stillAlive =
                (!GetExitCodeProcess(hOther, &exitCode) || exitCode == STILL_ACTIVE) &&
                (WaitForSingleObject(hOther, 0) != WAIT_OBJECT_0);
            bool otherAc = false, otherLpac = false;
            if (stillAlive) {
                QueryProcessTokenContainerFlags(hOther, otherAc, otherLpac);
            }
            CloseHandle(hOther);
            if (!stillAlive || otherAc || otherLpac) continue;

            // Ignore sleeping/paused Office Startup Boost processes so a background boosted
            // EXCEL.EXE never falsely blocks a real interactive EXCEL.EXE from Pre-Frame-1 hook!
            if (IsProcessSuspendedOrUninitialized(otherPid)) {
                continue;
            }

            std::wstring otherCmd;
            if (QueryProcessCommandLineW(otherPid, otherCmd)) {
                if (IsOfficeEmbeddingCommandLine(otherCmd)) continue;
                if (IsOfficeStartupBoostCommandLine(otherCmd) && !HasVisibleTopLevelWindowForPid(otherPid)) {
                    continue;
                }
            } else if (IsOfficeStartupBoostParentProcess(otherPid) && !HasVisibleTopLevelWindowForPid(otherPid)) {
                continue;
            }

            outFoundOther = true;
            if (HasVisibleTopLevelWindowForPid(otherPid)) {
                outOtherVisible = true;
            } else {
                outOtherVisible = false;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

} // namespace

bool IsOfficeEmbeddingCommandLine(const std::wstring& cmdLine) noexcept {
    static constexpr const wchar_t* kSw[] = { L"embedding" };
    return HasStandaloneCmdSwitch(cmdLine, kSw, _countof(kSw));
}

bool IsOfficeStartupBoostCommandLine(const std::wstring& cmdLine) noexcept {
    static constexpr const wchar_t* kSw[] = {
        L"startupboost",
        L"boost",
        L"prelaunch",
        L"preload",
        L"warmup",
        L"b",
        L"automation"
    };
    return HasStandaloneCmdSwitch(cmdLine, kSw, _countof(kSw));
}

bool IsOfficeExplicitNewInstanceCommandLine(const std::wstring& cmdLine) noexcept {
    static constexpr const wchar_t* kSw[] = { L"x" };
    return HasStandaloneCmdSwitch(cmdLine, kSw, _countof(kSw));
}

bool IsOfficeStartupBoostPid(DWORD pid) noexcept {
    if (pid <= 4) return false;
    if (HasVisibleTopLevelWindowForPid(pid)) return false;
    std::wstring cmdLine;
    if (QueryProcessCommandLineW(pid, cmdLine) && IsOfficeStartupBoostCommandLine(cmdLine)) {
        return true;
    }
    return IsOfficeStartupBoostParentProcess(pid);
}

bool EvaluateClickToRunReadiness(const ClickToRunReadinessSnapshot& snap) noexcept {
    // 1. NEVER inject while Office's MsoSplash ("Opening - Excel/Word/PowerPoint") is visible!
    if (snap.hasVisibleSplash) {
        return false;
    }

    // 2. Fast Post-Visible & WM_NULL-Idle Fallback Gate (covers woken Startup Boost processes,
    //    already-open Office windows, launches where MsoSplash stays up until ShowWindow, and
    //    close->immediate reopen once #2 shows its own visible & idle XLMAIN!):
    if (snap.hasVisibleMainFrame) {
        if (!snap.mainFrameResponsive) {
            return false;
        }
        if (snap.uptimeMs >= 5000ULL) {
            return true;
        }
        return (snap.uptimeMs >= 250ULL) && (snap.visibleSettledMs >= 50ULL);
    }

    // 3. Office Startup Boost protection (Microsoft 365 v25xx-v2612+):
    //    NEVER inject Pre-Frame-1 into a sleeping background Startup Boost warmup while hidden;
    //    Step 2 unlocks cleanly once the user opens a document and XLMAIN becomes visible & idle!
    if (snap.isStartupBoost) {
        return false;
    }

    // 4. Single-instance close-linger & transient-handoff-stub guard (Pre-Frame-1 ONLY):
    //    While another active main process of the same Office app exists in this session:
    //    - If that other process has NO visible window (closing/lingering ~2.3s), defer hidden
    //      Pre-Frame-1 (either #1 exits first -> Step 5 unlocks 0ms, or #2 becomes visible -> Step 2 unlocks!).
    //    - If that other process IS visible, defer normal launches (transient 300ms single-instance
    //      handoff stub!), while allowing explicit 2nd instances (`EXCEL.EXE /x`) Pre-Frame-1 cleanly!
    //    - Protected View /Embedding / AppContainer children remain unaffected by their host!
    if (snap.hasOtherMainSameAppProcess &&
        !snap.isEmbeddingChild &&
        !snap.isAppContainer &&
        !snap.hasProtectedViewFrame) {
        const bool allowExplicitSecond = snap.isExplicitNewInstance && snap.otherMainHasVisibleWindow;
        if (!allowExplicitSecond) {
            return false;
        }
    }

    // 5. Primary 0ms Pre-Frame-1 "Golden Window":
    //    Wait until BOTH a genuine Office main frame window (XLMAIN / XLMAINPV / OpusApp /
    //    PPTFrameClass — never NUIDialog!, even while IsWindowVisible == FALSE) AND the full
    //    settled Office UI module stack (dwrite.dll + mso.dll + gdiplus.dll + [oart.dll when
    //    expected] + uiautomationcore.dll/gfx.dll) are loaded! Attaches ~200-350ms BEFORE Frame #1
    //    paints so Titlebar, Ribbon, Formula Bar, Headers, Cells & Status Bar render in macOS
    //    FreeType from pixel #1 with 0ms delay and zero visual flicker!
    //    (Combined with v2.12.2-beta.7's ANSI_CHARSET + Office GetTextFaceW/GetTextMetricsW parity,
    //    eliminating the 620x Formula Bar recursion stack overflow completely!)
    const bool oartSatisfied = !snap.expectsOart || snap.hasOart;
    if (snap.hasMainFrameWindow &&
        snap.hasDWrite && snap.hasMso && snap.hasGdiPlus &&
        oartSatisfied && snap.hasUiAutomationOrGfx) {
        if (snap.hasProtectedViewFrame || snap.isAppContainer || snap.isEmbeddingChild) {
            return snap.uptimeMs >= 400ULL;
        }
        return true;
    }

    // 6. Headless Protected View / `/Embedding` child fallback (>= 2500ms uptime):
    if ((snap.isEmbeddingChild || snap.isAppContainer || snap.hasProtectedViewFrame) &&
        snap.hasDWrite && snap.hasMso && snap.hasGdiPlus &&
        snap.uptimeMs >= 2500ULL) {
        return true;
    }

    return false;
}

bool IsProcessReadyForClickToRunInjection(DWORD pid) noexcept {
    if (pid <= 4) return false;
    if (IsProcessSuspendedOrUninitialized(pid)) return false;

    std::wstring targetPath, targetBaseLower;
    const bool hasPath = GetProcessFullImagePath(pid, targetPath, &targetBaseLower);
    const bool isKnownOffice = hasPath && IsOfficeClickToRunAppProcessName(targetBaseLower);

    uint64_t createTime100ns = 0ULL;
    const uint64_t uptimeMs = QueryProcessUptimeAndCreateTime(pid, &createTime100ns);

    ClickToRunReadinessSnapshot snap{};
    snap.expectsOart = isKnownOffice ? DoesOfficeAppPreloadOart(targetBaseLower) : false;
    snap.uptimeMs    = uptimeMs;

    // Step 1: Inspect top-level windows FIRST (zero module snapshots during MsoSplash or early init!).
    ClickToRunWinProbeCtx winCtx{ pid, isKnownOffice, false, false, false, false, nullptr };
    EnumWindows(CheckClickToRunWinForPidProc, reinterpret_cast<LPARAM>(&winCtx));
    snap.hasVisibleSplash      = winCtx.hasVisibleSplash;
    snap.hasMainFrameWindow    = winCtx.hasMainFrameWindow;
    snap.hasVisibleMainFrame   = winCtx.hasVisibleMainFrame;
    snap.hasProtectedViewFrame = winCtx.hasProtectedViewFrame;

    if (snap.hasVisibleSplash) {
        UpdateC2rVisibleSettleMs(pid, createTime100ns, false);
        return false;
    }

    // Step 2: Fast Post-Visible WM_NULL-Idle fallback (zero module snapshots!).
    if (snap.hasVisibleMainFrame && winCtx.visibleMainFrameHwnd) {
        DWORD_PTR wmNullRes = 0;
        const bool responsive =
            SendMessageTimeoutW(winCtx.visibleMainFrameHwnd, WM_NULL, 0, 0,
                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 120, &wmNullRes) != 0;
        snap.mainFrameResponsive = responsive;
        snap.visibleSettledMs    = UpdateC2rVisibleSettleMs(pid, createTime100ns, responsive);
        return EvaluateClickToRunReadiness(snap);
    }

    UpdateC2rVisibleSettleMs(pid, createTime100ns, false);

    // Step 3: No hidden main frame yet AND < 2500ms -> fast exit with ZERO module snapshots during
    // early App-V/C2R bootstrap!
    if (!snap.hasMainFrameWindow && snap.uptimeMs < 2500ULL) {
        return false;
    }

    // Step 4: Check command-line / parent metadata so Startup Boost & blocked close-linger/stubs
    // bail out cleanly BEFORE taking any module snapshot!
    std::wstring cmdLine;
    if (QueryProcessCommandLineW(pid, cmdLine)) {
        snap.isEmbeddingChild      = IsOfficeEmbeddingCommandLine(cmdLine);
        snap.isStartupBoost        = IsOfficeStartupBoostCommandLine(cmdLine);
        snap.isExplicitNewInstance = IsOfficeExplicitNewInstanceCommandLine(cmdLine);
    }
    if (!snap.isStartupBoost && !snap.isEmbeddingChild && IsOfficeStartupBoostParentProcess(pid)) {
        snap.isStartupBoost = true;
    }
    if (snap.isStartupBoost) {
        return false;
    }
    if (HANDLE hLim = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        bool isAc = false, isLpac = false;
        QueryProcessTokenContainerFlags(hLim, isAc, isLpac);
        snap.isAppContainer = isAc || isLpac;
        CloseHandle(hLim);
    }
    if (!snap.hasMainFrameWindow && !snap.isEmbeddingChild && !snap.isAppContainer && !snap.hasProtectedViewFrame) {
        return false;
    }
    if (!snap.isEmbeddingChild && !snap.isAppContainer && !snap.hasProtectedViewFrame) {
        QueryOtherMainSameAppProcess(pid, snap.hasOtherMainSameAppProcess, snap.otherMainHasVisibleWindow);
        if (snap.hasOtherMainSameAppProcess &&
            !(snap.isExplicitNewInstance && snap.otherMainHasVisibleWindow)) {
            return false;
        }
    }

    // Step 5: Verify full settled pre-Frame-1 rendering module stack is loaded before unlocking!
    HANDLE snapMod = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapMod != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me{};
        me.dwSize = sizeof(me);
        if (Module32FirstW(snapMod, &me)) {
            do {
                if (_wcsicmp(me.szModule, L"dwrite.dll") == 0) {
                    snap.hasDWrite = true;
                } else if (_wcsicmp(me.szModule, L"mso.dll") == 0) {
                    snap.hasMso = true;
                } else if (_wcsicmp(me.szModule, L"gdiplus.dll") == 0) {
                    snap.hasGdiPlus = true;
                } else if (_wcsicmp(me.szModule, L"oart.dll") == 0) {
                    snap.hasOart = true;
                } else if (_wcsicmp(me.szModule, L"uiautomationcore.dll") == 0 ||
                           _wcsicmp(me.szModule, L"gfx.dll") == 0) {
                    snap.hasUiAutomationOrGfx = true;
                }
                if (snap.hasDWrite && snap.hasMso && snap.hasGdiPlus &&
                    (!snap.expectsOart || snap.hasOart) && snap.hasUiAutomationOrGfx) {
                    break;
                }
            } while (Module32NextW(snapMod, &me));
        }
        CloseHandle(snapMod);
    }

    return EvaluateClickToRunReadiness(snap);
}

namespace {

bool HasChromiumCmdLineFlagValue(
    const std::wstring& lower,
    const wchar_t* flagPrefix,
    const wchar_t* const* values,
    size_t valueCount) noexcept
{
    const size_t flagLen = wcslen(flagPrefix);
    size_t pos = 0;
    while ((pos = lower.find(flagPrefix, pos)) != std::wstring::npos) {
        // Require start-of-string or whitespace/quote boundary immediately before flagPrefix
        if (pos > 0) {
            wchar_t prev = lower[pos - 1];
            if (prev != L' ' && prev != L'\t' && prev != L'"' && prev != L'\'') {
                pos += flagLen;
                continue;
            }
        }
        size_t valStart = pos + flagLen;
        if (valStart < lower.size() && (lower[valStart] == L'"' || lower[valStart] == L'\'')) {
            ++valStart;
        }
        size_t valEnd = valStart;
        while (valEnd < lower.size() &&
               lower[valEnd] != L' ' && lower[valEnd] != L'\t' &&
               lower[valEnd] != L'"' && lower[valEnd] != L'\'') {
            ++valEnd;
        }
        const size_t valLen = valEnd - valStart;
        for (size_t i = 0; i < valueCount; ++i) {
            if (valLen == wcslen(values[i]) && lower.compare(valStart, valLen, values[i]) == 0) {
                return true;
            }
        }
        pos = valEnd;
    }
    return false;
}

} // namespace

bool IsInteractiveUiChromiumUtilityCommandLine(const std::wstring& cmdLine) noexcept {
    if (cmdLine.empty()) return false;

    std::wstring lower = ToLowerW(cmdLine);
    static const wchar_t* kUtilityType[] = { L"utility" };
    if (!HasChromiumCmdLineFlagValue(lower, L"--type=", kUtilityType, _countof(kUtilityType))) {
        return false;
    }

    // Chromium/Edge/Brave/Vivaldi/Opera/Whale run Windows IFileOpenDialog / IFileSaveDialog
    // (Download folder picker, Open, Save As) out-of-process inside an unsandboxed utility service
    // (`--utility-sub-type=chrome.mojom.UtilWin`, or `chrome.mojom.ShellHandler`).
    // Headless utility services (NetworkService, StorageService, AudioService, PlatformRuntimeService,
    // FileUtilService, etc.) are intentionally NOT matched and remain skipped.
    static const wchar_t* kInteractiveUiSubTypes[] = {
        L"chrome.mojom.utilwin",
        L"chrome.mojom.shellhandler"
    };
    return HasChromiumCmdLineFlagValue(
        lower, L"--utility-sub-type=", kInteractiveUiSubTypes, _countof(kInteractiveUiSubTypes));
}

bool IsCurrentProcessInteractiveUiChromiumUtility() noexcept {
    int st = g_interactiveUiChromiumUtilState.load(std::memory_order_acquire);
    if (st >= 0) {
        return st != 0;
    }
    const wchar_t* cmd = GetCommandLineW();
    const bool detected = (cmd && cmd[0] != L'\0') &&
        IsInteractiveUiChromiumUtilityCommandLine(std::wstring(cmd));
    g_interactiveUiChromiumUtilState.store(detected ? 1 : 0, std::memory_order_release);
    return detected;
}

bool IsNonRenderingChromiumSubprocessCommandLine(const std::wstring& cmdLine) noexcept {
    if (cmdLine.empty()) return false;

    // Interactive Windows shell UI utility dialogs (chrome.mojom.UtilWin / ShellHandler) DO draw
    // real Win32/DirectUI common file/folder dialog text and MUST stay hooked!
    if (IsInteractiveUiChromiumUtilityCommandLine(cmdLine)) {
        return false;
    }

    std::wstring lower = ToLowerW(cmdLine);
    static const wchar_t* kNonRenderingTypes[] = {
        L"gpu-process",
        L"utility",
        L"crashpad-handler",
        L"broker",
        L"ppapi",
        L"zygote",
        L"storage-service",
        L"audio",
        L"network"
    };
    return HasChromiumCmdLineFlagValue(lower, L"--type=", kNonRenderingTypes, _countof(kNonRenderingTypes));
}

bool QueryProcessCommandLineW(DWORD pid, std::wstring& outCmdLine) {
    outCmdLine.clear();
    if (pid <= 4) return false;
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return false;

    using FnNtQueryInfoProc = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    if (!g_ntQueryInfoResolved.load(std::memory_order_acquire)) {
        HMODULE hNt = GetModuleHandleW(L"ntdll.dll");
        void* fn = hNt ? reinterpret_cast<void*>(GetProcAddress(hNt, "NtQueryInformationProcess")) : nullptr;
        g_pNtQueryInfoProc.store(fn, std::memory_order_relaxed);
        g_ntQueryInfoResolved.store(true, std::memory_order_release);
    }
    auto pNtQuery = reinterpret_cast<FnNtQueryInfoProc>(g_pNtQueryInfoProc.load(std::memory_order_relaxed));

    bool ok = false;
    if (pNtQuery) {
        constexpr ULONG kProcessCommandLineInformation = 60u; // Win8.1+ (requires only PROCESS_QUERY_LIMITED_INFORMATION)
        constexpr LONG kStatusInfoLengthMismatch = static_cast<LONG>(0xC0000004L);
        constexpr LONG kStatusBufferTooSmall     = static_cast<LONG>(0xC0000023L);
        constexpr LONG kStatusBufferOverflow     = static_cast<LONG>(0x80000005L);

        ULONG bufBytes = 2048u;
        std::vector<uint8_t> buf;
        LONG status = kStatusInfoLengthMismatch;
        for (int tries = 0; tries < 4 && bufBytes <= 65536u; ++tries) {
            buf.resize(bufBytes);
            ULONG retLen = 0;
            status = pNtQuery(hProc, kProcessCommandLineInformation, buf.data(), bufBytes, &retLen);
            if (status >= 0) break;
            if (status == kStatusInfoLengthMismatch || status == kStatusBufferTooSmall || status == kStatusBufferOverflow) {
                bufBytes = (retLen > bufBytes) ? (retLen + 256u) : (bufBytes * 2u);
            } else {
                break;
            }
        }
        if (status >= 0 && buf.size() >= sizeof(UNICODE_STRING)) {
            const auto* us = reinterpret_cast<const UNICODE_STRING*>(buf.data());
            if (us->Buffer && us->Length > 0) {
                const uintptr_t baseAddr = reinterpret_cast<uintptr_t>(buf.data());
                const uintptr_t ptrAddr  = reinterpret_cast<uintptr_t>(us->Buffer);
                if (ptrAddr >= baseAddr && ptrAddr + us->Length <= baseAddr + buf.size()) {
                    outCmdLine.assign(us->Buffer, us->Length / sizeof(wchar_t));
                    ok = !outCmdLine.empty();
                }
            }
        }
    }

    CloseHandle(hProc);
    return ok;
}

bool IsNonRenderingChromiumSubprocessPid(DWORD pid) {
    std::wstring cmdLine;
    if (!QueryProcessCommandLineW(pid, cmdLine)) return false;
    return IsNonRenderingChromiumSubprocessCommandLine(cmdLine);
}

bool IsChromiumRendererSubprocessCommandLine(const std::wstring& cmdLine) noexcept {
    if (cmdLine.empty()) return false;
    std::wstring lower = ToLowerW(cmdLine);
    static const wchar_t* kRendererType[] = { L"renderer" };
    return HasChromiumCmdLineFlagValue(lower, L"--type=", kRendererType, _countof(kRendererType));
}

bool EvaluateGpuOverlayCefStartupSettled(
    uint64_t uptimeMs,
    bool isRendererSubprocess,
    bool hasVisibleWindow,
    bool visibleWindowResponsive) noexcept
{
    if (isRendererSubprocess) {
        // Wait >= 1500ms past Chromium/CEF sandbox::TargetServices::LowerToken(), initial SPA/JS
        // page load ("Site load done"), service worker registration, and GPU compositor IPC so
        // MH_ApplyQueued() never freezes the CEF renderer mid-startup!
        return uptimeMs >= 1500ULL;
    }
    // Main GPU companion / CEF UI process (e.g. NVIDIA App loads 19 plugins concurrently during t=0..800ms):
    // wait until initial plugin/CEF bootstrap settles and, if visible, UI thread answers WM_NULL cleanly.
    if (uptimeMs < 1500ULL) {
        return false;
    }
    if (hasVisibleWindow && !visibleWindowResponsive) {
        return false;
    }
    return true;
}

bool ShouldRunPassiveUiaNonEditProbe(
    bool subwordEnabled,
    bool isAltTrigger,
    const std::wstring& procNameLower,
    const std::wstring& fullExePath) noexcept
{
    if (!subwordEnabled || !isAltTrigger) {
        return false;
    }
    if (IsWindowsShellXamlSystemAppName(procNameLower)) {
        return false;
    }
    if (IsGpuOverlayOrCefUiProcessName(procNameLower) ||
        IsGpuOverlayOrCefUiImagePath(fullExePath)) {
        return false;
    }
    return true;
}

bool HasResponsiveVisibleTopLevelWindowForPid(DWORD pid, bool& outHasVisibleWindow) noexcept {
    outHasVisibleWindow = false;
    if (pid <= 4) return false;
    struct Ctx {
        DWORD targetPid;
        bool  hasVisible;
        bool  anyResponsive;
    } ctx{ pid, false, false };

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        DWORD wpid = 0;
        GetWindowThreadProcessId(hwnd, &wpid);
        if (wpid != c->targetPid || !IsWindowVisible(hwnd)) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
        RECT rc{};
        const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
        if ((GetWindowRect(hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) ||
            (style & WS_CAPTION) != 0)
        {
            c->hasVisible = true;
            DWORD_PTR res = 0;
            if (SendMessageTimeoutW(hwnd, WM_NULL, 0, 0,
                    SMTO_ABORTIFHUNG | SMTO_NORMAL, 150, &res) != 0) {
                c->anyResponsive = true;
                return FALSE;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    outHasVisibleWindow = ctx.hasVisible;
    return ctx.anyResponsive;
}

bool IsInteractiveUiComSurrogateCommandLine(const std::wstring& cmdLine) noexcept {
    if (cmdLine.empty()) return false;
    std::wstring lower = ToLowerW(cmdLine);
    if (lower.find(L"/processid:") == std::wstring::npos &&
        lower.find(L"-processid:") == std::wstring::npos) {
        return false;
    }

    // Well-known interactive Windows 11 shell UI COM Surrogate AppIDs hosted in dllhost.exe:
    static const wchar_t* kInteractiveUiAppIds[] = {
        L"{642ef9d6-48a5-476b-919a-a507cfd02c0f}", // Elevated Font Installer (fontext.dll — "Installing Fonts" progress dialog)
        L"{50d69d24-961d-4828-9d1c-5f4717f226d1}", // Microsoft Windows Font Folder (fontext.dll)
        L"{3ad05575-8857-4850-9277-11b85bdb8e09}", // Elevated Shell File Operation (OperationStatusWindow progress dialog)
        L"{4d111e08-cbf7-4f12-a926-2c7920af52fc}", // Shell Security Editor
        L"{a4c31131-ff70-4984-afd6-0609ced53ad6}", // Shell ChkdskEx Dialog
        L"{e96767e0-7eaa-45e1-8e7d-64414aff281a}", // File Prop Sheet Page Helper
        L"{76d0cb12-7604-4048-b83c-1005c7ddc503}"  // Windows Photo Viewer
    };
    for (const wchar_t* appId : kInteractiveUiAppIds) {
        if (lower.find(appId) != std::wstring::npos) {
            return true;
        }
    }
    return false;
}

bool IsInteractiveUiComSurrogatePid(DWORD pid) {
    std::wstring cmdLine;
    if (!QueryProcessCommandLineW(pid, cmdLine)) return false;
    return IsInteractiveUiComSurrogateCommandLine(cmdLine);
}

bool IsInteractiveMsiInstallerCommandLine(const std::wstring& cmdLine) noexcept {
    if (cmdLine.empty()) return false;

    // Tokenize respecting double quotes (skip token 0 = executable path).
    std::vector<std::wstring> tokens;
    size_t i = 0;
    const size_t n = cmdLine.size();
    while (i < n) {
        while (i < n && (cmdLine[i] == L' ' || cmdLine[i] == L'\t')) ++i;
        if (i >= n) break;
        std::wstring tok;
        bool inQuotes = false;
        while (i < n) {
            wchar_t ch = cmdLine[i++];
            if (ch == L'"') {
                inQuotes = !inQuotes;
            } else if (!inQuotes && (ch == L' ' || ch == L'\t')) {
                break;
            } else {
                tok.push_back(static_cast<wchar_t>(std::towlower(ch)));
            }
        }
        if (!tok.empty()) {
            tokens.push_back(std::move(tok));
        }
    }
    if (tokens.size() < 2u) return false;

    bool hasInteractiveAction = false;
    for (size_t idx = 1u; idx < tokens.size(); ++idx) {
        const std::wstring& t = tokens[idx];
        if (t.empty()) continue;

        if (t[0] == L'/' || t[0] == L'-') {
            std::wstring sw = t.substr(1u);
            // Strictly exclude Windows Installer service, silent headless installs, registration,
            // and background -Embedding custom-action/COM workers (if a user-session -Embedding MSI
            // later shows a visible MsiDialog window, HasVisibleTopLevelWindowForPid catches it!).
            if (sw == L"v" ||
                sw == L"embedding" ||
                sw == L"server" ||
                sw == L"regserver" ||
                sw == L"unregserver" ||
                sw == L"y" ||
                sw == L"z" ||
                sw == L"quiet" ||
                sw == L"q" ||
                sw == L"qn" ||
                sw.rfind(L"qn", 0) == 0) {
                return false;
            }
            if (sw == L"i" || sw == L"x" || sw == L"p" || sw == L"a" ||
                sw == L"package" || sw == L"uninstall" || sw == L"update" ||
                sw == L"passive" ||
                sw.rfind(L"f", 0) == 0 ||
                sw.rfind(L"j", 0) == 0 ||
                sw.rfind(L"qb", 0) == 0 ||
                sw.rfind(L"qr", 0) == 0 ||
                sw.rfind(L"qf", 0) == 0 ||
                (sw.size() >= 2u && (sw[0] == L'i' || sw[0] == L'x' || sw[0] == L'p' || sw[0] == L'a') &&
                 (sw[1] == L'{' || sw[1] == L'\\' || sw[1] == L':' ||
                  sw.find(L".msi") != std::wstring::npos || sw.find(L".msp") != std::wstring::npos))) {
                hasInteractiveAction = true;
            }
        } else {
            if (t.size() >= 4u) {
                const std::wstring ext = t.substr(t.size() - 4u);
                if (ext == L".msi" || ext == L".msp") {
                    hasInteractiveAction = true;
                }
            }
        }
    }
    return hasInteractiveAction;
}

bool IsInteractiveMsiInstallerPid(DWORD pid) {
    std::wstring cmdLine;
    if (!QueryProcessCommandLineW(pid, cmdLine)) return false;
    return IsInteractiveMsiInstallerCommandLine(cmdLine);
}

bool IsInteractiveJavaUiCommandLine(const std::wstring& cmdLine, const std::wstring& exePath) noexcept {
    if (cmdLine.empty() && exePath.empty()) return false;

    const std::wstring lowerCmd = ToLowerW(cmdLine);
    const std::wstring lowerExe = ToLowerW(exePath);

    // Strictly reject explicit headless mode and common CLI/build-daemon invocations.
    if (lowerCmd.find(L"java.awt.headless=true") != std::wstring::npos) {
        return false;
    }

    static const wchar_t* const kHeadlessMarkers[] = {
        L"org.gradle.",
        L"gradle-launcher",
        L"org.apache.maven.",
        L"maven-wrapper",
        L"org.codehaus.plexus.",
        L"org.jetbrains.jps.",
        L"org.jetbrains.kotlin.daemon.",
        L"com.intellij.compiler.",
        L"com.sun.tools.",
        L"sun.tools.jps",
        L"sun.tools.jstack",
        L"sun.tools.jmap",
        L"kotlin.cli.",
    };
    for (const wchar_t* m : kHeadlessMarkers) {
        if (lowerCmd.find(m) != std::wstring::npos) {
            return false;
        }
    }

    // Reject standalone informational switches (-version, --version, -showversion, -help, -XshowSettings)
    if (!lowerCmd.empty()) {
        size_t i = 0;
        const size_t n = lowerCmd.size();
        int tokIndex = 0;
        while (i < n) {
            while (i < n && (lowerCmd[i] == L' ' || lowerCmd[i] == L'\t')) ++i;
            if (i >= n) break;
            std::wstring tok;
            bool inQuotes = false;
            while (i < n) {
                wchar_t ch = lowerCmd[i++];
                if (ch == L'"') {
                    inQuotes = !inQuotes;
                } else if (!inQuotes && (ch == L' ' || ch == L'\t')) {
                    break;
                } else {
                    tok.push_back(ch);
                }
            }
            if (tokIndex > 0 && !tok.empty()) {
                if (tok == L"-version" || tok == L"--version" || tok == L"-showversion" ||
                    tok == L"-help" || tok == L"--help" || tok == L"-?" ||
                    tok.rfind(L"-xshowsettings", 0) == 0) {
                    return false;
                }
            }
            ++tokIndex;
        }
    }

    // Interactive Swing / AWT / JetBrains Patch Updater indicators:
    static const wchar_t* const kGuiCmdMarkers[] = {
        L"com.intellij.updater.runner",
        L"-didea.updater.log=",
        L"-dswing.defaultlaf=",
        L"-dawt.toolkit",
        L"-dawt.usesystemaafontsettings",
        L"-dswing.aatext",
        L"-dsun.java2d.",
        L"com.intellij.idea.main",
    };
    for (const wchar_t* m : kGuiCmdMarkers) {
        if (lowerCmd.find(m) != std::wstring::npos) {
            return true;
        }
    }

    // JetBrains Patch Updater copies JBR into ...\tmp\patch-update\jre\bin\java.exe
    if (lowerExe.find(L"\\patch-update\\jre\\") != std::wstring::npos ||
        lowerExe.find(L"/patch-update/jre/") != std::wstring::npos ||
        lowerCmd.find(L"\\patch-update\\jre\\") != std::wstring::npos ||
        lowerCmd.find(L"/patch-update/jre/") != std::wstring::npos) {
        return true;
    }

    return false;
}

bool IsInteractiveJavaUiPid(DWORD pid, const std::wstring& exePath) {
    std::wstring cmdLine;
    const bool hasCmd = QueryProcessCommandLineW(pid, cmdLine);
    if (!hasCmd && exePath.empty()) return false;
    return IsInteractiveJavaUiCommandLine(cmdLine, exePath);
}

bool IsInteractiveWinPowerShellCommandLine(const std::wstring& cmdLine) noexcept {
    if (cmdLine.empty()) return false;

    // Tokenize Windows command line arguments (respecting double-quoted argv[0] and parameters)
    std::vector<std::wstring> tokens;
    const size_t n = cmdLine.size();
    size_t i = 0;
    while (i < n) {
        while (i < n && std::iswspace(cmdLine[i])) ++i;
        if (i >= n) break;
        std::wstring tok;
        bool inQuotes = false;
        while (i < n) {
            const wchar_t ch = cmdLine[i];
            if (ch == L'"') {
                inQuotes = !inQuotes;
                ++i;
                continue;
            }
            if (!inQuotes && std::iswspace(ch)) break;
            tok.push_back(ch);
            ++i;
        }
        if (!tok.empty()) {
            tokens.push_back(ToLowerW(std::move(tok)));
        }
    }
    if (tokens.empty()) return false;

    bool hasNoExit = false;
    bool hasScriptOrCommand = false;
    bool expectValue = false;
    bool expectWindowStyleValue = false;

    for (size_t idx = 1; idx < tokens.size(); ++idx) {
        const std::wstring& raw = tokens[idx];
        if (expectWindowStyleValue) {
            expectWindowStyleValue = false;
            if (raw == L"hidden" || raw == L"h") {
                return false;
            }
            continue;
        }
        if (expectValue) {
            expectValue = false;
            continue;
        }

        const bool isSwitch = (!raw.empty() && (raw[0] == L'-' || raw[0] == L'/'));
        if (!isSwitch) {
            // Bare script path or command argument (e.g. `powershell.exe script.ps1`)
            hasScriptOrCommand = true;
            continue;
        }

        std::wstring sw = raw.substr(1);
        if (!sw.empty() && sw[0] == L'-') sw.erase(0, 1);
        std::wstring inlineVal;
        const size_t sep = sw.find_first_of(L":=");
        if (sep != std::wstring::npos) {
            inlineVal = sw.substr(sep + 1);
            sw.resize(sep);
        }

        // Always non-interactive switches (even if -NoExit is also supplied)
        if (sw == L"noninteractive" || sw == L"noni" || sw == L"nonint" ||
            sw == L"help" || sw == L"?" || sw == L"version" || sw == L"v") {
            return false;
        }
        if (sw == L"windowstyle" || sw == L"w") {
            if (!inlineVal.empty()) {
                if (inlineVal == L"hidden" || inlineVal == L"h") return false;
            } else {
                expectWindowStyleValue = true;
            }
            continue;
        }

        // Interactive / session-preserving flags
        if (sw == L"noexit" || sw == L"noe") {
            hasNoExit = true;
            continue;
        }
        if (sw == L"nologo" || sw == L"nol" ||
            sw == L"noprofile" || sw == L"nop" ||
            sw == L"sta" || sw == L"mta") {
            continue;
        }
        if (sw == L"executionpolicy" || sw == L"ep" || sw == L"ex" ||
            sw == L"inputformat" || sw == L"if" ||
            sw == L"outputformat" || sw == L"of" ||
            sw == L"configurationname" || sw == L"config" ||
            sw == L"psconsolefile" || sw == L"psc" ||
            sw == L"workingdirectory" || sw == L"wd") {
            if (inlineVal.empty()) expectValue = true;
            continue;
        }

        // One-shot script/command flags (terminate after executing unless -NoExit is set)
        if (sw == L"command" || sw == L"c" ||
            sw == L"encodedcommand" || sw == L"enc" || sw == L"ec" || sw == L"e" ||
            sw == L"encodedarguments" || sw == L"ea" ||
            sw == L"file" || sw == L"f") {
            hasScriptOrCommand = true;
            // All remaining tokens belong to the script/command unless -NoExit already appeared
            break;
        }
    }

    if (hasScriptOrCommand && !hasNoExit) {
        return false;
    }
    return true;
}

bool IsInteractiveWinPowerShellPid(DWORD pid) {
    std::wstring cmdLine;
    if (!QueryProcessCommandLineW(pid, cmdLine)) return false;
    return IsInteractiveWinPowerShellCommandLine(cmdLine);
}

namespace {

struct VisibleTopWinCtx {
    DWORD targetPid = 0;
    bool  foundVisible = false;
};

BOOL CALLBACK CheckVisibleTopWinForPidProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<VisibleTopWinCtx*>(lParam);
    if (!IsWindowVisible(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->targetPid) return TRUE;

    RECT rc{};
    const bool hasArea = GetWindowRect(hwnd, &rc) && (rc.right > rc.left) && (rc.bottom > rc.top);
    const bool hasCaption = (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    if (hasArea || hasCaption) {
        ctx->foundVisible = true;
        return FALSE;
    }
    return TRUE;
}

} // namespace

bool HasVisibleTopLevelWindowForPid(DWORD pid) noexcept {
    if (pid <= 4) return false;
    VisibleTopWinCtx ctx{ pid, false };
    EnumWindows(CheckVisibleTopWinForPidProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.foundVisible;
}

namespace {

bool IsConsoleWindowClassHwnd(HWND hwnd) noexcept {
    wchar_t cls[64]{};
    return GetClassNameW(hwnd, cls, _countof(cls)) > 0 && wcscmp(cls, L"ConsoleWindowClass") == 0;
}

BOOL CALLBACK CheckVisibleConsoleWinProc(HWND hwnd, LPARAM lParam) {
    if (IsWindowVisible(hwnd) && IsConsoleWindowClassHwnd(hwnd)) {
        *reinterpret_cast<bool*>(lParam) = true;
        return FALSE;
    }
    return TRUE;
}

struct MatchHwndCtx {
    HWND target = nullptr;
    bool matched = false;
};

BOOL CALLBACK MatchTargetHwndProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<MatchHwndCtx*>(lParam);
    if (hwnd == ctx->target) {
        ctx->matched = true;
        return FALSE;
    }
    return TRUE;
}

BOOL CALLBACK CollectOwnThreadWinProc(HWND hwnd, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<HWND>*>(lParam);
    if (hwnd && IsWindow(hwnd)) {
        list->push_back(hwnd);
    }
    return TRUE;
}

} // namespace

bool HasVisibleConsoleWindow(DWORD pid) {
    if (pid <= 4) return false;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;

    bool found = false;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(snap, &te)) {
        do {
            if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID) &&
                te.th32OwnerProcessID == pid) {
                EnumThreadWindows(te.th32ThreadID, CheckVisibleConsoleWinProc, reinterpret_cast<LPARAM>(&found));
                if (found) break;
            }
            te.dwSize = sizeof(te);
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    return found;
}

DWORD ResolveConsoleHostPidForWindow(HWND consoleHwnd) {
    if (!consoleHwnd || !IsWindow(consoleHwnd) || !IsConsoleWindowClassHwnd(consoleHwnd)) {
        return 0;
    }

    // Step 1: Collect active interactive console host PIDs (typically 3..15 processes)
    std::unordered_set<DWORD> hostPids;
    HANDLE procSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (procSnap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(procSnap, &pe)) {
        do {
            if (pe.th32ProcessID <= 4) continue;
            if (IsConsoleHostProcessName(ToLowerW(pe.szExeFile))) {
                DWORD sess = 0;
                if (ProcessIdToSessionId(pe.th32ProcessID, &sess) && sess != 0) {
                    hostPids.insert(pe.th32ProcessID);
                }
            }
        } while (Process32NextW(procSnap, &pe));
    }
    CloseHandle(procSnap);
    if (hostPids.empty()) return 0;

    // Step 2: Single thread snapshot to find the exact host thread owning `consoleHwnd`
    HANDLE thSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (thSnap == INVALID_HANDLE_VALUE) return 0;

    DWORD ownerPid = 0;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(thSnap, &te)) {
        do {
            if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID) &&
                hostPids.count(te.th32OwnerProcessID)) {
                MatchHwndCtx ctx{ consoleHwnd, false };
                EnumThreadWindows(te.th32ThreadID, MatchTargetHwndProc, reinterpret_cast<LPARAM>(&ctx));
                if (ctx.matched) {
                    ownerPid = te.th32OwnerProcessID;
                    break;
                }
            }
            te.dwSize = sizeof(te);
        } while (Thread32Next(thSnap, &te));
    }
    CloseHandle(thSnap);
    return ownerPid;
}

void CollectVisibleConsoleHostPids(std::vector<DWORD>& outPids) {
    outPids.clear();

    std::unordered_set<DWORD> hostPids;
    HANDLE procSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (procSnap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(procSnap, &pe)) {
        do {
            if (pe.th32ProcessID <= 4) continue;
            if (IsConsoleHostProcessName(ToLowerW(pe.szExeFile))) {
                DWORD sess = 0;
                if (ProcessIdToSessionId(pe.th32ProcessID, &sess) && sess != 0) {
                    hostPids.insert(pe.th32ProcessID);
                }
            }
        } while (Process32NextW(procSnap, &pe));
    }
    CloseHandle(procSnap);
    if (hostPids.empty()) return;

    HANDLE thSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (thSnap == INVALID_HANDLE_VALUE) return;

    std::unordered_set<DWORD> visibleHosts;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(thSnap, &te)) {
        do {
            if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID) &&
                hostPids.count(te.th32OwnerProcessID) &&
                !visibleHosts.count(te.th32OwnerProcessID)) {
                bool foundVis = false;
                EnumThreadWindows(te.th32ThreadID, CheckVisibleConsoleWinProc, reinterpret_cast<LPARAM>(&foundVis));
                if (foundVis) {
                    visibleHosts.insert(te.th32OwnerProcessID);
                }
            }
            te.dwSize = sizeof(te);
        } while (Thread32Next(thSnap, &te));
    }
    CloseHandle(thSnap);

    outPids.assign(visibleHosts.begin(), visibleHosts.end());
}

void EnumOwnProcessTopWindows(std::vector<HWND>& outWindows) {
    outWindows.clear();
    const DWORD selfPid = GetCurrentProcessId();
    HANDLE thSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (thSnap == INVALID_HANDLE_VALUE) return;

    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(thSnap, &te)) {
        do {
            if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID) &&
                te.th32OwnerProcessID == selfPid) {
                EnumThreadWindows(te.th32ThreadID, CollectOwnThreadWinProc, reinterpret_cast<LPARAM>(&outWindows));
            }
            te.dwSize = sizeof(te);
        } while (Thread32Next(thSnap, &te));
    }
    CloseHandle(thSnap);
}

} // namespace saeot
