#include "gdi_hook.h"
#include "hook_state.h"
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

static FnExtTextOutW   g_origExtTextOutW_Full  = nullptr;
static FnExtTextOutA   g_origExtTextOutA_Full  = nullptr;
static FnExtTextOutW   g_origExtTextOutW_Gdi   = nullptr;
static FnExtTextOutA   g_origExtTextOutA_Gdi   = nullptr;
static FnTextOutW      g_origTextOutW_Full     = nullptr;
static FnTextOutA      g_origTextOutA_Full     = nullptr;
static FnTextOutW      g_origTextOutW_Gdi      = nullptr;
static FnTextOutA      g_origTextOutA_Gdi      = nullptr;
static FnPolyTextOutW  g_origPolyTextOutW_Full = nullptr;
static FnPolyTextOutW  g_origPolyTextOutW_Gdi  = nullptr;
static FnScriptTextOut g_origScriptTextOut     = nullptr;

static void* g_targetExtTextOutW_Full  = nullptr;
static void* g_targetExtTextOutA_Full  = nullptr;
static void* g_targetExtTextOutW_Gdi   = nullptr;
static void* g_targetExtTextOutA_Gdi   = nullptr;
static void* g_targetTextOutW_Full     = nullptr;
static void* g_targetTextOutA_Full     = nullptr;
static void* g_targetTextOutW_Gdi      = nullptr;
static void* g_targetTextOutA_Gdi      = nullptr;
static void* g_targetPolyTextOutW_Full = nullptr;
static void* g_targetPolyTextOutW_Gdi  = nullptr;
static void* g_targetScriptTextOut     = nullptr;

// Thread-local reusable 32-bit top-down DIBSection scratch surface for fast GDI alpha blending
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
        if (reqW <= 0 || reqH <= 0 || reqW > 4096 || reqH > 1024) return false;
        if (memDC && bmp && bits && reqW <= width && reqH <= height) {
            return true;
        }

        int32_t allocW = std::max(reqW, std::max(width, 256));
        int32_t allocH = std::max(reqH, std::max(height, 64));
        allocW = (allocW + 63) & ~63;
        allocH = (allocH + 15) & ~15;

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

static thread_local ThreadDibScratch t_dibScratch;

// Maps HFONT -> cached FreeType faceKey + metadata to avoid calling GetFontData on every draw call
struct CachedGdiFontInfo {
    uint64_t faceKey = 0;
    uint64_t lfHash = 0;
    float    ppem = 0.0f;
    LONG     lfWidth = 0;
    LONG     lfWeight = 0;
    BYTE     lfItalic = 0;
    uint32_t synthFlags = 0;
    bool     supported = false;
};

static std::mutex g_gdiFontCacheMutex;
static std::unordered_map<HFONT, CachedGdiFontInfo> g_gdiFontCache;

static bool ResolveGdiFont(HDC hdc, CachedGdiFontInfo& outInfo, TEXTMETRICW& outTm) {
    HFONT hFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    if (!hFont) return false;

    if (!GetTextMetricsW(hdc, &outTm)) return false;

    LOGFONTW lf{};
    if (GetObjectW(hFont, sizeof(LOGFONTW), &lf) != sizeof(LOGFONTW)) return false;

    // Skip rotated text, explicitly aspect-stretched fonts (lfWidth != 0), vertical '@' CJK fonts, or bitmap/raster fonts
    if (lf.lfEscapement != 0 || lf.lfOrientation != 0) return false;
    if (lf.lfWidth != 0) return false;
    if (lf.lfFaceName[0] == L'@') return false;
    if ((outTm.tmPitchAndFamily & TMPF_TRUETYPE) == 0 && (outTm.tmPitchAndFamily & TMPF_VECTOR) == 0) {
        return false;
    }

    // Compute exact ppem from tmHeight - tmInternalLeading (which matches GDI EM height in device pixels)
    float ppem = static_cast<float>(outTm.tmHeight - outTm.tmInternalLeading);
    if (ppem <= 0.0f) {
        ppem = static_cast<float>(std::abs(lf.lfHeight));
    }

    // Validate face name + width + weight + italic to guard against GDI HFONT handle recycling!
    uint64_t lfHash = ComputeFontKeyHash(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE) * sizeof(wchar_t),
        static_cast<uint64_t>(lf.lfWeight) ^ (static_cast<uint64_t>(lf.lfItalic) << 32));

    {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        auto it = g_gdiFontCache.find(hFont);
        if (it != g_gdiFontCache.end() &&
            it->second.lfHash == lfHash &&
            it->second.lfWidth == lf.lfWidth &&
            it->second.lfWeight == lf.lfWeight &&
            it->second.lfItalic == lf.lfItalic &&
            std::fabs(it->second.ppem - ppem) < 0.01f) {
            if (!it->second.supported || GetGlobalEngine().HasFace(it->second.faceKey)) {
                outInfo = it->second;
                return outInfo.supported;
            }
        }
    }

    // Extract font file binary from GDI. Try 'ttcf' (0x66637474) first for TrueType Collections (.ttc).
    constexpr DWORD kTagTtcf = 0x66637474u;
    DWORD tableTag = kTagTtcf;
    DWORD byteSize = GetFontData(hdc, tableTag, 0, nullptr, 0);
    if (byteSize == GDI_ERROR || byteSize < 16) {
        tableTag = 0;
        byteSize = GetFontData(hdc, 0, 0, nullptr, 0);
    }

    CachedGdiFontInfo info{};
    info.ppem = ppem;
    info.lfHash = lfHash;
    info.lfWidth = lf.lfWidth;
    info.lfWeight = lf.lfWeight;
    info.lfItalic = lf.lfItalic;
    info.supported = false;

    if (byteSize != GDI_ERROR && byteSize >= 16 && byteSize <= 64 * 1024 * 1024) {
        // Read GDI's exact 54-byte 'head' table so TTC sub-faces (e.g. 굴림/돋움/바탕/궁서) match 100% identically!
        constexpr DWORD kTagHead = 0x64616568u; // 'head' in little-endian GDI tag format
        uint8_t gdiHead[54]{};
        bool hasGdiHead = (GetFontData(hdc, kTagHead, 0, gdiHead, sizeof(gdiHead)) == sizeof(gdiHead));

        std::vector<uint8_t> fontBytes(byteSize);
        if (GetFontData(hdc, tableTag, 0, fontBytes.data(), byteSize) == byteSize) {
            bool wantBold   = (lf.lfWeight >= FW_SEMIBOLD);
            bool wantItalic = (lf.lfItalic != 0);

            uint64_t salt = ComputeFontKeyHash(lf.lfFaceName, wcslen(lf.lfFaceName) * sizeof(wchar_t),
                (wantBold ? 1ULL : 0ULL) | (wantItalic ? 2ULL : 0ULL));
            if (hasGdiHead) {
                salt = ComputeFontKeyHash(gdiHead, sizeof(gdiHead), salt);
            }
            uint64_t faceKey = ComputeFontKeyHash(fontBytes.data(), fontBytes.size(), salt);

            int32_t faceIdx = (tableTag == kTagTtcf) ? -1 : 0;
            if (GetGlobalEngine().RegisterOrGetFaceFromMemory(
                    faceKey, fontBytes.data(), fontBytes.size(), faceIdx,
                    lf.lfFaceName, wantBold, wantItalic,
                    hasGdiHead ? gdiHead : nullptr)) {
                info.faceKey = faceKey;
                info.supported = true;
                if (wantBold && outTm.tmWeight < FW_SEMIBOLD) {
                    info.synthFlags |= kSynthBold;
                }
                if (wantItalic && outTm.tmItalic == 0) {
                    info.synthFlags |= kSynthOblique;
                }
            }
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

    // Skip non-standard mapping modes or rotated/sheared world transforms
    if (GetMapMode(hdc) != MM_TEXT) return false;
    if (GetGraphicsMode(hdc) == GM_ADVANCED) {
        XFORM xf{};
        if (GetWorldTransform(hdc, &xf)) {
            if (std::fabs(xf.eM11 - 1.0f) > 0.001f || std::fabs(xf.eM22 - 1.0f) > 0.001f ||
                std::fabs(xf.eM12) > 0.001f || std::fabs(xf.eM21) > 0.001f) {
                return false;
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

    if (fontInfo.ppem < static_cast<float>(cfg.minPpem) || fontInfo.ppem > static_cast<float>(cfg.maxPpem)) {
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

    const bool isGlyphIndex = (options & ETO_GLYPH_INDEX) != 0;
    const bool isPdy        = (options & ETO_PDY) != 0;
    const bool allowColor   = (cfg.enableColorEmoji != 0);
    const bool faceIsColor  = engine.IsColorFont(fontInfo.faceKey);
    uint64_t emojiFallbackKey = 0;
    uint64_t cjkFallbackKey   = 0;

    auto getSystemEmojiFace = [&]() -> uint64_t {
        if (emojiFallbackKey == 0) {
            emojiFallbackKey = engine.EnsureSystemEmojiFace();
        }
        return emojiFallbackKey;
    };

    auto getSystemCjkFace = [&]() -> uint64_t {
        if (cjkFallbackKey == 0) {
            cjkFallbackKey = engine.EnsureSystemCjkFallbackFace();
        }
        return cjkFallbackKey;
    };

    COLORREF tc = GetTextColor(hdc);
    uint8_t fgR = GetRValue(tc);
    uint8_t fgG = GetGValue(tc);
    uint8_t fgB = GetBValue(tc);
    const float fgLuma = MacOSGammaBlender::ComputeLuma(fgR, fgG, fgB);

    struct PositionedGlyph {
        std::shared_ptr<const CachedGlyph> glyph;
        uint64_t activeFace = 0;
        uint32_t gidx = 0;
        uint32_t effSynth = 0;
        float posX = 0.0f;
        float posY = 0.0f;
    };

    std::vector<PositionedGlyph> glyphs;
    glyphs.reserve(c);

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

            // CRITICAL LEGACY WIN32 UI FIX:
            // When DrawTextW / ScriptTextOut / ComCtl32 / User32 shapes emojis via Uniscribe,
            // Windows GDI FontLink often routes emojis to monochrome 'Segoe UI Symbol' or monochrome
            // glyphs in 'Segoe UI'/'Malgun Gothic'! Reverse-map emoji glyph indices and upgrade
            // them to full-color Apple Color Emoji / Windows 11 COLRv1 seguiemj.ttf!
            if (allowColor && !faceIsColor && gidx != 0) {
                uint32_t emojiCp = engine.LookupEmojiCodepointForGlyph(fontInfo.faceKey, gidx);
                if (emojiCp != 0) {
                    uint64_t emFace = getSystemEmojiFace();
                    if (emFace != 0) {
                        uint32_t emGidx = engine.GetGlyphIndex(emFace, emojiCp);
                        if (emGidx != 0) {
                            activeFace = emFace;
                            gidx = emGidx;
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
                }
                if (consumedSurrogate) ++i;
                continue;
            }

            UINT nextIdx = consumedSurrogate ? (i + 2) : (i + 1);
            bool nextIsEmojiVS = (nextIdx < c && lpString[nextIdx] == 0xFE0F);
            bool nextIsTextVS  = (nextIdx < c && lpString[nextIdx] == 0xFE0E);
            gidx = engine.GetGlyphIndex(fontInfo.faceKey, cp);

            // macOS-style automatic color emoji fallback cascade for legacy GDI apps
            if (allowColor && !faceIsColor && !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS)) {
                uint64_t emFace = getSystemEmojiFace();
                if (emFace != 0) {
                    uint32_t emGidx = engine.GetGlyphIndex(emFace, cp);
                    if (emGidx != 0) {
                        activeFace = emFace;
                        gidx = emGidx;
                    }
                }
            } else if (gidx == 0 && cp >= 0x80) {
                // Automatic GDI FontLink fallback for Korean/CJK/Symbols when primary font lacks glyph
                uint64_t cjkFace = getSystemCjkFace();
                if (cjkFace != 0 && cjkFace != fontInfo.faceKey) {
                    uint32_t fbGidx = engine.GetGlyphIndex(cjkFace, cp);
                    if (fbGidx != 0) {
                        activeFace = cjkFace;
                        gidx = fbGidx;
                    }
                }
            }
        }

        if (!lpDx && !isGlyphIndex && prevFace == activeFace && prevGidx != 0 && gidx != 0) {
            penX += static_cast<float>(engine.GetKerning26_6(activeFace, prevGidx, gidx, fontInfo.ppem, fontInfo.ppem)) / 64.0f;
        }

        float drawX = penX + (pGoffset ? static_cast<float>(pGoffset[i].du) : 0.0f);
        float drawY = penY - (pGoffset ? static_cast<float>(pGoffset[i].dv) : 0.0f);

        uint32_t effSynth = (activeFace != fontInfo.faceKey) ? kSynthNone : fontInfo.synthFlags;
        auto cg = engine.RasterizeGlyph(activeFace, gidx, fontInfo.ppem, fontInfo.ppem,
                                        static_cast<float>(x) + drawX, effSynth, allowColor, fgR, fgG, fgB);
        if (cg) {
            glyphs.push_back({cg, activeFace, gidx, effSynth, drawX, drawY});
        }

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
    float startX = static_cast<float>(x);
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
                if (auto shifted = engine.RasterizeGlyph(pg.activeFace, pg.gidx, fontInfo.ppem, fontInfo.ppem,
                                                         startX + pg.posX, pg.effSynth, allowColor, fgR, fgG, fgB)) {
                    pg.glyph = std::move(shifted);
                }
            }
        }
    }

    // Vertical baseline calculation
    float baselineY = static_cast<float>(y);
    UINT vAlign = align & (TA_TOP | TA_BOTTOM | TA_BASELINE);
    if (vAlign == TA_TOP) {
        baselineY = static_cast<float>(y + tm.tmAscent);
    } else if (vAlign == TA_BOTTOM) {
        baselineY = static_cast<float>(y - tm.tmDescent);
    }

    int32_t minX = static_cast<int32_t>(std::floor(startX));
    int32_t maxX = static_cast<int32_t>(std::ceil(startX + totalAdvanceX)) + 2;
    int32_t minY = static_cast<int32_t>(std::floor(baselineY)) - tm.tmAscent - 2;
    int32_t maxY = static_cast<int32_t>(std::ceil(baselineY)) + tm.tmDescent + 2;

    for (const auto& pg : glyphs) {
        int32_t gx0 = static_cast<int32_t>(std::floor(startX + pg.posX)) + pg.glyph->bearingX;
        int32_t gy0 = static_cast<int32_t>(std::floor(baselineY + pg.posY + 0.5f)) - pg.glyph->bearingY;
        minX = std::min(minX, gx0);
        minY = std::min(minY, gy0);
        maxX = std::max(maxX, gx0 + pg.glyph->width);
        maxY = std::max(maxY, gy0 + pg.glyph->height);
    }

    RECT drawRect{ minX, minY, maxX, maxY };
    if (lprect && (options & ETO_OPAQUE)) {
        drawRect.left   = std::min(drawRect.left, lprect->left);
        drawRect.top    = std::min(drawRect.top, lprect->top);
        drawRect.right  = std::max(drawRect.right, lprect->right);
        drawRect.bottom = std::max(drawRect.bottom, lprect->bottom);
    }

    if (lprect && (options & ETO_CLIPPED)) {
        if (!IntersectRect(&drawRect, &drawRect, lprect)) {
            if (align & TA_UPDATECP) {
                MoveToEx(hdc, static_cast<int>(std::lround(startX + totalAdvanceX)), y, nullptr);
            }
            return true;
        }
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
    if (boxW > 4096 || boxH > 1024) return false;

    if (!t_dibScratch.EnsureSize(boxW, boxH)) {
        return false;
    }

    const int32_t stride = t_dibScratch.width * 4;
    uint8_t* dibBits = t_dibScratch.bits;

    const bool bkOpaque = (GetBkMode(hdc) == OPAQUE);
    const bool hasOpaqueFill = bkOpaque || (lprect && (options & ETO_OPAQUE));
    RECT fillRc{ 0, 0, 0, 0 };
    bool fullOpaqueCoverage = false;

    if (hasOpaqueFill) {
        if (lprect && (options & ETO_OPAQUE)) {
            IntersectRect(&fillRc, &drawRect, lprect);
        } else {
            RECT textBg{
                static_cast<LONG>(std::floor(startX)),
                static_cast<LONG>(std::floor(baselineY)) - tm.tmAscent,
                static_cast<LONG>(std::ceil(startX + totalAdvanceX)),
                static_cast<LONG>(std::ceil(baselineY)) + tm.tmDescent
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
        if (!BitBlt(t_dibScratch.memDC, 0, 0, boxW, boxH, hdc, drawRect.left, drawRect.top, SRCCOPY)) {
            return false;
        }
    }

    if (hasOpaqueFill && fillRc.right > fillRc.left && fillRc.bottom > fillRc.top) {
        COLORREF bk = GetBkColor(hdc);
        uint32_t bgPixel = 0xFF000000u |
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

    // Detect transparent 32-bit ARGB UxTheme buffered paint DCs (e.g. DWM glass / composited controls)
    // Check 4 corners instead of center so partially-drawn buffers are still detected accurately.
    bool isTransparentArgbSurface = false;
    if (!hasOpaqueFill && objType == OBJ_MEMDC && boxW >= 2 && boxH >= 2) {
        const uint32_t* topRow = reinterpret_cast<const uint32_t*>(dibBits);
        const uint32_t* botRow = reinterpret_cast<const uint32_t*>(
            dibBits + static_cast<size_t>(boxH - 1) * static_cast<size_t>(stride));
        isTransparentArgbSurface =
            (topRow[0] == 0u && topRow[boxW - 1] == 0u &&
             botRow[0] == 0u && botRow[boxW - 1] == 0u);
    }

    for (const auto& pg : glyphs) {
        const auto& g = *pg.glyph;
        if (g.width <= 0 || g.height <= 0 || g.pixels.empty()) continue;

        int32_t gx0 = static_cast<int32_t>(std::floor(startX + pg.posX)) + g.bearingX - drawRect.left;
        int32_t gy0 = static_cast<int32_t>(std::floor(baselineY + pg.posY + 0.5f)) - g.bearingY - drawRect.top;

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
                } else if (isTransparentArgbSurface) {
                    blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                } else {
                    blender->BlendGrayscaleBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                }
            }
        }
    }

    BitBlt(hdc, drawRect.left, drawRect.top, boxW, boxH, t_dibScratch.memDC, 0, 0, SRCCOPY);

    if (tm.tmUnderlined || tm.tmStruckOut) {
        HPEN pen = CreatePen(PS_SOLID, std::max<int>(1, static_cast<int>(fontInfo.ppem / 14.0f)), tc);
        if (pen) {
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            int x0 = static_cast<int>(std::lround(startX));
            int x1 = static_cast<int>(std::lround(startX + totalAdvanceX));
            if (tm.tmUnderlined) {
                int uy = static_cast<int>(std::lround(baselineY)) + std::max<int>(1, static_cast<int>(tm.tmDescent / 3));
                MoveToEx(hdc, x0, uy, nullptr);
                LineTo(hdc, x1, uy);
            }
            if (tm.tmStruckOut) {
                int sy = static_cast<int>(std::lround(baselineY)) - tm.tmAscent / 3;
                MoveToEx(hdc, x0, sy, nullptr);
                LineTo(hdc, x1, sy);
            }
            SelectObject(hdc, oldPen);
            DeleteObject(pen);
        }
    }

    if (align & TA_UPDATECP) {
        MoveToEx(hdc, static_cast<int>(std::lround(startX + totalAdvanceX)), y, nullptr);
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
        if (wlen > 0 && wlen <= 4096) {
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
        bool allOk = true;
        for (int i = 0; i < nstrings; ++i) {
            DWORD exCode = 0;
            const RECT* rc = (ppt[i].uiFlags & (ETO_OPAQUE | ETO_CLIPPED)) ? &ppt[i].rcl : nullptr;
            if (!SafeInvokeGdiRender(hdc, ppt[i].x, ppt[i].y, ppt[i].uiFlags, rc, ppt[i].lpstr, ppt[i].n, ppt[i].pdx, nullptr, &exCode)) {
                if (exCode != 0) state.RecordFaultAndTripBreaker(L"GDI::PolyTextOutW", exCode);
                allOk = false;
                break;
            }
        }
        if (allOk) return TRUE;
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
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() &&
        hdc && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192 && !isLogicalRtl)
    {
        ReentrancyGuard guard;
        DWORD exCode = 0;
        const INT* adv = piJustify ? piJustify : piAdvance;
        UINT opts = (fuOptions & ~ETO_PDY) | ETO_GLYPH_INDEX;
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
    return g_origScriptTextOut(hdc, psc, x, y, fuOptions, lprc, psa, pwcReserved,
                               iReserved, pwGlyphs, cGlyphs, piAdvance, piJustify, pGoffset);
}

static bool CreateAndEnableHook(void* target, void* detour, void** orig, void*& slot) {
    if (!target || slot != nullptr) return false;
    if (MH_CreateHook(target, detour, orig) == MH_OK) {
        if (MH_EnableHook(target) == MH_OK) {
            slot = target;
            return true;
        }
    }
    return false;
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

        // Hook Uniscribe ScriptTextOut inside gdi32full.dll (shared with usp10.dll on Windows 11!)
        ok |= CreateAndEnableHook(GetProcAddress(hFull, "ScriptTextOut"), &Hook_ScriptTextOut,
                                  reinterpret_cast<void**>(&g_origScriptTextOut), g_targetScriptTextOut);
    }

    if (hGdi) {
        auto hookIfDistinct = [&](const char* name, void* fullTarget, void* detour, void** orig, void*& slot) {
            void* p = reinterpret_cast<void*>(GetProcAddress(hGdi, name));
            if (p && p != fullTarget) {
                return CreateAndEnableHook(p, detour, orig, slot);
            }
            return false;
        };

        ok |= hookIfDistinct("ExtTextOutW",  g_targetExtTextOutW_Full,  &Hook_ExtTextOutW_Gdi,  reinterpret_cast<void**>(&g_origExtTextOutW_Gdi),  g_targetExtTextOutW_Gdi);
        hookIfDistinct      ("ExtTextOutA",  g_targetExtTextOutA_Full,  &Hook_ExtTextOutA_Gdi,  reinterpret_cast<void**>(&g_origExtTextOutA_Gdi),  g_targetExtTextOutA_Gdi);
        ok |= hookIfDistinct("TextOutW",     g_targetTextOutW_Full,     &Hook_TextOutW_Gdi,     reinterpret_cast<void**>(&g_origTextOutW_Gdi),     g_targetTextOutW_Gdi);
        hookIfDistinct      ("TextOutA",     g_targetTextOutA_Full,     &Hook_TextOutA_Gdi,     reinterpret_cast<void**>(&g_origTextOutA_Gdi),     g_targetTextOutA_Gdi);
        hookIfDistinct      ("PolyTextOutW", g_targetPolyTextOutW_Full, &Hook_PolyTextOutW_Gdi, reinterpret_cast<void**>(&g_origPolyTextOutW_Gdi), g_targetPolyTextOutW_Gdi);
    }

    // Fallback: if usp10.dll is loaded separately and ScriptTextOut wasn't found in gdi32full
    if (!g_targetScriptTextOut) {
        HMODULE hUsp = GetModuleHandleW(L"usp10.dll");
        if (hUsp) {
            ok |= CreateAndEnableHook(GetProcAddress(hUsp, "ScriptTextOut"), &Hook_ScriptTextOut,
                                      reinterpret_cast<void**>(&g_origScriptTextOut), g_targetScriptTextOut);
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
    rem(g_targetScriptTextOut);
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

    std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
    g_gdiFontCache.clear();
}

} // namespace saeot::hook
