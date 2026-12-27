#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace saeot {

// Sentinel codepoints in the Unicode CJK Compatibility block (U+3300..U+33FF)
// that Adobe Source Han / Google Noto Sans & Serif CJK fonts map from ordinary
// lowercase ASCII words ("bar", "cal", "log", "in", "cc") inside OpenType GSUB 'dlig'.
// When a host framework (e.g. Windows 11 XAML / SystemSettings) enables 'dlig',
// English UI text like "taskbar", "title bars", "window", and "accent" collapses
// into 1-em square CJK compatibility glyphs (㍴, ㏌, ㏄) with broken horizontal widths.
inline constexpr uint32_t kCjkSquareUnitDligSentinels[] = {
    0x3374u, // ㍴ ("bar")
    0x3388u, // ㎈ ("cal")
    0x33D2u, // ㏒ ("log")
    0x33CCu, // ㏌ ("in")
    0x33C4u, // ㏄ ("cc")
};
inline constexpr size_t kCjkSquareUnitDligSentinelCount =
    sizeof(kCjkSquareUnitDligSentinels) / sizeof(kCjkSquareUnitDligSentinels[0]);

namespace detail {

inline bool ReadBe16Safe(const uint8_t* data, size_t size, size_t off, uint16_t& out) noexcept {
    if (!data || off > size || size - off < 2u) return false;
    out = static_cast<uint16_t>((static_cast<uint16_t>(data[off]) << 8) |
                                static_cast<uint16_t>(data[off + 1u]));
    return true;
}

inline bool ReadBe32Safe(const uint8_t* data, size_t size, size_t off, uint32_t& out) noexcept {
    if (!data || off > size || size - off < 4u) return false;
    out = (static_cast<uint32_t>(data[off]) << 24) |
          (static_cast<uint32_t>(data[off + 1u]) << 16) |
          (static_cast<uint32_t>(data[off + 2u]) << 8) |
          static_cast<uint32_t>(data[off + 3u]);
    return true;
}

inline bool IsNonZeroSentinelGid(uint16_t gid, const uint16_t* sentinelGids, size_t sentinelCount) noexcept {
    if (gid == 0) return false;
    for (size_t i = 0; i < sentinelCount; ++i) {
        if (sentinelGids[i] != 0 && sentinelGids[i] == gid) {
            return true;
        }
    }
    return false;
}

} // namespace detail

// Bounds-checked OpenType GSUB scanner: returns true iff any 'dlig' feature
// contains a LigatureSubst (Type 4 or Extension Type 7 -> Type 4) rule whose
// output glyph matches one of the caller-provided CJK square-unit sentinel GIDs.
// Leaves all Western/coding/non-affected fonts completely untouched.
inline bool SfntGsubHasCjkSquareUnitDlig(
    const uint8_t* gsubData,
    size_t gsubSize,
    const uint16_t* sentinelGids,
    size_t sentinelCount) noexcept
{
    if (!gsubData || gsubSize < 10u || !sentinelGids || sentinelCount == 0) {
        return false;
    }

    bool anyNonZeroSentinel = false;
    for (size_t i = 0; i < sentinelCount; ++i) {
        if (sentinelGids[i] != 0) {
            anyNonZeroSentinel = true;
            break;
        }
    }
    if (!anyNonZeroSentinel) {
        return false;
    }

    uint16_t majorVer = 0, minorVer = 0, scriptListOff = 0, featureListOff = 0, lookupListOff = 0;
    if (!detail::ReadBe16Safe(gsubData, gsubSize, 0u, majorVer) ||
        !detail::ReadBe16Safe(gsubData, gsubSize, 2u, minorVer) ||
        !detail::ReadBe16Safe(gsubData, gsubSize, 4u, scriptListOff) ||
        !detail::ReadBe16Safe(gsubData, gsubSize, 6u, featureListOff) ||
        !detail::ReadBe16Safe(gsubData, gsubSize, 8u, lookupListOff)) {
        return false;
    }
    (void)minorVer;
    (void)scriptListOff;
    if (majorVer != 1u || featureListOff == 0u || lookupListOff == 0u) {
        return false;
    }

    uint16_t featureCount = 0;
    if (!detail::ReadBe16Safe(gsubData, gsubSize, featureListOff, featureCount) || featureCount == 0u) {
        return false;
    }

    uint16_t lookupCount = 0;
    if (!detail::ReadBe16Safe(gsubData, gsubSize, lookupListOff, lookupCount) || lookupCount == 0u) {
        return false;
    }

    // Collect deduplicated lookup indices referenced by any 'dlig' feature record.
    std::vector<uint16_t> dligLookups;
    dligLookups.reserve(8u);
    const size_t flRecBase = static_cast<size_t>(featureListOff) + 2u;
    for (uint16_t fi = 0; fi < featureCount; ++fi) {
        const size_t recOff = flRecBase + static_cast<size_t>(fi) * 6u;
        if (recOff > gsubSize || gsubSize - recOff < 6u) break;
        if (gsubData[recOff]     == static_cast<uint8_t>('d') &&
            gsubData[recOff + 1] == static_cast<uint8_t>('l') &&
            gsubData[recOff + 2] == static_cast<uint8_t>('i') &&
            gsubData[recOff + 3] == static_cast<uint8_t>('g')) {
            uint16_t featRel = 0;
            if (!detail::ReadBe16Safe(gsubData, gsubSize, recOff + 4u, featRel)) continue;
            const size_t featAbs = static_cast<size_t>(featureListOff) + static_cast<size_t>(featRel);
            uint16_t lIdxCount = 0;
            if (!detail::ReadBe16Safe(gsubData, gsubSize, featAbs + 2u, lIdxCount)) continue;
            for (uint16_t j = 0; j < lIdxCount; ++j) {
                uint16_t li = 0;
                if (!detail::ReadBe16Safe(gsubData, gsubSize, featAbs + 4u + static_cast<size_t>(j) * 2u, li)) break;
                if (li >= lookupCount) continue;
                bool dup = false;
                for (uint16_t existing : dligLookups) {
                    if (existing == li) { dup = true; break; }
                }
                if (!dup && dligLookups.size() < 64u) {
                    dligLookups.push_back(li);
                }
            }
        }
    }

    if (dligLookups.empty()) {
        return false;
    }

    for (uint16_t li : dligLookups) {
        uint16_t lookupRel = 0;
        if (!detail::ReadBe16Safe(gsubData, gsubSize, static_cast<size_t>(lookupListOff) + 2u + static_cast<size_t>(li) * 2u, lookupRel)) {
            continue;
        }
        const size_t lookupAbs = static_cast<size_t>(lookupListOff) + static_cast<size_t>(lookupRel);
        uint16_t lookupType = 0, lookupFlag = 0, subtableCount = 0;
        if (!detail::ReadBe16Safe(gsubData, gsubSize, lookupAbs + 0u, lookupType) ||
            !detail::ReadBe16Safe(gsubData, gsubSize, lookupAbs + 2u, lookupFlag) ||
            !detail::ReadBe16Safe(gsubData, gsubSize, lookupAbs + 4u, subtableCount)) {
            continue;
        }
        (void)lookupFlag;
        if (lookupType != 4u && lookupType != 7u) {
            continue;
        }

        for (uint16_t si = 0; si < subtableCount; ++si) {
            uint16_t subRel = 0;
            if (!detail::ReadBe16Safe(gsubData, gsubSize, lookupAbs + 6u + static_cast<size_t>(si) * 2u, subRel)) {
                break;
            }
            size_t effSubAbs = lookupAbs + static_cast<size_t>(subRel);
            uint16_t effType = lookupType;
            if (effType == 7u) {
                uint16_t extFmt = 0, extType = 0;
                uint32_t extOff = 0;
                if (!detail::ReadBe16Safe(gsubData, gsubSize, effSubAbs + 0u, extFmt) ||
                    !detail::ReadBe16Safe(gsubData, gsubSize, effSubAbs + 2u, extType) ||
                    !detail::ReadBe32Safe(gsubData, gsubSize, effSubAbs + 4u, extOff) ||
                    extFmt != 1u || extType != 4u) {
                    continue;
                }
                if (extOff > gsubSize || effSubAbs > gsubSize - static_cast<size_t>(extOff)) {
                    continue;
                }
                effSubAbs += static_cast<size_t>(extOff);
                effType = extType;
            }

            if (effType != 4u) continue;

            uint16_t substFmt = 0, covRel = 0, ligSetCount = 0;
            if (!detail::ReadBe16Safe(gsubData, gsubSize, effSubAbs + 0u, substFmt) ||
                !detail::ReadBe16Safe(gsubData, gsubSize, effSubAbs + 2u, covRel) ||
                !detail::ReadBe16Safe(gsubData, gsubSize, effSubAbs + 4u, ligSetCount) ||
                substFmt != 1u) {
                continue;
            }
            (void)covRel;

            for (uint16_t ci = 0; ci < ligSetCount; ++ci) {
                uint16_t lsRel = 0;
                if (!detail::ReadBe16Safe(gsubData, gsubSize, effSubAbs + 6u + static_cast<size_t>(ci) * 2u, lsRel)) {
                    break;
                }
                const size_t lsAbs = effSubAbs + static_cast<size_t>(lsRel);
                uint16_t ligCount = 0;
                if (!detail::ReadBe16Safe(gsubData, gsubSize, lsAbs, ligCount)) {
                    continue;
                }
                for (uint16_t k = 0; k < ligCount; ++k) {
                    uint16_t ligRel = 0;
                    if (!detail::ReadBe16Safe(gsubData, gsubSize, lsAbs + 2u + static_cast<size_t>(k) * 2u, ligRel)) {
                        break;
                    }
                    const size_t ligAbs = lsAbs + static_cast<size_t>(ligRel);
                    uint16_t ligGlyph = 0, compCount = 0;
                    if (!detail::ReadBe16Safe(gsubData, gsubSize, ligAbs + 0u, ligGlyph) ||
                        !detail::ReadBe16Safe(gsubData, gsubSize, ligAbs + 2u, compCount)) {
                        continue;
                    }
                    if (compCount >= 2u && detail::IsNonZeroSentinelGid(ligGlyph, sentinelGids, sentinelCount)) {
                        return true;
                    }
                }
            }
        }
    }

    return false;
}

} // namespace saeot
