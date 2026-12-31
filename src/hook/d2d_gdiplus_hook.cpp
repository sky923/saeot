#include "d2d_gdiplus_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_nfd.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_titlebar_layout.h"
#include "../engine/macos_color_emoji.h"

#include <dwrite.h>
#include <d2d1.h>
#include <d2d1_1.h>
#include <d2d1_2.h>
#include <d2d1_3.h>
#include "saeot_hook_api.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace saeot::hook {

// ============================================================================
// Direct2D 1.0 & 1.1+ (ID2D1RenderTarget + ID2D1DeviceContext) ClearType Override Hook
// Direct2D renders text through DirectWrite's IDWriteGlyphRunAnalysis (replaced by our
// FreeType engine), and we ALSO intercept SetTextAntialiasMode across HwndRT, DCRT,
// DxgiSurfaceRT, and modern ID2D1DeviceContext (WinUI 3, Explorer, Notepad, Terminal, Edge)
// so ClearType is never forced and grayscale antialiasing is applied consistently.
// ============================================================================
using FnD2D1CreateFactory        = HRESULT(WINAPI*)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS*, void**);
using FnD2D1CreateDevice         = HRESULT(WINAPI*)(IDXGIDevice*, const D2D1_CREATION_PROPERTIES*, ID2D1Device**);
using FnD2D1CreateDeviceContext  = HRESULT(WINAPI*)(IDXGISurface*, const D2D1_CREATION_PROPERTIES*, ID2D1DeviceContext**);
using FnSetTextAntialiasMode     = void(STDMETHODCALLTYPE*)(ID2D1RenderTarget*, D2D1_TEXT_ANTIALIAS_MODE);
using FnD2DDrawText              = void(STDMETHODCALLTYPE*)(ID2D1RenderTarget*, const WCHAR*, UINT32, IDWriteTextFormat*, const D2D1_RECT_F*, ID2D1Brush*, D2D1_DRAW_TEXT_OPTIONS, DWRITE_MEASURING_MODE);
using FnD2DDrawTextLayout        = void(STDMETHODCALLTYPE*)(ID2D1RenderTarget*, D2D1_POINT_2F, IDWriteTextLayout*, ID2D1Brush*, D2D1_DRAW_TEXT_OPTIONS);
using FnD2DDrawGlyphRun          = void(STDMETHODCALLTYPE*)(ID2D1RenderTarget*, D2D1_POINT_2F, const DWRITE_GLYPH_RUN*, ID2D1Brush*, DWRITE_MEASURING_MODE);
using FnD2DDcDrawGlyphRun        = void(STDMETHODCALLTYPE*)(ID2D1DeviceContext*, D2D1_POINT_2F, const DWRITE_GLYPH_RUN*, const DWRITE_GLYPH_RUN_DESCRIPTION*, ID2D1Brush*, DWRITE_MEASURING_MODE);
using FnCreateWicRT              = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, IWICBitmap*, const D2D1_RENDER_TARGET_PROPERTIES*, ID2D1RenderTarget**);
using FnCreateHwndRT             = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, const D2D1_RENDER_TARGET_PROPERTIES*, const D2D1_HWND_RENDER_TARGET_PROPERTIES*, ID2D1HwndRenderTarget**);
using FnCreateDxgiRT             = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, IDXGISurface*, const D2D1_RENDER_TARGET_PROPERTIES*, ID2D1RenderTarget**);
using FnCreateDcRT               = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, const D2D1_RENDER_TARGET_PROPERTIES*, ID2D1DCRenderTarget**);
using FnFacCreateDevice          = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IDXGIDevice*, ID2D1Device**);
using FnDevCreateDeviceContext   = HRESULT(STDMETHODCALLTYPE*)(ID2D1Device*, D2D1_DEVICE_CONTEXT_OPTIONS, ID2D1DeviceContext**);

static FnD2D1CreateFactory       g_origD2D1CreateFactory = nullptr;
static FnD2D1CreateDevice        g_origD2D1CreateDevice  = nullptr;
static FnD2D1CreateDeviceContext g_origD2D1CreateDevCtx  = nullptr;
static FnCreateWicRT             g_origCreateWicRT       = nullptr;
static FnCreateHwndRT            g_origCreateHwndRT      = nullptr;
static FnCreateDxgiRT            g_origCreateDxgiRT      = nullptr;
static FnCreateDcRT              g_origCreateDcRT        = nullptr;

static void* g_targetD2D1CreateFactory = nullptr;
static void* g_targetD2D1CreateDevice  = nullptr;
static void* g_targetD2D1CreateDevCtx  = nullptr;
static void* g_targetCreateWicRT       = nullptr;
static void* g_targetCreateHwndRT      = nullptr;
static void* g_targetCreateDxgiRT      = nullptr;
static void* g_targetCreateDcRT        = nullptr;

static std::atomic<bool> g_d2dFactoryHooked{false};
static std::atomic<bool> g_d2dDeviceHooked{false};
static std::atomic<bool> g_d2dLateProbeDone{false};

// Support up to 8 distinct COM vtable implementations across ID2D1Factory1..7, ID2D1Device0..6,
// ID2D1RenderTarget (WIC/DC/Hwnd/DXGI), and ID2D1DeviceContext (WinUI 3 / XAML / Notepad / Explorer).
static constexpr size_t kMaxSetTextAASlots = 8;
static std::mutex g_setTextAAMutex;
static void* g_targetSetTextAA[kMaxSetTextAASlots]{};
static FnSetTextAntialiasMode g_origSetTextAA[kMaxSetTextAASlots]{};
static void* g_targetDrawText[kMaxSetTextAASlots]{};
static FnD2DDrawText g_origDrawText[kMaxSetTextAASlots]{};
static void* g_targetDrawTextLayout[kMaxSetTextAASlots]{};
static FnD2DDrawTextLayout g_origDrawTextLayout[kMaxSetTextAASlots]{};
static void* g_targetDrawGlyphRun[kMaxSetTextAASlots]{};
static FnD2DDrawGlyphRun g_origDrawGlyphRun[kMaxSetTextAASlots]{};
static void* g_targetDcDrawGlyphRun[kMaxSetTextAASlots]{};
static FnD2DDcDrawGlyphRun g_origDcDrawGlyphRun[kMaxSetTextAASlots]{};
static void* g_targetFacCreateDev[kMaxSetTextAASlots]{};
static FnFacCreateDevice g_origFacCreateDev[kMaxSetTextAASlots]{};
static void* g_targetDevCreateCtx[kMaxSetTextAASlots]{};
static FnDevCreateDeviceContext g_origDevCreateCtx[kMaxSetTextAASlots]{};

static void Dispatch_SetTextAntialiasMode(size_t slot, ID2D1RenderTarget* self, D2D1_TEXT_ANTIALIAS_MODE mode) {
    if (GetHookState().IsD2DActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            if (cfg.renderMode == kRenderModeMacOSGrayscale) {
                if (mode == D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE || mode == D2D1_TEXT_ANTIALIAS_MODE_DEFAULT) {
                    mode = D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE;
                }
            } else if (cfg.renderMode == kRenderModeAliasedMono) {
                mode = D2D1_TEXT_ANTIALIAS_MODE_ALIASED;
            }
        }
    }
    if (g_origSetTextAA[slot]) {
        g_origSetTextAA[slot](self, mode);
    }
}

static inline D2D1_DRAW_TEXT_OPTIONS EnableColorFontIfEligible(
    ID2D1RenderTarget* self, D2D1_DRAW_TEXT_OPTIONS options) noexcept
{
    if (self && (options & D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT) == 0 &&
        GetHookState().IsD2DActive() &&
        GetHookState().GetEffectiveConfig().enableColorEmoji != 0 &&
        self->GetPixelFormat().format != DXGI_FORMAT_A8_UNORM) {
        return static_cast<D2D1_DRAW_TEXT_OPTIONS>(options | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    return options;
}

static void DrawD2dNfdIndicatorsIfNeeded(
    ID2D1RenderTarget* rt,
    D2D1_POINT_2F baselineOrigin,
    const DWRITE_GLYPH_RUN* glyphRun,
    const DWRITE_GLYPH_RUN_DESCRIPTION* desc,
    ID2D1Brush* foregroundBrush)
{
    if (!rt || !glyphRun || !foregroundBrush || glyphRun->glyphCount == 0u || glyphRun->glyphCount > 8192u) {
        return;
    }
    auto& state = GetHookState();
    if (!state.IsD2DActive() || state.GetNfdRenderMode() != kNfdRenderNfcDotted) {
        return;
    }
    const SaeotNfdIndicatorConfig indCfg = state.GetNfdIndicatorConfig();
    if (indCfg.alpha == 0u) return;

    const bool isRtl = (glyphRun->bidiLevel & 1) != 0;
    std::vector<uint8_t> isNfd;
    bool hasNfd = false;

    // 1. Direct glyphRunDescription (ID2D1DeviceContext::DrawGlyphRun — WinUI 3 / XAML / Explorer / Notepad!)
    if (desc && desc->string && desc->stringLength >= 2u) {
        hasNfd = BuildNfdGlyphMaskFromClusterMap(
            desc->string, desc->stringLength, desc->clusterMap, glyphRun->glyphCount, isRtl, isNfd);
    }

    // 2. Active per-thread TLS description from IDWriteTextLayout::Draw / ID2D1RenderTarget::DrawText
    if (!hasNfd) {
        if (const ActiveDWriteNfdContext* tlsCtx = GetActiveDWriteNfdContext()) {
            if (tlsCtx->glyphRunDesc && (!tlsCtx->glyphRun || tlsCtx->glyphRun == glyphRun)) {
                const auto* td = static_cast<const DWRITE_GLYPH_RUN_DESCRIPTION*>(tlsCtx->glyphRunDesc);
                if (td->string && td->stringLength >= 2u) {
                    hasNfd = BuildNfdGlyphMaskFromClusterMap(
                        td->string, td->stringLength, td->clusterMap, glyphRun->glyphCount, isRtl, isNfd);
                }
            }
            if (!hasNfd && tlsCtx->drawTextStr && tlsCtx->drawTextLen >= 2u) {
                hasNfd = BuildNfdGlyphMaskFromClusterMap(
                    tlsCtx->drawTextStr, tlsCtx->drawTextLen, nullptr, glyphRun->glyphCount, isRtl, isNfd);
            }
        }
    }

    // 3. Fallback to DirectWrite TextAnalyzer::GetGlyphs ring buffer (direct DWrite callers with null desc)
    if (!hasNfd && glyphRun->fontFace && glyphRun->glyphIndices) {
        hasNfd = LookupDwNfdGlyphRunMask(glyphRun->fontFace, glyphRun->glyphIndices, glyphRun->glyphCount, isNfd);
    }

    if (!hasNfd || isNfd.size() != glyphRun->glyphCount) return;

    // Compute physical pixel scale (DIPs -> physical device pixels) so dotSizePx is razor-sharp at every DPI!
    float dpiX = 96.0f, dpiY = 96.0f;
    rt->GetDpi(&dpiX, &dpiY);
    if (dpiX < 1.0f) dpiX = 96.0f;
    if (dpiY < 1.0f) dpiY = 96.0f;
    float unitScaleX = dpiX / 96.0f;
    float unitScaleY = dpiY / 96.0f;
    {
        ID2D1DeviceContext* dc = nullptr;
        if (SUCCEEDED(rt->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc))) && dc) {
            if (dc->GetUnitMode() == D2D1_UNIT_MODE_PIXELS) {
                unitScaleX = 1.0f;
                unitScaleY = 1.0f;
            }
            dc->Release();
        }
    }
    D2D1_MATRIX_3X2_F xf{};
    rt->GetTransform(&xf);
    const float xfScaleX = std::hypot(xf._11, xf._12);
    const float xfScaleY = std::hypot(xf._21, xf._22);
    const float scaleX = std::clamp(unitScaleX * ((xfScaleX > 0.05f) ? xfScaleX : 1.0f), 0.25f, 8.0f);
    const float scaleY = std::clamp(unitScaleY * ((xfScaleY > 0.05f) ? xfScaleY : 1.0f), 0.25f, 8.0f);
    const float invScaleX = 1.0f / scaleX;
    const float invScaleY = 1.0f / scaleY;

    // Font vertical metrics in DIPs for accurate top (0%) .. bottom (100%) character box positioning
    const float emDip = (glyphRun->fontEmSize > 0.5f) ? glyphRun->fontEmSize : 12.0f;
    float ascentDip  = emDip * 0.80f;
    float descentDip = emDip * 0.22f;
    if (glyphRun->fontFace) {
        DWRITE_FONT_METRICS fm{};
        glyphRun->fontFace->GetMetrics(&fm);
        if (fm.designUnitsPerEm > 0u) {
            const float s = emDip / static_cast<float>(fm.designUnitsPerEm);
            ascentDip  = std::max(1.0f, static_cast<float>(fm.ascent) * s);
            descentDip = std::max(1.0f, static_cast<float>(fm.descent) * s);
        }
    }

    // Prepare brush honoring indCfg.alpha and indCfg.inheritAlpha
    const float cfgAlphaF = static_cast<float>(indCfg.alpha) / 255.0f;
    ID2D1Brush* drawBrush = foregroundBrush;
    ID2D1SolidColorBrush* tempSolidBrush = nullptr;
    bool modifiedOrigOpacity = false;
    const float savedOpacity = foregroundBrush->GetOpacity();

    if (indCfg.inheritAlpha) {
        foregroundBrush->SetOpacity(savedOpacity * cfgAlphaF);
        modifiedOrigOpacity = true;
    } else {
        ID2D1SolidColorBrush* solidOrig = nullptr;
        if (SUCCEEDED(foregroundBrush->QueryInterface(__uuidof(ID2D1SolidColorBrush), reinterpret_cast<void**>(&solidOrig))) && solidOrig) {
            D2D1_COLOR_F col = solidOrig->GetColor();
            col.a = cfgAlphaF;
            solidOrig->Release();
            if (SUCCEEDED(rt->CreateSolidColorBrush(col, &tempSolidBrush)) && tempSolidBrush) {
                drawBrush = tempSolidBrush;
            }
        }
        if (!tempSolidBrush) {
            foregroundBrush->SetOpacity(cfgAlphaF);
            modifiedOrigOpacity = true;
        }
    }

    const D2D1_ANTIALIAS_MODE savedAa = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    float penX = baselineOrigin.x;
    for (UINT32 i = 0u; i < glyphRun->glyphCount; ++i) {
        float adv = 0.0f;
        if (glyphRun->glyphAdvances) {
            adv = glyphRun->glyphAdvances[i];
        } else if (glyphRun->fontFace && glyphRun->glyphIndices) {
            DWRITE_GLYPH_METRICS gm{};
            if (SUCCEEDED(glyphRun->fontFace->GetDesignGlyphMetrics(&glyphRun->glyphIndices[i], 1u, &gm, glyphRun->isSideways))) {
                DWRITE_FONT_METRICS fm{};
                glyphRun->fontFace->GetMetrics(&fm);
                if (fm.designUnitsPerEm > 0u) {
                    adv = static_cast<float>(gm.advanceWidth) * emDip / static_cast<float>(fm.designUnitsPerEm);
                }
            }
        }
        if (isRtl) penX -= adv;

        const float offX = glyphRun->glyphOffsets ? glyphRun->glyphOffsets[i].advanceOffset : 0.0f;
        const float offY = glyphRun->glyphOffsets ? glyphRun->glyphOffsets[i].ascenderOffset : 0.0f;
        const float gxDip = penX + (isRtl ? -offX : offX);
        const float gyDip = baselineOrigin.y - offY;

        if (isNfd[i] != 0u && (adv > 0.01f || i == 0u || isNfd[i - 1u] == 0u)) {
            const float effAdv = std::max(adv, 2.0f * invScaleX);
            const int32_t cLeft  = static_cast<int32_t>(std::lround(gxDip * scaleX));
            const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround((gxDip + effAdv) * scaleX)));
            const int32_t cTop   = static_cast<int32_t>(std::floor((gyDip - ascentDip) * scaleY));
            const int32_t cBot   = static_cast<int32_t>(std::ceil((gyDip + descentDip) * scaleY));
            ForEachNfdIndicatorRect(indCfg, cLeft, cTop, cRight, cBot,
                [&](int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1) noexcept {
                    const D2D1_RECT_F rc{
                        static_cast<FLOAT>(rx0) * invScaleX,
                        static_cast<FLOAT>(ry0) * invScaleY,
                        static_cast<FLOAT>(rx1) * invScaleX,
                        static_cast<FLOAT>(ry1) * invScaleY
                    };
                    rt->FillRectangle(rc, drawBrush);
                });
        }

        if (!isRtl) penX += adv;
    }

    rt->SetAntialiasMode(savedAa);
    if (modifiedOrigOpacity) {
        foregroundBrush->SetOpacity(savedOpacity);
    }
    if (tempSolidBrush) {
        tempSolidBrush->Release();
    }
}

static void DrawD2dDeferredNfdCells(
    ID2D1RenderTarget* rt,
    const std::vector<D2dDeferredNfdCell>& cells,
    ID2D1Brush* foregroundBrush,
    const D2D1_RECT_F* clipRect)
{
    if (!rt || cells.empty() || !foregroundBrush) return;
    auto& state = GetHookState();
    if (!state.IsD2DActive() || state.GetNfdRenderMode() != kNfdRenderNfcDotted) return;
    const SaeotNfdIndicatorConfig indCfg = state.GetNfdIndicatorConfig();
    if (indCfg.alpha == 0u) return;

    float dpiX = 96.0f, dpiY = 96.0f;
    rt->GetDpi(&dpiX, &dpiY);
    if (dpiX < 1.0f) dpiX = 96.0f;
    if (dpiY < 1.0f) dpiY = 96.0f;
    float unitScaleX = dpiX / 96.0f;
    float unitScaleY = dpiY / 96.0f;
    {
        ID2D1DeviceContext* dc = nullptr;
        if (SUCCEEDED(rt->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc))) && dc) {
            if (dc->GetUnitMode() == D2D1_UNIT_MODE_PIXELS) {
                unitScaleX = 1.0f;
                unitScaleY = 1.0f;
            }
            dc->Release();
        }
    }
    D2D1_MATRIX_3X2_F xf{};
    rt->GetTransform(&xf);
    const float xfScaleX = std::hypot(xf._11, xf._12);
    const float xfScaleY = std::hypot(xf._21, xf._22);
    const float scaleX = std::clamp(unitScaleX * ((xfScaleX > 0.05f) ? xfScaleX : 1.0f), 0.25f, 8.0f);
    const float scaleY = std::clamp(unitScaleY * ((xfScaleY > 0.05f) ? xfScaleY : 1.0f), 0.25f, 8.0f);
    const float invScaleX = 1.0f / scaleX;
    const float invScaleY = 1.0f / scaleY;

    const float cfgAlphaF = static_cast<float>(indCfg.alpha) / 255.0f;
    ID2D1Brush* drawBrush = foregroundBrush;
    ID2D1SolidColorBrush* tempSolidBrush = nullptr;
    bool modifiedOrigOpacity = false;
    const float savedOpacity = foregroundBrush->GetOpacity();

    if (indCfg.inheritAlpha) {
        foregroundBrush->SetOpacity(savedOpacity * cfgAlphaF);
        modifiedOrigOpacity = true;
    } else {
        ID2D1SolidColorBrush* solidOrig = nullptr;
        if (SUCCEEDED(foregroundBrush->QueryInterface(__uuidof(ID2D1SolidColorBrush), reinterpret_cast<void**>(&solidOrig))) && solidOrig) {
            D2D1_COLOR_F col = solidOrig->GetColor();
            col.a = cfgAlphaF;
            solidOrig->Release();
            if (SUCCEEDED(rt->CreateSolidColorBrush(col, &tempSolidBrush)) && tempSolidBrush) {
                drawBrush = tempSolidBrush;
            }
        }
        if (!tempSolidBrush) {
            foregroundBrush->SetOpacity(cfgAlphaF);
            modifiedOrigOpacity = true;
        }
    }

    if (clipRect) {
        rt->PushAxisAlignedClip(*clipRect, D2D1_ANTIALIAS_MODE_ALIASED);
    }
    const D2D1_ANTIALIAS_MODE savedAa = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    for (const auto& cell : cells) {
        const int32_t cLeft  = static_cast<int32_t>(std::lround(cell.leftDip * scaleX));
        const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround(cell.rightDip * scaleX)));
        const int32_t cTop   = static_cast<int32_t>(std::floor(cell.topDip * scaleY));
        const int32_t cBot   = static_cast<int32_t>(std::ceil(cell.bottomDip * scaleY));
        ForEachNfdIndicatorRect(indCfg, cLeft, cTop, cRight, cBot,
            [&](int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1) noexcept {
                const D2D1_RECT_F rc{
                    static_cast<FLOAT>(rx0) * invScaleX,
                    static_cast<FLOAT>(ry0) * invScaleY,
                    static_cast<FLOAT>(rx1) * invScaleX,
                    static_cast<FLOAT>(ry1) * invScaleY
                };
                rt->FillRectangle(rc, drawBrush);
            });
    }

    rt->SetAntialiasMode(savedAa);
    if (clipRect) {
        rt->PopAxisAlignedClip();
    }
    if (modifiedOrigOpacity) {
        foregroundBrush->SetOpacity(savedOpacity);
    }
    if (tempSolidBrush) {
        tempSolidBrush->Release();
    }
}

static void Dispatch_D2DDrawText(
    size_t slot, ID2D1RenderTarget* self,
    const WCHAR* string, UINT32 stringLength, IDWriteTextFormat* textFormat,
    const D2D1_RECT_F* layoutRect, ID2D1Brush* defaultFillBrush,
    D2D1_DRAW_TEXT_OPTIONS options, DWRITE_MEASURING_MODE measuringMode)
{
    const bool active = GetHookState().IsD2DActive();
    LARGE_INTEGER t0{};
    if (active) QueryPerformanceCounter(&t0);
    options = EnableColorFontIfEligible(self, options);
    const bool trackNfd = active && !GetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun) &&
                          string && stringLength >= 2u && defaultFillBrush &&
                          GetHookState().GetNfdRenderMode() == kNfdRenderNfcDotted &&
                          MightContainNfdSequence(string, stringLength);
    if (g_origDrawText[slot]) {
        if (trackNfd) {
            std::vector<D2dDeferredNfdCell> deferredCells;
            SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, true);
            {
                ScopedActiveDWriteNfdContext nfdCtx(nullptr, nullptr, string, stringLength, &deferredCells);
                g_origDrawText[slot](self, string, stringLength, textFormat, layoutRect, defaultFillBrush, options, measuringMode);
            }
            if (!deferredCells.empty() && !IsHookProcessTerminating()) {
                const D2D1_RECT_F* clip = ((options & D2D1_DRAW_TEXT_OPTIONS_CLIP) != 0) ? layoutRect : nullptr;
                DrawD2dDeferredNfdCells(self, deferredCells, defaultFillBrush, clip);
            }
            SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, false);
        } else {
            g_origDrawText[slot](self, string, stringLength, textFormat, layoutRect, defaultFillBrush, options, measuringMode);
        }
    }
    if (active) {
        LARGE_INTEGER t1{};
        QueryPerformanceCounter(&t1);
        GetHookState().RecordD2dGpuCall((t1.QuadPart > t0.QuadPart) ? (t1.QuadPart - t0.QuadPart) : 0);
    }
}

static void Dispatch_D2DDrawTextLayout(
    size_t slot, ID2D1RenderTarget* self,
    D2D1_POINT_2F origin, IDWriteTextLayout* textLayout,
    ID2D1Brush* defaultFillBrush, D2D1_DRAW_TEXT_OPTIONS options)
{
    const bool active = GetHookState().IsD2DActive();
    LARGE_INTEGER t0{};
    if (active) QueryPerformanceCounter(&t0);
    options = EnableColorFontIfEligible(self, options);
    const bool trackNfd = active && !GetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun) &&
                          textLayout && defaultFillBrush &&
                          GetHookState().GetNfdRenderMode() == kNfdRenderNfcDotted &&
                          IsTrackedDWriteNfdTextLayout(textLayout);
    if (g_origDrawTextLayout[slot]) {
        if (trackNfd) {
            std::vector<D2dDeferredNfdCell> deferredCells;
            SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, true);
            {
                ScopedActiveDWriteNfdContext nfdCtx(nullptr, nullptr, nullptr, 0u, &deferredCells);
                g_origDrawTextLayout[slot](self, origin, textLayout, defaultFillBrush, options);
            }
            if (!deferredCells.empty() && !IsHookProcessTerminating()) {
                D2D1_RECT_F clipRc{};
                const D2D1_RECT_F* clip = nullptr;
                if ((options & D2D1_DRAW_TEXT_OPTIONS_CLIP) != 0) {
                    clipRc = { origin.x, origin.y, origin.x + textLayout->GetMaxWidth(), origin.y + textLayout->GetMaxHeight() };
                    clip = &clipRc;
                }
                DrawD2dDeferredNfdCells(self, deferredCells, defaultFillBrush, clip);
            }
            SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, false);
        } else {
            g_origDrawTextLayout[slot](self, origin, textLayout, defaultFillBrush, options);
        }
    }
    if (active) {
        LARGE_INTEGER t1{};
        QueryPerformanceCounter(&t1);
        GetHookState().RecordD2dGpuCall((t1.QuadPart > t0.QuadPart) ? (t1.QuadPart - t0.QuadPart) : 0);
    }
}

static void Dispatch_D2DDrawGlyphRun(
    size_t slot, ID2D1RenderTarget* self,
    D2D1_POINT_2F baselineOrigin, const DWRITE_GLYPH_RUN* glyphRun,
    ID2D1Brush* foregroundBrush, DWRITE_MEASURING_MODE measuringMode)
{
    if (!g_origDrawGlyphRun[slot]) return;
    if (IsHookProcessTerminating() || GetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun)) {
        g_origDrawGlyphRun[slot](self, baselineOrigin, glyphRun, foregroundBrush, measuringMode);
        return;
    }
    SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, true);
    g_origDrawGlyphRun[slot](self, baselineOrigin, glyphRun, foregroundBrush, measuringMode);
    if (!IsHookProcessTerminating()) {
        DrawD2dNfdIndicatorsIfNeeded(self, baselineOrigin, glyphRun, nullptr, foregroundBrush);
    }
    SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, false);
}

static void Dispatch_D2DDcDrawGlyphRun(
    size_t slot, ID2D1DeviceContext* self,
    D2D1_POINT_2F baselineOrigin, const DWRITE_GLYPH_RUN* glyphRun,
    const DWRITE_GLYPH_RUN_DESCRIPTION* glyphRunDescription,
    ID2D1Brush* foregroundBrush, DWRITE_MEASURING_MODE measuringMode)
{
    if (!g_origDcDrawGlyphRun[slot]) return;
    if (IsHookProcessTerminating() || GetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun)) {
        g_origDcDrawGlyphRun[slot](self, baselineOrigin, glyphRun, glyphRunDescription, foregroundBrush, measuringMode);
        return;
    }
    SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, true);
    g_origDcDrawGlyphRun[slot](self, baselineOrigin, glyphRun, glyphRunDescription, foregroundBrush, measuringMode);
    if (!IsHookProcessTerminating()) {
        DrawD2dNfdIndicatorsIfNeeded(self, baselineOrigin, glyphRun, glyphRunDescription, foregroundBrush);
    }
    SetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun, false);
}

static void HookD2DDeviceOnce(ID2D1Device* dev);
static void ConfigureAndHookRenderTarget(ID2D1RenderTarget* rt);

static HRESULT Dispatch_FacCreateDevice(size_t slot, IUnknown* self, IDXGIDevice* dxgiDev, ID2D1Device** outDev) {
    if (!g_origFacCreateDev[slot]) return E_FAIL;
    if (IsHookProcessTerminating()) return g_origFacCreateDev[slot](self, dxgiDev, outDev);
    HRESULT hr = g_origFacCreateDev[slot](self, dxgiDev, outDev);
    if (SUCCEEDED(hr) && outDev && *outDev && !IsHookProcessTerminating()) {
        HookD2DDeviceOnce(*outDev);
    }
    return hr;
}

static HRESULT Dispatch_DevCreateDeviceContext(size_t slot, ID2D1Device* self, D2D1_DEVICE_CONTEXT_OPTIONS options, ID2D1DeviceContext** outCtx) {
    if (!g_origDevCreateCtx[slot]) return E_FAIL;
    if (IsHookProcessTerminating()) return g_origDevCreateCtx[slot](self, options, outCtx);
    HRESULT hr = g_origDevCreateCtx[slot](self, options, outCtx);
    if (SUCCEEDED(hr) && outCtx && *outCtx && !IsHookProcessTerminating()) {
        ConfigureAndHookRenderTarget(*outCtx);
    }
    return hr;
}

#define SAEOT_D2D_RT_THUNKS(N) \
    static void STDMETHODCALLTYPE Hook_SetTextAA_##N(ID2D1RenderTarget* s, D2D1_TEXT_ANTIALIAS_MODE m) { Dispatch_SetTextAntialiasMode(N, s, m); } \
    static void STDMETHODCALLTYPE Hook_D2DDrawText_##N(ID2D1RenderTarget* s, const WCHAR* st, UINT32 l, IDWriteTextFormat* tf, const D2D1_RECT_F* r, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o, DWRITE_MEASURING_MODE mm) { Dispatch_D2DDrawText(N, s, st, l, tf, r, b, o, mm); } \
    static void STDMETHODCALLTYPE Hook_D2DDrawTextLayout_##N(ID2D1RenderTarget* s, D2D1_POINT_2F pt, IDWriteTextLayout* tl, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o) { Dispatch_D2DDrawTextLayout(N, s, pt, tl, b, o); } \
    static void STDMETHODCALLTYPE Hook_D2DDrawGlyphRun_##N(ID2D1RenderTarget* s, D2D1_POINT_2F pt, const DWRITE_GLYPH_RUN* gr, ID2D1Brush* b, DWRITE_MEASURING_MODE mm) { Dispatch_D2DDrawGlyphRun(N, s, pt, gr, b, mm); } \
    static void STDMETHODCALLTYPE Hook_D2DDcDrawGlyphRun_##N(ID2D1DeviceContext* s, D2D1_POINT_2F pt, const DWRITE_GLYPH_RUN* gr, const DWRITE_GLYPH_RUN_DESCRIPTION* d, ID2D1Brush* b, DWRITE_MEASURING_MODE mm) { Dispatch_D2DDcDrawGlyphRun(N, s, pt, gr, d, b, mm); } \
    static HRESULT STDMETHODCALLTYPE Hook_FacCreateDev_##N(IUnknown* s, IDXGIDevice* dx, ID2D1Device** od) { return Dispatch_FacCreateDevice(N, s, dx, od); } \
    static HRESULT STDMETHODCALLTYPE Hook_DevCreateCtx_##N(ID2D1Device* s, D2D1_DEVICE_CONTEXT_OPTIONS o, ID2D1DeviceContext** oc) { return Dispatch_DevCreateDeviceContext(N, s, o, oc); }

SAEOT_D2D_RT_THUNKS(0)
SAEOT_D2D_RT_THUNKS(1)
SAEOT_D2D_RT_THUNKS(2)
SAEOT_D2D_RT_THUNKS(3)
SAEOT_D2D_RT_THUNKS(4)
SAEOT_D2D_RT_THUNKS(5)
SAEOT_D2D_RT_THUNKS(6)
SAEOT_D2D_RT_THUNKS(7)
#undef SAEOT_D2D_RT_THUNKS

static void* const kSetTextAADetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_SetTextAA_0), reinterpret_cast<void*>(&Hook_SetTextAA_1),
    reinterpret_cast<void*>(&Hook_SetTextAA_2), reinterpret_cast<void*>(&Hook_SetTextAA_3),
    reinterpret_cast<void*>(&Hook_SetTextAA_4), reinterpret_cast<void*>(&Hook_SetTextAA_5),
    reinterpret_cast<void*>(&Hook_SetTextAA_6), reinterpret_cast<void*>(&Hook_SetTextAA_7),
};
static void* const kDrawTextDetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_D2DDrawText_0), reinterpret_cast<void*>(&Hook_D2DDrawText_1),
    reinterpret_cast<void*>(&Hook_D2DDrawText_2), reinterpret_cast<void*>(&Hook_D2DDrawText_3),
    reinterpret_cast<void*>(&Hook_D2DDrawText_4), reinterpret_cast<void*>(&Hook_D2DDrawText_5),
    reinterpret_cast<void*>(&Hook_D2DDrawText_6), reinterpret_cast<void*>(&Hook_D2DDrawText_7),
};
static void* const kDrawTextLayoutDetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_0), reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_1),
    reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_2), reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_3),
    reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_4), reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_5),
    reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_6), reinterpret_cast<void*>(&Hook_D2DDrawTextLayout_7),
};
static void* const kDrawGlyphRunDetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_0), reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_1),
    reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_2), reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_3),
    reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_4), reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_5),
    reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_6), reinterpret_cast<void*>(&Hook_D2DDrawGlyphRun_7),
};
static void* const kDcDrawGlyphRunDetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_0), reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_1),
    reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_2), reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_3),
    reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_4), reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_5),
    reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_6), reinterpret_cast<void*>(&Hook_D2DDcDrawGlyphRun_7),
};
static void* const kFacCreateDevDetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_FacCreateDev_0), reinterpret_cast<void*>(&Hook_FacCreateDev_1),
    reinterpret_cast<void*>(&Hook_FacCreateDev_2), reinterpret_cast<void*>(&Hook_FacCreateDev_3),
    reinterpret_cast<void*>(&Hook_FacCreateDev_4), reinterpret_cast<void*>(&Hook_FacCreateDev_5),
    reinterpret_cast<void*>(&Hook_FacCreateDev_6), reinterpret_cast<void*>(&Hook_FacCreateDev_7),
};
static void* const kDevCreateCtxDetours[kMaxSetTextAASlots] = {
    reinterpret_cast<void*>(&Hook_DevCreateCtx_0), reinterpret_cast<void*>(&Hook_DevCreateCtx_1),
    reinterpret_cast<void*>(&Hook_DevCreateCtx_2), reinterpret_cast<void*>(&Hook_DevCreateCtx_3),
    reinterpret_cast<void*>(&Hook_DevCreateCtx_4), reinterpret_cast<void*>(&Hook_DevCreateCtx_5),
    reinterpret_cast<void*>(&Hook_DevCreateCtx_6), reinterpret_cast<void*>(&Hook_DevCreateCtx_7),
};

static bool IsAddressInD2DModule(const void* addr) noexcept {
    if (!addr) return false;
    HMODULE hMod = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(addr), &hMod) || !hMod) {
        return false;
    }
    return hMod == GetModuleHandleW(L"d2d1.dll");
}

template <typename FnType>
static bool QueueHookRtSlotLocked(
    void* fnPtr,
    void* (&targets)[kMaxSetTextAASlots],
    FnType (&origs)[kMaxSetTextAASlots],
    void* const (&detours)[kMaxSetTextAASlots])
{
    if (!fnPtr || !IsAddressInD2DModule(fnPtr)) return false;
    size_t freeSlot = kMaxSetTextAASlots;
    for (size_t i = 0; i < kMaxSetTextAASlots; ++i) {
        if (targets[i] == fnPtr) return false;
        if (!targets[i] && freeSlot == kMaxSetTextAASlots) freeSlot = i;
    }
    if (freeSlot >= kMaxSetTextAASlots) return false;
    if (MH_CreateHook(fnPtr, detours[freeSlot], reinterpret_cast<void**>(&origs[freeSlot])) == MH_OK) {
        if (MH_QueueEnableHook(fnPtr) == MH_OK) {
            targets[freeSlot] = fnPtr;
            return true;
        }
    }
    return false;
}

static void ConfigureAndHookRenderTarget(ID2D1RenderTarget* rt) {
    if (!rt) return;

    // Hook verified Windows 11 SDK 10.0.26100.0 d2d1.h / d2d1_1.h slots:
    //   ID2D1RenderTarget: slot 27 = DrawText, slot 28 = DrawTextLayout, slot 29 = DrawGlyphRun, slot 34 = SetTextAntialiasMode
    //   ID2D1DeviceContext: slot 82 = DrawGlyphRun(with glyphRunDescription)
    void** vtbl = *reinterpret_cast<void***>(rt);
    ID2D1DeviceContext* dc = nullptr;
    void** dcVtbl = nullptr;
    if (SUCCEEDED(rt->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc))) && dc) {
        dcVtbl = *reinterpret_cast<void***>(dc);
    }

    if (vtbl || dcVtbl) {
        bool queuedAny = false;
        {
            std::lock_guard<std::mutex> lock(g_setTextAAMutex);
            if (vtbl) {
                queuedAny |= QueueHookRtSlotLocked(vtbl[34], g_targetSetTextAA,      g_origSetTextAA,      kSetTextAADetours);
                queuedAny |= QueueHookRtSlotLocked(vtbl[27], g_targetDrawText,       g_origDrawText,       kDrawTextDetours);
                queuedAny |= QueueHookRtSlotLocked(vtbl[28], g_targetDrawTextLayout, g_origDrawTextLayout, kDrawTextLayoutDetours);
                queuedAny |= QueueHookRtSlotLocked(vtbl[29], g_targetDrawGlyphRun,   g_origDrawGlyphRun,   kDrawGlyphRunDetours);
            }
            if (dcVtbl) {
                queuedAny |= QueueHookRtSlotLocked(dcVtbl[82], g_targetDcDrawGlyphRun, g_origDcDrawGlyphRun, kDcDrawGlyphRunDetours);
            }
        }
        if (queuedAny) {
            WaitForOsLoaderLockDrain();
            MH_ApplyQueued();
        }
    }
    if (dc) {
        dc->Release();
    }

    // Immediately configure newly created render target to match active Saeot pixel mode
    if (GetHookState().IsD2DActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            if (cfg.renderMode == kRenderModeMacOSGrayscale) {
                rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            } else if (cfg.renderMode == kRenderModeAliasedMono) {
                rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_ALIASED);
            }
        }
    }
}

static void HookD2DDeviceOnce(ID2D1Device* dev) {
    if (!dev || g_d2dDeviceHooked.exchange(true)) return;
    bool queuedAny = false;
    {
        std::lock_guard<std::mutex> lock(g_setTextAAMutex);
        auto tryHookDevSlot = [&](REFIID iid, size_t slotIdx) {
            IUnknown* sub = nullptr;
            if (SUCCEEDED(dev->QueryInterface(iid, reinterpret_cast<void**>(&sub))) && sub) {
                void** vt = *reinterpret_cast<void***>(sub);
                if (vt && vt[slotIdx]) {
                    queuedAny |= QueueHookRtSlotLocked(vt[slotIdx], g_targetDevCreateCtx, g_origDevCreateCtx, kDevCreateCtxDetours);
                }
                sub->Release();
            }
        };
        // Verified Windows 11 SDK 10.0.26100.0 d2d1_1..3.h ID2D1Device0..6::CreateDeviceContext slots:
        //   Device0=4, Device1=11, Device2=12 (NOT 14=GetDxgiDevice!), Device3=15,
        //   Device4=16 (NOT 18=GetMaximumColorGlyphCacheMemory!), Device5=19, Device6=20
        void** vtbl0 = *reinterpret_cast<void***>(dev);
        if (vtbl0 && vtbl0[4]) {
            queuedAny |= QueueHookRtSlotLocked(vtbl0[4], g_targetDevCreateCtx, g_origDevCreateCtx, kDevCreateCtxDetours);
        }
        tryHookDevSlot(__uuidof(ID2D1Device1), 11);
        tryHookDevSlot(__uuidof(ID2D1Device2), 12);
        tryHookDevSlot(__uuidof(ID2D1Device3), 15);
        tryHookDevSlot(__uuidof(ID2D1Device4), 16);
        tryHookDevSlot(__uuidof(ID2D1Device5), 19);
        tryHookDevSlot(__uuidof(ID2D1Device6), 20);
    }
    if (queuedAny) {
        WaitForOsLoaderLockDrain();
        MH_ApplyQueued();
    }
}

static HRESULT STDMETHODCALLTYPE Hook_CreateWicRT(
    ID2D1Factory* self,
    IWICBitmap* target,
    const D2D1_RENDER_TARGET_PROPERTIES* rtProps,
    ID2D1RenderTarget** outRt)
{
    if (IsHookProcessTerminating()) return g_origCreateWicRT(self, target, rtProps, outRt);
    HRESULT hr = g_origCreateWicRT(self, target, rtProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt && !IsHookProcessTerminating()) {
        ConfigureAndHookRenderTarget(*outRt);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateHwndRT(
    ID2D1Factory* self,
    const D2D1_RENDER_TARGET_PROPERTIES* rtProps,
    const D2D1_HWND_RENDER_TARGET_PROPERTIES* hwndProps,
    ID2D1HwndRenderTarget** outRt)
{
    if (IsHookProcessTerminating()) return g_origCreateHwndRT(self, rtProps, hwndProps, outRt);
    HRESULT hr = g_origCreateHwndRT(self, rtProps, hwndProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt && !IsHookProcessTerminating()) {
        ConfigureAndHookRenderTarget(*outRt);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateDxgiRT(
    ID2D1Factory* self,
    IDXGISurface* dxgiSurface,
    const D2D1_RENDER_TARGET_PROPERTIES* rtProps,
    ID2D1RenderTarget** outRt)
{
    if (IsHookProcessTerminating()) return g_origCreateDxgiRT(self, dxgiSurface, rtProps, outRt);
    HRESULT hr = g_origCreateDxgiRT(self, dxgiSurface, rtProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt && !IsHookProcessTerminating()) {
        ConfigureAndHookRenderTarget(*outRt);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateDcRT(
    ID2D1Factory* self,
    const D2D1_RENDER_TARGET_PROPERTIES* rtProps,
    ID2D1DCRenderTarget** outRt)
{
    if (IsHookProcessTerminating()) return g_origCreateDcRT(self, rtProps, outRt);
    HRESULT hr = g_origCreateDcRT(self, rtProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt && !IsHookProcessTerminating()) {
        ConfigureAndHookRenderTarget(*outRt);
    }
    return hr;
}

static void HookD2DFactoryOnce(IUnknown* unk) {
    if (!unk || g_d2dFactoryHooked.exchange(true)) return;

    bool queuedAny = false;
    auto queueOne = [&](void* target, void* detour, void** orig, void*& slot) {
        if (!target || slot != nullptr || !IsAddressInD2DModule(target)) return;
        if (MH_CreateHook(target, detour, orig) == MH_OK) {
            if (MH_QueueEnableHook(target) == MH_OK) {
                slot = target;
                queuedAny = true;
            }
        }
    };

    ID2D1Factory* fac = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(ID2D1Factory), reinterpret_cast<void**>(&fac))) && fac) {
        void** vtbl = *reinterpret_cast<void***>(fac);
        // Verified Windows 11 SDK d2d1.h vtable slots:
        // 13 CreateWicBitmapRenderTarget, 14 CreateHwndRenderTarget, 15 CreateDxgiSurfaceRenderTarget, 16 CreateDCRenderTarget
        queueOne(vtbl[13], reinterpret_cast<void*>(&Hook_CreateWicRT),  reinterpret_cast<void**>(&g_origCreateWicRT),  g_targetCreateWicRT);
        queueOne(vtbl[14], reinterpret_cast<void*>(&Hook_CreateHwndRT), reinterpret_cast<void**>(&g_origCreateHwndRT), g_targetCreateHwndRT);
        queueOne(vtbl[15], reinterpret_cast<void*>(&Hook_CreateDxgiRT), reinterpret_cast<void**>(&g_origCreateDxgiRT), g_targetCreateDxgiRT);
        queueOne(vtbl[16], reinterpret_cast<void*>(&Hook_CreateDcRT),   reinterpret_cast<void**>(&g_origCreateDcRT),   g_targetCreateDcRT);
        fac->Release();
    }

    {
        std::lock_guard<std::mutex> lock(g_setTextAAMutex);
        auto tryHookFacDev = [&](REFIID iid, size_t slotIdx) {
            IUnknown* sub = nullptr;
            if (SUCCEEDED(unk->QueryInterface(iid, reinterpret_cast<void**>(&sub))) && sub) {
                void** vt = *reinterpret_cast<void***>(sub);
                if (vt && vt[slotIdx]) {
                    queuedAny |= QueueHookRtSlotLocked(vt[slotIdx], g_targetFacCreateDev, g_origFacCreateDev, kFacCreateDevDetours);
                }
                sub->Release();
            }
        };
        // Verified Windows 11 SDK 10.0.26100.0 d2d1_1..3.h ID2D1Factory1..7::CreateDevice slots:
        tryHookFacDev(__uuidof(ID2D1Factory1), 17);
        tryHookFacDev(__uuidof(ID2D1Factory2), 27);
        tryHookFacDev(__uuidof(ID2D1Factory3), 28);
        tryHookFacDev(__uuidof(ID2D1Factory4), 29);
        tryHookFacDev(__uuidof(ID2D1Factory5), 30);
        tryHookFacDev(__uuidof(ID2D1Factory6), 31);
        tryHookFacDev(__uuidof(ID2D1Factory7), 32);
    }

    if (queuedAny) {
        WaitForOsLoaderLockDrain();
        MH_ApplyQueued();
    }
}

static HRESULT WINAPI Hook_D2D1CreateFactory(
    D2D1_FACTORY_TYPE factoryType,
    REFIID riid,
    const D2D1_FACTORY_OPTIONS* factoryOptions,
    void** ppIFactory)
{
    if (IsHookProcessTerminating()) return g_origD2D1CreateFactory(factoryType, riid, factoryOptions, ppIFactory);
    HRESULT hr = g_origD2D1CreateFactory(factoryType, riid, factoryOptions, ppIFactory);
    if (SUCCEEDED(hr) && ppIFactory && *ppIFactory && !IsHookProcessTerminating()) {
        HookD2DFactoryOnce(static_cast<IUnknown*>(*ppIFactory));
    }
    return hr;
}

static HRESULT WINAPI Hook_D2D1CreateDevice(
    IDXGIDevice* dxgiDevice,
    const D2D1_CREATION_PROPERTIES* creationProperties,
    ID2D1Device** d2dDevice)
{
    if (IsHookProcessTerminating()) return g_origD2D1CreateDevice(dxgiDevice, creationProperties, d2dDevice);
    HRESULT hr = g_origD2D1CreateDevice(dxgiDevice, creationProperties, d2dDevice);
    if (SUCCEEDED(hr) && d2dDevice && *d2dDevice && !IsHookProcessTerminating()) {
        HookD2DDeviceOnce(*d2dDevice);
    }
    return hr;
}

static HRESULT WINAPI Hook_D2D1CreateDeviceContext(
    IDXGISurface* dxgiSurface,
    const D2D1_CREATION_PROPERTIES* creationProperties,
    ID2D1DeviceContext** d2dDeviceContext)
{
    if (IsHookProcessTerminating()) return g_origD2D1CreateDevCtx(dxgiSurface, creationProperties, d2dDeviceContext);
    HRESULT hr = g_origD2D1CreateDevCtx(dxgiSurface, creationProperties, d2dDeviceContext);
    if (SUCCEEDED(hr) && d2dDeviceContext && *d2dDeviceContext && !IsHookProcessTerminating()) {
        ConfigureAndHookRenderTarget(*d2dDeviceContext);
    }
    return hr;
}

bool IsDirect2DHookInstalled() noexcept {
    return g_targetD2D1CreateFactory != nullptr;
}

bool InstallDirect2DHooks() {
    HMODULE hD2D = GetModuleHandleW(L"d2d1.dll");
    if (!hD2D) return false;
    if (g_targetD2D1CreateFactory) return true;

    g_targetD2D1CreateFactory = reinterpret_cast<void*>(GetProcAddress(hD2D, "D2D1CreateFactory"));
    if (!g_targetD2D1CreateFactory) return false;

    if (MH_CreateHook(g_targetD2D1CreateFactory, reinterpret_cast<void*>(&Hook_D2D1CreateFactory),
                      reinterpret_cast<void**>(&g_origD2D1CreateFactory)) != MH_OK) {
        g_targetD2D1CreateFactory = nullptr;
        return false;
    }
    MH_QueueEnableHook(g_targetD2D1CreateFactory);

    if (void* pCreateDev = reinterpret_cast<void*>(GetProcAddress(hD2D, "D2D1CreateDevice"))) {
        if (MH_CreateHook(pCreateDev, reinterpret_cast<void*>(&Hook_D2D1CreateDevice),
                          reinterpret_cast<void**>(&g_origD2D1CreateDevice)) == MH_OK) {
            if (MH_QueueEnableHook(pCreateDev) == MH_OK) g_targetD2D1CreateDevice = pCreateDev;
        }
    }
    if (void* pCreateDevCtx = reinterpret_cast<void*>(GetProcAddress(hD2D, "D2D1CreateDeviceContext"))) {
        if (MH_CreateHook(pCreateDevCtx, reinterpret_cast<void*>(&Hook_D2D1CreateDeviceContext),
                          reinterpret_cast<void**>(&g_origD2D1CreateDevCtx)) == MH_OK) {
            if (MH_QueueEnableHook(pCreateDevCtx) == MH_OK) g_targetD2D1CreateDevCtx = pCreateDevCtx;
        }
    }

    // IMPORTANT: Never proactively call D2D1CreateFactory / CreateDCRenderTarget from DllMain init
    // or lazy DLL-load hooks! Probing D2D/DXGI on a background thread races with WinUI/XAML Islands
    // (WindowsTerminal / Windows.UI.Xaml.dll -> CreateDXGIFactory1), causing dxgi.dll access violations.
    // Hooking the 3 factory/device/context creation exports safely intercepts every real D2D instance
    // on the application's own thread after DXGI initializes.
    return true;
}

void EnsureD2DDeviceContextVtableHookedOnRenderThread() noexcept {
    if (g_d2dLateProbeDone.load(std::memory_order_relaxed)) return;
    if (g_d2dDeviceHooked.load(std::memory_order_relaxed)) {
        g_d2dLateProbeDone.store(true, std::memory_order_relaxed);
        return;
    }
    if (IsHookProcessTerminating() || ReentrancyGuard::IsInsideHook() || !HasSufficientStackHeadroom()) return;
    HMODULE hD2D = GetModuleHandleW(L"d2d1.dll");
    if (!hD2D || !g_targetD2D1CreateFactory) return;

    if (g_d2dLateProbeDone.exchange(true, std::memory_order_acq_rel)) return;

    LastErrorGuard leGuard;
    ReentrancyGuard guard;

    FnD2D1CreateFactory createFac = g_origD2D1CreateFactory
        ? g_origD2D1CreateFactory
        : reinterpret_cast<FnD2D1CreateFactory>(GetProcAddress(hD2D, "D2D1CreateFactory"));
    if (!createFac) return;

    ID2D1Factory1* fac1 = nullptr;
    if (FAILED(createFac(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, reinterpret_cast<void**>(&fac1))) || !fac1) {
        return;
    }

    // 1. Hook D2D 1.0 CD2DRenderTarget vtable via lightweight GDI DC render target (zero DXGI)
    D2D1_RENDER_TARGET_PROPERTIES dcProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    ID2D1DCRenderTarget* dcRt = nullptr;
    if (SUCCEEDED(fac1->CreateDCRenderTarget(&dcProps, &dcRt)) && dcRt) {
        ConfigureAndHookRenderTarget(dcRt);
        dcRt->Release();
    }

    // 2. Hook D2D 1.1+ ID2D1DeviceContext vtable (Explorer, Notepad, WinUI 3, Edge, Office) using
    //    pure-CPU WARP on already-loaded d3d11.dll (ZERO LoadLibraryW, ZERO hardware GPU adapter touch).
    HMODULE hD3D11 = GetModuleHandleW(L"d3d11.dll");
    if (hD3D11) {
        using FnD3D11CreateDevice = HRESULT(WINAPI*)(
            void*, UINT, HMODULE, UINT, const UINT*, UINT, UINT, IUnknown**, UINT*, IUnknown**);
        auto pD3D11CreateDevice = reinterpret_cast<FnD3D11CreateDevice>(GetProcAddress(hD3D11, "D3D11CreateDevice"));
        if (pD3D11CreateDevice) {
            constexpr UINT kWarpDriverType = 5u;         // D3D_DRIVER_TYPE_WARP
            constexpr UINT kBgraSupportFlag = 0x20u;     // D3D11_CREATE_DEVICE_BGRA_SUPPORT
            constexpr UINT kD3d11SdkVersion = 7u;        // D3D11_SDK_VERSION
            IUnknown* d3dDev = nullptr;
            if (SUCCEEDED(pD3D11CreateDevice(nullptr, kWarpDriverType, nullptr, kBgraSupportFlag,
                                             nullptr, 0, kD3d11SdkVersion, &d3dDev, nullptr, nullptr)) && d3dDev) {
                IDXGIDevice* dxgiDev = nullptr;
                if (SUCCEEDED(d3dDev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgiDev))) && dxgiDev) {
                    ID2D1Device* d2dDev = nullptr;
                    if (SUCCEEDED(fac1->CreateDevice(dxgiDev, &d2dDev)) && d2dDev) {
                        HookD2DDeviceOnce(d2dDev);
                        ID2D1DeviceContext* d2dDc = nullptr;
                        if (SUCCEEDED(d2dDev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dDc)) && d2dDc) {
                            ConfigureAndHookRenderTarget(d2dDc);
                            d2dDc->Release();
                        }
                        d2dDev->Release();
                    }
                    dxgiDev->Release();
                }
                d3dDev->Release();
            }
        }
    }

    fac1->Release();
}

void UninstallDirect2DHooks() {
    auto rem = [](void*& t) {
        if (t) {
            MH_DisableHook(t);
            MH_RemoveHook(t);
            t = nullptr;
        }
    };
    {
        std::lock_guard<std::mutex> lock(g_setTextAAMutex);
        for (size_t i = 0; i < kMaxSetTextAASlots; ++i) {
            rem(g_targetDcDrawGlyphRun[i]);
            g_origDcDrawGlyphRun[i] = nullptr;
            rem(g_targetDrawGlyphRun[i]);
            g_origDrawGlyphRun[i] = nullptr;
            rem(g_targetDrawTextLayout[i]);
            g_origDrawTextLayout[i] = nullptr;
            rem(g_targetDrawText[i]);
            g_origDrawText[i] = nullptr;
            rem(g_targetSetTextAA[i]);
            g_origSetTextAA[i] = nullptr;
            rem(g_targetDevCreateCtx[i]);
            g_origDevCreateCtx[i] = nullptr;
            rem(g_targetFacCreateDev[i]);
            g_origFacCreateDev[i] = nullptr;
        }
    }
    rem(g_targetCreateDcRT);
    rem(g_targetCreateDxgiRT);
    rem(g_targetCreateHwndRT);
    rem(g_targetCreateWicRT);
    rem(g_targetD2D1CreateDevCtx);
    rem(g_targetD2D1CreateDevice);
    rem(g_targetD2D1CreateFactory);
    g_d2dFactoryHooked.store(false);
    g_d2dDeviceHooked.store(false);
    g_d2dLateProbeDone.store(false);
}

// ============================================================================
// GDI+ (gdiplus.dll) ClearType Elimination + Color Emoji Hook
// 1. Replaces TextRenderingHintClearTypeGridFit (5) with TextRenderingHintAntiAlias (4)
// 2. Intercepts GdipDrawString when emojis are present so legacy WinForms/GDI+ UIs
//    render full-color emojis instead of black-and-white monochrome outlines!
// ============================================================================
struct GpRectF {
    float X, Y, Width, Height;
};

using FnGdipSetTextRenderingHint    = int(WINAPI*)(void* graphics, int mode);
using FnGdipDrawString              = int(WINAPI*)(void* graphics, const WCHAR* str, INT len, const void* font, const GpRectF* layoutRect, const void* fmt, const void* brush);
using FnGdipCreateFontFamilyFromName = int(WINAPI*)(const WCHAR* name, void* fontCollection, void** fontFamily);
using FnGdipCreateFontFromLogfontW   = int(WINAPI*)(HDC hdc, const LOGFONTW* logfont, void** font);
using FnGdipCreateFontFromLogfontA   = int(WINAPI*)(HDC hdc, const LOGFONTA* logfont, void** font);
using FnGdipGetImageGraphicsContext  = int(WINAPI*)(void* image, void** graphics);
using FnGdipDeleteGraphics           = int(WINAPI*)(void* graphics);
using FnGdipGetImageType             = int(WINAPI*)(void* image, int* type);
using FnGdipGetCompositingMode       = int(WINAPI*)(void* graphics, int* mode);
using FnGdipGetTextRenderingHint     = int(WINAPI*)(void* graphics, int* mode);
using FnGdipGetPixelOffsetMode       = int(WINAPI*)(void* graphics, int* mode);
using FnGdipSetPixelOffsetMode       = int(WINAPI*)(void* graphics, int mode);
using FnGdipGetInterpolationMode     = int(WINAPI*)(void* graphics, int* mode);
using FnGdipSetInterpolationMode     = int(WINAPI*)(void* graphics, int mode);
using FnGdipCreateBitmapFromScan0    = int(WINAPI*)(INT width, INT height, INT stride, INT format, BYTE* scan0, void** bitmap);
using FnGdipBitmapSetResolution      = int(WINAPI*)(void* bitmap, float xdpi, float ydpi);
using FnGdipDrawImageRectI           = int(WINAPI*)(void* graphics, void* image, INT x, INT y, INT width, INT height);
using FnGdipDisposeImage             = int(WINAPI*)(void* image);
using FnGdipGetDC                = int(WINAPI*)(void* graphics, HDC* hdc);
using FnGdipReleaseDC            = int(WINAPI*)(void* graphics, HDC hdc);
using FnGdipGetLogFontW          = int(WINAPI*)(const void* font, void* graphics, LOGFONTW* logfontW);
using FnGdipGetBrushType         = int(WINAPI*)(const void* brush, int* type);
using FnGdipGetSolidFillColor    = int(WINAPI*)(const void* brush, DWORD* argb);
using FnGdipGetPageUnit          = int(WINAPI*)(void* graphics, int* unit);
using FnGdipGetPageScale         = int(WINAPI*)(void* graphics, float* scale);
using FnGdipGetDpiX              = int(WINAPI*)(void* graphics, float* dpi);
using FnGdipGetDpiY              = int(WINAPI*)(void* graphics, float* dpi);
using FnGdipCreateMatrix         = int(WINAPI*)(void** matrix);
using FnGdipDeleteMatrix         = int(WINAPI*)(void* matrix);
using FnGdipGetWorldTransform    = int(WINAPI*)(void* graphics, void* matrix);
using FnGdipIsMatrixIdentity     = int(WINAPI*)(void* matrix, BOOL* result);
using FnGdipGetStringFormatFlags = int(WINAPI*)(const void* format, INT* flags);
using FnGdipGetStringFormatAlign = int(WINAPI*)(const void* format, INT* align);
using FnGdipGetStringFormatLineAlign = int(WINAPI*)(const void* format, INT* align);
using FnGdipGetStringFormatTrimming  = int(WINAPI*)(const void* format, INT* trimming);
using FnGdipGetStringFormatHotkeyPrefix = int(WINAPI*)(const void* format, INT* hotkeyPrefix);

static FnGdipSetTextRenderingHint     g_origGdipSetTextRenderingHint     = nullptr;
static FnGdipDrawString               g_origGdipDrawString               = nullptr;
static FnGdipCreateFontFamilyFromName g_origGdipCreateFontFamilyFromName = nullptr;
static FnGdipCreateFontFromLogfontW   g_origGdipCreateFontFromLogfontW   = nullptr;
static FnGdipCreateFontFromLogfontA   g_origGdipCreateFontFromLogfontA   = nullptr;
static FnGdipGetImageGraphicsContext  g_origGdipGetImageGraphicsContext  = nullptr;
static FnGdipDeleteGraphics           g_origGdipDeleteGraphics           = nullptr;
static FnGdipGetImageType             g_pGdipGetImageType                = nullptr;
static FnGdipGetCompositingMode       g_pGdipGetCompositingMode          = nullptr;
static FnGdipGetTextRenderingHint     g_pGdipGetTextRenderingHint        = nullptr;
static FnGdipGetPixelOffsetMode       g_pGdipGetPixelOffsetMode          = nullptr;
static FnGdipSetPixelOffsetMode       g_pGdipSetPixelOffsetMode          = nullptr;
static FnGdipGetInterpolationMode     g_pGdipGetInterpolationMode        = nullptr;
static FnGdipSetInterpolationMode     g_pGdipSetInterpolationMode        = nullptr;
static FnGdipCreateBitmapFromScan0    g_pGdipCreateBitmapFromScan0       = nullptr;
static FnGdipBitmapSetResolution      g_pGdipBitmapSetResolution         = nullptr;
static FnGdipDrawImageRectI           g_pGdipDrawImageRectI              = nullptr;
static FnGdipDisposeImage             g_pGdipDisposeImage                = nullptr;
static FnGdipGetDC                g_pGdipGetDC                   = nullptr;
static FnGdipReleaseDC            g_pGdipReleaseDC               = nullptr;
static FnGdipGetLogFontW          g_pGdipGetLogFontW             = nullptr;
static FnGdipGetBrushType         g_pGdipGetBrushType            = nullptr;
static FnGdipGetSolidFillColor    g_pGdipGetSolidFillColor       = nullptr;
static FnGdipGetPageUnit          g_pGdipGetPageUnit             = nullptr;
static FnGdipGetPageScale         g_pGdipGetPageScale            = nullptr;
static FnGdipGetDpiX              g_pGdipGetDpiX                 = nullptr;
static FnGdipGetDpiY              g_pGdipGetDpiY                 = nullptr;
static FnGdipCreateMatrix         g_pGdipCreateMatrix            = nullptr;
static FnGdipDeleteMatrix         g_pGdipDeleteMatrix            = nullptr;
static FnGdipGetWorldTransform    g_pGdipGetWorldTransform       = nullptr;
static FnGdipIsMatrixIdentity     g_pGdipIsMatrixIdentity        = nullptr;
static FnGdipGetStringFormatFlags g_pGdipGetStringFormatFlags    = nullptr;
static FnGdipGetStringFormatAlign g_pGdipGetStringFormatAlign    = nullptr;
static FnGdipGetStringFormatLineAlign g_pGdipGetStringFormatLineAlign = nullptr;
static FnGdipGetStringFormatTrimming  g_pGdipGetStringFormatTrimming  = nullptr;
static FnGdipGetStringFormatHotkeyPrefix g_pGdipGetStringFormatHotkeyPrefix = nullptr;

static void* g_targetGdipSetTextRenderingHint     = nullptr;
static void* g_targetGdipDrawString               = nullptr;
static void* g_targetGdipCreateFontFamilyFromName = nullptr;
static void* g_targetGdipCreateFontFromLogfontW   = nullptr;
static void* g_targetGdipCreateFontFromLogfontA   = nullptr;
static void* g_targetGdipGetImageGraphicsContext  = nullptr;
static void* g_targetGdipDeleteGraphics           = nullptr;

enum class GdipGraphicsSurfaceKind : uint8_t {
    Unknown   = 0,
    Bitmap    = 1, // Image-backed Gdiplus::Bitmap (GdipGetDC returns 0x000D0B0C chroma-key temp DIB!)
    Metafile  = 2, // EMF/EMF+ recording metafile (preserve native vector text)
    NonScreen = 3, // Printer or metafile DC (preserve native GDI+)
};

static std::mutex g_gdipSurfMutex;
static std::unordered_map<void*, GdipGraphicsSurfaceKind> g_gdipSurfKinds;

static GdipGraphicsSurfaceKind LookupGdipSurfaceKind(void* graphics) {
    std::lock_guard<std::mutex> lock(g_gdipSurfMutex);
    auto it = g_gdipSurfKinds.find(graphics);
    return (it != g_gdipSurfKinds.end()) ? it->second : GdipGraphicsSurfaceKind::Unknown;
}

static void RecordGdipSurfaceKind(void* graphics, GdipGraphicsSurfaceKind kind) {
    if (!graphics || kind == GdipGraphicsSurfaceKind::Unknown) return;
    std::lock_guard<std::mutex> lock(g_gdipSurfMutex);
    if (g_gdipSurfKinds.size() > 2048u) {
        g_gdipSurfKinds.clear();
    }
    g_gdipSurfKinds[graphics] = kind;
}

static void EraseGdipSurfaceKind(void* graphics) {
    if (!graphics) return;
    std::lock_guard<std::mutex> lock(g_gdipSurfMutex);
    g_gdipSurfKinds.erase(graphics);
}

static int WINAPI Hook_GdipGetImageGraphicsContext(void* image, void** graphics) {
    if (IsHookProcessTerminating()) {
        return g_origGdipGetImageGraphicsContext(image, graphics);
    }
    int st = g_origGdipGetImageGraphicsContext(image, graphics);
    if (st == 0 && image && graphics && *graphics && !IsHookProcessTerminating()) {
        int imgType = 1; // ImageTypeBitmap default
        if (g_pGdipGetImageType) {
            g_pGdipGetImageType(image, &imgType);
        }
        // ImageTypeBitmap = 1, ImageTypeMetafile = 2
        RecordGdipSurfaceKind(*graphics, (imgType == 2) ? GdipGraphicsSurfaceKind::Metafile
                                                        : GdipGraphicsSurfaceKind::Bitmap);
    }
    return st;
}

static int WINAPI Hook_GdipDeleteGraphics(void* graphics) {
    if (!IsHookProcessTerminating()) {
        EraseGdipSurfaceKind(graphics);
    }
    return g_origGdipDeleteGraphics(graphics);
}

// Detects gdiplus.dll's synthetic GdipGetDC temporary chroma-key DIBSection (filled with 0x000D0B0C
// for ALL image-backed Graphics — 32bppARGB, 32bppPARGB, 32bppRGB, 24bppRGB). Drawing anti-aliased
// text directly into this HDC blends fringes against near-black RGB(13,11,12) and stamps A=255!
static bool IsGdiPlusChromaKeyDib(HDC hdc) noexcept {
    if (!hdc || GetObjectType(hdc) != OBJ_MEMDC) return false;
    HBITMAP hBmp = static_cast<HBITMAP>(GetCurrentObject(hdc, OBJ_BITMAP));
    if (!hBmp) return false;
    DIBSECTION ds{};
    if (GetObjectW(hBmp, sizeof(DIBSECTION), &ds) != sizeof(DIBSECTION)) return false;
    if (!ds.dsBm.bmBits || ds.dsBm.bmBitsPixel != 32 || ds.dsBm.bmWidth <= 0 || ds.dsBmih.biHeight == 0) {
        return false;
    }
    GdiFlush();
    const int32_t w = ds.dsBm.bmWidth;
    const int32_t h = std::abs(ds.dsBmih.biHeight);
    const size_t stride = static_cast<size_t>(ds.dsBm.bmWidthBytes);
    const uint8_t* raw = static_cast<const uint8_t*>(ds.dsBm.bmBits);
    auto pxAt = [&](int32_t x, int32_t y) noexcept -> uint32_t {
        return reinterpret_cast<const uint32_t*>(raw + static_cast<size_t>(y) * stride)[x];
    };
    constexpr uint32_t kGdipChromaKey = 0x000D0B0Cu;
    return pxAt(0, 0) == kGdipChromaKey &&
           pxAt(w - 1, 0) == kGdipChromaKey &&
           pxAt(0, h - 1) == kGdipChromaKey &&
           pxAt(w - 1, h - 1) == kGdipChromaKey &&
           pxAt(w / 2, h / 2) == kGdipChromaKey;
}

static bool TryDrawGdiPlusTextViaPremulBitmap(
    void* graphics, const WCHAR* str, int len, const LOGFONTW& lf,
    const GpRectF* layoutRect, UINT gdiHAlign, int lineAlign, bool noClip, bool noWrap,
    DWORD argb, float gpDpiX, float gpDpiY)
{
    if (!g_pGdipCreateBitmapFromScan0 || !g_pGdipDrawImageRectI || !g_pGdipDisposeImage) {
        return false;
    }
    if (!GetHookState().IsGdiActive()) {
        return false;
    }
    if (gpDpiX > 290.0f || gpDpiY > 290.0f) {
        return false; // Skip 300/600/1200 DPI printer surfaces
    }
    if (g_pGdipGetCompositingMode) {
        int compMode = 0; // CompositingModeSourceOver
        if (g_pGdipGetCompositingMode(graphics, &compMode) == 0 && compMode != 0) {
            return false; // SourceCopy would overwrite transparent pixels around text box
        }
    }
    if (g_pGdipGetTextRenderingHint) {
        int trHint = 0;
        if (g_pGdipGetTextRenderingHint(graphics, &trHint) == 0 &&
            (trHint == 1 /*SingleBitPerPixelGridFit*/ || trHint == 2 /*SingleBitPerPixel*/) &&
            GetHookState().GetEffectiveConfig().renderMode != kRenderModeAliasedMono) {
            return false;
        }
    }

    HDC memDc = CreateCompatibleDC(nullptr);
    if (!memDc) return false;

    HFONT hFont = CreateFontIndirectW(&lf);
    if (!hFont) {
        DeleteDC(memDc);
        return false;
    }

    HGDIOBJ oldFont = SelectObject(memDc, hFont);
    TEXTMETRICW tm{};
    SIZE sz{};
    const bool gotMetrics = (GetTextMetricsW(memDc, &tm) != FALSE) &&
                            (GetTextExtentPoint32W(memDc, str, len, &sz) != FALSE);
    if (!gotMetrics || tm.tmHeight <= 0 || sz.cx < 0) {
        SelectObject(memDc, oldFont);
        DeleteObject(hFont);
        DeleteDC(memDc);
        return false;
    }

    // If bounded width is narrower than single-line extent, let native GDI+ wrap or ellipsis-trim cleanly.
    if (layoutRect->Width > 0.0f && !noWrap &&
        sz.cx > static_cast<LONG>(std::ceil(layoutRect->Width)) + 2) {
        SelectObject(memDc, oldFont);
        DeleteObject(hFont);
        DeleteDC(memDc);
        return false;
    }

    float drawX = layoutRect->X;
    float drawY = layoutRect->Y;
    if (layoutRect->Width > 0.0f) {
        if (gdiHAlign == TA_CENTER) drawX = layoutRect->X + layoutRect->Width * 0.5f;
        else if (gdiHAlign == TA_RIGHT) drawX = layoutRect->X + layoutRect->Width;
    }
    if (layoutRect->Height > 0.0f) {
        if (lineAlign == 1 /*Center*/) drawY = layoutRect->Y + (layoutRect->Height - static_cast<float>(tm.tmHeight)) * 0.5f;
        else if (lineAlign == 2 /*Far*/) drawY = layoutRect->Y + (layoutRect->Height - static_cast<float>(tm.tmHeight));
    }

    float textLeft = drawX;
    if (gdiHAlign == TA_CENTER) textLeft = drawX - static_cast<float>(sz.cx) * 0.5f;
    else if (gdiHAlign == TA_RIGHT) textLeft = drawX - static_cast<float>(sz.cx);

    const int padL = std::max<int>(8, tm.tmHeight / 2);
    const int padR = std::max<int>(12, tm.tmHeight + std::max<int>(0, tm.tmOverhang));
    const int padT = std::max<int>(6, tm.tmHeight / 2);
    const int padB = std::max<int>(8, tm.tmHeight / 2);

    int boxLeft   = static_cast<int>(std::floor(textLeft)) - padL;
    int boxTop    = static_cast<int>(std::floor(drawY)) - padT;
    int boxRight  = static_cast<int>(std::ceil(textLeft + static_cast<float>(sz.cx))) + padR;
    int boxBottom = static_cast<int>(std::ceil(drawY + static_cast<float>(tm.tmHeight))) + padB;

    if (!noClip && layoutRect->Width > 0.0f && layoutRect->Height > 0.0f) {
        const int cL = static_cast<int>(std::floor(layoutRect->X));
        const int cT = static_cast<int>(std::floor(layoutRect->Y));
        const int cR = static_cast<int>(std::ceil(layoutRect->X + layoutRect->Width));
        const int cB = static_cast<int>(std::ceil(layoutRect->Y + layoutRect->Height));
        boxLeft   = std::max(boxLeft, cL);
        boxTop    = std::max(boxTop, cT);
        boxRight  = std::min(boxRight, cR);
        boxBottom = std::min(boxBottom, cB);
        if (boxLeft >= boxRight || boxTop >= boxBottom) {
            SelectObject(memDc, oldFont);
            DeleteObject(hFont);
            DeleteDC(memDc);
            return true; // Completely clipped out
        }
    }

    const int boxW = boxRight - boxLeft;
    const int boxH = boxBottom - boxTop;
    if (boxW <= 0 || boxH <= 0 || boxW > 8192 || boxH > 1024) {
        SelectObject(memDc, oldFont);
        DeleteObject(hFont);
        DeleteDC(memDc);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = boxW;
    bmi.bmiHeader.biHeight      = -boxH; // Top-down 32bpp BGRA
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* dibBits = nullptr;
    HBITMAP hDib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
    if (!hDib || !dibBits) {
        if (hDib) DeleteObject(hDib);
        SelectObject(memDc, oldFont);
        DeleteObject(hFont);
        DeleteDC(memDc);
        return false;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, hDib);
    const size_t totalBytes = static_cast<size_t>(boxW) * static_cast<size_t>(boxH) * 4u;
    std::memset(dibBits, 0, totalBytes); // 0x00000000 -> RenderGdiTextCore_Impl enters true premultiplied ARGB mode!

    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, RGB((argb >> 16) & 0xFFu, (argb >> 8) & 0xFFu, argb & 0xFFu));
    SetTextAlign(memDc, gdiHAlign | TA_TOP);

    const uint8_t brushAlpha = static_cast<uint8_t>((argb >> 24) & 0xFFu);
    const uint8_t prevTextAlpha = GetActiveGdiTextAlpha();
    SetActiveGdiTextAlpha(brushAlpha);
    BOOL etoOk = ExtTextOutW(memDc,
                             static_cast<int>(std::lround(drawX)) - boxLeft,
                             static_cast<int>(std::lround(drawY)) - boxTop,
                             0, nullptr, str, static_cast<UINT>(len), nullptr);
    SetActiveGdiTextAlpha(prevTextAlpha);
    GdiFlush();

    bool ok = false;
    if (etoOk) {
        bool hasVisibleChar = false;
        for (int i = 0; i < len; ++i) {
            if (!std::iswspace(str[i])) {
                hasVisibleChar = true;
                break;
            }
        }
        bool anyNonZeroAlpha = false;
        if (hasVisibleChar) {
            const uint32_t* px32 = static_cast<const uint32_t*>(dibBits);
            const size_t nPx = static_cast<size_t>(boxW) * static_cast<size_t>(boxH);
            for (size_t i = 0; i < nPx; ++i) {
                if ((px32[i] & 0xFF000000u) != 0u) {
                    anyNonZeroAlpha = true;
                    break;
                }
            }
        }

        if (!hasVisibleChar) {
            ok = true; // Whitespace-only draw succeeded trivially
        } else if (anyNonZeroAlpha) {
            constexpr INT kPixelFormat32bppPARGB = 0xE200B;
            void* gpBmp = nullptr;
            if (g_pGdipCreateBitmapFromScan0(boxW, boxH, boxW * 4, kPixelFormat32bppPARGB,
                                             static_cast<BYTE*>(dibBits), &gpBmp) == 0 && gpBmp) {
                if (g_pGdipBitmapSetResolution && gpDpiX > 1.0f && gpDpiY > 1.0f) {
                    g_pGdipBitmapSetResolution(gpBmp, gpDpiX, gpDpiY);
                }
                int savedPom = 0;
                bool changedPom = false;
                if (g_pGdipGetPixelOffsetMode && g_pGdipSetPixelOffsetMode &&
                    g_pGdipGetPixelOffsetMode(graphics, &savedPom) == 0 &&
                    (savedPom == 2 /*HighQuality*/ || savedPom == 4 /*Half*/)) {
                    if (g_pGdipSetPixelOffsetMode(graphics, 0 /*Default*/) == 0) {
                        changedPom = true;
                    }
                }
                int savedInterp = 0;
                bool changedInterp = false;
                if (g_pGdipGetInterpolationMode && g_pGdipSetInterpolationMode &&
                    g_pGdipGetInterpolationMode(graphics, &savedInterp) == 0 &&
                    savedInterp != 5 /*NearestNeighbor*/) {
                    if (g_pGdipSetInterpolationMode(graphics, 5 /*NearestNeighbor*/) == 0) {
                        changedInterp = true;
                    }
                }

                ok = (g_pGdipDrawImageRectI(graphics, gpBmp, boxLeft, boxTop, boxW, boxH) == 0);

                if (changedInterp) g_pGdipSetInterpolationMode(graphics, savedInterp);
                if (changedPom)    g_pGdipSetPixelOffsetMode(graphics, savedPom);
                g_pGdipDisposeImage(gpBmp);
            }
        }
    }

    SelectObject(memDc, oldBmp);
    DeleteObject(hDib);
    SelectObject(memDc, oldFont);
    DeleteObject(hFont);
    DeleteDC(memDc);
    return ok;
}

static bool StringContainsEmoji(const WCHAR* str, int len) noexcept {
    for (int i = 0; i < len; ++i) {
        uint32_t cp = static_cast<uint32_t>(str[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && (i + 1) < len) {
            uint32_t lo = static_cast<uint32_t>(str[i + 1]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                ++i;
            }
        }
        if (cp == 0xFE0F || IsEmojiCodepoint(cp)) return true;
    }
    return false;
}

static bool TryDrawGdiPlusTextViaMacOS(
    void* graphics, const WCHAR* str, int len, const void* font, const GpRectF* layoutRect, const void* fmt, const void* brush)
{
    if (!graphics || !str || len <= 0 || !font || !layoutRect || !brush) return false;
    if (!g_pGdipGetDC || !g_pGdipReleaseDC || !g_pGdipGetLogFontW || !g_pGdipGetBrushType || !g_pGdipGetSolidFillColor) {
        return false;
    }
    // Keep multi-line wrapped strings on native GDI+ path if newlines are present
    for (int i = 0; i < len; ++i) {
        if (str[i] == L'\n' || str[i] == L'\r' || str[i] == L'\t') return false;
    }

    // Inspect optional StringFormat: support standard single-line horizontal text (Near/Center/Far)
    // used by .NET WinForms / GDI+ apps while safely passing vertical, RTL, or trimmed/wrapped blocks to GDI+.
    UINT gdiHAlign = TA_LEFT;
    int lineAlign = 0; // StringAlignmentNear
    bool noClip = false;
    bool noWrap = false;
    if (fmt != nullptr) {
        if (!g_pGdipGetStringFormatFlags || !g_pGdipGetStringFormatAlign || !g_pGdipGetStringFormatLineAlign) {
            return false;
        }
        INT flags = 0, hAlign = 0, vAlign = 0;
        if (g_pGdipGetStringFormatFlags(fmt, &flags) != 0) return false;
        // Reject RTL (0x0001), Vertical (0x0002), DisplayFormatControl (0x0020)
        if ((flags & (0x0001 | 0x0002 | 0x0020)) != 0) return false;
        noWrap = (flags & 0x1000 /*StringFormatFlagsNoWrap*/) != 0;
        noClip = (flags & 0x4000 /*StringFormatFlagsNoClip*/) != 0;
        if (g_pGdipGetStringFormatTrimming) {
            INT trim = 0;
            if (g_pGdipGetStringFormatTrimming(fmt, &trim) == 0 && trim >= 3 /*Ellipsis*/) {
                noWrap = false; // Force width-fit check so overflowing text falls back for ellipsis trimming
            }
        }

        if (g_pGdipGetStringFormatHotkeyPrefix) {
            INT hk = 0;
            if (g_pGdipGetStringFormatHotkeyPrefix(fmt, &hk) == 0 && hk != 0 /*HotkeyPrefixNone*/) {
                for (int i = 0; i < len; ++i) {
                    if (str[i] == L'&') return false;
                }
            }
        }
        if (g_pGdipGetStringFormatAlign(fmt, &hAlign) != 0) return false;
        if (g_pGdipGetStringFormatLineAlign(fmt, &vAlign) != 0) return false;
        if (hAlign == 1) gdiHAlign = TA_CENTER;
        else if (hAlign == 2) gdiHAlign = TA_RIGHT;
        lineAlign = vAlign;
    }

    // DPI/Scale safety: only route through raw pixel GdipGetDC when PageUnit is Display/Pixel,
    // PageScale == 1.0, DPI is isotropic & matches the HDC, and Graphics has an identity WorldTransform
    // (prevents horizontal/vertical scale distortion on DPI-scaled or PageScale-transformed GDI+ surfaces!).
    if (g_pGdipGetPageUnit) {
        int unit = 0;
        if (g_pGdipGetPageUnit(graphics, &unit) == 0 && unit != 0 /*UnitWorld*/ && unit != 1 /*UnitDisplay*/ && unit != 2 /*UnitPixel*/) {
            return false;
        }
    }
    if (g_pGdipGetPageScale) {
        float pageScale = 1.0f;
        if (g_pGdipGetPageScale(graphics, &pageScale) == 0 && std::fabs(pageScale - 1.0f) > 0.001f) {
            return false;
        }
    }
    float gpDpiX = 0.0f;
    float gpDpiY = 0.0f;
    if (g_pGdipGetDpiX && g_pGdipGetDpiY &&
        g_pGdipGetDpiX(graphics, &gpDpiX) == 0 && g_pGdipGetDpiY(graphics, &gpDpiY) == 0) {
        if (gpDpiX > 1.0f && gpDpiY > 1.0f && std::fabs(gpDpiX - gpDpiY) > 0.5f) {
            return false;
        }
    }
    if (g_pGdipCreateMatrix && g_pGdipDeleteMatrix && g_pGdipGetWorldTransform && g_pGdipIsMatrixIdentity) {
        void* mat = nullptr;
        if (g_pGdipCreateMatrix(&mat) == 0 && mat) {
            BOOL isIdent = TRUE;
            if (g_pGdipGetWorldTransform(graphics, mat) == 0) {
                g_pGdipIsMatrixIdentity(mat, &isIdent);
            }
            g_pGdipDeleteMatrix(mat);
            if (!isIdent) return false;
        }
    }

    int brushType = -1;
    if (g_pGdipGetBrushType(brush, &brushType) != 0 || brushType != 0 /*BrushTypeSolidColor*/) {
        return false;
    }
    DWORD argb = 0xFF000000u;
    if (g_pGdipGetSolidFillColor(brush, &argb) != 0) return false;
    // Skip semi-transparent GDI+ brushes (let native GDI+ composite alpha brushes)
    if (((argb >> 24) & 0xFFu) < 250u) return false;

    LOGFONTW lf{};
    if (g_pGdipGetLogFontW(font, graphics, &lf) != 0) return false;

    // Fast path for known image-backed Gdiplus::Graphics (Bitmap vs Metafile):
    // - Metafile / NonScreen (printer): skip cleanly so vector EMF/EMF+ & printer text stays native.
    // - Bitmap (32bppARGB / 32bppPARGB / 24bppRGB / 32bppRGB): NEVER call GdipGetDC! gdiplus.dll
    //   fills GdipGetDC's temp DIB with chroma-key 0x000D0B0C and stamps A=255 on GdipReleaseDC,
    //   producing severe black/navy opaque halos around anti-aliased text in Samsung Settings,
    //   Microsoft Excel, WinForms double-buffered bitmaps, etc. Render to a tight premultiplied
    //   PARGB bitmap and composite via GdipDrawImageRectI instead!
    const GdipGraphicsSurfaceKind surfKind = LookupGdipSurfaceKind(graphics);
    if (surfKind == GdipGraphicsSurfaceKind::Metafile || surfKind == GdipGraphicsSurfaceKind::NonScreen) {
        return false;
    }
    if (surfKind == GdipGraphicsSurfaceKind::Bitmap) {
        return TryDrawGdiPlusTextViaPremulBitmap(
            graphics, str, len, lf, layoutRect, gdiHAlign, lineAlign, noClip, noWrap, argb, gpDpiX, gpDpiY);
    }

    HDC hdc = nullptr;
    if (g_pGdipGetDC(graphics, &hdc) != 0 || !hdc) return false;

    const DWORD dcObjType = GetObjectType(hdc);
    if (dcObjType == OBJ_METADC || dcObjType == OBJ_ENHMETADC ||
        GetDeviceCaps(hdc, TECHNOLOGY) == DT_RASPRINTER) {
        RecordGdipSurfaceKind(graphics, GdipGraphicsSurfaceKind::NonScreen);
        g_pGdipReleaseDC(graphics, hdc);
        return false;
    }

    // Defense-in-depth for image-backed Gdiplus::Graphics created BEFORE saeot_hook attached:
    // detect gdiplus.dll's 0x000D0B0C chroma-key temp DIB, release untouched, and switch to PARGB!
    if (IsGdiPlusChromaKeyDib(hdc)) {
        RecordGdipSurfaceKind(graphics, GdipGraphicsSurfaceKind::Bitmap);
        g_pGdipReleaseDC(graphics, hdc);
        return TryDrawGdiPlusTextViaPremulBitmap(
            graphics, str, len, lf, layoutRect, gdiHAlign, lineAlign, noClip, noWrap, argb, gpDpiX, gpDpiY);
    }

    if (gpDpiX > 1.0f && gpDpiY > 1.0f) {
        const int dcDpiX = GetDeviceCaps(hdc, LOGPIXELSX);
        const int dcDpiY = GetDeviceCaps(hdc, LOGPIXELSY);
        UINT winDpi = 0u;
        if (dcObjType == OBJ_DC) {
            if (HWND hwndDc = WindowFromDC(hdc)) {
                using PFN_GetDpiForWindow = UINT(WINAPI*)(HWND);
                if (HMODULE hUser = GetModuleHandleW(L"user32.dll")) {
                    if (auto pGetWinDpi = reinterpret_cast<PFN_GetDpiForWindow>(GetProcAddress(hUser, "GetDpiForWindow"))) {
                        winDpi = pGetWinDpi(hwndDc);
                    }
                }
            }
        }
        if (!IsGdiPlusDpiCompatibleWithDc(gpDpiX, gpDpiY, dcDpiX, dcDpiY, winDpi)) {
            g_pGdipReleaseDC(graphics, hdc);
            return false;
        }
    }

    bool ok = false;
    HFONT hFont = CreateFontIndirectW(&lf);
    if (hFont) {
        HGDIOBJ oldFont = SelectObject(hdc, hFont);
        int oldBk = SetBkMode(hdc, TRANSPARENT);
        COLORREF oldCol = SetTextColor(hdc, RGB((argb >> 16) & 0xFFu, (argb >> 8) & 0xFFu, argb & 0xFFu));

        // If layoutRect has a bounded width and text exceeds it (would wrap or ellipsis-trim), fall back to GDI+!
        bool fitsSingleLine = true;
        TEXTMETRICW tm{};
        GetTextMetricsW(hdc, &tm);
        if (layoutRect->Width > 0.0f && !noWrap) {
            SIZE sz{};
            if (GetTextExtentPoint32W(hdc, str, len, &sz) && sz.cx > static_cast<LONG>(std::ceil(layoutRect->Width)) + 2) {
                fitsSingleLine = false;
            }
        }

        if (fitsSingleLine) {
            UINT oldAlign = SetTextAlign(hdc, gdiHAlign | TA_TOP);
            float drawX = layoutRect->X;
            float drawY = layoutRect->Y;
            if (layoutRect->Width > 0.0f) {
                if (gdiHAlign == TA_CENTER) drawX = layoutRect->X + layoutRect->Width * 0.5f;
                else if (gdiHAlign == TA_RIGHT) drawX = layoutRect->X + layoutRect->Width;
            }
            if (layoutRect->Height > 0.0f && tm.tmHeight > 0) {
                if (lineAlign == 1 /*Center*/) drawY = layoutRect->Y + (layoutRect->Height - static_cast<float>(tm.tmHeight)) * 0.5f;
                else if (lineAlign == 2 /*Far*/) drawY = layoutRect->Y + (layoutRect->Height - static_cast<float>(tm.tmHeight));
            }

            UINT opts = 0;
            RECT clipRc{};
            const RECT* pClip = nullptr;
            if (!noClip && layoutRect->Width > 0.0f && layoutRect->Height > 0.0f) {
                clipRc.left   = static_cast<LONG>(std::floor(layoutRect->X));
                clipRc.top    = static_cast<LONG>(std::floor(layoutRect->Y));
                clipRc.right  = static_cast<LONG>(std::ceil(layoutRect->X + layoutRect->Width));
                clipRc.bottom = static_cast<LONG>(std::ceil(layoutRect->Y + layoutRect->Height));
                opts = ETO_CLIPPED;
                pClip = &clipRc;
            }

            // Routed directly through Saeot's hooked ExtTextOutW (macOS FreeType + Full-Color Emoji!)
            ok = (ExtTextOutW(hdc, static_cast<int>(std::lround(drawX)),
                              static_cast<int>(std::lround(drawY)),
                              opts, pClip, str, static_cast<UINT>(len), nullptr) != FALSE);
            SetTextAlign(hdc, oldAlign);
        }

        SetTextColor(hdc, oldCol);
        SetBkMode(hdc, oldBk);
        SelectObject(hdc, oldFont);
        DeleteObject(hFont);
    }

    g_pGdipReleaseDC(graphics, hdc);
    return ok;
}

struct ScopedGdiPlusDrawGuard {
    bool prev;
    ScopedGdiPlusDrawGuard() noexcept : prev(GetHookTlsFlag(HookTlsFlag::InGdiPlusDrawString)) {
        SetHookTlsFlag(HookTlsFlag::InGdiPlusDrawString, true);
    }
    ~ScopedGdiPlusDrawGuard() noexcept {
        SetHookTlsFlag(HookTlsFlag::InGdiPlusDrawString, prev);
    }
};

static int WINAPI Hook_GdipDrawString(
    void* graphics, const WCHAR* str, INT len, const void* font,
    const GpRectF* layoutRect, const void* fmt, const void* brush)
{
    if (IsHookProcessTerminating()) {
        return g_origGdipDrawString(graphics, str, len, font, layoutRect, fmt, brush);
    }
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() &&
        !GetHookTlsFlag(HookTlsFlag::InGdiPlusDrawString) &&
        state.IsGdiPlusActive() && str &&
        HasSufficientStackHeadroom(kMinFreeTypeStackHeadroomBytes))
    {
        int actualLen = (len < 0) ? static_cast<int>(wcslen(str)) : len;
        if (actualLen > 0 && actualLen <= 2048) {
            ScopedGdiPlusDrawGuard drawGuard;
            if (TryDrawGdiPlusTextViaMacOS(graphics, str, actualLen, font, layoutRect, fmt, brush)) {
                return 0; // Gdiplus::Ok
            }
        }
    }
    return g_origGdipDrawString(graphics, str, len, font, layoutRect, fmt, brush);
}

static int WINAPI Hook_GdipCreateFontFamilyFromName(
    const WCHAR* name, void* fontCollection, void** fontFamily)
{
    if (IsHookProcessTerminating()) {
        return g_origGdipCreateFontFamilyFromName(name, fontCollection, fontFamily);
    }
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiPlusActive() &&
        !fontCollection && name && name[0] != L'\0' && !IsCurrentProcessWpfRuntime()) {
        std::wstring target;
        {
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            ResolveRuntimeFontSubstitution(name, 0u, state.GetCurrentGeneration(), target);
        }
        if (!target.empty()) {
            ReentrancyGuard guard;
            int st = g_origGdipCreateFontFamilyFromName(target.c_str(), nullptr, fontFamily);
            if (st == 0) {
                return 0;
            }
        }
    }
    return g_origGdipCreateFontFamilyFromName(name, fontCollection, fontFamily);
}

static int WINAPI Hook_GdipCreateFontFromLogfontW(HDC hdc, const LOGFONTW* logfont, void** font) {
    if (IsHookProcessTerminating()) {
        return g_origGdipCreateFontFromLogfontW(hdc, logfont, font);
    }
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiPlusActive() &&
        logfont && logfont->lfCharSet != SYMBOL_CHARSET && !IsCurrentProcessWpfRuntime()) {
        const LONG gen = state.GetCurrentGeneration();
        if (logfont->lfFaceName[0] != L'\0' && logfont->lfCharSet != OEM_CHARSET) {
            std::wstring target;
            {
                LastErrorGuard leGuard;
                ReentrancyGuard guard;
                ResolveRuntimeFontSubstitution(logfont->lfFaceName, logfont->lfPitchAndFamily, gen, target);
            }
            if (!target.empty() && target.size() < LF_FACESIZE) {
                LOGFONTW sub = *logfont;
                wcsncpy_s(sub.lfFaceName, target.c_str(), _TRUNCATE);
                sub.lfWidth   = 0;
                sub.lfCharSet = DEFAULT_CHARSET;
                ReentrancyGuard guard;
                int st = g_origGdipCreateFontFromLogfontW(hdc, &sub, font);
                if (st == 0) return 0;
            }
        }
        if (logfont->lfWidth != 0) {
            bool sanitize = false;
            {
                LastErrorGuard leGuard;
                ReentrancyGuard guard;
                sanitize = ShouldSanitizeLogFontWidthForRuntimeSub(logfont->lfFaceName, gen);
            }
            if (sanitize) {
                LOGFONTW clean = *logfont;
                clean.lfWidth = 0;
                ReentrancyGuard guard;
                return g_origGdipCreateFontFromLogfontW(hdc, &clean, font);
            }
        }
    }
    return g_origGdipCreateFontFromLogfontW(hdc, logfont, font);
}

static int WINAPI Hook_GdipCreateFontFromLogfontA(HDC hdc, const LOGFONTA* logfont, void** font) {
    if (IsHookProcessTerminating()) {
        return g_origGdipCreateFontFromLogfontA(hdc, logfont, font);
    }
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiPlusActive() &&
        logfont && logfont->lfCharSet != SYMBOL_CHARSET && !IsCurrentProcessWpfRuntime()) {
        const LONG gen = state.GetCurrentGeneration();
        wchar_t wFace[LF_FACESIZE]{};
        const bool hasFace = (logfont->lfFaceName[0] != '\0' &&
                              MultiByteToWideChar(CP_ACP, 0, logfont->lfFaceName, -1, wFace, LF_FACESIZE) > 0);
        if (hasFace && logfont->lfCharSet != OEM_CHARSET) {
            std::wstring target;
            {
                LastErrorGuard leGuard;
                ReentrancyGuard guard;
                ResolveRuntimeFontSubstitution(wFace, logfont->lfPitchAndFamily, gen, target);
            }
            if (!target.empty() && target.size() < LF_FACESIZE && g_origGdipCreateFontFromLogfontW) {
                LOGFONTW sub{};
                sub.lfHeight         = logfont->lfHeight;
                sub.lfWidth          = 0;
                sub.lfEscapement     = logfont->lfEscapement;
                sub.lfOrientation    = logfont->lfOrientation;
                sub.lfWeight         = logfont->lfWeight;
                sub.lfItalic         = logfont->lfItalic;
                sub.lfUnderline      = logfont->lfUnderline;
                sub.lfStrikeOut      = logfont->lfStrikeOut;
                sub.lfCharSet        = DEFAULT_CHARSET;
                sub.lfOutPrecision   = logfont->lfOutPrecision;
                sub.lfClipPrecision  = logfont->lfClipPrecision;
                sub.lfQuality        = logfont->lfQuality;
                sub.lfPitchAndFamily = logfont->lfPitchAndFamily;
                wcsncpy_s(sub.lfFaceName, target.c_str(), _TRUNCATE);
                ReentrancyGuard guard;
                int st = g_origGdipCreateFontFromLogfontW(hdc, &sub, font);
                if (st == 0) return 0;
            }
        }
        if (logfont->lfWidth != 0) {
            bool sanitize = false;
            {
                LastErrorGuard leGuard;
                ReentrancyGuard guard;
                sanitize = ShouldSanitizeLogFontWidthForRuntimeSub(hasFace ? wFace : L"", gen);
            }
            if (sanitize) {
                LOGFONTA clean = *logfont;
                clean.lfWidth = 0;
                ReentrancyGuard guard;
                return g_origGdipCreateFontFromLogfontA(hdc, &clean, font);
            }
        }
    }
    return g_origGdipCreateFontFromLogfontA(hdc, logfont, font);
}

static int WINAPI Hook_GdipSetTextRenderingHint(void* graphics, int mode) {
    if (IsHookProcessTerminating()) {
        return g_origGdipSetTextRenderingHint(graphics, mode);
    }
    if (GetHookState().IsGdiPlusActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            if (cfg.renderMode == kRenderModeAliasedMono) {
                mode = 1; // TextRenderingHintSingleBitPerPixelGridFit
            } else if (mode == 5 || mode == 0 || mode == 3) {
                // 0=SystemDefault, 3=AntiAliasGridFit, 4=AntiAlias, 5=ClearTypeGridFit
                mode = (cfg.hintingMode == kHintingNone) ? 4 : 3;
            }
        }
    }
    return g_origGdipSetTextRenderingHint(graphics, mode);
}

bool IsGdiPlusHookInstalled() noexcept {
    return g_targetGdipSetTextRenderingHint != nullptr || g_targetGdipDrawString != nullptr;
}

bool InstallGdiPlusHooks() {
    HMODULE hGdip = GetModuleHandleW(L"gdiplus.dll");
    if (!hGdip) return false;
    if (g_targetGdipSetTextRenderingHint) return true;

    g_pGdipGetImageType             = reinterpret_cast<FnGdipGetImageType>(GetProcAddress(hGdip, "GdipGetImageType"));
    g_pGdipGetCompositingMode       = reinterpret_cast<FnGdipGetCompositingMode>(GetProcAddress(hGdip, "GdipGetCompositingMode"));
    g_pGdipGetTextRenderingHint     = reinterpret_cast<FnGdipGetTextRenderingHint>(GetProcAddress(hGdip, "GdipGetTextRenderingHint"));
    g_pGdipGetPixelOffsetMode       = reinterpret_cast<FnGdipGetPixelOffsetMode>(GetProcAddress(hGdip, "GdipGetPixelOffsetMode"));
    g_pGdipSetPixelOffsetMode       = reinterpret_cast<FnGdipSetPixelOffsetMode>(GetProcAddress(hGdip, "GdipSetPixelOffsetMode"));
    g_pGdipGetInterpolationMode     = reinterpret_cast<FnGdipGetInterpolationMode>(GetProcAddress(hGdip, "GdipGetInterpolationMode"));
    g_pGdipSetInterpolationMode     = reinterpret_cast<FnGdipSetInterpolationMode>(GetProcAddress(hGdip, "GdipSetInterpolationMode"));
    g_pGdipCreateBitmapFromScan0    = reinterpret_cast<FnGdipCreateBitmapFromScan0>(GetProcAddress(hGdip, "GdipCreateBitmapFromScan0"));
    g_pGdipBitmapSetResolution      = reinterpret_cast<FnGdipBitmapSetResolution>(GetProcAddress(hGdip, "GdipBitmapSetResolution"));
    g_pGdipDrawImageRectI           = reinterpret_cast<FnGdipDrawImageRectI>(GetProcAddress(hGdip, "GdipDrawImageRectI"));
    g_pGdipDisposeImage             = reinterpret_cast<FnGdipDisposeImage>(GetProcAddress(hGdip, "GdipDisposeImage"));
    g_pGdipGetDC             = reinterpret_cast<FnGdipGetDC>(GetProcAddress(hGdip, "GdipGetDC"));
    g_pGdipReleaseDC         = reinterpret_cast<FnGdipReleaseDC>(GetProcAddress(hGdip, "GdipReleaseDC"));
    g_pGdipGetLogFontW       = reinterpret_cast<FnGdipGetLogFontW>(GetProcAddress(hGdip, "GdipGetLogFontW"));
    g_pGdipGetBrushType      = reinterpret_cast<FnGdipGetBrushType>(GetProcAddress(hGdip, "GdipGetBrushType"));
    g_pGdipGetSolidFillColor = reinterpret_cast<FnGdipGetSolidFillColor>(GetProcAddress(hGdip, "GdipGetSolidFillColor"));
    g_pGdipGetPageUnit       = reinterpret_cast<FnGdipGetPageUnit>(GetProcAddress(hGdip, "GdipGetPageUnit"));
    g_pGdipGetPageScale      = reinterpret_cast<FnGdipGetPageScale>(GetProcAddress(hGdip, "GdipGetPageScale"));
    g_pGdipGetDpiX           = reinterpret_cast<FnGdipGetDpiX>(GetProcAddress(hGdip, "GdipGetDpiX"));
    g_pGdipGetDpiY           = reinterpret_cast<FnGdipGetDpiY>(GetProcAddress(hGdip, "GdipGetDpiY"));
    g_pGdipCreateMatrix      = reinterpret_cast<FnGdipCreateMatrix>(GetProcAddress(hGdip, "GdipCreateMatrix"));
    g_pGdipDeleteMatrix      = reinterpret_cast<FnGdipDeleteMatrix>(GetProcAddress(hGdip, "GdipDeleteMatrix"));
    g_pGdipGetWorldTransform       = reinterpret_cast<FnGdipGetWorldTransform>(GetProcAddress(hGdip, "GdipGetWorldTransform"));
    g_pGdipIsMatrixIdentity        = reinterpret_cast<FnGdipIsMatrixIdentity>(GetProcAddress(hGdip, "GdipIsMatrixIdentity"));
    g_pGdipGetStringFormatFlags    = reinterpret_cast<FnGdipGetStringFormatFlags>(GetProcAddress(hGdip, "GdipGetStringFormatFlags"));
    g_pGdipGetStringFormatAlign    = reinterpret_cast<FnGdipGetStringFormatAlign>(GetProcAddress(hGdip, "GdipGetStringFormatAlign"));
    g_pGdipGetStringFormatLineAlign = reinterpret_cast<FnGdipGetStringFormatLineAlign>(GetProcAddress(hGdip, "GdipGetStringFormatLineAlign"));
    g_pGdipGetStringFormatTrimming  = reinterpret_cast<FnGdipGetStringFormatTrimming>(GetProcAddress(hGdip, "GdipGetStringFormatTrimming"));
    g_pGdipGetStringFormatHotkeyPrefix = reinterpret_cast<FnGdipGetStringFormatHotkeyPrefix>(GetProcAddress(hGdip, "GdipGetStringFormatHotkeyPrefix"));

    bool ok = false;
    g_targetGdipSetTextRenderingHint = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipSetTextRenderingHint"));
    if (g_targetGdipSetTextRenderingHint) {
        if (MH_CreateHook(g_targetGdipSetTextRenderingHint, reinterpret_cast<void*>(&Hook_GdipSetTextRenderingHint),
                          reinterpret_cast<void**>(&g_origGdipSetTextRenderingHint)) == MH_OK) {
            MH_QueueEnableHook(g_targetGdipSetTextRenderingHint);
            ok = true;
        } else {
            g_targetGdipSetTextRenderingHint = nullptr;
        }
    }

    g_targetGdipDrawString = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipDrawString"));
    if (g_targetGdipDrawString) {
        MH_STATUS mhGp = MH_CreateHook(g_targetGdipDrawString, reinterpret_cast<void*>(&Hook_GdipDrawString),
                                       reinterpret_cast<void**>(&g_origGdipDrawString));
        if (mhGp == MH_OK) {
            MH_QueueEnableHook(g_targetGdipDrawString);
            ok = true;
        } else {
            LogRenderFailure(DiagLevel::Warn, L"GDIPLUS", L"gdiplus_hook_install_failed", L"InstallGdiPlusHooks",
                L"MH_CreateHook(GdipDrawString) failed with status " + std::to_wstring(static_cast<int>(mhGp)),
                static_cast<DWORD>(mhGp), 0, 0, nullptr, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr, true);
            g_targetGdipDrawString = nullptr;
        }
    }
    g_targetGdipCreateFontFamilyFromName = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipCreateFontFamilyFromName"));
    if (g_targetGdipCreateFontFamilyFromName) {
        if (MH_CreateHook(g_targetGdipCreateFontFamilyFromName, reinterpret_cast<void*>(&Hook_GdipCreateFontFamilyFromName),
                          reinterpret_cast<void**>(&g_origGdipCreateFontFamilyFromName)) == MH_OK) {
            MH_QueueEnableHook(g_targetGdipCreateFontFamilyFromName);
            ok = true;
        } else {
            g_targetGdipCreateFontFamilyFromName = nullptr;
        }
    }
    g_targetGdipCreateFontFromLogfontW = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipCreateFontFromLogfontW"));
    if (g_targetGdipCreateFontFromLogfontW) {
        if (MH_CreateHook(g_targetGdipCreateFontFromLogfontW, reinterpret_cast<void*>(&Hook_GdipCreateFontFromLogfontW),
                          reinterpret_cast<void**>(&g_origGdipCreateFontFromLogfontW)) == MH_OK) {
            MH_QueueEnableHook(g_targetGdipCreateFontFromLogfontW);
            ok = true;
        } else {
            g_targetGdipCreateFontFromLogfontW = nullptr;
        }
    }
    g_targetGdipCreateFontFromLogfontA = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipCreateFontFromLogfontA"));
    if (g_targetGdipCreateFontFromLogfontA) {
        if (MH_CreateHook(g_targetGdipCreateFontFromLogfontA, reinterpret_cast<void*>(&Hook_GdipCreateFontFromLogfontA),
                          reinterpret_cast<void**>(&g_origGdipCreateFontFromLogfontA)) == MH_OK) {
            MH_QueueEnableHook(g_targetGdipCreateFontFromLogfontA);
            ok = true;
        } else {
            g_targetGdipCreateFontFromLogfontA = nullptr;
        }
    }
    g_targetGdipGetImageGraphicsContext = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipGetImageGraphicsContext"));
    if (g_targetGdipGetImageGraphicsContext) {
        if (MH_CreateHook(g_targetGdipGetImageGraphicsContext, reinterpret_cast<void*>(&Hook_GdipGetImageGraphicsContext),
                          reinterpret_cast<void**>(&g_origGdipGetImageGraphicsContext)) == MH_OK) {
            MH_QueueEnableHook(g_targetGdipGetImageGraphicsContext);
            ok = true;
        } else {
            g_targetGdipGetImageGraphicsContext = nullptr;
        }
    }
    g_targetGdipDeleteGraphics = reinterpret_cast<void*>(GetProcAddress(hGdip, "GdipDeleteGraphics"));
    if (g_targetGdipDeleteGraphics) {
        if (MH_CreateHook(g_targetGdipDeleteGraphics, reinterpret_cast<void*>(&Hook_GdipDeleteGraphics),
                          reinterpret_cast<void**>(&g_origGdipDeleteGraphics)) == MH_OK) {
            MH_QueueEnableHook(g_targetGdipDeleteGraphics);
            ok = true;
        } else {
            g_targetGdipDeleteGraphics = nullptr;
        }
    }
    return ok;
}

void UninstallGdiPlusHooks() {
    if (g_targetGdipDeleteGraphics) {
        MH_DisableHook(g_targetGdipDeleteGraphics);
        MH_RemoveHook(g_targetGdipDeleteGraphics);
        g_targetGdipDeleteGraphics = nullptr;
    }
    if (g_targetGdipGetImageGraphicsContext) {
        MH_DisableHook(g_targetGdipGetImageGraphicsContext);
        MH_RemoveHook(g_targetGdipGetImageGraphicsContext);
        g_targetGdipGetImageGraphicsContext = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(g_gdipSurfMutex);
        g_gdipSurfKinds.clear();
    }
    if (g_targetGdipCreateFontFromLogfontA) {
        MH_DisableHook(g_targetGdipCreateFontFromLogfontA);
        MH_RemoveHook(g_targetGdipCreateFontFromLogfontA);
        g_targetGdipCreateFontFromLogfontA = nullptr;
    }
    if (g_targetGdipCreateFontFromLogfontW) {
        MH_DisableHook(g_targetGdipCreateFontFromLogfontW);
        MH_RemoveHook(g_targetGdipCreateFontFromLogfontW);
        g_targetGdipCreateFontFromLogfontW = nullptr;
    }
    if (g_targetGdipCreateFontFamilyFromName) {
        MH_DisableHook(g_targetGdipCreateFontFamilyFromName);
        MH_RemoveHook(g_targetGdipCreateFontFamilyFromName);
        g_targetGdipCreateFontFamilyFromName = nullptr;
    }
    if (g_targetGdipDrawString) {
        MH_DisableHook(g_targetGdipDrawString);
        MH_RemoveHook(g_targetGdipDrawString);
        g_targetGdipDrawString = nullptr;
    }
    if (g_targetGdipSetTextRenderingHint) {
        MH_DisableHook(g_targetGdipSetTextRenderingHint);
        MH_RemoveHook(g_targetGdipSetTextRenderingHint);
        g_targetGdipSetTextRenderingHint = nullptr;
    }
}

} // namespace saeot::hook
