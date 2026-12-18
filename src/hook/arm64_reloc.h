#pragma once

// Platform-independent AArch64 (Windows 11 ARM64) instruction relocation & stub decoding.
// Compiled on ARM64 for the native hook engine AND compiled on x64/x86 for automated unit tests!

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace saeot::arm64 {

constexpr uint32_t kLdrX16PcPlus8 = 0x58000050u; // LDR X16, #8
constexpr uint32_t kBrX16         = 0xD61F0200u; // BR X16
constexpr uint32_t kBlrX16        = 0xD63F0200u; // BLR X16
constexpr uint32_t kNop           = 0xD503201Fu; // NOP

constexpr size_t kPatchBytes       = 16;  // 4 x 32-bit instructions: LDR X16,#8; BR X16; .quad addr
constexpr size_t kTrampolineSlot   = 256; // Max emitted: 4*20 + 16 = 96 bytes (ample headroom)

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

// Recognizes a 4-byte unconditional branch stub: `B <rel26>`
inline bool DecodeUnconditionalBranchTarget(uint32_t insn0, uint64_t pc, uint64_t& outTarget) noexcept {
    if ((insn0 & 0xFC000000u) != 0x14000000u) {
        return false;
    }
    const int64_t imm = SignExtend(insn0 & 0x03FFFFFFu, 26) << 2;
    outTarget = pc + static_cast<uint64_t>(imm);
    return true;
}

// Recognizes a 12-byte Windows 11 ARM64 MSVC/linker IAT jump thunk:
//   ADRP X16/X17, #page
//   LDR  X16/X17, [X16/X17, #uimm12*8]
//   BR   X16/X17
inline bool DecodeAdrpLdrBrIatStub(
    uint32_t insn0, uint32_t insn1, uint32_t insn2,
    uint64_t pc, uint64_t& outIatSlotAddr) noexcept
{
    if ((insn0 & 0x9F000000u) != 0x90000000u) return false; // ADRP
    const uint32_t reg = insn0 & 31u;
    if (reg != 16u && reg != 17u) return false;

    if ((insn1 & 0xFFC00000u) != 0xF9400000u) return false; // LDR Xt, [Xn, #uimm12*8]
    const uint32_t rn = (insn1 >> 5) & 31u;
    const uint32_t rt = insn1 & 31u;
    if (rn != reg || rt != reg) return false;

    if (insn2 != (0xD61F0000u | (reg << 5))) return false;  // BR Xreg

    const uint64_t immlo = (insn0 >> 29) & 0x3u;
    const uint64_t immhi = (insn0 >> 5) & 0x7FFFFu;
    const int64_t pageOff = SignExtend((immhi << 2) | immlo, 21) << 12;
    const uint64_t page = (pc & ~0xFFFULL) + static_cast<uint64_t>(pageOff);
    const uint64_t byteOff = static_cast<uint64_t>((insn1 >> 10) & 0xFFFu) * 8ULL;
    outIatSlotAddr = page + byteOff;
    return true;
}

// Returns the exact number of bytes emitted by RelocateInstruction for `insn`.
// Independent of target address so pass-1 layout computation is exact!
inline uint32_t MeasureRelocatedInstructionBytes(uint32_t insn) noexcept {
    // ADRP / ADR
    if ((insn & 0x9F000000u) == 0x90000000u || (insn & 0x9F000000u) == 0x10000000u) {
        return ((insn & 31u) == 31u) ? 4u : 16u;
    }
    // B / BL
    if ((insn & 0x7C000000u) == 0x14000000u) {
        return ((insn & 0x80000000u) != 0) ? 20u : 16u;
    }
    // CBZ / CBNZ
    if ((insn & 0x7E000000u) == 0x34000000u) {
        return 20u;
    }
    // B.cond (cond 0xE=AL / 0xF=NV are unconditional jumps -> 16 bytes; others -> 20 bytes)
    if ((insn & 0xFF000010u) == 0x54000000u) {
        return ((insn & 0xFu) >= 0xEu) ? 16u : 20u;
    }
    // TBZ / TBNZ
    if ((insn & 0x7E000000u) == 0x36000000u) {
        return 20u;
    }
    // PRFM (literal)
    if ((insn & 0xFF000000u) == 0xD8000000u) {
        return 4u;
    }
    // LDR (literal) 32-bit, 64-bit, LDRSW (literal)
    if ((insn & 0x3F000000u) == 0x18000000u) {
        return ((insn & 31u) == 31u) ? 4u : 20u;
    }
    // LDR (literal, SIMD&FP): S (0x1C), D (0x5C), Q (0x9C)
    if ((insn & 0x3F000000u) == 0x1C000000u && ((insn >> 30) & 3u) != 3u) {
        return 20u;
    }
    return 4u;
}

struct RelocatePrologueResult {
    bool     ok = false;
    size_t   trampolineBytes = 0;
    uint32_t insnTrampOffsets[4]{}; // Byte offset in trampoline corresponding to original insn[0..3]
};

// Relocates the 4-instruction (16-byte) ARM64 prologue at `origBytes` (originally located at `srcBase`)
// into `trampOut` (which will execute at virtual address `trampBase`), followed by a final jump back to
// `srcBase + 16`. Intra-prologue branches (destinations in [srcBase, srcBase+16)) are remapped directly
// to their relocated trampoline slots so they never jump into overwritten patch bytes!
inline RelocatePrologueResult RelocatePrologue(
    const uint8_t origBytes[kPatchBytes],
    uint64_t srcBase,
    uint8_t* trampOut,
    uint64_t trampBase,
    size_t trampCapacity) noexcept
{
    RelocatePrologueResult res{};
    if (!origBytes || !trampOut || trampCapacity < kPatchBytes) {
        return res;
    }

    uint32_t insns[4]{};
    uint32_t offsets[5]{};
    offsets[0] = 0;
    for (size_t i = 0; i < 4; ++i) {
        std::memcpy(&insns[i], origBytes + i * 4, 4);
        res.insnTrampOffsets[i] = offsets[i];
        offsets[i + 1] = offsets[i] + MeasureRelocatedInstructionBytes(insns[i]);
    }
    const size_t totalBytes = static_cast<size_t>(offsets[4]) + kPatchBytes;
    if (totalBytes > trampCapacity) {
        return res;
    }

    auto remapBranchTarget = [&](uint64_t dest) noexcept -> uint64_t {
        if (dest >= srcBase && dest < srcBase + kPatchBytes) {
            const uint64_t delta = dest - srcBase;
            if ((delta & 3ULL) == 0ULL) {
                return trampBase + offsets[delta / 4ULL];
            }
        }
        return dest;
    };

    uint8_t* dst = trampOut;
    for (size_t i = 0; i < 4; ++i) {
        const uint32_t insn = insns[i];
        const uint64_t srcPc = srcBase + static_cast<uint64_t>(i * 4);

        // 1. ADRP Xd, imm (op=1, bits[28:24]=10000 -> mask 0x9F000000 == 0x90000000)
        if ((insn & 0x9F000000u) == 0x90000000u) {
            const uint32_t rd = insn & 31u;
            if (rd == 31u) {
                EmitU32(dst, kNop);
            } else {
                const uint64_t immlo = (insn >> 29) & 0x3u;
                const uint64_t immhi = (insn >> 5) & 0x7FFFFu;
                const int64_t imm = SignExtend((immhi << 2) | immlo, 21) << 12;
                const uint64_t page = (srcPc & ~0xFFFULL) + static_cast<uint64_t>(imm);
                EmitLoadAbs64(dst, rd, page);
            }
            continue;
        }

        // 2. ADR Xd, imm (op=0, bits[28:24]=10000 -> mask 0x9F000000 == 0x10000000)
        if ((insn & 0x9F000000u) == 0x10000000u) {
            const uint32_t rd = insn & 31u;
            if (rd == 31u) {
                EmitU32(dst, kNop);
            } else {
                const uint64_t immlo = (insn >> 29) & 0x3u;
                const uint64_t immhi = (insn >> 5) & 0x7FFFFu;
                const int64_t imm = SignExtend((immhi << 2) | immlo, 21);
                const uint64_t addr = srcPc + static_cast<uint64_t>(imm);
                EmitLoadAbs64(dst, rd, addr);
            }
            continue;
        }

        // 3. Unconditional B / BL (mask 0x7C000000 == 0x14000000)
        if ((insn & 0x7C000000u) == 0x14000000u) {
            const bool isLink = (insn & 0x80000000u) != 0;
            const int64_t imm = SignExtend(insn & 0x03FFFFFFu, 26) << 2;
            const uint64_t dest = remapBranchTarget(srcPc + static_cast<uint64_t>(imm));
            if (isLink) {
                // LDR X16, #12; BLR X16; B #12; .quad dest
                EmitU32(dst, 0x58000070u); // LDR X16, #12
                EmitU32(dst, kBlrX16);
                EmitU32(dst, 0x14000003u); // B #12
                EmitU64(dst, dest);
            } else {
                EmitAbsJump(dst, dest);
            }
            continue;
        }

        // 4. CBZ / CBNZ (mask 0x7E000000 == 0x34000000)
        if ((insn & 0x7E000000u) == 0x34000000u) {
            const int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
            const uint64_t dest = remapBranchTarget(srcPc + static_cast<uint64_t>(imm));
            uint32_t inv = (insn ^ 0x01000000u) & 0xFF00001Fu;
            inv |= (5u << 5);
            EmitU32(dst, inv);
            EmitAbsJump(dst, dest);
            continue;
        }

        // 5. B.cond (mask 0xFF000010 == 0x54000000)
        if ((insn & 0xFF000010u) == 0x54000000u) {
            const int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
            const uint64_t dest = remapBranchTarget(srcPc + static_cast<uint64_t>(imm));
            const uint32_t cond = insn & 0xFu;
            if (cond >= 0xEu) {
                // B.AL / B.NV are always-taken unconditional branches
                EmitAbsJump(dst, dest);
            } else {
                const uint32_t invCond = cond ^ 1u;
                const uint32_t inv = 0x54000000u | (5u << 5) | invCond;
                EmitU32(dst, inv);
                EmitAbsJump(dst, dest);
            }
            continue;
        }

        // 6. TBZ / TBNZ (mask 0x7E000000 == 0x36000000)
        if ((insn & 0x7E000000u) == 0x36000000u) {
            const int64_t imm = SignExtend((insn >> 5) & 0x3FFFu, 14) << 2;
            const uint64_t dest = remapBranchTarget(srcPc + static_cast<uint64_t>(imm));
            uint32_t inv = (insn ^ 0x01000000u) & 0xFFF8001Fu;
            inv |= (5u << 5);
            EmitU32(dst, inv);
            EmitAbsJump(dst, dest);
            continue;
        }

        // 7. PRFM (literal): 0xD8000000 -> prefetch hint only; emit NOP
        if ((insn & 0xFF000000u) == 0xD8000000u) {
            EmitU32(dst, kNop);
            continue;
        }

        // 8. LDR (literal) 32-bit (0x18), 64-bit (0x58), LDRSW (0x98)
        if ((insn & 0x3F000000u) == 0x18000000u) {
            const uint32_t opc = (insn >> 30) & 3u;
            const uint32_t rt = insn & 31u;
            if (rt == 31u) {
                EmitU32(dst, kNop);
            } else {
                const int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
                const uint64_t litAddr = srcPc + static_cast<uint64_t>(imm);
                EmitLoadAbs64(dst, rt, litAddr);
                uint32_t loadBase = 0xB9400000u; // LDR Wt, [Xt]
                if (opc == 1u) loadBase = 0xF9400000u;      // LDR Xt, [Xt]
                else if (opc == 2u) loadBase = 0xB9800000u; // LDRSW Xt, [Xt]
                EmitU32(dst, loadBase | (rt << 5) | rt);
            }
            continue;
        }

        // 9. LDR (literal, SIMD&FP): S (0x1C), D (0x5C), Q (0x9C)
        if ((insn & 0x3F000000u) == 0x1C000000u && ((insn >> 30) & 3u) != 3u) {
            const uint32_t opc = (insn >> 30) & 3u;
            const uint32_t rt = insn & 31u;
            const int64_t imm = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
            const uint64_t litAddr = srcPc + static_cast<uint64_t>(imm);
            EmitLoadAbs64(dst, 16u, litAddr);
            uint32_t simdLoad = 0xBD400200u; // LDR St, [X16]
            if (opc == 1u) simdLoad = 0xFD400200u;      // LDR Dt, [X16]
            else if (opc == 2u) simdLoad = 0x3DC00200u; // LDR Qt, [X16]
            EmitU32(dst, simdLoad | rt);
            continue;
        }

        // 10. Position-independent instruction: copy verbatim
        EmitU32(dst, insn);
    }

    EmitAbsJump(dst, srcBase + kPatchBytes);
    res.trampolineBytes = static_cast<size_t>(dst - trampOut);
    res.ok = (res.trampolineBytes == totalBytes);
    return res;
}

} // namespace saeot::arm64
