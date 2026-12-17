#include "gdi_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_symbols_font.h"
#include "../engine/macos_color_emoji.h"

#include <usp10.h>
#include "saeot_hook_api.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace saeot::hook {

using FnExtTextOutW  = BOOL(WINAPI*)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*);
using FnExtTextOutA  = BOOL(WINAPI*)(HDC, int, int, UINT, const RECT*, LPCSTR, UINT, const INT*);
using FnTextOutW     = BOOL(WINAPI*)(HDC, int, int, LPCWSTR, int);
using FnTextOutA     = BOOL(WINAPI*)(HDC, int, int, LPCSTR, int);
using FnPolyTextOutW = BOOL(WINAPI*)(HDC, const POLYTEXTW*, int);
using FnScriptTextOut = HRESULT(WINAPI*)(
    const HDC, SCRIPT_CACHE*, int, int, UINT, const RECT*, const SCRIPT_ANALYSIS*,
    const WCHAR*, int, const WORD*, int, const int*, const int*, const GOFFSET*);
using FnScriptShape = HRESULT(WINAPI*)(
    HDC, SCRIPT_CACHE*, const WCHAR*, int, int, SCRIPT_ANALYSIS*,
    WORD*, WORD*, SCRIPT_VISATTR*, int*);
using FnScriptShapeOpenType = HRESULT(WINAPI*)(
    HDC, SCRIPT_CACHE*, SCRIPT_ANALYSIS*, OPENTYPE_TAG, OPENTYPE_TAG,
    int*, TEXTRANGE_PROPERTIES**, int, const WCHAR*, int, int,
    WORD*, SCRIPT_CHARPROP*, WORD*, SCRIPT_GLYPHPROP*, int*);
using FnScriptPlace = HRESULT(WINAPI*)(
    HDC, SCRIPT_CACHE*, const WORD*, int, const SCRIPT_VISATTR*, SCRIPT_ANALYSIS*,
    int*, GOFFSET*, ABC*);
using FnScriptPlaceOpenType = HRESULT(WINAPI*)(
    HDC, SCRIPT_CACHE*, SCRIPT_ANALYSIS*, OPENTYPE_TAG, OPENTYPE_TAG,
    int*, TEXTRANGE_PROPERTIES**, int, const WCHAR*, WORD*, SCRIPT_CHARPROP*, int,
    const WORD*, const SCRIPT_GLYPHPROP*, int, int*, GOFFSET*, ABC*);
using FnScriptFreeCache = HRESULT(WINAPI*)(SCRIPT_CACHE*);
using FnGetGlyphOutlineW = DWORD(WINAPI*)(HDC, UINT, UINT, LPGLYPHMETRICS, DWORD, LPVOID, CONST MAT2*);
using FnGetGlyphOutlineA = DWORD(WINAPI*)(HDC, UINT, UINT, LPGLYPHMETRICS, DWORD, LPVOID, CONST MAT2*);
using FnGetFontData      = DWORD(WINAPI*)(HDC, DWORD, DWORD, PVOID, DWORD);

static FnExtTextOutW         g_origExtTextOutW_Full      = nullptr;
static FnExtTextOutA         g_origExtTextOutA_Full      = nullptr;
static FnExtTextOutW         g_origExtTextOutW_Gdi       = nullptr;
static FnExtTextOutA         g_origExtTextOutA_Gdi       = nullptr;
static FnTextOutW            g_origTextOutW_Full         = nullptr;
static FnTextOutA            g_origTextOutA_Full         = nullptr;
static FnTextOutW            g_origTextOutW_Gdi          = nullptr;
static FnTextOutA            g_origTextOutA_Gdi          = nullptr;
static FnPolyTextOutW        g_origPolyTextOutW_Full     = nullptr;
static FnPolyTextOutW        g_origPolyTextOutW_Gdi      = nullptr;
static FnScriptTextOut       g_origScriptTextOut         = nullptr;
static FnScriptShape         g_origScriptShape           = nullptr;
static FnScriptShapeOpenType g_origScriptShapeOpenType   = nullptr;
static FnScriptPlace         g_origScriptPlace           = nullptr;
static FnScriptPlaceOpenType g_origScriptPlaceOpenType   = nullptr;
static FnScriptFreeCache     g_origScriptFreeCache       = nullptr;
static FnGetGlyphOutlineW    g_origGetGlyphOutlineW_Full = nullptr;
static FnGetGlyphOutlineA    g_origGetGlyphOutlineA_Full = nullptr;
static FnGetGlyphOutlineW    g_origGetGlyphOutlineW_Gdi  = nullptr;
static FnGetGlyphOutlineA    g_origGetGlyphOutlineA_Gdi  = nullptr;
static FnGetFontData         g_origGetFontData_Full      = nullptr;
static FnGetFontData         g_origGetFontData_Gdi       = nullptr;

static void* g_targetExtTextOutW_Full      = nullptr;
static void* g_targetExtTextOutA_Full      = nullptr;
static void* g_targetExtTextOutW_Gdi       = nullptr;
static void* g_targetExtTextOutA_Gdi       = nullptr;
static void* g_targetTextOutW_Full         = nullptr;
static void* g_targetTextOutA_Full         = nullptr;
static void* g_targetTextOutW_Gdi          = nullptr;
static void* g_targetTextOutA_Gdi          = nullptr;
static void* g_targetPolyTextOutW_Full     = nullptr;
static void* g_targetPolyTextOutW_Gdi      = nullptr;
static void* g_targetScriptTextOut         = nullptr;
static void* g_targetScriptShape           = nullptr;
static void* g_targetScriptShapeOpenType   = nullptr;
static void* g_targetScriptPlace           = nullptr;
static void* g_targetScriptPlaceOpenType   = nullptr;
static void* g_targetScriptFreeCache       = nullptr;
static void* g_targetGetGlyphOutlineW_Full = nullptr;
static void* g_targetGetGlyphOutlineA_Full = nullptr;
static void* g_targetGetGlyphOutlineW_Gdi  = nullptr;
static void* g_targetGetGlyphOutlineA_Gdi  = nullptr;
static void* g_targetGetFontData_Full      = nullptr;
static void* g_targetGetFontData_Gdi       = nullptr;

// Lock-free reusable 32-bit top-down DIBSection scratch pool (ZERO implicit PE .tls / gs:[0x58]!)
struct ThreadDibScratch {
    HDC      memDC  = nullptr;
    HBITMAP  bmp    = nullptr;
    HGDIOBJ  oldBmp = nullptr;
    uint8_t* bits   = nullptr;
    int32_t  width  = 0;
    int32_t  height = 0;

    ~ThreadDibScratch() {
        Release();
    }

    void Release() {
        if (memDC && oldBmp) {
            SelectObject(memDC, oldBmp);
            oldBmp = nullptr;
        }
        if (bmp) {
            DeleteObject(bmp);
            bmp = nullptr;
        }
        if (memDC) {
            DeleteDC(memDC);
            memDC = nullptr;
        }
        bits = nullptr;
        width = height = 0;
    }

    bool EnsureSize(int32_t reqW, int32_t reqH) {
        if (reqW <= 0 || reqH <= 0 || reqW > 16384 || reqH > 2048) return false;
        if (static_cast<int64_t>(reqW) * static_cast<int64_t>(reqH) > 16LL * 1024LL * 1024LL) return false;
        if (memDC && bmp && bits && reqW <= width && reqH <= height) {
            return true;
        }

        int32_t allocW = std::max(reqW, std::max(width, 256));
        int32_t allocH = std::max(reqH, std::max(height, 64));
        allocW = std::min<int32_t>(16384, (allocW + 63) & ~63);
        allocH = std::min<int32_t>(2048,  (allocH + 15) & ~15);
        // If growing only one axis would exceed the 16M-pixel cap due to a previous tall/wide draw,
        // tighten the non-requested axis back down to reqW/reqH!
        if (static_cast<int64_t>(allocW) * static_cast<int64_t>(allocH) > 16LL * 1024LL * 1024LL) {
            allocW = std::min<int32_t>(16384, (reqW + 63) & ~63);
            allocH = std::min<int32_t>(2048,  (reqH + 15) & ~15);
        }

        Release();

        memDC = CreateCompatibleDC(nullptr);
        if (!memDC) return false;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = allocW;
        bmi.bmiHeader.biHeight      = -allocH; // Top-down DIB
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* rawBits = nullptr;
        bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
        if (!bmp || !rawBits) {
            Release();
            return false;
        }

        oldBmp = SelectObject(memDC, bmp);
        bits   = static_cast<uint8_t*>(rawBits);
        width  = allocW;
        height = allocH;
        return true;
    }
};

struct PooledDibScratchSlot {
    std::atomic<bool> inUse{false};
    ThreadDibScratch  scratch;
};

static constexpr size_t kDibScratchPoolSize = 4;
static PooledDibScratchSlot g_dibScratchPool[kDibScratchPoolSize];

struct ScopedDibScratch {
    int slotIdx = -1;
    ThreadDibScratch fallback;
    ThreadDibScratch* ptr = nullptr;

    ScopedDibScratch() noexcept {
        for (size_t i = 0; i < kDibScratchPoolSize; ++i) {
            bool expected = false;
            if (g_dibScratchPool[i].inUse.compare_exchange_strong(expected, true, std::memory_order_acquire)) {
                slotIdx = static_cast<int>(i);
                ptr = &g_dibScratchPool[i].scratch;
                return;
            }
        }
        ptr = &fallback;
    }
    ~ScopedDibScratch() {
        if (slotIdx >= 0) {
            auto& sc = g_dibScratchPool[slotIdx].scratch;
            // Release transient giant 5K/6K/8K buffers (> 8 MB) so pooled slots stay lightweight
            if (static_cast<int64_t>(sc.width) * static_cast<int64_t>(sc.height) > 2LL * 1024LL * 1024LL) {
                sc.Release();
            }
            g_dibScratchPool[slotIdx].inUse.store(false, std::memory_order_release);
        }
    }
    ThreadDibScratch& Get() noexcept { return *ptr; }
};

static void ReleaseDibScratchPool() {
    for (size_t i = 0; i < kDibScratchPoolSize; ++i) {
        bool expected = false;
        if (g_dibScratchPool[i].inUse.compare_exchange_strong(expected, true, std::memory_order_acquire)) {
            g_dibScratchPool[i].scratch.Release();
            g_dibScratchPool[i].inUse.store(false, std::memory_order_release);
        }
    }
}

// Maps HFONT -> cached FreeType faceKey + metadata to avoid calling GetFontData on every draw call
struct CachedGdiFontInfo {
    uint64_t faceKey = 0;
    uint64_t lfHash = 0;
    float    ppem = 0.0f;
    float    ppemX = 0.0f;
    LONG     lfWidth = 0;
    LONG     lfWeight = 0;
    BYTE     lfItalic = 0;
    BYTE     charset = DEFAULT_CHARSET;
    uint32_t synthFlags = 0;
    bool     isSymbolCharset = false;
    bool     isRasterFont = false;
    bool     isSaeotSymbolsFace = false;
    bool     isSegoeUiSymbol = false;
    bool     isKbdFallbackFont = false;
    bool     isIconFont = false;
    bool     supported = false;
};

// ============================================================================
// Uniscribe Sentinel Glyph Codec for Cross-OS Saeot Symbols
// Win32 System UIs (DrawTextW, DrawThemeTextEx, Explorer, ComCtl32, Menus,
// MessageBox, RichEdit, WinForms) shape text via Uniscribe ScriptShape* ->
// ScriptPlace* -> ScriptTextOut -> ExtTextOutW(ETO_GLYPH_INDEX). Because GDI
// reads stock C:\Windows\Fonts directly (without HKLM\FontLink modification),
// missing PUA/Apple/Nintendo/Linux symbols become GID=0 (.notdef) BEFORE draw!
// Encoding missing/ugly-fallback Saeot Symbols as deterministic sentinel GIDs
// [0xFD00..0xFDFD] (+ 0xFDFE zero-width surrogate tail) carries exact symbol
// identity & advance widths seamlessly across ScriptShape -> ScriptPlace ->
// ScriptTextOut/ExtTextOutW, while sanitizing back to 0 if saeot is disabled!
// ============================================================================
static constexpr uint16_t kSaeotSentinelBase = 0xFD00u;
static constexpr uint16_t kSaeotSentinelMax  = 0xFDFDu;
static constexpr uint16_t kSaeotSentinelZero = 0xFDFEu;

struct SaeotSentinelCodec {
    std::vector<uint32_t> codepoints;
    std::unordered_map<uint32_t, uint16_t> cpToSentinel;

    SaeotSentinelCodec() {
        codepoints = GetAllSaeotSymbolCodepoints();
        const size_t limit = std::min<size_t>(codepoints.size(), static_cast<size_t>(kSaeotSentinelMax - kSaeotSentinelBase + 1u));
        codepoints.resize(limit);
        cpToSentinel.reserve(limit * 2u);
        for (size_t i = 0; i < limit; ++i) {
            cpToSentinel.emplace(codepoints[i], static_cast<uint16_t>(kSaeotSentinelBase + i));
        }
    }
};

static const SaeotSentinelCodec& GetSaeotSentinelCodec() {
    static const SaeotSentinelCodec s_codec;
    return s_codec;
}

static inline bool IsSaeotSentinelGlyph(uint32_t gidx) noexcept {
    return gidx >= kSaeotSentinelBase && gidx <= kSaeotSentinelZero;
}

static inline uint16_t EncodeSaeotSentinelGlyph(uint32_t cp) {
    const auto& codec = GetSaeotSentinelCodec();
    auto it = codec.cpToSentinel.find(cp);
    return (it != codec.cpToSentinel.end()) ? it->second : 0u;
}

static inline uint32_t DecodeSaeotSentinelGlyph(uint32_t gidx) noexcept {
    if (gidx < kSaeotSentinelBase || gidx > kSaeotSentinelMax) return 0u;
    const auto& codec = GetSaeotSentinelCodec();
    const size_t idx = static_cast<size_t>(gidx - kSaeotSentinelBase);
    return (idx < codec.codepoints.size()) ? codec.codepoints[idx] : 0u;
}

static inline bool HasAnySaeotSentinel(const WORD* glyphs, int count) noexcept {
    if (!glyphs || count <= 0) return false;
    for (int i = 0; i < count; ++i) {
        if (IsSaeotSentinelGlyph(glyphs[i])) return true;
    }
    return false;
}

struct CachedScriptFontMeta {
    CachedGdiFontInfo fontInfo{};
    float             scaleX   = 1.0f;
    float             effPpemX = 0.0f;
    float             effPpemY = 0.0f;
};

static std::mutex g_gdiFontCacheMutex;
static std::unordered_map<HFONT, CachedGdiFontInfo> g_gdiFontCache;
static std::unordered_map<uint64_t, uint64_t> g_gdiFaceKeyByMeta;
static std::unordered_map<SCRIPT_CACHE, CachedScriptFontMeta> g_scriptCacheFontMeta;

static bool ResolveGdiFont(HDC hdc, CachedGdiFontInfo& outInfo, TEXTMETRICW& outTm) {
    HFONT hFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    if (!hFont) return false;

    if (!GetTextMetricsW(hdc, &outTm)) return false;

    LOGFONTW lf{};
    if (GetObjectW(hFont, sizeof(LOGFONTW), &lf) != sizeof(LOGFONTW)) return false;

    // Skip rotated text and vertical '@' CJK fonts.
    // SYMBOL_CHARSET TrueType fonts (Webdings/Wingdings/Symbol/Marlett) ARE supported via FT_ENCODING_MS_SYMBOL.
    // Legacy bitmap/raster fonts (e.g. conhost.exe 'Raster Fonts' / Terminal / Fixedsys / System) are flagged
    // isRasterFont=true so pure ASCII keeps 100% native GDI bitmap pixels while non-ASCII (Korean/CJK/Emoji)
    // seamlessly composites via FreeType multi-script fallback instead of broken OEM default '`' glyphs!
    if (lf.lfEscapement != 0 || lf.lfOrientation != 0) return false;
    if (lf.lfFaceName[0] == L'@') return false;
    const bool isRasterFont =
        ((outTm.tmPitchAndFamily & TMPF_TRUETYPE) == 0 && (outTm.tmPitchAndFamily & TMPF_VECTOR) == 0);

    // Compute exact ppem from tmHeight - tmInternalLeading (which matches GDI EM height in device pixels)
    float ppem = static_cast<float>(outTm.tmHeight - outTm.tmInternalLeading);
    if (ppem <= 0.0f) {
        ppem = static_cast<float>(std::abs(lf.lfHeight));
    }

    // Validate face name + width + weight + italic + charset + raster flag to guard against HFONT handle recycling!
    uint64_t lfHash = ComputeFontKeyHash(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE) * sizeof(wchar_t),
        static_cast<uint64_t>(lf.lfWeight) ^ (static_cast<uint64_t>(lf.lfItalic) << 32) ^
        (static_cast<uint64_t>(lf.lfCharSet) << 40) ^ (isRasterFont ? (1ULL << 48) : 0ULL));

    {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        auto it = g_gdiFontCache.find(hFont);
        if (it != g_gdiFontCache.end() &&
            it->second.lfHash == lfHash &&
            it->second.lfWidth == lf.lfWidth &&
            it->second.lfWeight == lf.lfWeight &&
            it->second.lfItalic == lf.lfItalic &&
            it->second.isRasterFont == isRasterFont &&
            std::fabs(it->second.ppem - ppem) < 0.01f) {
            if (!it->second.supported || it->second.isRasterFont || GetGlobalEngine().HasFace(it->second.faceKey)) {
                outInfo = it->second;
                return outInfo.supported;
            }
        }
    }

    CachedGdiFontInfo info{};
    info.ppem = ppem;
    info.ppemX = ppem;
    info.lfHash = lfHash;
    info.lfWidth = lf.lfWidth;
    info.lfWeight = lf.lfWeight;
    info.lfItalic = lf.lfItalic;
    info.charset = (lf.lfCharSet != DEFAULT_CHARSET && lf.lfCharSet != ANSI_CHARSET && lf.lfCharSet != OEM_CHARSET)
        ? lf.lfCharSet
        : ((outTm.tmCharSet != OEM_CHARSET) ? outTm.tmCharSet : DEFAULT_CHARSET);
    info.isSymbolCharset = (lf.lfCharSet == SYMBOL_CHARSET || outTm.tmCharSet == SYMBOL_CHARSET);
    info.isRasterFont = isRasterFont;
    info.supported = false;

    const bool wantBold   = (lf.lfWeight >= FW_SEMIBOLD);
    const bool wantItalic = (lf.lfItalic != 0);

    if (isRasterFont) {
        if (!info.isSymbolCharset && ppem >= 4.0f) {
            info.supported = true;
            if (wantBold && outTm.tmWeight < FW_SEMIBOLD) {
                info.synthFlags |= kSynthBold;
            }
            if (wantItalic && outTm.tmItalic == 0) {
                info.synthFlags |= kSynthOblique;
            }
        }
        {
            std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
            if (g_gdiFontCache.size() > 512) {
                g_gdiFontCache.clear();
            }
            g_gdiFontCache[hFont] = info;
        }
        outInfo = info;
        return outInfo.supported;
    }

    // Use GetTextFaceW to obtain the actual realized physical typeface name whenever Windows GDI
    // performs font substitution (e.g. "MS Shell Dlg 2" -> "Tahoma", "MS Sans Serif" + HANGEUL_CHARSET -> "Gulim").
    wchar_t realizedFace[LF_FACESIZE]{};
    const wchar_t* effectiveFaceName = lf.lfFaceName;
    if (GetTextFaceW(hdc, LF_FACESIZE, realizedFace) > 0 && realizedFace[0] != L'\0') {
        if (realizedFace[0] == L'@') return false;
        effectiveFaceName = realizedFace;
    }
    info.isSaeotSymbolsFace = (_wcsicmp(effectiveFaceName, kSaeotSymbolsFamilyName) == 0);
    info.isSegoeUiSymbol = (_wcsicmp(effectiveFaceName, L"Segoe UI Symbol") == 0);
    info.isKbdFallbackFont =
        info.isSegoeUiSymbol ||
        (_wcsicmp(effectiveFaceName, L"Segoe UI Emoji") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Cambria Math") == 0) ||
        (_wcsicmp(effectiveFaceName, L"MS Gothic") == 0) ||
        (_wcsicmp(effectiveFaceName, L"MS UI Gothic") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Yu Gothic") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Yu Gothic UI") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Lucida Sans Unicode") == 0);
    info.isIconFont =
        info.isSymbolCharset ||
        (_wcsicmp(effectiveFaceName, L"Segoe Fluent Icons") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Segoe MDL2 Assets") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Segoe Boot Semilight") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Hololens MDL2 Assets") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Marlett") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Webdings") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Wingdings") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Wingdings 2") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Wingdings 3") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Symbol") == 0);

    // Read GDI's exact 54-byte 'head' table (~200ns, zero alloc) so TTC sub-faces (Gulim/Dotum/Batang)
    // and transient Uniscribe fallback HFONTs (e.g. Segoe UI Emoji 12.9MB / Malgun Gothic 11MB in conhost.exe)
    // match 100% deterministically without re-copying multi-megabyte font binaries!
    constexpr DWORD kTagHead = 0x64616568u; // 'head' in little-endian GDI tag format
    uint8_t gdiHead[54]{};
    const bool hasGdiHead = (GetFontData(hdc, kTagHead, 0, gdiHead, sizeof(gdiHead)) == sizeof(gdiHead));

    const LONG effWeight = (outTm.tmWeight > 0) ? outTm.tmWeight : lf.lfWeight;
    uint64_t metaSalt = ComputeFontKeyHash(effectiveFaceName, wcslen(effectiveFaceName) * sizeof(wchar_t),
        (wantBold ? 1ULL : 0ULL) | (wantItalic ? 2ULL : 0ULL) | (static_cast<uint64_t>(effWeight) << 16));
    if (hasGdiHead) {
        metaSalt = ComputeFontKeyHash(gdiHead, sizeof(gdiHead), metaSalt);
    }

    auto& engine = GetGlobalEngine();
    uint64_t resolvedFaceKey = 0;

    // Fast path 1: Secondary cache hit by realized physical font metadata + 'head' table
    if (hasGdiHead) {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        auto mit = g_gdiFaceKeyByMeta.find(metaSalt);
        if (mit != g_gdiFaceKeyByMeta.end() && engine.HasFace(mit->second)) {
            resolvedFaceKey = mit->second;
        }
    }

    // Fast path 2: Zero-copy file mapping for Windows Segoe UI Emoji (12.9MB) selected by Uniscribe
    // in conhost.exe / legacy Win32 apps -> avoids 12.9MB private heap copy while keeping 100% exact glyph IDs!
    if (resolvedFaceKey == 0 && _wcsicmp(effectiveFaceName, L"Segoe UI Emoji") == 0) {
        const wchar_t* kSeguiEmjPath = L"C:\\Windows\\Fonts\\seguiemj.ttf";
        if (GetFileAttributesW(kSeguiEmjPath) != INVALID_FILE_ATTRIBUTES) {
            uint64_t key = ComputeFontKeyHash(kSeguiEmjPath, wcslen(kSeguiEmjPath) * sizeof(wchar_t), 0xE3011F00ULL);
            if (engine.RegisterOrGetFaceFromFile(key, kSeguiEmjPath, 0)) {
                resolvedFaceKey = key;
            }
        }
    }

    // Slow path: Extract font file binary from GDI. Try 'ttcf' (0x66637474) first for TrueType Collections (.ttc).
    if (resolvedFaceKey == 0) {
        constexpr DWORD kTagTtcf = 0x66637474u;
        DWORD tableTag = kTagTtcf;
        DWORD byteSize = GetFontData(hdc, tableTag, 0, nullptr, 0);
        if (byteSize == GDI_ERROR || byteSize < 16) {
            tableTag = 0;
            byteSize = GetFontData(hdc, 0, 0, nullptr, 0);
        }

        if (byteSize != GDI_ERROR && byteSize >= 16 && byteSize <= 64 * 1024 * 1024) {
            std::vector<uint8_t> fontBytes(byteSize);
            if (GetFontData(hdc, tableTag, 0, fontBytes.data(), byteSize) == byteSize) {
                uint64_t faceKey = ComputeFontKeyHash(fontBytes.data(), fontBytes.size(), metaSalt);
                int32_t faceIdx = (tableTag == kTagTtcf) ? -1 : 0;
                if (engine.RegisterOrGetFaceFromMemory(
                        faceKey, fontBytes.data(), fontBytes.size(), faceIdx,
                        effectiveFaceName, wantBold, wantItalic,
                        hasGdiHead ? gdiHead : nullptr)) {
                    // Apply OpenType Variable Font 'wght' axis when present (e.g. Cascadia Mono Light/Bold,
                    // Segoe UI Variable, Bahnschrift). Fast no-op on non-variable static fonts!
                    if (effWeight >= 100 && effWeight <= 1000) {
                        constexpr uint32_t kWghtTagBE =
                            (static_cast<uint32_t>('w') << 24) | (static_cast<uint32_t>('g') << 16) |
                            (static_cast<uint32_t>('h') << 8)  | static_cast<uint32_t>('t');
                        engine.ApplyVariableFontAxes(faceKey, { { kWghtTagBE, static_cast<float>(effWeight) } });
                    }
                    resolvedFaceKey = faceKey;
                } else {
                    LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_font_register_failed", L"ResolveGdiFont",
                        std::wstring(L"FreeType failed to parse GDI font bytes for face '") + effectiveFaceName +
                        L"' (size=" + std::to_wstring(byteSize) + L" bytes, ttc=" + (tableTag == kTagTtcf ? L"1" : L"0") + L")",
                        0, 0, 0, nullptr, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr, true);
                }
            }
        }
    }

    if (resolvedFaceKey != 0) {
        bool aspectOk = true;
        if (lf.lfWidth != 0) {
            float natAvg = engine.GetFaceNaturalAvgWidthPixels(resolvedFaceKey, ppem);
            float ratio = (natAvg > 0.5f) ? (static_cast<float>(std::abs(lf.lfWidth)) / natAvg) : 1.0f;
            if (ratio >= 0.40f && ratio <= 2.50f) {
                info.ppemX = ppem * ratio;
            } else {
                aspectOk = false;
            }
        }
        if (aspectOk) {
            info.faceKey = resolvedFaceKey;
            info.supported = true;
            if (wantBold && outTm.tmWeight < FW_SEMIBOLD) {
                info.synthFlags |= kSynthBold;
            }
            if (wantItalic && outTm.tmItalic == 0) {
                info.synthFlags |= kSynthOblique;
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        if (g_gdiFontCache.size() > 512) {
            g_gdiFontCache.clear();
        }
        g_gdiFontCache[hFont] = info;
        if (hasGdiHead && resolvedFaceKey != 0) {
            if (g_gdiFaceKeyByMeta.size() > 256) {
                g_gdiFaceKeyByMeta.clear();
            }
            g_gdiFaceKeyByMeta[metaSalt] = resolvedFaceKey;
        }
    }

    outInfo = info;
    return outInfo.supported;
}

// Unified GDI & Uniscribe macOS FreeType + Full-Color Emoji renderer.
// Supports both Unicode strings (TextOutW/ExtTextOutW/PolyTextOutW) and shaped glyph-index
// arrays with GOFFSET positioning (ScriptTextOut / DrawTextW / DrawThemeTextEx / Win32 controls).
static bool RenderGdiTextCore_Impl(
    HDC hdc,
    int x,
    int y,
    UINT options,
    const RECT* lprect,
    LPCWSTR lpString,
    UINT c,
    const INT* lpDx,
    const GOFFSET* pGoffset)
{
    if (!hdc) return false;

    // Only intercept display / memory bitmap DCs (never printers, metafiles, info DCs)
    DWORD objType = GetObjectType(hdc);
    if (objType != OBJ_DC && objType != OBJ_MEMDC) return false;
    if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY) return false;

    // Skip non-standard mapping modes; support GM_ADVANCED scaling, oblique shear, and subpixel translation
    // (critical for Qt QWindowsFontEngine::drawGDIGlyph at 125%/150%/200% DPI & scaled GDI canvases!).
    if (GetMapMode(hdc) != MM_TEXT) return false;
    XFORM worldXf{ 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
    bool hasWorldXform = false;
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    float shearM21 = 0.0f;
    float skewX = 0.0f;
    if (GetGraphicsMode(hdc) == GM_ADVANCED) {
        XFORM xf{};
        if (GetWorldTransform(hdc, &xf)) {
            const bool isIdentity =
                std::fabs(xf.eM11 - 1.0f) < 0.001f && std::fabs(xf.eM22 - 1.0f) < 0.001f &&
                std::fabs(xf.eM12) < 0.001f && std::fabs(xf.eM21) < 0.001f &&
                std::fabs(xf.eDx) < 0.001f && std::fabs(xf.eDy) < 0.001f;
            if (!isIdentity) {
                // Reject rotations (eM12 != 0), reflections/degenerate scales, or extreme shears
                if (std::fabs(xf.eM12) > 0.001f || xf.eM11 <= 0.001f || xf.eM22 <= 0.001f) {
                    return false;
                }
                const float relShear = -xf.eM21 / xf.eM22;
                if (std::fabs(relShear) > 0.65f) {
                    return false;
                }
                worldXf = xf;
                hasWorldXform = true;
                scaleX = xf.eM11;
                scaleY = xf.eM22;
                shearM21 = xf.eM21;
                skewX = (std::fabs(relShear) > 0.001f) ? relShear : 0.0f;
            }
        }
    }

    if (!lpString || c == 0 || c > 8192) return false;

    auto& state = GetHookState();
    state.SyncEngineConfig();
    SaeotConfig cfg = state.GetEffectiveConfig();

    CachedGdiFontInfo fontInfo{};
    TEXTMETRICW tm{};
    if (!ResolveGdiFont(hdc, fontInfo, tm)) return false;

    const bool isGlyphIndex = (options & ETO_GLYPH_INDEX) != 0;
    if (fontInfo.isRasterFont) {
        // Only engage hybrid FreeType fallback on Raster Fonts (e.g. conhost.exe 'Terminal')
        // when the run contains non-ASCII characters (>= 0x80) that OEM/ANSI .FON bitmap fonts
        // cannot represent; pure ASCII stays 100% native GDI with zero overhead!
        if (isGlyphIndex || hasWorldXform) return false;
        bool hasNonAscii = false;
        for (UINT i = 0; i < c; ++i) {
            if (lpString[i] >= 0x80u) {
                hasNonAscii = true;
                break;
            }
        }
        if (!hasNonAscii) return false;
    }

    const float effPpemX = fontInfo.ppemX * scaleX;
    const float effPpemY = fontInfo.ppem * scaleY;
    if (effPpemX < static_cast<float>(cfg.minPpem) || effPpemY < static_cast<float>(cfg.minPpem) ||
        effPpemX > static_cast<float>(cfg.maxPpem) || effPpemY > static_cast<float>(cfg.maxPpem)) {
        return false;
    }

    auto& engine = GetGlobalEngine();
    auto blender = engine.GetBlender();
    if (!blender) return false;

    UINT align = GetTextAlign(hdc);
    if (align & TA_UPDATECP) {
        POINT cp{};
        if (GetCurrentPositionEx(hdc, &cp)) {
            x = cp.x;
            y = cp.y;
        }
    }

    // Compute baseline in page space (applying GM_ADVANCED WorldTransform when present)
    float logBaselineY = static_cast<float>(y);
    UINT vAlign = align & (TA_TOP | TA_BOTTOM | TA_BASELINE);
    if (vAlign == TA_TOP) {
        logBaselineY = static_cast<float>(y + tm.tmAscent);
    } else if (vAlign == TA_BOTTOM) {
        logBaselineY = static_cast<float>(y - tm.tmDescent);
    }
    const float pageOriginX = hasWorldXform
        ? (static_cast<float>(x) * scaleX + logBaselineY * shearM21 + worldXf.eDx)
        : static_cast<float>(x);
    const float baselineY = hasWorldXform
        ? (logBaselineY * scaleY + worldXf.eDy)
        : logBaselineY;
    const float scaledAscent  = static_cast<float>(tm.tmAscent) * scaleY;
    const float scaledDescent = static_cast<float>(tm.tmDescent) * scaleY;
    const bool useSubpixelY = hasWorldXform &&
        (cfg.hintingMode == kHintingNone && cfg.renderMode != kRenderModeAliasedMono && cfg.subpixelPhases > 1u);

    const bool isPdy        = (options & ETO_PDY) != 0;
    const bool allowColor   = (cfg.enableColorEmoji != 0) && !fontInfo.isSymbolCharset;
    const bool faceIsColor  = !fontInfo.isRasterFont && engine.IsColorFont(fontInfo.faceKey);
    uint64_t emojiFallbackKey = 0;

    auto getSystemEmojiFace = [&]() -> uint64_t {
        if (emojiFallbackKey == 0) {
            emojiFallbackKey = engine.EnsureSystemEmojiFace();
        }
        return emojiFallbackKey;
    };

    COLORREF tc = GetTextColor(hdc);
    uint8_t fgR = GetRValue(tc);
    uint8_t fgG = GetGValue(tc);
    uint8_t fgB = GetBValue(tc);
    const float fgLuma = MacOSGammaBlender::ComputeLuma(fgR, fgG, fgB);

    // Detect single-glyph black-on-DIB alpha-mask rasterization (e.g. Qt QWindowsFontEngine::drawGDIGlyph):
    // Qt measures the glyph box via GetGlyphOutlineW(GGO_METRICS | GGO_GLYPH_INDEX), allocates a tight DIB
    // (with margin == 0 under Grayscale / ClearType OFF), draws 1 black glyph at TA_BASELINE with ETO_GLYPH_INDEX,
    // and converts RGB luminance to an 8-bit alpha mask. Never substitute a differently-sized color emoji font
    // into such a tight mask DIB or its strokes will clip and yellow/light colors will wash out to faint gray!
    bool isSingleGlyphAlphaMask = false;
    if (isGlyphIndex && c == 1 && !lpDx && !pGoffset && !lprect &&
        objType == OBJ_MEMDC && vAlign == TA_BASELINE &&
        GetBkMode(hdc) == TRANSPARENT && tc == RGB(0, 0, 0))
    {
        HBITMAP hMaskBmp = static_cast<HBITMAP>(GetCurrentObject(hdc, OBJ_BITMAP));
        DIBSECTION maskDs{};
        if (hMaskBmp && GetObjectW(hMaskBmp, sizeof(DIBSECTION), &maskDs) == sizeof(DIBSECTION) &&
            maskDs.dsBm.bmBits != nullptr && maskDs.dsBm.bmBitsPixel == 32) {
            const int32_t maxMaskW = std::max<int32_t>(64, static_cast<int32_t>(std::ceil(effPpemX * 4.0f)));
            const int32_t maxMaskH = std::max<int32_t>(64, static_cast<int32_t>(std::ceil(effPpemY * 4.0f)));
            if (maskDs.dsBm.bmWidth > 0 && maskDs.dsBm.bmWidth <= maxMaskW &&
                std::abs(maskDs.dsBmih.biHeight) > 0 && std::abs(maskDs.dsBmih.biHeight) <= maxMaskH) {
                isSingleGlyphAlphaMask = true;
            }
        }
    }

    struct PositionedGlyph {
        std::shared_ptr<const CachedGlyph> glyph;
        uint64_t activeFace = 0;
        uint32_t gidx = 0;
        uint32_t effSynth = 0;
        float posX = 0.0f;
        float posY = 0.0f;
    };

    struct RasterAsciiSpan {
        UINT  startIdx = 0;
        UINT  count    = 0;
        float posX     = 0.0f;
        float posY     = 0.0f;
    };

    std::vector<PositionedGlyph> glyphs;
    glyphs.reserve(c);
    std::vector<RasterAsciiSpan> asciiSpans;

    float penX = 0.0f;
    float penY = 0.0f;
    uint32_t prevGidx = 0;
    uint64_t prevFace = fontInfo.faceKey;

    for (UINT i = 0; i < c; ++i) {
        uint64_t activeFace = fontInfo.faceKey;
        uint32_t gidx = 0;
        bool consumedSurrogate = false;

        if (isGlyphIndex) {
            gidx = static_cast<uint32_t>(lpString[i]);

            // 1. Decode Saeot Symbols sentinels emitted by Hook_ScriptShape* (zero-width tail skips cleanly!)
            if (gidx == kSaeotSentinelZero) {
                if (lpDx) {
                    if (isPdy) {
                        penX += static_cast<float>(lpDx[i * 2]) * scaleX + static_cast<float>(lpDx[i * 2 + 1]) * shearM21;
                        penY += static_cast<float>(lpDx[i * 2 + 1]) * scaleY;
                    } else {
                        penX += static_cast<float>(lpDx[i]) * scaleX;
                    }
                }
                continue;
            }
            if (uint32_t sentinelCp = DecodeSaeotSentinelGlyph(gidx)) {
                uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
                if (symFace != 0) {
                    uint32_t symGidx = engine.GetGlyphIndex(symFace, sentinelCp);
                    if (symGidx != 0) {
                        activeFace = symFace;
                        gidx = symGidx;
                    } else {
                        gidx = 0;
                    }
                } else {
                    gidx = 0;
                }
            }

            // 2. CRITICAL LEGACY WIN32 UI FIX:
            // When DrawTextW / ScriptTextOut / ComCtl32 / User32 shapes emojis via Uniscribe,
            // Windows GDI FontLink often routes emojis to monochrome 'Segoe UI Symbol' or monochrome
            // glyphs in 'Segoe UI'/'Malgun Gothic'! Reverse-map emoji glyph indices and upgrade
            // them to full-color Apple Color Emoji / Windows 11 COLRv1 seguiemj.ttf!
            if (activeFace == fontInfo.faceKey && allowColor && !faceIsColor && !isSingleGlyphAlphaMask && gidx != 0) {
                uint32_t emojiCp = engine.LookupEmojiCodepointForGlyph(fontInfo.faceKey, gidx);
                if (emojiCp != 0) {
                    uint64_t emFace = getSystemEmojiFace();
                    if (emFace != 0) {
                        uint32_t emGidx = engine.GetGlyphIndex(emFace, emojiCp);
                        if (emGidx != 0 && engine.HasColorGlyph(emFace, emGidx)) {
                            activeFace = emFace;
                            gidx = emGidx;
                        }
                    }
                }
            }

            // 3. Upgrade pre-shaped Uniscribe/DrawTextW monochrome fallback glyphs:
            //    - Segoe UI Symbol: overlaps 60 Nintendo PUA + 28 Apple Keyboard codepoints -> upgrade ALL!
            //    - Cambria Math / MS Gothic / Yu Gothic / Segoe UI Emoji: upgrade the 28 Apple Keyboard symbols!
            if (activeFace == fontInfo.faceKey && (fontInfo.isSegoeUiSymbol || fontInfo.isKbdFallbackFont) &&
                !fontInfo.isIconFont && !fontInfo.isSaeotSymbolsFace && !isSingleGlyphAlphaMask && gidx != 0) {
                uint32_t symCp = fontInfo.isSegoeUiSymbol
                    ? engine.LookupSaeotSymbolCodepointForGlyph(fontInfo.faceKey, gidx)
                    : engine.LookupSaeotKeyboardCodepointForGlyph(fontInfo.faceKey, gidx);
                if (symCp != 0) {
                    uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
                    if (symFace != 0) {
                        uint32_t symGidx = engine.GetGlyphIndex(symFace, symCp);
                        if (symGidx != 0) {
                            activeFace = symFace;
                            gidx = symGidx;
                        }
                    }
                }
            }
        } else {
            uint32_t cp = static_cast<uint32_t>(lpString[i]);
            if (cp >= 0xD800 && cp <= 0xDBFF && (i + 1) < c) {
                uint32_t lo = static_cast<uint32_t>(lpString[i + 1]);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                    consumedSurrogate = true;
                }
            }

            if (IsIgnorableNonSpacingCodepoint(cp)) {
                if (lpDx) {
                    if (isPdy) {
                        penX += static_cast<float>(lpDx[i * 2]) * scaleX + static_cast<float>(lpDx[i * 2 + 1]) * shearM21;
                        penY += static_cast<float>(lpDx[i * 2 + 1]) * scaleY;
                        if (consumedSurrogate && (i + 1) < c) {
                            penX += static_cast<float>(lpDx[(i + 1) * 2]) * scaleX + static_cast<float>(lpDx[(i + 1) * 2 + 1]) * shearM21;
                            penY += static_cast<float>(lpDx[(i + 1) * 2 + 1]) * scaleY;
                        }
                    } else {
                        penX += static_cast<float>(lpDx[i]) * scaleX;
                        if (consumedSurrogate && (i + 1) < c) {
                            penX += static_cast<float>(lpDx[i + 1]) * scaleX;
                        }
                    }
                }
                if (consumedSurrogate) ++i;
                continue;
            }

            UINT nextIdx = consumedSurrogate ? (i + 2) : (i + 1);
            bool nextIsEmojiVS = (nextIdx < c && lpString[nextIdx] == 0xFE0F);
            bool nextIsTextVS  = (nextIdx < c && lpString[nextIdx] == 0xFE0E);

            if (fontInfo.isRasterFont) {
                if (cp < 0x80u && !nextIsEmojiVS) {
                    // Keep 7-bit ASCII in native GDI Raster Font spans (authentic Terminal / Fixedsys bitmap!)
                    if (!asciiSpans.empty() &&
                        asciiSpans.back().startIdx + asciiSpans.back().count == i &&
                        !isPdy && !pGoffset &&
                        std::fabs(asciiSpans.back().posY - penY) < 0.01f) {
                        asciiSpans.back().count += 1;
                    } else {
                        asciiSpans.push_back({ i, 1, penX, penY });
                    }
                    if (lpDx) {
                        if (isPdy) {
                            penX += static_cast<float>(lpDx[i * 2]);
                            penY += static_cast<float>(lpDx[i * 2 + 1]);
                        } else {
                            penX += static_cast<float>(lpDx[i]);
                        }
                    } else {
                        SIZE chSz{};
                        if (GetTextExtentPoint32W(hdc, &lpString[i], 1, &chSz) && chSz.cx > 0) {
                            penX += static_cast<float>(chSz.cx);
                        } else {
                            penX += static_cast<float>(std::max<LONG>(1, tm.tmAveCharWidth));
                        }
                    }
                    prevGidx = 0;
                    prevFace = 0;
                    continue;
                }

                // Non-ASCII character inside a Raster Font (Korean/Japanese/Chinese/Cyrillic/Greek/Latin-Ext/Box/Emoji/Symbols):
                // resolve Saeot Symbols (unless explicit U+FE0F emoji presentation), full-color emoji, or multi-script FreeType fallback!
                bool resolved = false;
                const SaeotSymbolCategory symCat = ClassifySaeotSymbol(cp);
                const bool preferSaeotSymbol = !nextIsEmojiVS && (symCat != SaeotSymbolCategory::None);
                if (preferSaeotSymbol) {
                    uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
                    if (symFace != 0) {
                        uint32_t symGidx = engine.GetGlyphIndex(symFace, cp);
                        if (symGidx != 0) {
                            activeFace = symFace;
                            gidx = symGidx;
                            resolved = true;
                        }
                    }
                }
                if (!resolved && allowColor && !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS)) {
                    uint64_t emFace = getSystemEmojiFace();
                    if (emFace != 0) {
                        uint32_t emGidx = engine.GetGlyphIndex(emFace, cp);
                        if (emGidx != 0) {
                            activeFace = emFace;
                            gidx = emGidx;
                            resolved = true;
                        }
                    }
                }
                if (!resolved) {
                    uint64_t fbFace = 0;
                    uint32_t fbGidx = 0;
                    if (engine.ResolveSystemFallbackGlyph(cp, fontInfo.charset, 0, fbFace, fbGidx)) {
                        activeFace = fbFace;
                        gidx = fbGidx;
                        resolved = true;
                    }
                }
                if (!resolved) {
                    // Unmapped non-ASCII whitespace/symbol: advance cleanly without falling back to garbage '`'
                    if (lpDx) {
                        if (isPdy) {
                            penX += static_cast<float>(lpDx[i * 2]);
                            penY += static_cast<float>(lpDx[i * 2 + 1]);
                            if (consumedSurrogate && (i + 1) < c) {
                                penX += static_cast<float>(lpDx[(i + 1) * 2]);
                                penY += static_cast<float>(lpDx[(i + 1) * 2 + 1]);
                            }
                        } else {
                            penX += static_cast<float>(lpDx[i]);
                            if (consumedSurrogate && (i + 1) < c) {
                                penX += static_cast<float>(lpDx[i + 1]);
                            }
                        }
                    } else {
                        penX += static_cast<float>(std::max<LONG>(1, tm.tmAveCharWidth));
                    }
                    if (consumedSurrogate) ++i;
                    prevGidx = 0;
                    prevFace = 0;
                    continue;
                }
            } else {
                gidx = engine.GetGlyphIndex(fontInfo.faceKey, cp);

                if (fontInfo.isSymbolCharset) {
                    // SYMBOL_CHARSET fonts (Webdings, Wingdings, Symbol, Marlett) map codepoints via MS_SYMBOL
                    // (0xF000+cp) or GDI's native symbol table (including CP1252 0x80..0x9F Unicode mappings).
                    // Never substitute emoji or CJK fonts into a Symbol font run!
                    if (gidx == 0 && !consumedSurrogate) {
                        WORD gdiGid = 0xFFFFu;
                        wchar_t wch = lpString[i];
                        if (GetGlyphIndicesW(hdc, &wch, 1, &gdiGid, GGI_MARK_NONEXISTING_GLYPHS) == 1 &&
                            gdiGid != 0xFFFFu && gdiGid != 0u) {
                            gidx = static_cast<uint32_t>(gdiGid);
                        }
                    }
                } else {
                    const SaeotSymbolCategory symCat = ClassifySaeotSymbol(cp);
                    const bool preferSaeotSymbol = !nextIsEmojiVS && (symCat != SaeotSymbolCategory::None);
                    // Upgrade ugly/overlapping Segoe UI Symbol (Nintendo PUA + Apple Keyboard) and
                    // monochrome keyboard fallback fonts directly to Saeot Symbols on non-glyph-index calls too!
                    if (preferSaeotSymbol && !fontInfo.isIconFont && !fontInfo.isSaeotSymbolsFace &&
                        (gidx == 0 ||
                         fontInfo.isSegoeUiSymbol ||
                         (fontInfo.isKbdFallbackFont && symCat == SaeotSymbolCategory::AppleKeyboard))) {
                        uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
                        if (symFace != 0) {
                            uint32_t symGidx = engine.GetGlyphIndex(symFace, cp);
                            if (symGidx != 0) {
                                activeFace = symFace;
                                gidx = symGidx;
                            }
                        }
                    }
                    if (!preferSaeotSymbol && allowColor && !faceIsColor && !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS)) {
                        // macOS-style automatic color emoji fallback cascade for legacy GDI apps
                        uint64_t emFace = getSystemEmojiFace();
                        if (emFace != 0) {
                            uint32_t emGidx = engine.GetGlyphIndex(emFace, cp);
                            if (emGidx != 0 && (gidx == 0 || engine.HasColorGlyph(emFace, emGidx))) {
                                activeFace = emFace;
                                gidx = emGidx;
                            }
                        }
                    }
                    if (gidx == 0 && cp >= 0x80) {
                        // Multi-script GDI FontLink fallback cascade (+ Saeot Symbols for Apple/Nintendo/Linux icons)
                        uint64_t fbFace = 0;
                        uint32_t fbGidx = 0;
                        if (engine.ResolveSystemFallbackGlyph(cp, fontInfo.charset, fontInfo.faceKey, fbFace, fbGidx)) {
                            activeFace = fbFace;
                            gidx = fbGidx;
                        } else if (cp != 0x00A0u && cp != 0x3000u) {
                            // Only if no installed system fallback covers this codepoint, let native GDI handle it cleanly
                            return false;
                        }
                    }
                }
            }
        }

        if (!lpDx && !isGlyphIndex && prevFace == activeFace && prevGidx != 0 && gidx != 0) {
            penX += static_cast<float>(engine.GetKerning26_6(activeFace, prevGidx, gidx, effPpemX, effPpemY)) / 64.0f;
        }

        float drawX = penX + (pGoffset ? (static_cast<float>(pGoffset[i].du) * scaleX - static_cast<float>(pGoffset[i].dv) * shearM21) : 0.0f);
        float drawY = penY - (pGoffset ? (static_cast<float>(pGoffset[i].dv) * scaleY) : 0.0f);

        float cellAdvX = 0.0f;
        if (lpDx) {
            if (isPdy) {
                cellAdvX = static_cast<float>(lpDx[i * 2]) * scaleX + static_cast<float>(lpDx[i * 2 + 1]) * shearM21;
                if (consumedSurrogate && (i + 1) < c) {
                    cellAdvX += static_cast<float>(lpDx[(i + 1) * 2]) * scaleX + static_cast<float>(lpDx[(i + 1) * 2 + 1]) * shearM21;
                }
            } else {
                cellAdvX = static_cast<float>(lpDx[i]) * scaleX;
                if (consumedSurrogate && (i + 1) < c) {
                    cellAdvX += static_cast<float>(lpDx[i + 1]) * scaleX;
                }
            }
        }

        uint32_t effSynth = (fontInfo.isRasterFont || activeFace != fontInfo.faceKey)
            ? ((fontInfo.isRasterFont && activeFace != emojiFallbackKey) ? fontInfo.synthFlags : kSynthNone)
            : fontInfo.synthFlags;
        auto cg = engine.RasterizeGlyph(activeFace, gidx, effPpemX, effPpemY,
                                        pageOriginX + drawX, effSynth, allowColor, fgR, fgG, fgB,
                                        useSubpixelY ? (baselineY + drawY) : 0.0f, skewX);

        // Monospace terminal / fixed-cell fitting (conhost.exe, grid editors & Raster Fonts fallback):
        // - For color emojis (any font) AND non-ASCII fallback glyphs inside Raster Fonts ('Terminal' 6x8..12x16),
        //   proportionally fit oversized bitmaps into [cellAdvX x lineH] and center horizontally inside wide cells!
        const bool fitToCell = cg && cg->width > 0 && cg->height > 0 && lpDx &&
            ((cg->isColorBgra && cellAdvX >= 6.0f) || (fontInfo.isRasterFont && cellAdvX >= 4.0f));
        if (fitToCell) {
            const float lineH = scaledAscent + scaledDescent;
            float fitScale = 1.0f;
            if (static_cast<float>(cg->width) > cellAdvX + 1.0f) {
                fitScale = std::min(fitScale, cellAdvX / static_cast<float>(cg->width));
            }
            if (lineH >= 6.0f && static_cast<float>(cg->height) > lineH + 1.0f) {
                fitScale = std::min(fitScale, lineH / static_cast<float>(cg->height));
            }
            if (fitScale < 0.94f) {
                const float fitPpemX = std::max(static_cast<float>(cfg.minPpem), effPpemX * fitScale);
                const float fitPpemY = std::max(static_cast<float>(cfg.minPpem), effPpemY * fitScale);
                if (auto fitted = engine.RasterizeGlyph(activeFace, gidx, fitPpemX, fitPpemY,
                                                        pageOriginX + drawX, effSynth, allowColor, fgR, fgG, fgB,
                                                        0.0f, 0.0f)) {
                    cg = std::move(fitted);
                    drawX += (cellAdvX - static_cast<float>(cg->width)) * 0.5f - static_cast<float>(cg->bearingX);
                }
            } else if (fontInfo.isRasterFont && cellAdvX > static_cast<float>(cg->width) + 1.5f) {
                // Center CJK/non-English glyphs horizontally inside wide raster console cells (e.g. 24px slot for 12x16 Terminal)
                drawX += (cellAdvX - static_cast<float>(cg->width)) * 0.5f - static_cast<float>(cg->bearingX);
            }
            // Keep glyph vertically within [baselineY - scaledAscent .. baselineY + scaledDescent]
            if (lineH >= 6.0f && cg->height > 0) {
                const float topOff = -static_cast<float>(cg->bearingY);
                const float botOff = topOff + static_cast<float>(cg->height);
                if (topOff < -scaledAscent) {
                    drawY += (-scaledAscent - topOff);
                } else if (botOff > scaledDescent) {
                    drawY -= (botOff - scaledDescent);
                }
            }
        }

        if (cg) {
            glyphs.push_back({cg, activeFace, gidx, effSynth, drawX, drawY});
        }

        if (lpDx) {
            if (isPdy) {
                penX += static_cast<float>(lpDx[i * 2]) * scaleX + static_cast<float>(lpDx[i * 2 + 1]) * shearM21;
                penY += static_cast<float>(lpDx[i * 2 + 1]) * scaleY;
                if (consumedSurrogate && (i + 1) < c) {
                    penX += static_cast<float>(lpDx[(i + 1) * 2]) * scaleX + static_cast<float>(lpDx[(i + 1) * 2 + 1]) * shearM21;
                    penY += static_cast<float>(lpDx[(i + 1) * 2 + 1]) * scaleY;
                }
            } else {
                penX += static_cast<float>(lpDx[i]) * scaleX;
                if (consumedSurrogate && (i + 1) < c) {
                    penX += static_cast<float>(lpDx[i + 1]) * scaleX;
                }
            }
        } else if (cg) {
            penX += static_cast<float>(cg->advanceX26_6) / 64.0f;
        }

        if (consumedSurrogate) {
            ++i;
        }
        prevGidx = gidx;
        prevFace = activeFace;
    }

    const float totalAdvanceX = penX;

    // Horizontal alignment adjustment (re-quantize subpixel phase if TA_RIGHT/TA_CENTER shifted fractional X)
    float startX = pageOriginX;
    UINT hAlign = align & (TA_LEFT | TA_RIGHT | TA_CENTER);
    if (hAlign == TA_RIGHT) {
        startX -= totalAdvanceX;
    } else if (hAlign == TA_CENTER) {
        startX -= totalAdvanceX * 0.5f;
    }
    if (hAlign != TA_LEFT) {
        const float startFrac = startX - std::floor(startX);
        if (startFrac > 0.01f && startFrac < 0.99f) {
            for (auto& pg : glyphs) {
                if (auto shifted = engine.RasterizeGlyph(pg.activeFace, pg.gidx, effPpemX, effPpemY,
                                                         startX + pg.posX, pg.effSynth, allowColor, fgR, fgG, fgB,
                                                         useSubpixelY ? (baselineY + pg.posY) : 0.0f, skewX)) {
                    pg.glyph = std::move(shifted);
                }
            }
        }
    }

    int32_t minX = static_cast<int32_t>(std::floor(startX));
    int32_t maxX = static_cast<int32_t>(std::ceil(startX + totalAdvanceX)) + 2;
    int32_t minY = static_cast<int32_t>(std::floor(baselineY - scaledAscent)) - 2;
    int32_t maxY = static_cast<int32_t>(std::ceil(baselineY + scaledDescent)) + 2;

    for (const auto& pg : glyphs) {
        int32_t gx0 = static_cast<int32_t>(std::floor(startX + pg.posX)) + pg.glyph->bearingX;
        int32_t gy0 = (useSubpixelY
            ? static_cast<int32_t>(std::floor(baselineY + pg.posY))
            : static_cast<int32_t>(std::floor(baselineY + pg.posY + 0.5f))) - pg.glyph->bearingY;
        minX = std::min(minX, gx0);
        minY = std::min(minY, gy0);
        maxX = std::max(maxX, gx0 + pg.glyph->width);
        maxY = std::max(maxY, gy0 + pg.glyph->height);
    }

    RECT pageRect{};
    const RECT* effRect = lprect;
    if (lprect && hasWorldXform) {
        const float xs[4] = {
            lprect->left  * scaleX + lprect->top    * shearM21 + worldXf.eDx,
            lprect->right * scaleX + lprect->top    * shearM21 + worldXf.eDx,
            lprect->left  * scaleX + lprect->bottom * shearM21 + worldXf.eDx,
            lprect->right * scaleX + lprect->bottom * shearM21 + worldXf.eDx
        };
        const float yTop = lprect->top    * scaleY + worldXf.eDy;
        const float yBot = lprect->bottom * scaleY + worldXf.eDy;
        pageRect.left   = static_cast<LONG>(std::floor(std::min({ xs[0], xs[1], xs[2], xs[3] })));
        pageRect.right  = static_cast<LONG>(std::ceil (std::max({ xs[0], xs[1], xs[2], xs[3] })));
        pageRect.top    = static_cast<LONG>(std::floor(std::min(yTop, yBot)));
        pageRect.bottom = static_cast<LONG>(std::ceil (std::max(yTop, yBot)));
        effRect = &pageRect;
    }

    RECT drawRect{ minX, minY, maxX, maxY };
    if (effRect && (options & ETO_OPAQUE)) {
        drawRect.left   = std::min(drawRect.left, effRect->left);
        drawRect.top    = std::min(drawRect.top, effRect->top);
        drawRect.right  = std::max(drawRect.right, effRect->right);
        drawRect.bottom = std::max(drawRect.bottom, effRect->bottom);
    }

    if (effRect && (options & ETO_CLIPPED)) {
        if (!IntersectRect(&drawRect, &drawRect, effRect)) {
            if (align & TA_UPDATECP) {
                MoveToEx(hdc, static_cast<int>(std::lround(static_cast<float>(x) + totalAdvanceX / scaleX)), y, nullptr);
            }
            return true;
        }
    }

    // Temporarily reset WorldTransform to identity during 1:1 Page-space GetClipBox & BitBlt
    // so scaled/sheared GM_ADVANCED surfaces read and write exact pixels without distortion!
    struct WorldTransformResetGuard {
        HDC hdc = nullptr;
        XFORM saved{};
        bool active = false;
        WorldTransformResetGuard(HDC dc, const XFORM& xf, bool enable) : hdc(dc), saved(xf) {
            if (enable) {
                XFORM ident{ 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
                if (SetWorldTransform(hdc, &ident)) {
                    active = true;
                }
            }
        }
        ~WorldTransformResetGuard() {
            Restore();
        }
        void Restore() {
            if (active) {
                SetWorldTransform(hdc, &saved);
                active = false;
            }
        }
    };

    WorldTransformResetGuard xfGuard(hdc, worldXf, hasWorldXform);
    if (hasWorldXform && !xfGuard.active) {
        return false;
    }

    RECT clipBox{};
    int clipType = GetClipBox(hdc, &clipBox);
    if (clipType == NULLREGION) {
        return true;
    }
    if (clipType == SIMPLEREGION || clipType == COMPLEXREGION) {
        if (!IntersectRect(&drawRect, &drawRect, &clipBox)) {
            return true;
        }
    }

    int32_t boxW = drawRect.right - drawRect.left;
    int32_t boxH = drawRect.bottom - drawRect.top;
    if (boxW <= 0 || boxH <= 0) return true;
    if (boxW > 16384 || boxH > 2048 ||
        static_cast<int64_t>(boxW) * static_cast<int64_t>(boxH) > 16LL * 1024LL * 1024LL) return false;

    ScopedDibScratch scopedScratch;
    ThreadDibScratch& dibScratch = scopedScratch.Get();
    if (!dibScratch.EnsureSize(boxW, boxH)) {
        LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_dib_alloc_failed", L"RenderGdiTextCore_Impl",
            L"CreateDIBSection scratch allocation failed (" + std::to_wstring(boxW) + L"x" + std::to_wstring(boxH) + L")",
            GetLastError(), 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
        return false;
    }

    const int32_t stride = dibScratch.width * 4;
    uint8_t* dibBits = dibScratch.bits;

    // Inspect destination 32-bit DIBSection so we strictly preserve Windows GDI XRGB (alpha=0) vs
    // premultiplied ARGB (UxTheme/Open-Shell glass/layered surfaces) contracts and NEVER stamp
    // 0xFF000000 opaque black boxes onto zero-alpha icon/glyph DIBs!
    bool dstIs32BitDib = false;
    DIBSECTION dstDs{};
    if (objType == OBJ_MEMDC) {
        HBITMAP hDstBmp = static_cast<HBITMAP>(GetCurrentObject(hdc, OBJ_BITMAP));
        if (hDstBmp && GetObjectW(hDstBmp, sizeof(DIBSECTION), &dstDs) == sizeof(DIBSECTION) &&
            dstDs.dsBm.bmBits != nullptr && dstDs.dsBm.bmBitsPixel == 32 &&
            dstDs.dsBm.bmWidth > 0 && dstDs.dsBmih.biHeight != 0) {
            dstIs32BitDib = true;
        }
    }

    const bool bkOpaque = (GetBkMode(hdc) == OPAQUE);
    const bool hasOpaqueFill = bkOpaque || (effRect && (options & ETO_OPAQUE));
    RECT fillRc{ 0, 0, 0, 0 };
    bool fullOpaqueCoverage = false;

    if (hasOpaqueFill) {
        if (effRect && (options & ETO_OPAQUE)) {
            IntersectRect(&fillRc, &drawRect, effRect);
        } else {
            RECT textBg{
                static_cast<LONG>(std::floor(startX)),
                static_cast<LONG>(std::floor(baselineY - scaledAscent)),
                static_cast<LONG>(std::ceil(startX + totalAdvanceX)),
                static_cast<LONG>(std::ceil(baselineY + scaledDescent))
            };
            IntersectRect(&fillRc, &drawRect, &textBg);
        }
        fullOpaqueCoverage =
            (fillRc.left <= drawRect.left && fillRc.top <= drawRect.top &&
             fillRc.right >= drawRect.right && fillRc.bottom >= drawRect.bottom);
    }

    // PERFORMANCE OPTIMIZATION: Skip expensive GPU-to-CPU BitBlt readback whenever the opaque fill
    // completely covers drawRect! Saves huge frame latency on lists, menus, editors, and status bars.
    if (!fullOpaqueCoverage) {
        if (!BitBlt(dibScratch.memDC, 0, 0, boxW, boxH, hdc, drawRect.left, drawRect.top, SRCCOPY)) {
            DWORD err = GetLastError();
            LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_bitblt_readback_failed", L"RenderGdiTextCore_Impl",
                L"BitBlt readback from target HDC failed (" + std::to_wstring(boxW) + L"x" + std::to_wstring(boxH) +
                L", objType=" + std::to_wstring(objType) + L"); fell back to native GDI",
                err, 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
            return false;
        }
    }

    // Classify 32-bit DIB alpha contract BEFORE overwriting fillRc:
    //  - isPremulArgbSurface: all-zero 0x00000000 layered/UxTheme DIB or translucent ARGB (0 < A < 255 / mixed A)
    //  - preserveZeroAlphaXrgb: standard GDI 32-bit XRGB DIB (alpha == 0 everywhere, e.g. CreateDIBSection icon/glyph
    //    buffers or GDI FillRect surfaces). Writing alpha=255 here tricks ImageList/CreateIconIndirect/Open-Shell into
    //    interpreting the DIB as premultiplied ARGB and turning black backgrounds into solid opaque black boxes!
    bool isPremulArgbSurface = false;
    bool preserveZeroAlphaXrgb = false;
    if (dstIs32BitDib) {
        bool allZero = true;
        bool anyNonZeroAlpha = false;
        bool anyPartialAlpha = false;
        bool anyZeroAlpha = false;

        auto samplePx = [&](uint32_t px) noexcept {
            if (px != 0u) allZero = false;
            const uint8_t a = static_cast<uint8_t>(px >> 24);
            if (a == 0u) anyZeroAlpha = true;
            else {
                anyNonZeroAlpha = true;
                if (a < 255u) anyPartialAlpha = true;
            }
        };

        if (!fullOpaqueCoverage) {
            const int32_t stepX = std::max<int32_t>(1, boxW / 8);
            const int32_t stepY = std::max<int32_t>(1, boxH / 8);
            for (int32_t sy = 0; sy < boxH; sy += stepY) {
                const uint32_t* row32 = reinterpret_cast<const uint32_t*>(
                    dibBits + static_cast<size_t>(sy) * static_cast<size_t>(stride));
                for (int32_t sx = 0; sx < boxW; sx += stepX) {
                    samplePx(row32[sx]);
                }
                samplePx(row32[boxW - 1]);
            }
            const uint32_t* lastRow = reinterpret_cast<const uint32_t*>(
                dibBits + static_cast<size_t>(boxH - 1) * static_cast<size_t>(stride));
            samplePx(lastRow[0]);
            samplePx(lastRow[boxW - 1]);
        } else {
            GdiFlush();
            const int32_t dw = dstDs.dsBm.bmWidth;
            const int32_t dh = std::abs(dstDs.dsBmih.biHeight);
            const uint8_t* raw = static_cast<const uint8_t*>(dstDs.dsBm.bmBits);
            const size_t rawStride = static_cast<size_t>(dstDs.dsBm.bmWidthBytes);
            auto readDst = [&](int32_t px, int32_t py) noexcept -> uint32_t {
                px = std::clamp(px, 0, dw - 1);
                py = std::clamp(py, 0, dh - 1);
                return reinterpret_cast<const uint32_t*>(raw + static_cast<size_t>(py) * rawStride)[px];
            };
            samplePx(readDst(0, 0));
            samplePx(readDst(dw - 1, 0));
            samplePx(readDst(0, dh - 1));
            samplePx(readDst(dw - 1, dh - 1));
            samplePx(readDst(dw / 2, dh / 2));
        }

        if (!hasOpaqueFill && allZero) {
            isPremulArgbSurface = true;
        } else if (!hasOpaqueFill && anyNonZeroAlpha && (anyPartialAlpha || anyZeroAlpha)) {
            isPremulArgbSurface = true;
        } else if (!anyNonZeroAlpha) {
            preserveZeroAlphaXrgb = true;
        }
    }

    if (hasOpaqueFill && fillRc.right > fillRc.left && fillRc.bottom > fillRc.top) {
        COLORREF bk = GetBkColor(hdc);
        const uint32_t alphaBits = preserveZeroAlphaXrgb ? 0x00000000u : 0xFF000000u;
        uint32_t bgPixel = alphaBits |
            (static_cast<uint32_t>(GetRValue(bk)) << 16) |
            (static_cast<uint32_t>(GetGValue(bk)) << 8)  |
            static_cast<uint32_t>(GetBValue(bk));

        for (LONG py = fillRc.top; py < fillRc.bottom; ++py) {
            int32_t localY = py - drawRect.top;
            uint32_t* row32 = reinterpret_cast<uint32_t*>(dibBits + static_cast<size_t>(localY) * static_cast<size_t>(stride));
            for (LONG px = fillRc.left; px < fillRc.right; ++px) {
                row32[px - drawRect.left] = bgPixel;
            }
        }
    }

    // Hybrid Raster Font pass: draw native 7-bit ASCII bitmap spans onto dibScratch.memDC first,
    // flush GDI to DIB memory, then composite FreeType non-ASCII & full-color emoji glyphs in one atomic BitBlt!
    if (fontInfo.isRasterFont && !asciiSpans.empty()) {
        FnExtTextOutW origEto = g_origExtTextOutW_Full ? g_origExtTextOutW_Full : g_origExtTextOutW_Gdi;
        if (origEto) {
            HFONT curFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
            HGDIOBJ oldScrFont = curFont ? SelectObject(dibScratch.memDC, curFont) : nullptr;
            SetTextColor(dibScratch.memDC, tc);
            SetBkMode(dibScratch.memDC, TRANSPARENT);
            SetTextAlign(dibScratch.memDC, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
            const int scratchBaseY = static_cast<int>(std::lround(baselineY)) - drawRect.top;
            for (const auto& sp : asciiSpans) {
                const int sx = static_cast<int>(std::lround(startX + sp.posX)) - drawRect.left;
                const int sy = scratchBaseY + static_cast<int>(std::lround(sp.posY));
                const INT* spanDx = lpDx ? (lpDx + (isPdy ? sp.startIdx * 2u : sp.startIdx)) : nullptr;
                origEto(dibScratch.memDC, sx, sy, isPdy ? ETO_PDY : 0u, nullptr,
                        lpString + sp.startIdx, sp.count, spanDx);
            }
            if (oldScrFont) SelectObject(dibScratch.memDC, oldScrFont);
            GdiFlush();
            // GDI ExtTextOutW on a 32-bit DIB zeros alpha of drawn pixels; restore contract alpha before CPU blending
            if (!isPremulArgbSurface) {
                const uint8_t targetAlpha = preserveZeroAlphaXrgb ? 0x00u : 0xFFu;
                for (int32_t py = 0; py < boxH; ++py) {
                    uint8_t* rowPtr = dibBits + static_cast<size_t>(py) * static_cast<size_t>(stride);
                    for (int32_t px = 0; px < boxW; ++px) {
                        rowPtr[px * 4 + 3] = targetAlpha;
                    }
                }
            }
        }
    }

    for (const auto& pg : glyphs) {
        const auto& g = *pg.glyph;
        if (g.width <= 0 || g.height <= 0 || g.pixels.empty()) continue;

        int32_t gx0 = static_cast<int32_t>(std::floor(startX + pg.posX)) + g.bearingX - drawRect.left;
        int32_t gy0 = (useSubpixelY
            ? static_cast<int32_t>(std::floor(baselineY + pg.posY))
            : static_cast<int32_t>(std::floor(baselineY + pg.posY + 0.5f))) - g.bearingY - drawRect.top;

        for (int32_t row = 0; row < g.height; ++row) {
            int32_t dy = gy0 + row;
            if (dy < 0 || dy >= boxH) continue;

            uint8_t* dstRow = dibBits + static_cast<size_t>(dy) * static_cast<size_t>(stride);
            const uint8_t* srcRow = g.pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(g.pitch);

            for (int32_t col = 0; col < g.width; ++col) {
                int32_t dx = gx0 + col;
                if (dx < 0 || dx >= boxW) continue;

                uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 4;
                if (g.isColorBgra) {
                    const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                    blender->BlendPremultipliedBGRA(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                } else if (g.isLcd) {
                    const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                    blender->BlendLcdBGRA(dstPx, fgR, fgG, fgB, rgb[0], rgb[1], rgb[2]);
                } else if (isPremulArgbSurface) {
                    blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                } else {
                    blender->BlendGrayscaleBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                }
                if (preserveZeroAlphaXrgb) {
                    dstPx[3] = 0;
                }
            }
        }
    }

    if (!BitBlt(hdc, drawRect.left, drawRect.top, boxW, boxH, dibScratch.memDC, 0, 0, SRCCOPY)) {
        DWORD err = GetLastError();
        LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_bitblt_writeback_failed", L"RenderGdiTextCore_Impl",
            L"BitBlt writeback to target HDC failed (" + std::to_wstring(boxW) + L"x" + std::to_wstring(boxH) + L")",
            err, 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
    }

    if (tm.tmUnderlined || tm.tmStruckOut) {
        HPEN pen = CreatePen(PS_SOLID, std::max<int>(1, static_cast<int>(effPpemY / 14.0f)), tc);
        if (pen) {
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            int x0 = static_cast<int>(std::lround(startX));
            int x1 = static_cast<int>(std::lround(startX + totalAdvanceX));
            if (tm.tmUnderlined) {
                int uy = static_cast<int>(std::lround(baselineY)) + std::max<int>(1, static_cast<int>(scaledDescent / 3.0f));
                MoveToEx(hdc, x0, uy, nullptr);
                LineTo(hdc, x1, uy);
            }
            if (tm.tmStruckOut) {
                int sy = static_cast<int>(std::lround(baselineY)) - static_cast<int>(scaledAscent / 3.0f);
                MoveToEx(hdc, x0, sy, nullptr);
                LineTo(hdc, x1, sy);
            }
            SelectObject(hdc, oldPen);
            DeleteObject(pen);
        }
    }

    xfGuard.Restore();

    if (align & TA_UPDATECP) {
        MoveToEx(hdc, static_cast<int>(std::lround(static_cast<float>(x) + totalAdvanceX / scaleX)), y, nullptr);
    }

    state.RecordGdiCall(static_cast<uint32_t>(glyphs.size()));
    return true;
}

// Pure SEH wrapper (no C++ objects with destructors in this function frame)
static bool SafeInvokeGdiRender(
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCWSTR lpString, UINT c,
    const INT* lpDx, const GOFFSET* pGoffset, DWORD* outCode)
{
    __try {
        return RenderGdiTextCore_Impl(hdc, x, y, options, lprect, lpString, c, lpDx, pGoffset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

// ============================================================================
// ExtTextOutW / ExtTextOutA Hooks (gdi32.dll + gdi32full.dll)
// ============================================================================
static BOOL WINAPI Dispatch_ExtTextOutW(
    FnExtTextOutW origFn,
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCWSTR lpString, UINT c, const INT* lpDx)
{
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive()) {
        ReentrancyGuard guard;
        DWORD exCode = 0;
        if (SafeInvokeGdiRender(hdc, x, y, options, lprect, lpString, c, lpDx, nullptr, &exCode)) {
            return TRUE;
        }
        if (exCode != 0) {
            state.RecordFaultAndTripBreaker(L"GDI::ExtTextOutW", exCode);
        }
    }
    // Never pass Saeot sentinel GIDs [0xFD00..0xFDFE] to native GDI if saeot was toggled OFF
    // or RenderGdiTextCore_Impl fell back (e.g. metafile/printer/rotated DC)!
    if ((options & ETO_GLYPH_INDEX) && lpString && c > 0 && c <= 8192 &&
        HasAnySaeotSentinel(reinterpret_cast<const WORD*>(lpString), static_cast<int>(c))) {
        std::vector<WORD> sanitized(c);
        const WORD* raw = reinterpret_cast<const WORD*>(lpString);
        for (UINT i = 0; i < c; ++i) {
            sanitized[i] = IsSaeotSentinelGlyph(raw[i]) ? 0u : raw[i];
        }
        return origFn(hdc, x, y, options, lprect, reinterpret_cast<LPCWSTR>(sanitized.data()), c, lpDx);
    }
    return origFn(hdc, x, y, options, lprect, lpString, c, lpDx);
}

static BOOL WINAPI Hook_ExtTextOutW_Full(
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCWSTR lpString, UINT c, const INT* lpDx)
{
    return Dispatch_ExtTextOutW(g_origExtTextOutW_Full, hdc, x, y, options, lprect, lpString, c, lpDx);
}

static BOOL WINAPI Hook_ExtTextOutW_Gdi(
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCWSTR lpString, UINT c, const INT* lpDx)
{
    return Dispatch_ExtTextOutW(g_origExtTextOutW_Gdi, hdc, x, y, options, lprect, lpString, c, lpDx);
}

static BOOL WINAPI Dispatch_ExtTextOutA(
    FnExtTextOutA origFnA, FnExtTextOutW origFnW,
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCSTR lpString, UINT c, const INT* lpDx)
{
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() && lpString && c > 0 && c <= 4096 && !(options & ETO_GLYPH_INDEX)) {
        int wlen = MultiByteToWideChar(CP_ACP, 0, lpString, static_cast<int>(c), nullptr, 0);
        if (wlen > 0 && wlen <= 4096 && (!lpDx || static_cast<UINT>(wlen) == c)) {
            std::vector<wchar_t> wbuf(static_cast<size_t>(wlen));
            if (MultiByteToWideChar(CP_ACP, 0, lpString, static_cast<int>(c), wbuf.data(), wlen) == wlen) {
                return Dispatch_ExtTextOutW(origFnW, hdc, x, y, options, lprect, wbuf.data(), static_cast<UINT>(wlen), lpDx);
            }
        }
    }
    return origFnA(hdc, x, y, options, lprect, lpString, c, lpDx);
}

static BOOL WINAPI Hook_ExtTextOutA_Full(
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCSTR lpString, UINT c, const INT* lpDx)
{
    return Dispatch_ExtTextOutA(g_origExtTextOutA_Full, g_origExtTextOutW_Full, hdc, x, y, options, lprect, lpString, c, lpDx);
}

static BOOL WINAPI Hook_ExtTextOutA_Gdi(
    HDC hdc, int x, int y, UINT options, const RECT* lprect, LPCSTR lpString, UINT c, const INT* lpDx)
{
    return Dispatch_ExtTextOutA(g_origExtTextOutA_Gdi, g_origExtTextOutW_Gdi, hdc, x, y, options, lprect, lpString, c, lpDx);
}

// ============================================================================
// TextOutW / TextOutA Hooks (On Windows 11, TextOutW calls internal ExtTextOutWImpl
// directly, bypassing ExtTextOutW hooks unless explicitly hooked!)
// ============================================================================
static BOOL WINAPI Dispatch_TextOutW(FnTextOutW origFn, HDC hdc, int x, int y, LPCWSTR lpString, int c) {
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() && lpString && c > 0) {
        ReentrancyGuard guard;
        DWORD exCode = 0;
        if (SafeInvokeGdiRender(hdc, x, y, 0, nullptr, lpString, static_cast<UINT>(c), nullptr, nullptr, &exCode)) {
            return TRUE;
        }
        if (exCode != 0) {
            state.RecordFaultAndTripBreaker(L"GDI::TextOutW", exCode);
        }
    }
    return origFn(hdc, x, y, lpString, c);
}

static BOOL WINAPI Hook_TextOutW_Full(HDC hdc, int x, int y, LPCWSTR lpString, int c) {
    return Dispatch_TextOutW(g_origTextOutW_Full, hdc, x, y, lpString, c);
}

static BOOL WINAPI Hook_TextOutW_Gdi(HDC hdc, int x, int y, LPCWSTR lpString, int c) {
    return Dispatch_TextOutW(g_origTextOutW_Gdi, hdc, x, y, lpString, c);
}

static BOOL WINAPI Dispatch_TextOutA(FnTextOutA origFn, HDC hdc, int x, int y, LPCSTR lpString, int c) {
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() && lpString && c > 0 && c <= 4096) {
        int wlen = MultiByteToWideChar(CP_ACP, 0, lpString, c, nullptr, 0);
        if (wlen > 0 && wlen <= 4096) {
            std::vector<wchar_t> wbuf(static_cast<size_t>(wlen));
            if (MultiByteToWideChar(CP_ACP, 0, lpString, c, wbuf.data(), wlen) == wlen) {
                ReentrancyGuard guard;
                DWORD exCode = 0;
                if (SafeInvokeGdiRender(hdc, x, y, 0, nullptr, wbuf.data(), static_cast<UINT>(wlen), nullptr, nullptr, &exCode)) {
                    return TRUE;
                }
                if (exCode != 0) {
                    state.RecordFaultAndTripBreaker(L"GDI::TextOutA", exCode);
                }
            }
        }
    }
    return origFn(hdc, x, y, lpString, c);
}

static BOOL WINAPI Hook_TextOutA_Full(HDC hdc, int x, int y, LPCSTR lpString, int c) {
    return Dispatch_TextOutA(g_origTextOutA_Full, hdc, x, y, lpString, c);
}

static BOOL WINAPI Hook_TextOutA_Gdi(HDC hdc, int x, int y, LPCSTR lpString, int c) {
    return Dispatch_TextOutA(g_origTextOutA_Gdi, hdc, x, y, lpString, c);
}

// ============================================================================
// PolyTextOutW Hook
// ============================================================================
static BOOL WINAPI Dispatch_PolyTextOutW(FnPolyTextOutW origFn, HDC hdc, const POLYTEXTW* ppt, int nstrings) {
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() && ppt && nstrings > 0 && nstrings <= 256) {
        ReentrancyGuard guard;
        BOOL ok = TRUE;
        for (int i = 0; i < nstrings; ++i) {
            DWORD exCode = 0;
            const RECT* rc = (ppt[i].uiFlags & (ETO_OPAQUE | ETO_CLIPPED)) ? &ppt[i].rcl : nullptr;
            if (!SafeInvokeGdiRender(hdc, ppt[i].x, ppt[i].y, ppt[i].uiFlags, rc, ppt[i].lpstr, ppt[i].n, ppt[i].pdx, nullptr, &exCode)) {
                if (exCode != 0) state.RecordFaultAndTripBreaker(L"GDI::PolyTextOutW", exCode);
                if (!origFn(hdc, &ppt[i], 1)) {
                    ok = FALSE;
                }
            }
        }
        return ok;
    }
    return origFn(hdc, ppt, nstrings);
}

static BOOL WINAPI Hook_PolyTextOutW_Full(HDC hdc, const POLYTEXTW* ppt, int nstrings) {
    return Dispatch_PolyTextOutW(g_origPolyTextOutW_Full, hdc, ppt, nstrings);
}

static BOOL WINAPI Hook_PolyTextOutW_Gdi(HDC hdc, const POLYTEXTW* ppt, int nstrings) {
    return Dispatch_PolyTextOutW(g_origPolyTextOutW_Gdi, hdc, ppt, nstrings);
}

// ============================================================================
// Uniscribe ScriptShape / ScriptShapeOpenType / ScriptPlace / ScriptPlaceOpenType
// / ScriptFreeCache Hooks (gdi32full.dll / usp10.dll)
// Carries cross-OS Saeot Symbols cleanly through DrawTextW, DrawThemeTextEx,
// Explorer, Menus, Dialogs, ListView, TreeView, ComCtl32, RichEdit, WinForms!
// ============================================================================
static bool RunContainsAnySaeotSymbol(const WCHAR* chars, int cChars) noexcept {
    if (!chars || cChars <= 0) return false;
    for (int i = 0; i < cChars; ++i) {
        uint32_t cp = static_cast<uint32_t>(chars[i]);
        if (cp >= 0xD800u && cp <= 0xDBFFu && (i + 1) < cChars) {
            uint32_t lo = static_cast<uint32_t>(chars[i + 1]);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                ++i;
            }
        }
        if (IsSaeotSymbolCodepoint(cp)) return true;
    }
    return false;
}

static bool ResolveScriptFontMeta(HDC hdc, SCRIPT_CACHE* psc, CachedScriptFontMeta& outMeta) {
    if (hdc) {
        CachedGdiFontInfo fi{};
        TEXTMETRICW tm{};
        if (ResolveGdiFont(hdc, fi, tm)) {
            float sx = 1.0f, sy = 1.0f;
            if (GetGraphicsMode(hdc) == GM_ADVANCED) {
                XFORM xf{};
                if (GetWorldTransform(hdc, &xf) && xf.eM11 > 0.001f && xf.eM22 > 0.001f) {
                    sx = xf.eM11;
                    sy = xf.eM22;
                }
            }
            outMeta.fontInfo = fi;
            outMeta.scaleX   = sx;
            outMeta.effPpemX = fi.ppemX * sx;
            outMeta.effPpemY = fi.ppem  * sy;
            if (psc && *psc) {
                std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
                if (g_scriptCacheFontMeta.size() > 512) {
                    g_scriptCacheFontMeta.clear();
                }
                g_scriptCacheFontMeta[*psc] = outMeta;
            }
            return true;
        }
    }
    if (psc && *psc) {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        auto it = g_scriptCacheFontMeta.find(*psc);
        if (it != g_scriptCacheFontMeta.end() &&
            (!it->second.fontInfo.supported || it->second.fontInfo.isRasterFont ||
             GetGlobalEngine().HasFace(it->second.fontInfo.faceKey))) {
            outMeta = it->second;
            return true;
        }
    }
    return false;
}

static void PatchScriptShapeForSaeotSymbols_Impl(
    HDC hdc,
    SCRIPT_CACHE* psc,
    const WCHAR* pwcChars,
    int cChars,
    const SCRIPT_ANALYSIS* psa,
    WORD* pwOutGlyphs,
    const WORD* pwLogClust,
    SCRIPT_VISATTR* psva,
    SCRIPT_GLYPHPROP* pGlyphProps,
    int cGlyphs)
{
    if (!pwcChars || cChars <= 0 || !psa || psa->fNoGlyphIndex != 0 ||
        !pwOutGlyphs || !pwLogClust || cGlyphs <= 0 || cGlyphs > 8192) {
        return;
    }

    CachedScriptFontMeta meta{};
    const bool hasMeta = ResolveScriptFontMeta(hdc, psc, meta);
    if (!hasMeta && hdc != nullptr) {
        // hdc was supplied and ResolveGdiFont rejected the font (e.g. rotated/vertical) -> do not touch
        return;
    }

    auto& engine = GetGlobalEngine();
    if (hasMeta) {
        const auto& fi = meta.fontInfo;
        if (!fi.supported || fi.isRasterFont || fi.isIconFont || fi.isSaeotSymbolsFace) {
            return;
        }
        if (engine.GetFaceGlyphCount(fi.faceKey) >= kSaeotSentinelBase) {
            return;
        }
    } else {
        // Already-running Win32 app with pre-warmed SCRIPT_CACHE (hdc == NULL):
        // Guard against 65K-glyph fonts colliding with our private sentinel range.
        for (int k = 0; k < cGlyphs; ++k) {
            if (pwOutGlyphs[k] >= kSaeotSentinelBase) {
                return;
            }
        }
    }

    for (int i = 0; i < cChars; ++i) {
        uint32_t cp = static_cast<uint32_t>(pwcChars[i]);
        int unitLen = 1;
        if (cp >= 0xD800u && cp <= 0xDBFFu && (i + 1) < cChars) {
            uint32_t lo = static_cast<uint32_t>(pwcChars[i + 1]);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                unitLen = 2;
            }
        }

        const SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
        if (cat == SaeotSymbolCategory::None) {
            if (unitLen == 2) ++i;
            continue;
        }
        // Respect explicit color emoji variation selector U+FE0F on non-PUA keyboard symbols (⌨️, ⏏️)
        if (cat == SaeotSymbolCategory::AppleKeyboard && (i + unitLen) < cChars && pwcChars[i + unitLen] == 0xFE0Fu) {
            if (unitLen == 2) ++i;
            continue;
        }

        const WORD g0 = pwLogClust[i];
        if (g0 >= static_cast<WORD>(cGlyphs)) {
            if (unitLen == 2) ++i;
            continue;
        }

        bool shouldUpgrade = false;
        if (hasMeta) {
            const auto& fi = meta.fontInfo;
            const bool missingInFace = (pwOutGlyphs[g0] == 0u) || (engine.GetGlyphIndex(fi.faceKey, cp) == 0u);
            shouldUpgrade =
                missingInFace ||
                fi.isSegoeUiSymbol ||
                (fi.isKbdFallbackFont && cat == SaeotSymbolCategory::AppleKeyboard);
        } else {
            // When font metadata isn't cached yet (pre-warmed SCRIPT_CACHE with hdc==NULL), ONLY patch
            // confirmed missing (.notdef == 0) tofu glyphs so icon/custom fonts are 100% preserved!
            shouldUpgrade = (pwOutGlyphs[g0] == 0u);
        }

        if (shouldUpgrade) {
            const uint16_t sentinel = EncodeSaeotSentinelGlyph(cp);
            if (sentinel != 0u) {
                pwOutGlyphs[g0] = sentinel;
                if (psva)        psva[g0].fZeroWidth = 0;
                if (pGlyphProps) pGlyphProps[g0].sva.fZeroWidth = 0;

                // If Uniscribe emitted a 2nd missing glyph for the low surrogate of a supplementary
                // PUA symbol (U+F0035 Apple Logo / U+F033D Linux Tux), silence it with zero-width tail!
                if (unitLen == 2) {
                    const WORD g1 = pwLogClust[i + 1];
                    if (g1 != g0 && g1 < static_cast<WORD>(cGlyphs) && pwOutGlyphs[g1] == 0u) {
                        pwOutGlyphs[g1] = kSaeotSentinelZero;
                        if (psva)        psva[g1].fZeroWidth = 1;
                        if (pGlyphProps) pGlyphProps[g1].sva.fZeroWidth = 1;
                    }
                }
            }
        }

        if (unitLen == 2) ++i;
    }
}

static void SafePatchScriptShape(
    HDC hdc, SCRIPT_CACHE* psc, const WCHAR* pwcChars, int cChars,
    const SCRIPT_ANALYSIS* psa, WORD* pwOutGlyphs, const WORD* pwLogClust,
    SCRIPT_VISATTR* psva, SCRIPT_GLYPHPROP* pGlyphProps, int cGlyphs) noexcept
{
    __try {
        PatchScriptShapeForSaeotSymbols_Impl(
            hdc, psc, pwcChars, cChars, psa, pwOutGlyphs, pwLogClust, psva, pGlyphProps, cGlyphs);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Never allow shaping hook faults to disturb Win32 layout
    }
}

static void PatchScriptPlaceForSaeotSymbols_Impl(
    HDC hdc,
    SCRIPT_CACHE* psc,
    const WORD* pwGlyphs,
    int cGlyphs,
    int* piAdvance,
    GOFFSET* pGoffset,
    ABC* pABC)
{
    if (!pwGlyphs || cGlyphs <= 0 || !piAdvance) return;

    CachedScriptFontMeta meta{};
    const bool hasMeta = ResolveScriptFontMeta(hdc, psc, meta);
    auto& engine = GetGlobalEngine();
    uint64_t symFace = hasMeta ? engine.EnsureSaeotSymbolsFallbackFace() : 0u;
    const float scaleX = (hasMeta && meta.scaleX > 0.001f) ? meta.scaleX : 1.0f;

    int deltaTotal = 0;
    for (int i = 0; i < cGlyphs; ++i) {
        const WORD g = pwGlyphs[i];
        if (g == kSaeotSentinelZero) {
            deltaTotal += (0 - piAdvance[i]);
            piAdvance[i] = 0;
            if (pGoffset) {
                pGoffset[i].du = 0;
                pGoffset[i].dv = 0;
            }
        } else if (uint32_t cp = DecodeSaeotSentinelGlyph(g)) {
            if (hasMeta && symFace != 0u && meta.effPpemX > 0.5f && meta.effPpemY > 0.5f) {
                uint32_t symGidx = engine.GetGlyphIndex(symFace, cp);
                if (symGidx != 0u) {
                    if (auto cg = engine.RasterizeGlyph(symFace, symGidx, meta.effPpemX, meta.effPpemY,
                                                        0.0f, kSynthNone, false)) {
                        int newAdv = std::max(1, static_cast<int>(std::lround(
                            (static_cast<float>(cg->advanceX26_6) / 64.0f) / scaleX)));
                        deltaTotal += (newAdv - piAdvance[i]);
                        piAdvance[i] = newAdv;
                        if (pGoffset) {
                            pGoffset[i].du = 0;
                            pGoffset[i].dv = 0;
                        }
                    }
                }
            }
        }
    }

    if (pABC && deltaTotal != 0) {
        int newB = static_cast<int>(pABC->abcB) + deltaTotal;
        pABC->abcB = static_cast<UINT>(std::max(0, newB));
    }
}

static void SafePatchScriptPlace(
    HDC hdc, SCRIPT_CACHE* psc, const WORD* pwGlyphs, int cGlyphs,
    int* piAdvance, GOFFSET* pGoffset, ABC* pABC) noexcept
{
    __try {
        PatchScriptPlaceForSaeotSymbols_Impl(hdc, psc, pwGlyphs, cGlyphs, piAdvance, pGoffset, pABC);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static HRESULT WINAPI Hook_ScriptShape(
    HDC hdc, SCRIPT_CACHE* psc, const WCHAR* pwcChars, int cChars, int cMaxGlyphs,
    SCRIPT_ANALYSIS* psa, WORD* pwOutGlyphs, WORD* pwLogClust, SCRIPT_VISATTR* psva, int* pcGlyphs)
{
    HRESULT hr = g_origScriptShape(hdc, psc, pwcChars, cChars, cMaxGlyphs, psa, pwOutGlyphs, pwLogClust, psva, pcGlyphs);
    if (SUCCEEDED(hr) && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive() &&
        pcGlyphs && *pcGlyphs > 0 && RunContainsAnySaeotSymbol(pwcChars, cChars)) {
        ReentrancyGuard guard;
        SafePatchScriptShape(hdc, psc, pwcChars, cChars, psa, pwOutGlyphs, pwLogClust, psva, nullptr, *pcGlyphs);
    } else if (SUCCEEDED(hr) && hdc && psc && *psc && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive()) {
        // Warm SCRIPT_CACHE -> font metadata lazily only if hdc was provided and not yet mapped
        bool known = false;
        {
            std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
            known = (g_scriptCacheFontMeta.find(*psc) != g_scriptCacheFontMeta.end());
        }
        if (!known) {
            ReentrancyGuard guard;
            CachedScriptFontMeta dummy{};
            ResolveScriptFontMeta(hdc, psc, dummy);
        }
    }
    return hr;
}

static HRESULT WINAPI Hook_ScriptShapeOpenType(
    HDC hdc, SCRIPT_CACHE* psc, SCRIPT_ANALYSIS* psa, OPENTYPE_TAG tagScript, OPENTYPE_TAG tagLangSys,
    int* rcRangeChars, TEXTRANGE_PROPERTIES** rpRangeProperties, int cRanges,
    const WCHAR* pwcChars, int cChars, int cMaxGlyphs,
    WORD* pwLogClust, SCRIPT_CHARPROP* pCharProps, WORD* pwOutGlyphs, SCRIPT_GLYPHPROP* pOutGlyphProps, int* pcGlyphs)
{
    HRESULT hr = g_origScriptShapeOpenType(
        hdc, psc, psa, tagScript, tagLangSys, rcRangeChars, rpRangeProperties, cRanges,
        pwcChars, cChars, cMaxGlyphs, pwLogClust, pCharProps, pwOutGlyphs, pOutGlyphProps, pcGlyphs);
    if (SUCCEEDED(hr) && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive() &&
        pcGlyphs && *pcGlyphs > 0 && RunContainsAnySaeotSymbol(pwcChars, cChars)) {
        ReentrancyGuard guard;
        SafePatchScriptShape(hdc, psc, pwcChars, cChars, psa, pwOutGlyphs, pwLogClust, nullptr, pOutGlyphProps, *pcGlyphs);
    } else if (SUCCEEDED(hr) && hdc && psc && *psc && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive()) {
        bool known = false;
        {
            std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
            known = (g_scriptCacheFontMeta.find(*psc) != g_scriptCacheFontMeta.end());
        }
        if (!known) {
            ReentrancyGuard guard;
            CachedScriptFontMeta dummy{};
            ResolveScriptFontMeta(hdc, psc, dummy);
        }
    }
    return hr;
}

static HRESULT WINAPI Hook_ScriptPlace(
    HDC hdc, SCRIPT_CACHE* psc, const WORD* pwGlyphs, int cGlyphs,
    const SCRIPT_VISATTR* psva, SCRIPT_ANALYSIS* psa, int* piAdvance, GOFFSET* pGoffset, ABC* pABC)
{
    if (!ReentrancyGuard::IsInsideHook() && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192 &&
        HasAnySaeotSentinel(pwGlyphs, cGlyphs)) {
        std::vector<WORD> clean(static_cast<size_t>(cGlyphs));
        for (int i = 0; i < cGlyphs; ++i) {
            clean[i] = IsSaeotSentinelGlyph(pwGlyphs[i]) ? 0u : pwGlyphs[i];
        }
        HRESULT hr = g_origScriptPlace(hdc, psc, clean.data(), cGlyphs, psva, psa, piAdvance, pGoffset, pABC);
        if (SUCCEEDED(hr) && GetHookState().IsGdiActive()) {
            ReentrancyGuard guard;
            SafePatchScriptPlace(hdc, psc, pwGlyphs, cGlyphs, piAdvance, pGoffset, pABC);
        }
        return hr;
    }
    return g_origScriptPlace(hdc, psc, pwGlyphs, cGlyphs, psva, psa, piAdvance, pGoffset, pABC);
}

static HRESULT WINAPI Hook_ScriptPlaceOpenType(
    HDC hdc, SCRIPT_CACHE* psc, SCRIPT_ANALYSIS* psa, OPENTYPE_TAG tagScript, OPENTYPE_TAG tagLangSys,
    int* rcRangeChars, TEXTRANGE_PROPERTIES** rpRangeProperties, int cRanges,
    const WCHAR* pwcChars, WORD* pwLogClust, SCRIPT_CHARPROP* pCharProps, int cChars,
    const WORD* pwGlyphs, const SCRIPT_GLYPHPROP* pGlyphProps, int cGlyphs,
    int* piAdvance, GOFFSET* pGoffset, ABC* pABC)
{
    if (!ReentrancyGuard::IsInsideHook() && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192 &&
        HasAnySaeotSentinel(pwGlyphs, cGlyphs)) {
        std::vector<WORD> clean(static_cast<size_t>(cGlyphs));
        for (int i = 0; i < cGlyphs; ++i) {
            clean[i] = IsSaeotSentinelGlyph(pwGlyphs[i]) ? 0u : pwGlyphs[i];
        }
        HRESULT hr = g_origScriptPlaceOpenType(
            hdc, psc, psa, tagScript, tagLangSys, rcRangeChars, rpRangeProperties, cRanges,
            pwcChars, pwLogClust, pCharProps, cChars, clean.data(), pGlyphProps, cGlyphs,
            piAdvance, pGoffset, pABC);
        if (SUCCEEDED(hr) && GetHookState().IsGdiActive()) {
            ReentrancyGuard guard;
            SafePatchScriptPlace(hdc, psc, pwGlyphs, cGlyphs, piAdvance, pGoffset, pABC);
        }
        return hr;
    }
    return g_origScriptPlaceOpenType(
        hdc, psc, psa, tagScript, tagLangSys, rcRangeChars, rpRangeProperties, cRanges,
        pwcChars, pwLogClust, pCharProps, cChars, pwGlyphs, pGlyphProps, cGlyphs,
        piAdvance, pGoffset, pABC);
}

static HRESULT WINAPI Hook_ScriptFreeCache(SCRIPT_CACHE* psc) {
    if (psc && *psc) {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        g_scriptCacheFontMeta.erase(*psc);
    }
    return g_origScriptFreeCache(psc);
}

// ============================================================================
// Uniscribe ScriptTextOut Hook (gdi32full.dll / usp10.dll)
// Intercepts DrawTextW, DrawTextExW, DrawThemeTextEx, Button, Static, Edit,
// ListView, TreeView, Menu, MessageBox, and all legacy Win32 native UIs!
// ============================================================================
static HRESULT WINAPI Hook_ScriptTextOut(
    const HDC hdc,
    SCRIPT_CACHE* psc,
    int x,
    int y,
    UINT fuOptions,
    const RECT* lprc,
    const SCRIPT_ANALYSIS* psa,
    const WCHAR* pwcReserved,
    int iReserved,
    const WORD* pwGlyphs,
    int cGlyphs,
    const int* piAdvance,
    const int* piJustify,
    const GOFFSET* pGoffset)
{
    auto& state = GetHookState();
    // Skip logical-order RTL runs (let Uniscribe reorder them safely); handle all visual/LTR/CJK/Emoji runs!
    bool isLogicalRtl = (psa && psa->fRTL && psa->fLogicalOrder);
    const bool noGlyphIndex = (psa && psa->fNoGlyphIndex != 0);
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() &&
        hdc && psa && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192 && !isLogicalRtl)
    {
        ReentrancyGuard guard;
        DWORD exCode = 0;
        const INT* adv = piJustify ? piJustify : piAdvance;
        // CRITICAL: When psa->fNoGlyphIndex is set (e.g. Batang/Dotum/Gulim/legacy CJK fonts and
        // SCRIPT_UNDEFINED runs in ChooseFont / SQL Server Profiler / MFC / Win32 controls),
        // pwGlyphs holds RAW UTF-16 character codes rather than glyph indices! Never set ETO_GLYPH_INDEX then.
        UINT opts = (fuOptions & ~(ETO_PDY | ETO_GLYPH_INDEX)) | (noGlyphIndex ? 0u : ETO_GLYPH_INDEX);
        if (SafeInvokeGdiRender(hdc, x, y, opts, lprc,
                                reinterpret_cast<LPCWSTR>(pwGlyphs),
                                static_cast<UINT>(cGlyphs),
                                adv, pGoffset, &exCode)) {
            return S_OK;
        }
        if (exCode != 0) {
            state.RecordFaultAndTripBreaker(L"Uniscribe::ScriptTextOut", exCode);
        }
    }
    if (!noGlyphIndex && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192 && HasAnySaeotSentinel(pwGlyphs, cGlyphs)) {
        std::vector<WORD> sanitized(static_cast<size_t>(cGlyphs));
        for (int i = 0; i < cGlyphs; ++i) {
            sanitized[i] = IsSaeotSentinelGlyph(pwGlyphs[i]) ? 0u : pwGlyphs[i];
        }
        return g_origScriptTextOut(hdc, psc, x, y, fuOptions, lprc, psa, pwcReserved,
                                   iReserved, sanitized.data(), cGlyphs, piAdvance, piJustify, pGoffset);
    }
    return g_origScriptTextOut(hdc, psc, x, y, fuOptions, lprc, psa, pwcReserved,
                               iReserved, pwGlyphs, cGlyphs, piAdvance, piJustify, pGoffset);
}

// ============================================================================
// GetGlyphOutlineW / GetGlyphOutlineA Hooks (gdi32.dll + gdi32full.dll)
// Intercepts Qt (P4V, P4Merge, OBS, Wireshark, VirtualBox, VLC, Qt Creator, etc.),
// OpenGL/D3D/CAD/Java glyph metrics & bitmap extraction via GGO_METRICS /
// GGO_GRAY8_BITMAP / GGO_GRAY4_BITMAP / GGO_GRAY2_BITMAP / GGO_BITMAP while
// leaving vector outline queries (GGO_NATIVE / GGO_BEZIER) untouched!
//
// CRITICAL Qt 96 DPI (100% scale) FIX:
// At devicePixelRatio == 1.0 (e.g. 2560x1440 @ 100% scale), Qt's QWindowsFontDatabase
// uses the GDI QWindowsFontEngine rather than DirectWrite. QWindowsFontEngine queries
// GetGlyphOutlineW(GGO_METRICS | GGO_GLYPH_INDEX) to size both its texture atlas cell
// and its QWindowsNativeImage DIB in drawGDIGlyph (with margin = 0 under Grayscale!).
// Returning FreeType's exact unhinted + stem-darkened black box (while preserving
// native gmCellIncX/Y advances) prevents per-glyph rectangular outer-edge clipping!
// ============================================================================
static inline float Mat2FixedToFloat(FIXED f) noexcept {
    return static_cast<float>(f.value) + static_cast<float>(f.fract) * (1.0f / 65536.0f);
}

static bool RenderGdiGlyphOutline_Impl(
    FnGetGlyphOutlineW origFn,
    HDC hdc,
    UINT uChar,
    UINT fuFormat,
    LPGLYPHMETRICS lpgm,
    DWORD cjBuffer,
    LPVOID pvBuffer,
    CONST MAT2* lpmat2,
    DWORD* outResult)
{
    if (!hdc || !lpgm || !lpmat2 || !outResult) return false;

    const UINT baseFmt = fuFormat & ~(GGO_GLYPH_INDEX | GGO_UNHINTED);
    const bool isMetricsOnly = (baseFmt == GGO_METRICS);
    if (!isMetricsOnly &&
        baseFmt != GGO_GRAY8_BITMAP && baseFmt != GGO_GRAY4_BITMAP &&
        baseFmt != GGO_GRAY2_BITMAP && baseFmt != GGO_BITMAP) {
        return false;
    }

    DWORD objType = GetObjectType(hdc);
    if (objType != OBJ_DC && objType != OBJ_MEMDC) return false;
    if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY) return false;
    if (GetMapMode(hdc) != MM_TEXT) return false;

    float xfScaleX = 1.0f;
    float xfScaleY = 1.0f;
    float xfSkewX  = 0.0f;
    if (GetGraphicsMode(hdc) == GM_ADVANCED) {
        XFORM xf{};
        if (GetWorldTransform(hdc, &xf)) {
            if (std::fabs(xf.eM12) > 0.001f || xf.eM11 <= 0.001f || xf.eM22 <= 0.001f) {
                return false;
            }
            const float relShear = -xf.eM21 / xf.eM22;
            if (std::fabs(relShear) > 0.65f) {
                return false;
            }
            xfScaleX = xf.eM11;
            xfScaleY = xf.eM22;
            xfSkewX  = (std::fabs(relShear) > 0.001f) ? relShear : 0.0f;
        }
    }

    // In Windows GDI MAT2 (Y-up font space): x' = x*eM11 + y*eM12, y' = x*eM21 + y*eM22
    const float m11 = Mat2FixedToFloat(lpmat2->eM11);
    const float m12 = Mat2FixedToFloat(lpmat2->eM12);
    const float m21 = Mat2FixedToFloat(lpmat2->eM21);
    const float m22 = Mat2FixedToFloat(lpmat2->eM22);
    if (std::fabs(m21) > 0.001f || m11 <= 0.001f || m22 <= 0.001f) {
        return false;
    }
    const float matSkew = m12 / m22;
    const float totalSkew = xfSkewX + matSkew;
    if (std::fabs(totalSkew) > 0.65f) {
        return false;
    }

    auto& state = GetHookState();
    state.SyncEngineConfig();
    SaeotConfig cfg = state.GetEffectiveConfig();

    CachedGdiFontInfo fontInfo{};
    TEXTMETRICW tm{};
    if (!ResolveGdiFont(hdc, fontInfo, tm)) return false;
    if (fontInfo.isRasterFont || fontInfo.faceKey == 0) return false;

    const float effPpemX = fontInfo.ppemX * xfScaleX * m11;
    const float effPpemY = fontInfo.ppem  * xfScaleY * m22;
    if (effPpemX < static_cast<float>(cfg.minPpem) || effPpemY < static_cast<float>(cfg.minPpem) ||
        effPpemX > static_cast<float>(cfg.maxPpem) || effPpemY > static_cast<float>(cfg.maxPpem)) {
        return false;
    }

    auto& engine = GetGlobalEngine();
    uint64_t activeFace = fontInfo.faceKey;
    uint32_t gidx = 0;
    if (fuFormat & GGO_GLYPH_INDEX) {
        gidx = static_cast<uint32_t>(uChar);
        if (gidx == kSaeotSentinelZero) {
            lpgm->gmBlackBoxX       = 0;
            lpgm->gmBlackBoxY       = 0;
            lpgm->gmptGlyphOrigin.x = 0;
            lpgm->gmptGlyphOrigin.y = 0;
            lpgm->gmCellIncX        = 0;
            lpgm->gmCellIncY        = 0;
            *outResult = 0;
            return true;
        }
        if (uint32_t sentinelCp = DecodeSaeotSentinelGlyph(gidx)) {
            uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
            if (symFace != 0) {
                uint32_t symGidx = engine.GetGlyphIndex(symFace, sentinelCp);
                if (symGidx != 0) {
                    activeFace = symFace;
                    gidx = symGidx;
                } else {
                    return false;
                }
            } else {
                return false;
            }
        } else if ((fontInfo.isSegoeUiSymbol || fontInfo.isKbdFallbackFont) &&
                   !fontInfo.isIconFont && !fontInfo.isSaeotSymbolsFace && gidx != 0) {
            uint32_t symCp = fontInfo.isSegoeUiSymbol
                ? engine.LookupSaeotSymbolCodepointForGlyph(fontInfo.faceKey, gidx)
                : engine.LookupSaeotKeyboardCodepointForGlyph(fontInfo.faceKey, gidx);
            if (symCp != 0) {
                uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
                if (symFace != 0) {
                    uint32_t symGidx = engine.GetGlyphIndex(symFace, symCp);
                    if (symGidx != 0) {
                        activeFace = symFace;
                        gidx = symGidx;
                    }
                }
            }
        }
    } else {
        gidx = engine.GetGlyphIndex(fontInfo.faceKey, static_cast<uint32_t>(uChar));
        if (gidx == 0 && fontInfo.isSymbolCharset && uChar <= 0xFFFFu) {
            WORD gdiGid = 0xFFFFu;
            wchar_t wch = static_cast<wchar_t>(uChar);
            if (GetGlyphIndicesW(hdc, &wch, 1, &gdiGid, GGI_MARK_NONEXISTING_GLYPHS) == 1 &&
                gdiGid != 0xFFFFu && gdiGid != 0u) {
                gidx = static_cast<uint32_t>(gdiGid);
            }
        }
        if (!fontInfo.isSymbolCharset && !fontInfo.isIconFont && !fontInfo.isSaeotSymbolsFace) {
            const SaeotSymbolCategory symCat = ClassifySaeotSymbol(static_cast<uint32_t>(uChar));
            if (symCat != SaeotSymbolCategory::None &&
                (gidx == 0 ||
                 fontInfo.isSegoeUiSymbol ||
                 (fontInfo.isKbdFallbackFont && symCat == SaeotSymbolCategory::AppleKeyboard))) {
                uint64_t symFace = engine.EnsureSaeotSymbolsFallbackFace();
                if (symFace != 0) {
                    uint32_t symGidx = engine.GetGlyphIndex(symFace, static_cast<uint32_t>(uChar));
                    if (symGidx != 0) {
                        activeFace = symFace;
                        gidx = symGidx;
                    }
                }
            }
        }
        if (gidx == 0 && !fontInfo.isSymbolCharset && uChar >= 0x80u) {
            uint64_t fbFace = 0;
            uint32_t fbGidx = 0;
            if (engine.ResolveSystemFallbackGlyph(static_cast<uint32_t>(uChar), fontInfo.charset, fontInfo.faceKey, fbFace, fbGidx)) {
                activeFace = fbFace;
                gidx = fbGidx;
            }
        }
        if (gidx == 0 && uChar >= 0x20u) {
            // Let native GDI handle missing glyph / FontLink fallback
            return false;
        }
    }

    // Preserve exact native cell increments (gmCellIncX/Y) for primary face glyphs so Qt/app layout spacing
    // never drifts; for fallback / Saeot Symbols glyphs (including sentinels where origFn would return GDI_ERROR),
    // compute accurate cell increments directly from FreeType's rasterized glyph advance!
    short cellIncX = 0;
    short cellIncY = 0;
    DWORD nativeMetricsRes = 0;
    if (activeFace == fontInfo.faceKey) {
        GLYPHMETRICS nativeGm{};
        const UINT metricsFmt = (fuFormat & (GGO_GLYPH_INDEX | GGO_UNHINTED)) | GGO_METRICS;
        nativeMetricsRes = origFn(hdc, uChar, metricsFmt, &nativeGm, 0, nullptr, lpmat2);
        if (nativeMetricsRes == GDI_ERROR) {
            return false;
        }
        cellIncX = nativeGm.gmCellIncX;
        cellIncY = nativeGm.gmCellIncY;
    }

    const uint32_t effSynth = (activeFace != fontInfo.faceKey) ? kSynthNone : fontInfo.synthFlags;
    const float skewArg = (std::fabs(totalSkew) > 0.001f) ? totalSkew : 0.0f;
    auto cg = engine.RasterizeGlyph(
        activeFace, gidx, effPpemX, effPpemY,
        0.0f, effSynth, /*allowColor=*/false, 0, 0, 0, 0.0f, skewArg);
    if (!cg) {
        return false;
    }

    if (activeFace != fontInfo.faceKey) {
        cellIncX = static_cast<short>(std::clamp<long>(
            std::lround(static_cast<float>(cg->advanceX26_6) / 64.0f), 1L, 32000L));
        cellIncY = 0;
    }

    if (cg->width <= 0 || cg->height <= 0 || cg->pixels.empty()) {
        lpgm->gmBlackBoxX       = 0;
        lpgm->gmBlackBoxY       = 0;
        lpgm->gmptGlyphOrigin.x = 0;
        lpgm->gmptGlyphOrigin.y = 0;
        lpgm->gmCellIncX        = cellIncX;
        lpgm->gmCellIncY        = cellIncY;
        *outResult = isMetricsOnly ? nativeMetricsRes : 0;
        return true;
    }

    lpgm->gmBlackBoxX       = static_cast<UINT>(cg->width);
    lpgm->gmBlackBoxY       = static_cast<UINT>(cg->height);
    lpgm->gmptGlyphOrigin.x = cg->bearingX;
    lpgm->gmptGlyphOrigin.y = cg->bearingY;
    lpgm->gmCellIncX        = cellIncX;
    lpgm->gmCellIncY        = cellIncY;

    if (isMetricsOnly) {
        *outResult = nativeMetricsRes;
        return true;
    }

    const uint32_t dstStride = (baseFmt == GGO_BITMAP)
        ? (((static_cast<uint32_t>(cg->width) + 31u) / 32u) * 4u)
        : ((static_cast<uint32_t>(cg->width) + 3u) & ~3u);
    const uint64_t requiredBytes64 = static_cast<uint64_t>(dstStride) * static_cast<uint64_t>(cg->height);
    if (requiredBytes64 > 16ULL * 1024ULL * 1024ULL) {
        return false;
    }
    const DWORD requiredBytes = static_cast<DWORD>(requiredBytes64);

    if (cjBuffer == 0 || pvBuffer == nullptr) {
        *outResult = requiredBytes;
        return true;
    }
    if (cjBuffer < requiredBytes) {
        *outResult = GDI_ERROR;
        return true;
    }

    uint8_t* dstBuf = static_cast<uint8_t*>(pvBuffer);
    std::memset(dstBuf, 0, requiredBytes);

    auto blender = engine.GetBlender();
    const bool applyShape = (cfg.renderMode != kRenderModeAliasedMono && !cg->isEmbeddedBitmap && blender != nullptr);

    for (int32_t row = 0; row < cg->height; ++row) {
        const uint8_t* srcRow = cg->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(cg->pitch);
        uint8_t* dstRow = dstBuf + static_cast<size_t>(row) * static_cast<size_t>(dstStride);

        for (int32_t col = 0; col < cg->width; ++col) {
            const uint8_t raw = cg->isLcd
                ? static_cast<uint8_t>((static_cast<uint32_t>(srcRow[col * 3]) +
                                        static_cast<uint32_t>(srcRow[col * 3 + 1]) +
                                        static_cast<uint32_t>(srcRow[col * 3 + 2])) / 3u)
                : srcRow[col];
            const uint8_t a = applyShape ? blender->ShapeDirectWriteAlpha(raw) : raw;

            if (baseFmt == GGO_GRAY8_BITMAP) {
                dstRow[col] = static_cast<uint8_t>((static_cast<uint32_t>(a) * 64u + 127u) / 255u);
            } else if (baseFmt == GGO_GRAY4_BITMAP) {
                dstRow[col] = static_cast<uint8_t>((static_cast<uint32_t>(a) * 16u + 127u) / 255u);
            } else if (baseFmt == GGO_GRAY2_BITMAP) {
                dstRow[col] = static_cast<uint8_t>((static_cast<uint32_t>(a) * 4u + 127u) / 255u);
            } else {
                // GGO_BITMAP: 1-bit MSB-first monochrome bitmap
                if (a >= 128u) {
                    dstRow[col >> 3] |= static_cast<uint8_t>(0x80u >> (col & 7));
                }
            }
        }
    }

    state.RecordGdiCall(1);
    *outResult = requiredBytes;
    return true;
}

static bool SafeInvokeGetGlyphOutline(
    FnGetGlyphOutlineW origFn, HDC hdc, UINT uChar, UINT fuFormat,
    LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2,
    DWORD* outResult, DWORD* outCode)
{
    __try {
        return RenderGdiGlyphOutline_Impl(origFn, hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2, outResult);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

static DWORD WINAPI Dispatch_GetGlyphOutlineW(
    FnGetGlyphOutlineW origFn,
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2)
{
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive()) {
        ReentrancyGuard guard;
        DWORD result = GDI_ERROR;
        DWORD exCode = 0;
        if (SafeInvokeGetGlyphOutline(origFn, hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2, &result, &exCode)) {
            return result;
        }
        if (exCode != 0) {
            state.RecordFaultAndTripBreaker(L"GDI::GetGlyphOutlineW", exCode);
        }
    }
    if ((fuFormat & GGO_GLYPH_INDEX) && IsSaeotSentinelGlyph(uChar)) {
        uChar = 0u;
    }
    return origFn(hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

static DWORD WINAPI Hook_GetGlyphOutlineW_Full(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2)
{
    return Dispatch_GetGlyphOutlineW(g_origGetGlyphOutlineW_Full, hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

static DWORD WINAPI Hook_GetGlyphOutlineW_Gdi(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2)
{
    return Dispatch_GetGlyphOutlineW(g_origGetGlyphOutlineW_Gdi, hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

static DWORD WINAPI Dispatch_GetGlyphOutlineA(
    FnGetGlyphOutlineA origFnA, FnGetGlyphOutlineW origFnW,
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2)
{
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() && origFnW) {
        UINT wChar = uChar;
        bool convOk = true;
        if (!(fuFormat & GGO_GLYPH_INDEX)) {
            char mb[2]{};
            int mbLen = 0;
            if (uChar > 0xFFu) {
                mb[0] = static_cast<char>((uChar >> 8) & 0xFFu);
                mb[1] = static_cast<char>(uChar & 0xFFu);
                mbLen = 2;
            } else {
                mb[0] = static_cast<char>(uChar & 0xFFu);
                mbLen = 1;
            }
            wchar_t wc[2]{};
            if (MultiByteToWideChar(CP_ACP, 0, mb, mbLen, wc, 2) == 1) {
                wChar = static_cast<UINT>(wc[0]);
            } else {
                convOk = false;
            }
        }
        if (convOk) {
            ReentrancyGuard guard;
            DWORD result = GDI_ERROR;
            DWORD exCode = 0;
            if (SafeInvokeGetGlyphOutline(origFnW, hdc, wChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2, &result, &exCode)) {
                return result;
            }
            if (exCode != 0) {
                state.RecordFaultAndTripBreaker(L"GDI::GetGlyphOutlineA", exCode);
            }
        }
    }
    if ((fuFormat & GGO_GLYPH_INDEX) && IsSaeotSentinelGlyph(uChar)) {
        uChar = 0u;
    }
    return origFnA(hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

static DWORD WINAPI Hook_GetGlyphOutlineA_Full(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2)
{
    return Dispatch_GetGlyphOutlineA(g_origGetGlyphOutlineA_Full, g_origGetGlyphOutlineW_Full, hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

static DWORD WINAPI Hook_GetGlyphOutlineA_Gdi(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm, DWORD cjBuffer, LPVOID pvBuffer, CONST MAT2* lpmat2)
{
    return Dispatch_GetGlyphOutlineA(g_origGetGlyphOutlineA_Gdi, g_origGetGlyphOutlineW_Gdi, hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

// ============================================================================
// GetFontData Hook (gdi32.dll + gdi32full.dll)
// When IgnoreEmbeddedBitmaps is enabled, hides EBDT/EBLC/EBSC/bdat/bloc tables
// from external callers (Qt, Java, Skia, layout engines) so they never drop
// legacy CJK fonts (Gulim/Dotum/Batang/MS Gothic/SimSun) into bitmap-only mode!
// ============================================================================
static inline bool IsGdiEbdtTableTag(DWORD tag) noexcept {
    constexpr DWORD kTagEbdt = 0x54444245u; // 'EBDT' (little-endian)
    constexpr DWORD kTagEblc = 0x434C4245u; // 'EBLC'
    constexpr DWORD kTagEbsc = 0x43534245u; // 'EBSC'
    constexpr DWORD kTagBdat = 0x74616462u; // 'bdat'
    constexpr DWORD kTagBloc = 0x636F6C62u; // 'bloc'
    return tag == kTagEbdt || tag == kTagEblc || tag == kTagEbsc || tag == kTagBdat || tag == kTagBloc;
}

static DWORD WINAPI Dispatch_GetFontData(
    FnGetFontData origFn, HDC hdc, DWORD dwTable, DWORD dwOffset, PVOID pvBuffer, DWORD cjBuffer)
{
    if (IsGdiEbdtTableTag(dwTable) && !ReentrancyGuard::IsInsideHook()) {
        auto& state = GetHookState();
        if (state.IsGdiActive() && state.GetEffectiveConfig().ignoreEmbeddedBitmaps != 0) {
            return GDI_ERROR;
        }
    }
    return origFn(hdc, dwTable, dwOffset, pvBuffer, cjBuffer);
}

static DWORD WINAPI Hook_GetFontData_Full(HDC hdc, DWORD dwTable, DWORD dwOffset, PVOID pvBuffer, DWORD cjBuffer) {
    return Dispatch_GetFontData(g_origGetFontData_Full, hdc, dwTable, dwOffset, pvBuffer, cjBuffer);
}

static DWORD WINAPI Hook_GetFontData_Gdi(HDC hdc, DWORD dwTable, DWORD dwOffset, PVOID pvBuffer, DWORD cjBuffer) {
    return Dispatch_GetFontData(g_origGetFontData_Gdi, hdc, dwTable, dwOffset, pvBuffer, cjBuffer);
}

static bool CreateAndEnableHook(void* target, void* detour, void** orig, void*& slot) {
    if (!target || slot != nullptr) return false;
    if (MH_CreateHook(target, detour, orig) == MH_OK) {
        if (MH_QueueEnableHook(target) == MH_OK) {
            slot = target;
            return true;
        }
    }
    return false;
}

bool IsScriptTextOutHookInstalled() noexcept {
    return g_targetScriptTextOut != nullptr;
}

bool InstallGdiHooks() {
    HMODULE hFull = GetModuleHandleW(L"gdi32full.dll");
    HMODULE hGdi  = GetModuleHandleW(L"gdi32.dll");
    bool ok = false;

    if (hFull) {
        ok |= CreateAndEnableHook(GetProcAddress(hFull, "ExtTextOutW"), &Hook_ExtTextOutW_Full,
                                  reinterpret_cast<void**>(&g_origExtTextOutW_Full), g_targetExtTextOutW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "ExtTextOutA"), &Hook_ExtTextOutA_Full,
                            reinterpret_cast<void**>(&g_origExtTextOutA_Full), g_targetExtTextOutA_Full);
        ok |= CreateAndEnableHook(GetProcAddress(hFull, "TextOutW"), &Hook_TextOutW_Full,
                                  reinterpret_cast<void**>(&g_origTextOutW_Full), g_targetTextOutW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "TextOutA"), &Hook_TextOutA_Full,
                            reinterpret_cast<void**>(&g_origTextOutA_Full), g_targetTextOutA_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "PolyTextOutW"), &Hook_PolyTextOutW_Full,
                            reinterpret_cast<void**>(&g_origPolyTextOutW_Full), g_targetPolyTextOutW_Full);
        ok |= CreateAndEnableHook(GetProcAddress(hFull, "GetGlyphOutlineW"), &Hook_GetGlyphOutlineW_Full,
                                  reinterpret_cast<void**>(&g_origGetGlyphOutlineW_Full), g_targetGetGlyphOutlineW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetGlyphOutlineA"), &Hook_GetGlyphOutlineA_Full,
                            reinterpret_cast<void**>(&g_origGetGlyphOutlineA_Full), g_targetGetGlyphOutlineA_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetFontData"), &Hook_GetFontData_Full,
                            reinterpret_cast<void**>(&g_origGetFontData_Full), g_targetGetFontData_Full);

        // Hook Uniscribe ScriptTextOut / ScriptShape* / ScriptPlace* / ScriptFreeCache inside gdi32full.dll
        // (shared with usp10.dll on Windows 11!)
        ok |= CreateAndEnableHook(GetProcAddress(hFull, "ScriptTextOut"), &Hook_ScriptTextOut,
                                  reinterpret_cast<void**>(&g_origScriptTextOut), g_targetScriptTextOut);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptShape"), &Hook_ScriptShape,
                            reinterpret_cast<void**>(&g_origScriptShape), g_targetScriptShape);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptShapeOpenType"), &Hook_ScriptShapeOpenType,
                            reinterpret_cast<void**>(&g_origScriptShapeOpenType), g_targetScriptShapeOpenType);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptPlace"), &Hook_ScriptPlace,
                            reinterpret_cast<void**>(&g_origScriptPlace), g_targetScriptPlace);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptPlaceOpenType"), &Hook_ScriptPlaceOpenType,
                            reinterpret_cast<void**>(&g_origScriptPlaceOpenType), g_targetScriptPlaceOpenType);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptFreeCache"), &Hook_ScriptFreeCache,
                            reinterpret_cast<void**>(&g_origScriptFreeCache), g_targetScriptFreeCache);
    }

    if (hGdi) {
        auto hookIfDistinct = [&](const char* name, void* fullTarget, void* detour, void** orig, void*& slot) {
            void* p = reinterpret_cast<void*>(GetProcAddress(hGdi, name));
            if (p && p != fullTarget) {
                return CreateAndEnableHook(p, detour, orig, slot);
            }
            return false;
        };

        ok |= hookIfDistinct("ExtTextOutW",      g_targetExtTextOutW_Full,      &Hook_ExtTextOutW_Gdi,      reinterpret_cast<void**>(&g_origExtTextOutW_Gdi),      g_targetExtTextOutW_Gdi);
        hookIfDistinct      ("ExtTextOutA",      g_targetExtTextOutA_Full,      &Hook_ExtTextOutA_Gdi,      reinterpret_cast<void**>(&g_origExtTextOutA_Gdi),      g_targetExtTextOutA_Gdi);
        ok |= hookIfDistinct("TextOutW",         g_targetTextOutW_Full,         &Hook_TextOutW_Gdi,         reinterpret_cast<void**>(&g_origTextOutW_Gdi),         g_targetTextOutW_Gdi);
        hookIfDistinct      ("TextOutA",         g_targetTextOutA_Full,         &Hook_TextOutA_Gdi,         reinterpret_cast<void**>(&g_origTextOutA_Gdi),         g_targetTextOutA_Gdi);
        hookIfDistinct      ("PolyTextOutW",     g_targetPolyTextOutW_Full,     &Hook_PolyTextOutW_Gdi,     reinterpret_cast<void**>(&g_origPolyTextOutW_Gdi),     g_targetPolyTextOutW_Gdi);
        ok |= hookIfDistinct("GetGlyphOutlineW", g_targetGetGlyphOutlineW_Full, &Hook_GetGlyphOutlineW_Gdi, reinterpret_cast<void**>(&g_origGetGlyphOutlineW_Gdi), g_targetGetGlyphOutlineW_Gdi);
        hookIfDistinct      ("GetGlyphOutlineA", g_targetGetGlyphOutlineA_Full, &Hook_GetGlyphOutlineA_Gdi, reinterpret_cast<void**>(&g_origGetGlyphOutlineA_Gdi), g_targetGetGlyphOutlineA_Gdi);
        hookIfDistinct      ("GetFontData",      g_targetGetFontData_Full,      &Hook_GetFontData_Gdi,      reinterpret_cast<void**>(&g_origGetFontData_Gdi),      g_targetGetFontData_Gdi);
    }

    // Fallback: if usp10.dll is loaded separately and Uniscribe exports weren't found in gdi32full
    if (HMODULE hUsp = GetModuleHandleW(L"usp10.dll")) {
        if (!g_targetScriptTextOut) {
            ok |= CreateAndEnableHook(GetProcAddress(hUsp, "ScriptTextOut"), &Hook_ScriptTextOut,
                                      reinterpret_cast<void**>(&g_origScriptTextOut), g_targetScriptTextOut);
        }
        if (!g_targetScriptShape) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptShape"), &Hook_ScriptShape,
                                reinterpret_cast<void**>(&g_origScriptShape), g_targetScriptShape);
        }
        if (!g_targetScriptShapeOpenType) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptShapeOpenType"), &Hook_ScriptShapeOpenType,
                                reinterpret_cast<void**>(&g_origScriptShapeOpenType), g_targetScriptShapeOpenType);
        }
        if (!g_targetScriptPlace) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptPlace"), &Hook_ScriptPlace,
                                reinterpret_cast<void**>(&g_origScriptPlace), g_targetScriptPlace);
        }
        if (!g_targetScriptPlaceOpenType) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptPlaceOpenType"), &Hook_ScriptPlaceOpenType,
                                reinterpret_cast<void**>(&g_origScriptPlaceOpenType), g_targetScriptPlaceOpenType);
        }
        if (!g_targetScriptFreeCache) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptFreeCache"), &Hook_ScriptFreeCache,
                                reinterpret_cast<void**>(&g_origScriptFreeCache), g_targetScriptFreeCache);
        }
    }

    return ok;
}

void UninstallGdiHooks() {
    auto rem = [](void*& t) {
        if (t) {
            MH_DisableHook(t);
            MH_RemoveHook(t);
            t = nullptr;
        }
    };
    rem(g_targetScriptFreeCache);
    rem(g_targetScriptPlaceOpenType);
    rem(g_targetScriptPlace);
    rem(g_targetScriptShapeOpenType);
    rem(g_targetScriptShape);
    rem(g_targetScriptTextOut);
    rem(g_targetGetFontData_Gdi);
    rem(g_targetGetFontData_Full);
    rem(g_targetGetGlyphOutlineA_Gdi);
    rem(g_targetGetGlyphOutlineW_Gdi);
    rem(g_targetGetGlyphOutlineA_Full);
    rem(g_targetGetGlyphOutlineW_Full);
    rem(g_targetPolyTextOutW_Gdi);
    rem(g_targetPolyTextOutW_Full);
    rem(g_targetTextOutA_Gdi);
    rem(g_targetTextOutW_Gdi);
    rem(g_targetTextOutA_Full);
    rem(g_targetTextOutW_Full);
    rem(g_targetExtTextOutA_Gdi);
    rem(g_targetExtTextOutW_Gdi);
    rem(g_targetExtTextOutA_Full);
    rem(g_targetExtTextOutW_Full);

    ReleaseDibScratchPool();

    std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
    g_gdiFontCache.clear();
    g_gdiFaceKeyByMeta.clear();
    g_scriptCacheFontMeta.clear();
}

} // namespace saeot::hook
