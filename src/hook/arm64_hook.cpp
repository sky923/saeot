// Native Windows 11 ARM64 (AArch64) inline trampoline hook engine for saeot (새옷)
// Provides the exact MH_* API subset used by saeot hooks with zero external dependencies.
#if defined(_M_ARM64) || defined(__aarch64__)

#include "saeot_hook_api.h"

#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace {

constexpr uint32_t kLdrX16PcPlus8 = 0x58000050u; // LDR X16, #8
constexpr uint32_t kBrX16         = 0xD61F0200u; // BR X16
constexpr uint32_t kBlrX16        = 0xD63F0200u; // BLR X16
constexpr uint32_t kNop           = 0xD503201Fu; // NOP

constexpr size_t kPatchBytes = 16; // 4 x 32-bit instructions: LDR X16,#8; BR X16; .quad addr

struct Arm64HookEntry {
    uint8_t* target = nullptr;
    uint8_t* detour = nullptr;
    uint8_t* trampoline = nullptr;
    uint8_t  origBytes[kPatchBytes]{};
    bool     enabled = false;
    bool     queuedEnable = false;
    bool     queuedDisable = false;
};

std::mutex g_arm64HookMutex;
bool g_arm64Initialized = false;
std::unordered_map<void*, Arm64HookEntry> g_arm64Hooks;

inline int64_t SignExtend(uint64_t val, int bits) noexcept {
    const uint64_t mask = 1ULL << (bits - 1);
    return static_cast<int64_t>((val ^ mask) - mask);
}

inline void EmitU32(uint8_t*& dst, uint32_t insn) noexcept {
    std::memcpy(dst, &insn, 4);
    dst += 4;
}

inline void EmitU64(uint8_t*& dst, uint64_t val) noexcept {
    std::memcpy(dst, &val, 8);
    dst += 8;
}

// Emits: LDR Xd, #8; B +12 (skip 8-byte literal); .quad imm64  (16 bytes total)
inline void EmitLoadAbs64(uint8_t*& dst, uint32_t rd, uint64_t imm64) noexcept {
    // LDR Xd, #8 => 0x58000040 | (rd & 31)
    EmitU32(dst, 0x58000040u | (rd & 31u));
    // B #12 (skip 8-byte literal) => 0x14000003
    EmitU32(dst, 0x14000003u);
    EmitU64(dst, imm64);
}

// Emits: LDR X16, #8; BR X16; .quad target (16 bytes)
inline void EmitAbsJump(uint8_t*& dst, uint64_t target) noexcept {
    EmitU32(dst, kLdrX16PcPlus8);
    EmitU32(dst, kBrX16);
    EmitU64(dst, target);
}

// Relocates a single 32-bit ARM64 instruction from `srcPc` into `dst`.
// Handles common Windows 11 ARM64 function prologue instructions (ADRP, ADR, B, BL, CBZ/CBNZ, B.cond, LDR lit).
bool RelocateInstruction(uint32_t insn, uint64_t srcPc, uint8_t*& dst) noexcept {
    // 1. ADRP Xd, imm (op=1, bits[28:24]=10000 -> mask 0x9F000000 == 0x90000000)
    if ((insn & 0x9F000000u) == 0x90000000u) {
        uint32_t rd = insn & 31u;
        uint64_t immlo = (insn >> 29) & 0x3u;
        uint64_t immhi = (insn >> 5) & 0x7FFFFu;
        int64_t imm = SignExtend((immhi << 2) | immlo, 21) << 12;
        uint64_t page = (srcPc & ~0xFFFULL) + static_cast<uint64_t>(imm);
        EmitLoadAbs64(dst, rd, page);
        return true;
    }

    // 2. ADR Xd, imm (op=0, bits[28:24]=10000 -> mask 0x9F000000 == 0x10000000)
    if ((insn & 0x9F000000u) == 0x10000000u) {
        uint32_t rd = insn & 31u;
        uint64_t immlo = (insn >> 29) & 0x3u;
        uint64_t immhi = (insn >> 5) & 0x7FFFFu;
        int64_t imm = SignExtend((immhi << 2) | immlo, 21);
        uint64_t addr = srcPc + static_cast<uint64_t>(imm);
        EmitLoadAbs64(dst, rd, addr);
        return true;
    }

    // 3. Unconditional B / BL (mask 0x7C000000 == 0x14000000)
    if ((insn & 0x7C000000u) == 0x14000000u) {
        bool isLink = (insn & 0x80000000u) != 0;
        int64_t imm = SignExtend(insn & 0x03FFFFFFu, 26) << 2;
        uint64_t dest = srcPc + static_cast<uint64_t>(imm);
        if (isLink) {
            // LDR X16, #12; BLR X16; B #12; .quad dest
            EmitU32(dst, 0x58000070u); // LDR X16, #12
            EmitU32(dst, kBlrX16);
            EmitU32(dst, 0x14000003u); // B #12
            EmitU64(dst, dest);
        } else {
            EmitAbsJump(dst, dest);
        }
        return true;
    }

    // 4. CBZ / CBNZ (mask 0x7E000000 == 0x34000000)
    if ((insn & 0x7E000000u) == 0x34000000u) {
        int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
        uint64_t dest = srcPc + static_cast<uint64_t>(imm);
        // Invert condition (bit 24) to skip the 16-byte jump when branch NOT taken:
        // inverted CB(N)Z Rt, #20 (5 instructions: self + 16-byte abs jump)
        uint32_t inv = (insn ^ 0x01000000u) & 0xFF00001Fu;
        inv |= (5u << 5);
        EmitU32(dst, inv);
        EmitAbsJump(dst, dest);
        return true;
    }

    // 5. B.cond (mask 0xFF000010 == 0x54000000)
    if ((insn & 0xFF000010u) == 0x54000000u) {
        int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
        uint64_t dest = srcPc + static_cast<uint64_t>(imm);
        uint32_t invCond = (insn & 0xFu) ^ 1u;
        uint32_t inv = 0x54000000u | (5u << 5) | invCond;
        EmitU32(dst, inv);
        EmitAbsJump(dst, dest);
        return true;
    }

    // 6. TBZ / TBNZ (mask 0x7E000000 == 0x36000000)
    if ((insn & 0x7E000000u) == 0x36000000u) {
        int64_t imm = SignExtend((insn >> 5) & 0x3FFFu, 14) << 2;
        uint64_t dest = srcPc + static_cast<uint64_t>(imm);
        uint32_t inv = (insn ^ 0x01000000u) & 0xFFF8001Fu;
        inv |= (5u << 5);
        EmitU32(dst, inv);
        EmitAbsJump(dst, dest);
        return true;
    }

    // 7. LDR (literal) 32-bit or 64-bit GPR (mask 0xBF000000 == 0x18000000)
    if ((insn & 0xBF000000u) == 0x18000000u) {
        bool is64 = (insn & 0x40000000u) != 0;
        uint32_t rt = insn & 31u;
        int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
        uint64_t litAddr = srcPc + static_cast<uint64_t>(imm);
        EmitLoadAbs64(dst, rt, litAddr);
        // LDR Xt/Wt, [Xt]
        EmitU32(dst, (is64 ? 0xF9400000u : 0xB9400000u) | (rt << 5) | rt);
        return true;
    }

    // Position-independent instruction (SUB SP, STP, MOV, PACIBSP, etc.): copy verbatim
    EmitU32(dst, insn);
    return true;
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
    for (auto& kv : g_arm64Hooks) {
        if (kv.second.enabled) {
            WriteCodeBytes(kv.second.target, kv.second.origBytes, kPatchBytes);
        }
        if (kv.second.trampoline) {
            VirtualFree(kv.second.trampoline, 0, MEM_RELEASE);
        }
    }
    g_arm64Hooks.clear();
    g_arm64Initialized = false;
    return MH_OK;
}

MH_STATUS WINAPI MH_CreateHook(LPVOID pTarget, LPVOID pDetour, LPVOID* ppOriginal) {
    if (!pTarget || !pDetour) return MH_ERROR_UNSUPPORTED_FUNCTION;
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    if (g_arm64Hooks.count(pTarget)) return MH_ERROR_ALREADY_CREATED;

    // Allocate an executable page for this trampoline (up to 160 bytes needed; OS allocates 4KB)
    uint8_t* tramp = static_cast<uint8_t*>(VirtualAlloc(nullptr, 256, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) return MH_ERROR_MEMORY_ALLOC;

    Arm64HookEntry entry{};
    entry.target     = static_cast<uint8_t*>(pTarget);
    entry.detour     = static_cast<uint8_t*>(pDetour);
    entry.trampoline = tramp;
    std::memcpy(entry.origBytes, entry.target, kPatchBytes);

    uint8_t* cursor = tramp;
    for (size_t i = 0; i < 4; ++i) {
        uint32_t insn = 0;
        std::memcpy(&insn, entry.origBytes + i * 4, 4);
        uint64_t srcPc = reinterpret_cast<uint64_t>(entry.target + i * 4);
        if (!RelocateInstruction(insn, srcPc, cursor)) {
            VirtualFree(tramp, 0, MEM_RELEASE);
            return MH_ERROR_UNSUPPORTED_FUNCTION;
        }
    }
    EmitAbsJump(cursor, reinterpret_cast<uint64_t>(entry.target + kPatchBytes));
    FlushInstructionCache(GetCurrentProcess(), tramp, static_cast<size_t>(cursor - tramp));

    g_arm64Hooks.emplace(pTarget, entry);
    if (ppOriginal) *ppOriginal = tramp;
    return MH_OK;
}

MH_STATUS WINAPI MH_EnableHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    auto enableEntry = [](Arm64HookEntry& e) -> MH_STATUS {
        if (e.enabled) return MH_OK;
        uint8_t patch[kPatchBytes]{};
        uint8_t* p = patch;
        EmitAbsJump(p, reinterpret_cast<uint64_t>(e.detour));
        if (!WriteCodeBytes(e.target, patch, kPatchBytes)) {
            return MH_ERROR_MEMORY_PROTECT;
        }
        e.enabled = true;
        e.queuedEnable = false;
        e.queuedDisable = false;
        return MH_OK;
    };
    if (pTarget == MH_ALL_HOOKS) {
        for (auto& kv : g_arm64Hooks) {
            enableEntry(kv.second);
        }
        return MH_OK;
    }
    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    if (it->second.enabled) return MH_ERROR_ENABLED;
    return enableEntry(it->second);
}

MH_STATUS WINAPI MH_DisableHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    auto disableEntry = [](Arm64HookEntry& e) -> MH_STATUS {
        if (!e.enabled) return MH_OK;
        if (!WriteCodeBytes(e.target, e.origBytes, kPatchBytes)) {
            return MH_ERROR_MEMORY_PROTECT;
        }
        e.enabled = false;
        e.queuedEnable = false;
        e.queuedDisable = false;
        return MH_OK;
    };
    if (pTarget == MH_ALL_HOOKS) {
        for (auto& kv : g_arm64Hooks) {
            disableEntry(kv.second);
        }
        return MH_OK;
    }
    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    if (!it->second.enabled) return MH_ERROR_DISABLED;
    return disableEntry(it->second);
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
    for (auto& kv : g_arm64Hooks) {
        Arm64HookEntry& e = kv.second;
        if (e.queuedEnable && !e.enabled) {
            uint8_t patch[kPatchBytes]{};
            uint8_t* p = patch;
            EmitAbsJump(p, reinterpret_cast<uint64_t>(e.detour));
            if (WriteCodeBytes(e.target, patch, kPatchBytes)) {
                e.enabled = true;
            }
        } else if (e.queuedDisable && e.enabled) {
            if (WriteCodeBytes(e.target, e.origBytes, kPatchBytes)) {
                e.enabled = false;
            }
        }
        e.queuedEnable = false;
        e.queuedDisable = false;
    }
    return MH_OK;
}

MH_STATUS WINAPI MH_RemoveHook(LPVOID pTarget) {
    std::lock_guard<std::mutex> lock(g_arm64HookMutex);
    if (!g_arm64Initialized) return MH_ERROR_NOT_INITIALIZED;
    auto it = g_arm64Hooks.find(pTarget);
    if (it == g_arm64Hooks.end()) return MH_ERROR_NOT_CREATED;
    if (it->second.enabled) {
        WriteCodeBytes(it->second.target, it->second.origBytes, kPatchBytes);
    }
    if (it->second.trampoline) {
        VirtualFree(it->second.trampoline, 0, MEM_RELEASE);
    }
    g_arm64Hooks.erase(it);
    return MH_OK;
}

} // extern "C"

#endif // _M_ARM64 || __aarch64__
