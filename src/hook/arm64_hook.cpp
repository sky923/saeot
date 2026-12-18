// Native Windows 11 ARM64 (AArch64) W^X inline trampoline hook engine for saeot (새옷)
// Provides the exact MH_* API subset used by saeot hooks with zero external dependencies:
// - Strict W^X trampolines (VirtualAlloc PAGE_READWRITE -> emit -> VirtualProtect PAGE_EXECUTE_READ; zero RWX pages!)
// - Immediately executable on MH_CreateHook return (required when callers invoke *ppOriginal before MH_ApplyQueued)
// - Automatic leading stub following (`B rel26` and 12-byte `ADRP+LDR+BR` IAT thunks)
// - Thread-safe patching with allocation-free sibling-thread freeze & CONTEXT::Pc relocation
#if defined(_M_ARM64) || defined(__aarch64__)

#include "saeot_hook_api.h"
#include "arm64_reloc.h"

#include <tlhelp32.h>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {

using namespace saeot::arm64;

constexpr size_t kMaxFreezeThreads = 512;

struct Arm64HookEntry {
    uint8_t* keyTarget   = nullptr; // Caller-provided pTarget (map key)
    uint8_t* patchTarget = nullptr; // Resolved real function entry (after following leading stubs)
    uint8_t* detour      = nullptr;
    uint8_t* trampoline  = nullptr;
    size_t   trampBytes  = 0;
    uint32_t insnTrampOffsets[4]{};
    uint8_t  origBytes[kPatchBytes]{};
    bool     enabled       = false;
    bool     queuedEnable  = false;
    bool     queuedDisable = false;
};

std::mutex g_arm64HookMutex;
bool g_arm64Initialized = false;
std::unordered_map<void*, Arm64HookEntry> g_arm64Hooks;
std::vector<uint8_t*> g_retiredTrampolines; // Kept mapped RX until MH_Uninitialize so in-flight calls drain safely

bool IsExecutableReadableAddress(const void* addr, size_t minBytes) noexcept {
    if (!addr) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(addr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    constexpr DWORD kExecMask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kExecMask) == 0 || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
        return false;
    }
    const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    const uintptr_t cur  = reinterpret_cast<uintptr_t>(addr);
    return (cur >= base) && (cur + minBytes <= base + mbi.RegionSize);
}

bool IsReadableAddress(const void* addr, size_t minBytes) noexcept {
    if (!addr) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(addr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) return false;
    const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    const uintptr_t cur  = reinterpret_cast<uintptr_t>(addr);
    return (cur >= base) && (cur + minBytes <= base + mbi.RegionSize);
}

bool SafeReadMemory(const void* src, void* dst, size_t len) noexcept {
    __try {
        std::memcpy(dst, src, len);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Follows up to 4 hops of short Windows 11 ARM64 export/IAT stubs (`B rel26` or `ADRP+LDR+BR`)
// so 4-byte or 12-byte jump thunks are never overwritten past their end into the next function.
uint8_t* ResolveLeadingStubs(uint8_t* target) noexcept {
    uint8_t* cur = target;
    for (int hop = 0; hop < 4; ++hop) {
        if (!IsExecutableReadableAddress(cur, 12)) {
            break;
        }
        uint32_t words[3]{};
        if (!SafeReadMemory(cur, words, sizeof(words))) {
            break;
        }
        const uint64_t pc = reinterpret_cast<uint64_t>(cur);

        uint64_t branchDest = 0;
        if (DecodeUnconditionalBranchTarget(words[0], pc, branchDest)) {
            uint8_t* next = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(branchDest));
            if (next != cur && IsExecutableReadableAddress(next, kPatchBytes)) {
                cur = next;
                continue;
            }
            break;
        }

        uint64_t iatSlotAddr = 0;
        if (DecodeAdrpLdrBrIatStub(words[0], words[1], words[2], pc, iatSlotAddr)) {
            const void* slotPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(iatSlotAddr));
            uint64_t resolved = 0;
            if (IsReadableAddress(slotPtr, sizeof(resolved)) && SafeReadMemory(slotPtr, &resolved, sizeof(resolved))) {
                uint8_t* next = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(resolved));
                if (next != cur && IsExecutableReadableAddress(next, kPatchBytes)) {
                    cur = next;
                    continue;
                }
            }
            break;
        }

        break;
    }
    return cur;
}

bool WriteCodeBytes(void* addr, const void* data, size_t len) noexcept {
    DWORD oldProt = 0;
    if (!VirtualProtect(addr, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    std::memcpy(addr, data, len);
    DWORD dummy = 0;
    VirtualProtect(addr, len, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), addr, len);
    return true;
}

struct PatchAction {
    Arm64HookEntry* entry  = nullptr;
    bool            enable = false;
};

// Allocation-free sibling thread freeze during code patching (same safety pattern as MinHook).
// Suspends sibling threads into a fixed stack array, adjusts any thread whose PC lies inside
// a patched 16-byte prologue, performs the patches, then resumes all suspended threads.
bool ApplyPatchBatchWithThreadFreeze(const PatchAction* actions, size_t actionCount) noexcept {
    if (!actions || actionCount == 0) return true;

    DWORD threadIds[kMaxFreezeThreads]{};
    size_t tidCount = 0;

    const DWORD selfPid = GetCurrentProcessId();
    const DWORD selfTid = GetCurrentThreadId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        if (Thread32First(snap, &te)) {
            do {
                if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID) &&
                    te.th32OwnerProcessID == selfPid &&
                    te.th32ThreadID != selfTid &&
                    tidCount < kMaxFreezeThreads) {
                    threadIds[tidCount++] = te.th32ThreadID;
                }
                te.dwSize = sizeof(te);
            } while (Thread32Next(snap, &te));
        }
        CloseHandle(snap);
    }

    // Open & suspend sibling threads (ZERO heap allocations from here until ResumeThread completes!)
    HANDLE suspended[kMaxFreezeThreads]{};
    size_t suspCount = 0;
    for (size_t i = 0; i < tidCount; ++i) {
        HANDLE hTh = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, threadIds[i]);
        if (!hTh) continue;
        if (SuspendThread(hTh) != static_cast<DWORD>(-1)) {
            suspended[suspCount++] = hTh;
        } else {
            CloseHandle(hTh);
        }
    }

    // Relocate any sibling thread PC currently sitting inside a patched 16-byte prologue
    for (size_t i = 0; i < suspCount; ++i) {
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_CONTROL;
        if (!GetThreadContext(suspended[i], &ctx)) continue;

        bool modified = false;
        const uint64_t pc = static_cast<uint64_t>(ctx.Pc);
        for (size_t a = 0; a < actionCount; ++a) {
            Arm64HookEntry* e = actions[a].entry;
            const uint64_t targetAddr = reinterpret_cast<uint64_t>(e->patchTarget);
            const uint64_t trampAddr  = reinterpret_cast<uint64_t>(e->trampoline);
            if (actions[a].enable) {
                if (pc >= targetAddr && pc < targetAddr + kPatchBytes) {
                    const uint64_t delta = pc - targetAddr;
                    if ((delta & 3ULL) == 0ULL) {
                        ctx.Pc = static_cast<DWORD64>(trampAddr + e->insnTrampOffsets[delta / 4ULL]);
                        modified = true;
                        break;
                    }
                }
            } else {
                // Disabling: if a thread paused right at `BR X16` (targetAddr + 4) after `LDR X16, #8`,
                // rewind PC to `targetAddr` so it executes the restored original prologue cleanly from insn 0.
                if (pc == targetAddr + 4ULL) {
                    ctx.Pc = static_cast<DWORD64>(targetAddr);
                    modified = true;
                    break;
                }
            }
        }
        if (modified) {
            SetThreadContext(suspended[i], &ctx);
        }
    }

    bool allOk = true;
    for (size_t a = 0; a < actionCount; ++a) {
        Arm64HookEntry* e = actions[a].entry;
        if (actions[a].enable) {
            uint8_t patch[kPatchBytes]{};
            uint8_t* p = patch;
            EmitAbsJump(p, reinterpret_cast<uint64_t>(e->detour));
            if (WriteCodeBytes(e->patchTarget, patch, kPatchBytes)) {
                e->enabled = true;
            } else {
                allOk = false;
            }
        } else {
            if (WriteCodeBytes(e->patchTarget, e->origBytes, kPatchBytes)) {
                e->enabled = false;
            } else {
                allOk = false;
            }
        }
        e->queuedEnable = false;
        e->queuedDisable = false;
    }

    for (size_t i = 0; i < suspCount; ++i) {
        ResumeThread(suspended[i]);
        CloseHandle(suspended[i]);
    }
    return allOk;
}

} // namespace

extern "C" {

MH_STATUS WINAPI MH_Initialize(VOID) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (g_arm64Initialized) return MH_ERROR_ALREADY_INITIALIZED;
    g_arm64Initialized = true;
    return MH_OK;
}

MH_STATUS WINAPI MH_Uninitialize(VOID) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;

    std::vector<PatchAction> actions;
    actions.reserve(g_arm64Hooks.size());
    for (auto& kv : g_arm64Hooks) {
        if (kv.second.enabled) {
            actions.push_back({ &kv.second, false });
        }
    }
    if (!actions.empty()) {
        ApplyPatchBatchWithThreadFreeze(actions.data(), actions.size());
    }

    for (auto& kv : g_arm64Hooks) {
        if (kv.second.trampoline) {
            VirtualFree(kv.second.trampoline, 0, MEM_RELEASE);
        }
    }
    g_arm64Hooks.clear();
    for (uint8_t* retired : g_retiredTrampolines) {
        if (retired) {
            VirtualFree(retired, 0, MEM_RELEASE);
        }
    }
    g_retiredTrampolines.clear();
    g_arm64Initialized = false;
    return MH_OK;
}

MH_STATUS WINAPI MH_CreateHook(LPVOID pTarget, LPVOID pDetour, LPVOID* ppOriginal) {
    if (!pTarget || !pDetour) return MH_ERROR_UNSUPPORTED_FUNCTION;
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    if (g_arm64Hooks.count(pTarget)) return MH_ERROR_ALREADY_CREATED;

    uint8_t* resolvedTarget = ResolveLeadingStubs(static_cast<uint8_t*>(pTarget));
    if (!IsExecutableReadableAddress(resolvedTarget, kPatchBytes)) {
        return MH_ERROR_NOT_EXECUTABLE;
    }
    for (const auto& kv : g_arm64Hooks) {
        if (kv.second.patchTarget == resolvedTarget) {
            return MH_ERROR_ALREADY_CREATED;
        }
    }

    uint8_t origBytes[kPatchBytes]{};
    if (!SafeReadMemory(resolvedTarget, origBytes, kPatchBytes)) {
        return MH_ERROR_NOT_EXECUTABLE;
    }

    // Strict W^X: allocate PAGE_READWRITE (never RWX!), relocate prologue, then transition ONCE to PAGE_EXECUTE_READ.
    uint8_t* tramp = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, kTrampolineSlot, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!tramp) return MH_ERROR_MEMORY_ALLOC;

    RelocatePrologueResult rel = RelocatePrologue(
        origBytes,
        reinterpret_cast<uint64_t>(resolvedTarget),
        tramp,
        reinterpret_cast<uint64_t>(tramp),
        kTrampolineSlot);
    if (!rel.ok) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return MH_ERROR_UNSUPPORTED_FUNCTION;
    }

    DWORD oldProt = 0;
    if (!VirtualProtect(tramp, kTrampolineSlot, PAGE_EXECUTE_READ, &oldProt)) {
        // Under OS ACG (ProhibitDynamicCode), transitioning private memory to executable fails with ERROR_DYNAMIC_CODE_BLOCKED.
        VirtualFree(tramp, 0, MEM_RELEASE);
        return MH_ERROR_MEMORY_ALLOC;
    }
    FlushInstructionCache(GetCurrentProcess(), tramp, rel.trampolineBytes);

    Arm64HookEntry entry{};
    entry.keyTarget   = static_cast<uint8_t*>(pTarget);
    entry.patchTarget = resolvedTarget;
    entry.detour      = static_cast<uint8_t*>(pDetour);
    entry.trampoline  = tramp;
    entry.trampBytes  = rel.trampolineBytes;
    std::memcpy(entry.insnTrampOffsets, rel.insnTrampOffsets, sizeof(entry.insnTrampOffsets));
    std::memcpy(entry.origBytes, origBytes, kPatchBytes);

    g_arm64Hooks.emplace(pTarget, entry);
    if (ppOriginal) *ppOriginal = tramp;
    return MH_OK;
}

MH_STATUS WINAPI MH_EnableHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;

    if (pTarget == MH_ALL_HOOKS) {
        std::vector<PatchAction> actions;
        actions.reserve(g_arm64Hooks.size());
        for (auto& kv : g_arm64Hooks) {
            if (!kv.second.enabled) {
                actions.push_back({ &kv.second, true });
            }
        }
        return ApplyPatchBatchWithThreadFreeze(actions.data(), actions.size()) ? MH_OK : MH_ERROR_MEMORY_PROTECT;
    }

    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    if (it->second.enabled) return MH_ERROR_ENABLED;
    PatchAction act{ &it->second, true };
    return ApplyPatchBatchWithThreadFreeze(&act, 1) ? MH_OK : MH_ERROR_MEMORY_PROTECT;
}

MH_STATUS WINAPI MH_DisableHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;

    if (pTarget == MH_ALL_HOOKS) {
        std::vector<PatchAction> actions;
        actions.reserve(g_arm64Hooks.size());
        for (auto& kv : g_arm64Hooks) {
            if (kv.second.enabled) {
                actions.push_back({ &kv.second, false });
            }
        }
        return ApplyPatchBatchWithThreadFreeze(actions.data(), actions.size()) ? MH_OK : MH_ERROR_MEMORY_PROTECT;
    }

    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    if (!it->second.enabled) return MH_ERROR_DISABLED;
    PatchAction act{ &it->second, false };
    return ApplyPatchBatchWithThreadFreeze(&act, 1) ? MH_OK : MH_ERROR_MEMORY_PROTECT;
}

MH_STATUS WINAPI MH_QueueEnableHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    if (pTarget == MH_ALL_HOOKS) {
        for (auto& kv : g_arm64Hooks) {
            kv.second.queuedEnable = true;
            kv.second.queuedDisable = false;
        }
        return MH_OK;
    }
    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    it->second.queuedEnable = true;
    it->second.queuedDisable = false;
    return MH_OK;
}

MH_STATUS WINAPI MH_QueueDisableHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    if (pTarget == MH_ALL_HOOKS) {
        for (auto& kv : g_arm64Hooks) {
            kv.second.queuedDisable = true;
            kv.second.queuedEnable = false;
        }
        return MH_OK;
    }
    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    it->second.queuedDisable = true;
    it->second.queuedEnable = false;
    return MH_OK;
}

MH_STATUS WINAPI MH_ApplyQueued(VOID) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;

    std::vector<PatchAction> actions;
    for (auto& kv : g_arm64Hooks) {
        Arm64HookEntry& e = kv.second;
        if (e.queuedEnable && !e.enabled) {
            actions.push_back({ &e, true });
        } else if (e.queuedDisable && e.enabled) {
            actions.push_back({ &e, false });
        } else {
            e.queuedEnable = false;
            e.queuedDisable = false;
        }
    }

    if (!actions.empty()) {
        if (!ApplyPatchBatchWithThreadFreeze(actions.data(), actions.size())) {
            return MH_ERROR_MEMORY_PROTECT;
        }
    }
    return MH_OK;
}

MH_STATUS WINAPI MH_RemoveHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    if (it->second.enabled) {
        PatchAction act{ &it->second, false };
        ApplyPatchBatchWithThreadFreeze(&act, 1);
    }
    if (it->second.trampoline) {
        // Retire until MH_Uninitialize so any in-flight trampoline execution drains cleanly
        g_retiredTrampolines.push_back(it->second.trampoline);
    }
    g_arm64Hooks.erase(it);
    return MH_OK;
}

} // extern "C"

#endif // _M_ARM64 || __aarch64__
