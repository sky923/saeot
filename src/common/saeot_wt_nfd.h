#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "saeot_nfd.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace saeot {

// ============================================================================
// Windows Terminal (wt.exe) ConPTY Input NFD -> NFC Transparent Normalizer
//
// In Windows Terminal (`WindowsTerminal.exe`), OpenConsole (`--textMeasurement
// graphemes`) + Saeot DirectWrite render NFD clusters in exact grapheme-cluster
// widths (e.g. NFD Hangul U+1112 U+1161 U+11AB -> 2 cells). However, interactive
// shells attached to ConPTY do NOT understand NFD grapheme clusters during line
// editing:
//   - PowerShell (`pwsh.exe` PSReadLine 2.4.5 & `powershell.exe` 2.0.0) counts
//     each Jamo/combining mark separately (4 cells instead of 2), causing
//     progressive rightward caret drift (`+1..+2` cells per syllable).
//   - Git Bash (`bash.exe` MSYS2 GNU Readline) moves/deletes 1 Jamo codepoint
//     at a time and disagrees on `wcwidth()`, slicing the cursor into the middle
//     of Hangul syllables and corrupting edits into orphaned `□□` Jamo tofu.
//
// Normalizing ConPTY keyboard/paste input (both plain UTF-8 / bracketed paste
// `\x1B[200~...\x1B[201~` and Win32 Input Mode `\x1B[vk;sc;uc;kd;cs;rc_`)
// while leaving program stdout and all ANSI/VT escape sequences untouched fixes
// both PowerShell and Git Bash editing cleanly with ~5ns fast-path overhead!
// ============================================================================

inline bool MightContainUtf8OrWin32InputNfd(const uint8_t* data, size_t len) noexcept {
    if (!data || len < 2u) return false;
    for (size_t i = 0u; i < len; ++i) {
        const uint8_t b = data[i];
        if (b >= 0xC0u) {
            // 2-byte UTF-8 combining marks: U+0300..U+036F (0xCC 0x80 .. 0xCD 0xAF),
            // Cyrillic/Hebrew/Arabic combining marks (0xD2..0xDF)
            if ((b == 0xCCu || b == 0xCDu || (b >= 0xD2u && b <= 0xDFu)) && (i + 1u) < len) {
                return true;
            }
            // 3-byte UTF-8:
            //   U+1100..U+11FF Hangul Jamo       -> E1 84 80 .. E1 87 BF
            //   U+1AB0..U+1DFF Combining Ext/Sup -> E1 AA .. E1 B7
            //   U+093C..U+0F84 Indic/Tibetan     -> E0 A4 .. E0 BE
            //   U+20D0..U+20FF Symbol Combining  -> E2 83 90 .. E2 83 BF
            //   U+3099..U+309A Kana Dakuten      -> E3 82 99 / E3 82 9A
            //   U+FE20..U+FE2F Half Marks        -> EF B8 A0 .. EF B8 AF
            if (b == 0xE1u && (i + 2u) < len) {
                const uint8_t b1 = data[i + 1u];
                if ((b1 >= 0x84u && b1 <= 0x87u) || (b1 >= 0xAAu && b1 <= 0xB7u)) {
                    return true;
                }
            } else if (b == 0xE3u && (i + 2u) < len) {
                if (data[i + 1u] == 0x82u && (data[i + 2u] == 0x99u || data[i + 2u] == 0x9Au)) {
                    return true;
                }
            } else if (b == 0xE0u && (i + 2u) < len) {
                const uint8_t b1 = data[i + 1u];
                if (b1 >= 0xA4u && b1 <= 0xBEu) {
                    return true;
                }
            } else if (b == 0xE2u && (i + 2u) < len && data[i + 1u] == 0x83u) {
                return true;
            } else if (b == 0xEFu && (i + 2u) < len && data[i + 1u] == 0xB8u) {
                const uint8_t b2 = data[i + 2u];
                if (b2 >= 0xA0u && b2 <= 0xAFu) {
                    return true;
                }
            }
        } else if (b == 0x1Bu && (i + 4u) < len && data[i + 1u] == '[') {
            // Check for Win32 Input Mode CSI ending in '_' (e.g. "\x1B[0;0;4370;1;0;1_")
            size_t j = i + 2u;
            const size_t scanEnd = (i + 40u < len) ? (i + 40u) : len;
            while (j < scanEnd && ((data[j] >= '0' && data[j] <= '9') || data[j] == ';')) {
                ++j;
            }
            if (j < scanEnd && data[j] == '_') {
                // Parse 3rd semicolon-delimited field (UnicodeChar decimal)
                int semi = 0;
                uint32_t uc = 0u;
                for (size_t k = i + 2u; k < j; ++k) {
                    if (data[k] == ';') {
                        ++semi;
                        if (semi > 2) break;
                    } else if (semi == 2) {
                        uc = uc * 10u + static_cast<uint32_t>(data[k] - '0');
                        if (uc > 0x10FFFFu) break;
                    }
                }
                if (semi >= 2 && uc <= 0xFFFFu && IsPotentialNfdTriggerCodeUnit(static_cast<uint16_t>(uc))) {
                    return true;
                }
            }
        }
    }
    return false;
}

namespace detail {

struct Win32InputCharEvt {
    size_t   rawStart  = 0u;
    size_t   rawLen    = 0u;
    wchar_t  ch        = 0;
    bool     hasKeyUp  = false;
};

inline bool ParseWin32InputCsi(
    const uint8_t* data,
    size_t seqStart,
    size_t seqLen,
    uint32_t& outVk,
    uint32_t& outSc,
    uint32_t& outUc,
    uint32_t& outKd,
    uint32_t& outCs,
    uint32_t& outRc) noexcept
{
    // Format: "\x1B[vk;sc;uc;kd;cs;rc_" (omitted fields default to 0, rc defaults to 1)
    if (seqLen < 4u || data[seqStart] != 0x1Bu || data[seqStart + 1u] != '[' ||
        data[seqStart + seqLen - 1u] != '_') {
        return false;
    }
    uint32_t vals[6] = { 0u, 0u, 0u, 0u, 0u, 1u };
    bool hasVal[6] = {};
    int idx = 0;
    for (size_t k = seqStart + 2u; k + 1u < seqStart + seqLen; ++k) {
        const uint8_t c = data[k];
        if (c == ';') {
            ++idx;
            if (idx >= 6) return false;
        } else if (c >= '0' && c <= '9') {
            if (!hasVal[idx]) {
                vals[idx] = 0u;
                hasVal[idx] = true;
            }
            if (vals[idx] > 1000000u) return false;
            vals[idx] = vals[idx] * 10u + static_cast<uint32_t>(c - '0');
        } else {
            return false;
        }
    }
    outVk = vals[0];
    outSc = vals[1];
    outUc = vals[2];
    outKd = vals[3];
    outCs = vals[4];
    outRc = hasVal[5] ? vals[5] : 1u;
    return true;
}

inline size_t ScanEscapeSequenceLen(const uint8_t* data, size_t len, size_t pos) noexcept {
    if (pos >= len || data[pos] != 0x1Bu) return 0u;
    if (pos + 1u >= len) return 1u;
    const uint8_t next = data[pos + 1u];
    if (next == '[') {
        // CSI: ESC [ (0x30..0x3F)* (0x20..0x2F)* (0x40..0x7E)
        size_t j = pos + 2u;
        while (j < len && data[j] >= 0x30u && data[j] <= 0x3Fu) ++j;
        while (j < len && data[j] >= 0x20u && data[j] <= 0x2Fu) ++j;
        if (j < len && data[j] >= 0x40u && data[j] <= 0x7Eu) {
            return (j - pos) + 1u;
        }
        return j - pos;
    }
    if (next == ']') {
        // OSC: ESC ] ... (BEL | ESC \)
        size_t j = pos + 2u;
        while (j < len) {
            if (data[j] == 0x07u) return (j - pos) + 1u;
            if (data[j] == 0x1Bu && (j + 1u) < len && data[j + 1u] == '\\') return (j - pos) + 2u;
            ++j;
        }
        return len - pos;
    }
    if (next == 'O') {
        // SS3: ESC O <final>
        return ((pos + 2u) < len) ? 3u : (len - pos);
    }
    return 2u;
}

inline bool AppendNormalizedUtf8Span(
    const uint8_t* span,
    size_t spanLen,
    std::vector<uint8_t>& out)
{
    if (!span || spanLen == 0u) return false;
    bool hasNonAscii = false;
    for (size_t i = 0u; i < spanLen; ++i) {
        if (span[i] >= 0x80u) { hasNonAscii = true; break; }
    }
    if (!hasNonAscii) {
        out.insert(out.end(), span, span + spanLen);
        return false;
    }

    const int wLen = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS,
        reinterpret_cast<LPCCH>(span), static_cast<int>(spanLen),
        nullptr, 0);
    if (wLen <= 0) {
        out.insert(out.end(), span, span + spanLen);
        return false;
    }
    std::wstring wide(static_cast<size_t>(wLen), L'\0');
    if (MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS,
            reinterpret_cast<LPCCH>(span), static_cast<int>(spanLen),
            wide.data(), wLen) != wLen) {
        out.insert(out.end(), span, span + spanLen);
        return false;
    }
    if (!MightContainNfdSequence(wide.data(), wide.size())) {
        out.insert(out.end(), span, span + spanLen);
        return false;
    }
    NfdComposeResult res{};
    if (!ComposeNfdToNfcWithClusters(wide.data(), wide.size(), res) || !res.changed || res.nfcText.empty()) {
        out.insert(out.end(), span, span + spanLen);
        return false;
    }
    const int utf8Len = WideCharToMultiByte(
        CP_UTF8, 0,
        res.nfcText.data(), static_cast<int>(res.nfcText.size()),
        nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) {
        out.insert(out.end(), span, span + spanLen);
        return false;
    }
    const size_t base = out.size();
    out.resize(base + static_cast<size_t>(utf8Len));
    WideCharToMultiByte(
        CP_UTF8, 0,
        res.nfcText.data(), static_cast<int>(res.nfcText.size()),
        reinterpret_cast<LPSTR>(out.data() + base), utf8Len, nullptr, nullptr);
    return true;
}

inline bool FlushWin32InputRun(
    const uint8_t* rawData,
    std::vector<Win32InputCharEvt>& run,
    std::vector<uint8_t>& out)
{
    if (run.empty()) return false;
    std::wstring wide;
    wide.reserve(run.size());
    bool anyKeyUp = false;
    for (const auto& ev : run) {
        wide.push_back(ev.ch);
        if (ev.hasKeyUp) anyKeyUp = true;
    }
    bool changed = false;
    if (MightContainNfdSequence(wide.data(), wide.size())) {
        NfdComposeResult res{};
        if (ComposeNfdToNfcWithClusters(wide.data(), wide.size(), res) && res.changed && !res.nfcText.empty()) {
            char seqBuf[64]{};
            for (wchar_t ch : res.nfcText) {
                const unsigned uc = static_cast<unsigned>(static_cast<uint16_t>(ch));
                const int n1 = std::snprintf(seqBuf, sizeof(seqBuf), "\x1B[0;0;%u;1;0;1_", uc);
                if (n1 > 0) {
                    out.insert(out.end(), reinterpret_cast<const uint8_t*>(seqBuf),
                               reinterpret_cast<const uint8_t*>(seqBuf) + n1);
                }
                if (anyKeyUp) {
                    const int n2 = std::snprintf(seqBuf, sizeof(seqBuf), "\x1B[0;0;%u;0;0;1_", uc);
                    if (n2 > 0) {
                        out.insert(out.end(), reinterpret_cast<const uint8_t*>(seqBuf),
                                   reinterpret_cast<const uint8_t*>(seqBuf) + n2);
                    }
                }
            }
            changed = true;
        }
    }
    if (!changed) {
        for (const auto& ev : run) {
            out.insert(out.end(), rawData + ev.rawStart, rawData + ev.rawStart + ev.rawLen);
        }
    }
    run.clear();
    return changed;
}

} // namespace detail

// Normalizes NFD sequences inside a Windows Terminal ConPTY input buffer (plain UTF-8,
// bracketed paste `\x1B[200~...\x1B[201~`, and Win32 Input Mode `\x1B[0;0;uc;kd;0;1_`)
// to NFC while preserving all ANSI/VT control sequences byte-for-byte.
// Returns true iff at least one NFD cluster was normalized (`out` holds the normalized bytes).
inline bool NormalizeTerminalConptyInputNfd(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out)
{
    out.clear();
    if (!data || len < 2u || !MightContainUtf8OrWin32InputNfd(data, len)) {
        return false;
    }

    out.reserve(len);
    std::vector<detail::Win32InputCharEvt> w32Run;
    bool anyChanged = false;
    size_t i = 0u;

    while (i < len) {
        if (data[i] == 0x1Bu) {
            const size_t escLen = detail::ScanEscapeSequenceLen(data, len, i);
            uint32_t vk = 0, sc = 0, uc = 0, kd = 0, cs = 0, rc = 1;
            if (escLen >= 4u && data[i + escLen - 1u] == '_' &&
                detail::ParseWin32InputCsi(data, i, escLen, vk, sc, uc, kd, cs, rc) &&
                vk == 0u && sc == 0u && uc >= 0x20u && uc <= 0xFFFFu && cs == 0u && rc == 1u &&
                (kd == 1u || kd == 0u))
            {
                if (kd == 1u) {
                    detail::Win32InputCharEvt evt{};
                    evt.rawStart = i;
                    evt.rawLen   = escLen;
                    evt.ch       = static_cast<wchar_t>(uc);
                    evt.hasKeyUp = false;
                    // Pair immediately following matching keyup if present
                    const size_t nextPos = i + escLen;
                    if (nextPos < len && data[nextPos] == 0x1Bu) {
                        const size_t nextLen = detail::ScanEscapeSequenceLen(data, len, nextPos);
                        uint32_t vk2 = 0, sc2 = 0, uc2 = 0, kd2 = 0, cs2 = 0, rc2 = 1;
                        if (nextLen >= 4u && data[nextPos + nextLen - 1u] == '_' &&
                            detail::ParseWin32InputCsi(data, nextPos, nextLen, vk2, sc2, uc2, kd2, cs2, rc2) &&
                            vk2 == 0u && sc2 == 0u && uc2 == uc && kd2 == 0u && cs2 == 0u && rc2 == 1u)
                        {
                            evt.rawLen  += nextLen;
                            evt.hasKeyUp = true;
                        }
                    }
                    w32Run.push_back(evt);
                    i += evt.rawLen;
                    continue;
                }
            }
            if (!w32Run.empty()) {
                if (detail::FlushWin32InputRun(data, w32Run, out)) anyChanged = true;
            }
            out.insert(out.end(), data + i, data + i + escLen);
            i += escLen;
            continue;
        }

        if (!w32Run.empty()) {
            if (detail::FlushWin32InputRun(data, w32Run, out)) anyChanged = true;
        }

        const size_t textStart = i;
        while (i < len && data[i] != 0x1Bu) {
            ++i;
        }
        if (detail::AppendNormalizedUtf8Span(data + textStart, i - textStart, out)) {
            anyChanged = true;
        }
    }

    if (!w32Run.empty()) {
        if (detail::FlushWin32InputRun(data, w32Run, out)) anyChanged = true;
    }
    if (!anyChanged) {
        out.clear();
    }
    return anyChanged;
}

} // namespace saeot
