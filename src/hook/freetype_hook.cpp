#include "freetype_hook.h"
#include "hook_state.h"
#include "../common/saeot_external_freetype.h"
#include "../engine/macos_freetype_engine.h"
#include "saeot_hook_api.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_LCD_FILTER_H

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <mutex>

namespace saeot::hook {

// Verify our cross-header FreeType 2.x ABI constants match the official FreeType headers bit-for-bit.
static_assert(saeot::kExtFtLoadNoScale       == FT_LOAD_NO_SCALE);
static_assert(saeot::kExtFtLoadNoHinting     == FT_LOAD_NO_HINTING);
static_assert(saeot::kExtFtLoadRender        == FT_LOAD_RENDER);
static_assert(saeot::kExtFtLoadNoBitmap      == FT_LOAD_NO_BITMAP);
static_assert(saeot::kExtFtLoadForceAutohint == FT_LOAD_FORCE_AUTOHINT);
static_assert(saeot::kExtFtLoadNoAutohint    == FT_LOAD_NO_AUTOHINT);
static_assert(saeot::kExtFtLoadColor         == FT_LOAD_COLOR);
static_assert(saeot::kExtFtRenderModeNormal  == static_cast<int32_t>(FT_RENDER_MODE_NORMAL));
static_assert(saeot::kExtFtRenderModeLight   == static_cast<int32_t>(FT_RENDER_MODE_LIGHT));
static_assert(saeot::kExtFtRenderModeMono    == static_cast<int32_t>(FT_RENDER_MODE_MONO));
static_assert(saeot::kExtFtRenderModeLcd     == static_cast<int32_t>(FT_RENDER_MODE_LCD));
static_assert(saeot::kExtFtRenderModeLcdV    == static_cast<int32_t>(FT_RENDER_MODE_LCD_V));
static_assert(saeot::kExtFtPixelModeNone     == static_cast<uint8_t>(FT_PIXEL_MODE_NONE));
static_assert(saeot::kExtFtPixelModeMono     == static_cast<uint8_t>(FT_PIXEL_MODE_MONO));
static_assert(saeot::kExtFtPixelModeGray     == static_cast<uint8_t>(FT_PIXEL_MODE_GRAY));
static_assert(saeot::kExtFtPixelModeLcd      == static_cast<uint8_t>(FT_PIXEL_MODE_LCD));
static_assert(saeot::kExtFtPixelModeLcdV     == static_cast<uint8_t>(FT_PIXEL_MODE_LCD_V));
static_assert(saeot::kExtFtPixelModeBgra     == static_cast<uint8_t>(FT_PIXEL_MODE_BGRA));

#if defined(_WIN64)
// Verified live against OpenJDK / JetBrains Runtime 25 (FreeType 2.15.0) LLP64 ABI.
static_assert(offsetof(FT_FaceRec_, glyph)        == 0x78);
static_assert(offsetof(FT_FaceRec_, size)         == 0x80);
static_assert(offsetof(FT_GlyphSlotRec_, format)  == 0x60);
static_assert(offsetof(FT_GlyphSlotRec_, bitmap)  == 0x68);
static_assert(offsetof(FT_GlyphSlotRec_, outline) == 0x98);
static_assert(offsetof(FT_SizeRec_, metrics)      == 0x18);
#endif

namespace {

using FnFT_Load_Glyph          = FT_Error(*)(FT_Face, FT_UInt, FT_Int32);
using FnFT_Render_Glyph        = FT_Error(*)(FT_GlyphSlot, FT_Render_Mode);
using FnFT_Outline_Get_Bitmap  = FT_Error(*)(FT_Library, FT_Outline*, const FT_Bitmap*);
using FnFT_Library_SetLcdFilter = FT_Error(*)(FT_Library, FT_LcdFilter);
using FnFT_Outline_EmboldenXY  = FT_Error(*)(FT_Outline*, FT_Pos, FT_Pos);
using FnFT_Outline_Embolden    = FT_Error(*)(FT_Outline*, FT_Pos);
using FnFT_Outline_Translate   = void(*)(const FT_Outline*, FT_Pos, FT_Pos);
using FnFT_Library_Version     = void(*)(FT_Library, FT_Int*, FT_Int*, FT_Int*);

static const wchar_t* const kExternalFreeTypeModuleNames[] = {
    L"freetype.dll",
    L"freetype6.dll",
    L"libfreetype-6.dll",
    L"libfreetype.dll",
};

std::mutex g_extFtMutex;
std::atomic<bool> g_extFtHookInstalled{ false };
std::atomic<int>  g_extFtAbiVerified{ 0 }; // 0 = unknown, 1 = verified FT 2.x, -1 = incompatible
std::atomic<int>  g_javaFontMgrLoaded{ -1 };

HMODULE g_hookedFtModule = nullptr;
void* g_targetFT_Load_Glyph           = nullptr;
void* g_targetFT_Render_Glyph         = nullptr;
void* g_targetFT_Outline_Get_Bitmap   = nullptr;
void* g_targetFT_Library_SetLcdFilter = nullptr;

FnFT_Load_Glyph           g_origFT_Load_Glyph           = nullptr;
FnFT_Render_Glyph         g_origFT_Render_Glyph         = nullptr;
FnFT_Outline_Get_Bitmap   g_origFT_Outline_Get_Bitmap   = nullptr;
FnFT_Library_SetLcdFilter g_origFT_Library_SetLcdFilter = nullptr;

// Helper pointers resolved from the HOST's own freetype.dll (never mix static FreeType calls
// with foreign FT_Library / FT_Face / FT_GlyphSlot instances!).
FnFT_Outline_EmboldenXY   g_hostFT_Outline_EmboldenXY   = nullptr;
FnFT_Outline_Embolden     g_hostFT_Outline_Embolden     = nullptr;
FnFT_Outline_Translate    g_hostFT_Outline_Translate    = nullptr;
FnFT_Library_Version      g_hostFT_Library_Version      = nullptr;

// Cached optical coverage LUT synchronized on config generation changes.
std::mutex g_lutMutex;
LONG       g_lutGen = -1;
uint32_t   g_lutRenderMode = 0xFFFFFFFFu;
float      g_lutDarkContrast = -1.0f;
uint8_t    g_cachedLut[256]{};

void CopyEffectiveCoverageLut(const SaeotConfig& cfg, LONG gen, uint8_t outLut[256]) noexcept {
    std::lock_guard<std::mutex> lock(g_lutMutex);
    if (g_lutGen != gen ||
        g_lutRenderMode != cfg.renderMode ||
        g_lutDarkContrast != cfg.darkTextContrast) {
        BuildExternalFreeTypeCoverageLut(cfg, g_cachedLut);
        g_lutGen = gen;
        g_lutRenderMode = cfg.renderMode;
        g_lutDarkContrast = cfg.darkTextContrast;
    }
    std::memcpy(outLut, g_cachedLut, sizeof(g_cachedLut));
}

bool IsJavaFontManagerLoadedFast() noexcept {
    int st = g_javaFontMgrLoaded.load(std::memory_order_acquire);
    if (st == 1) return true;
    if (GetModuleHandleW(L"fontmanager.dll") != nullptr) {
        g_javaFontMgrLoaded.store(1, std::memory_order_release);
        return true;
    }
    return false;
}

bool VerifyHostFreeTypeAbi(FT_Library lib) noexcept {
    int st = g_extFtAbiVerified.load(std::memory_order_acquire);
    if (st != 0) return st > 0;
    if (!lib) return true;
    if (g_hostFT_Library_Version) {
        FT_Int maj = 0, min = 0, pat = 0;
        g_hostFT_Library_Version(lib, &maj, &min, &pat);
        const bool ok = (maj == 2);
        g_extFtAbiVerified.store(ok ? 1 : -1, std::memory_order_release);
        return ok;
    }
    g_extFtAbiVerified.store(1, std::memory_order_release);
    return true;
}

bool ExtractFacePpem(FT_Face face, float& outPpemX, float& outPpemY) noexcept {
    outPpemX = 0.0f;
    outPpemY = 0.0f;
    if (!face || !face->size) return false;

    const FT_Size_Metrics& m = face->size->metrics;
    if (m.x_ppem > 0 && m.y_ppem > 0) {
        outPpemX = static_cast<float>(m.x_ppem);
        outPpemY = static_cast<float>(m.y_ppem);
        return true;
    }
    if (face->units_per_EM > 0 && m.y_scale > 0) {
        const float em = static_cast<float>(face->units_per_EM);
        const float sy = (static_cast<float>(m.y_scale) * em) / (65536.0f * 64.0f);
        const float sx = (m.x_scale > 0)
            ? ((static_cast<float>(m.x_scale) * em) / (65536.0f * 64.0f))
            : sy;
        if (sx > 0.0f && sy > 0.0f) {
            outPpemX = sx;
            outPpemY = sy;
            return true;
        }
    }
    return false;
}

FT_LcdFilter MapConfigLcdFilter(uint32_t lcdFilterMode) noexcept {
    if (lcdFilterMode == kLcdFilterDefault) return FT_LCD_FILTER_DEFAULT;
    if (lcdFilterMode == kLcdFilterNone)    return FT_LCD_FILTER_NONE;
    return FT_LCD_FILTER_LIGHT;
}

bool ApplyMacOSStemDarkeningToSlot(FT_GlyphSlot slot, float ppemX, float ppemY, const SaeotConfig& cfg) noexcept {
    if (!slot || slot->format != FT_GLYPH_FORMAT_OUTLINE) return false;
    if (slot->outline.n_contours <= 0 || slot->outline.n_points <= 0) return false;

    int32_t stemDx = 0, stemDy = 0;
    if (!ComputeExternalFreeTypeStemDarkening26_6(ppemX, ppemY, cfg, stemDx, stemDy)) {
        return false;
    }

    // Pure POD winding normalization prevents mixed-winding CJK/legacy glyphs (Gulim/Dotum/SimSun)
    // from eroding inward when emboldened.
    NormalizeOutlineWindingForEmbolden(&slot->outline);

    if (g_hostFT_Outline_EmboldenXY) {
        if (g_hostFT_Outline_EmboldenXY(&slot->outline, static_cast<FT_Pos>(stemDx), static_cast<FT_Pos>(stemDy)) != 0) {
            return false;
        }
    } else if (g_hostFT_Outline_Embolden) {
        const FT_Pos avg = static_cast<FT_Pos>((stemDx + stemDy) / 2);
        if (avg <= 0 || g_hostFT_Outline_Embolden(&slot->outline, avg) != 0) {
            return false;
        }
    } else {
        return false;
    }

    if (g_hostFT_Outline_Translate) {
        g_hostFT_Outline_Translate(&slot->outline, static_cast<FT_Pos>(-stemDx / 2), static_cast<FT_Pos>(-stemDy / 2));
    }
    return true;
}

FT_Error RenderSlotWithMacOSImpl(
    FT_GlyphSlot slot,
    FT_Render_Mode renderMode,
    const SaeotConfig& cfg,
    LONG gen) noexcept
{
    if (!slot || !slot->face || !g_origFT_Render_Glyph) {
        return g_origFT_Render_Glyph ? g_origFT_Render_Glyph(slot, renderMode) : 0;
    }
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE || FT_HAS_COLOR(slot->face) ||
        renderMode == FT_RENDER_MODE_MONO) {
        return g_origFT_Render_Glyph(slot, renderMode);
    }
    if (!VerifyHostFreeTypeAbi(slot->library)) {
        return g_origFT_Render_Glyph(slot, renderMode);
    }

    float ppemX = 0.0f, ppemY = 0.0f;
    if (!ExtractFacePpem(slot->face, ppemX, ppemY)) {
        return g_origFT_Render_Glyph(slot, renderMode);
    }
    if (ppemX < static_cast<float>(cfg.minPpem) || ppemY < static_cast<float>(cfg.minPpem) ||
        ppemX > static_cast<float>(cfg.maxPpem) || ppemY > static_cast<float>(cfg.maxPpem)) {
        return g_origFT_Render_Glyph(slot, renderMode);
    }

    ApplyMacOSStemDarkeningToSlot(slot, ppemX, ppemY, cfg);

    const bool isJava = IsJavaFontManagerLoadedFast();
    const FT_Render_Mode targetMode = static_cast<FT_Render_Mode>(
        ReconcileExternalFreeTypeRenderMode(static_cast<int32_t>(renderMode), cfg, isJava));

    if ((targetMode == FT_RENDER_MODE_LCD || targetMode == FT_RENDER_MODE_LCD_V) &&
        g_origFT_Library_SetLcdFilter && slot->library) {
        g_origFT_Library_SetLcdFilter(slot->library, MapConfigLcdFilter(cfg.lcdFilterMode));
    }

    const FT_Error err = g_origFT_Render_Glyph(slot, targetMode);
    if (err == 0 && slot->format == FT_GLYPH_FORMAT_BITMAP && slot->bitmap.buffer) {
        uint8_t lut[256];
        CopyEffectiveCoverageLut(cfg, gen, lut);
        ShapeExternalFreeTypeBitmapPixels(
            slot->bitmap.buffer,
            slot->bitmap.rows,
            slot->bitmap.width,
            slot->bitmap.pitch,
            slot->bitmap.pixel_mode,
            cfg,
            lut);
        GetHookState().RecordExternalFreeTypeCall(1);
    }
    return err;
}

FT_Error SafeRenderSlotWithMacOS(
    FT_GlyphSlot slot,
    FT_Render_Mode renderMode,
    const SaeotConfig& cfg,
    LONG gen) noexcept
{
    __try {
        return RenderSlotWithMacOSImpl(slot, renderMode, cfg, gen);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        GetHookState().RecordFaultAndTripBreaker(L"ExternalFreeType_RenderGlyph", GetExceptionCode());
        return g_origFT_Render_Glyph ? g_origFT_Render_Glyph(slot, renderMode) : 0;
    }
}

FT_Error Hook_FT_Load_Glyph(FT_Face face, FT_UInt glyphIndex, FT_Int32 loadFlags) {
    if (IsHookProcessTerminating() || !g_origFT_Load_Glyph) {
        return g_origFT_Load_Glyph ? g_origFT_Load_Glyph(face, glyphIndex, loadFlags) : 0;
    }
    if (!face || ReentrancyGuard::IsInsideHook() || !HasSufficientStackHeadroom()) {
        return g_origFT_Load_Glyph(face, glyphIndex, loadFlags);
    }

    auto& state = GetHookState();
    if (!state.IsExternalFreeTypeActive()) {
        return g_origFT_Load_Glyph(face, glyphIndex, loadFlags);
    }
    if ((loadFlags & FT_LOAD_NO_SCALE) != 0 || (loadFlags & FT_LOAD_COLOR) != 0 || FT_HAS_COLOR(face)) {
        return g_origFT_Load_Glyph(face, glyphIndex, loadFlags);
    }

    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    state.SyncEngineConfig();
    const SaeotConfig cfg = state.GetEffectiveConfig();
    const LONG gen = state.GetCurrentGeneration();

    float ppemX = 0.0f, ppemY = 0.0f;
    if (!ExtractFacePpem(face, ppemX, ppemY) ||
        ppemX < static_cast<float>(cfg.minPpem) || ppemY < static_cast<float>(cfg.minPpem) ||
        ppemX > static_cast<float>(cfg.maxPpem) || ppemY > static_cast<float>(cfg.maxPpem)) {
        return g_origFT_Load_Glyph(face, glyphIndex, loadFlags);
    }

    const bool wantsImmediateRender = (loadFlags & FT_LOAD_RENDER) != 0;
    const FT_Int32 adjustedFlags = ComputeExternalFreeTypeLoadFlags(
        loadFlags,
        cfg,
        FT_IS_SCALABLE(face) != 0,
        FT_HAS_COLOR(face) != 0,
        FT_HAS_FIXED_SIZES(face) != 0);

    if (!wantsImmediateRender) {
        return g_origFT_Load_Glyph(face, glyphIndex, adjustedFlags);
    }

    // Caller requested load + immediate render in one call: load outline first, then run our
    // stem darkening + optical coverage shaping pass on the resulting slot!
    const FT_Error loadErr = g_origFT_Load_Glyph(face, glyphIndex, adjustedFlags & ~FT_LOAD_RENDER);
    if (loadErr != 0) {
        return loadErr;
    }
    if (face->glyph && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE && g_origFT_Render_Glyph) {
        const FT_Render_Mode impliedMode = static_cast<FT_Render_Mode>(FT_LOAD_TARGET_MODE(loadFlags));
        return SafeRenderSlotWithMacOS(face->glyph, impliedMode, cfg, gen);
    }
    return 0;
}

FT_Error Hook_FT_Render_Glyph(FT_GlyphSlot slot, FT_Render_Mode renderMode) {
    if (IsHookProcessTerminating() || !g_origFT_Render_Glyph) {
        return g_origFT_Render_Glyph ? g_origFT_Render_Glyph(slot, renderMode) : 0;
    }
    if (!slot || !slot->face || slot->format != FT_GLYPH_FORMAT_OUTLINE ||
        ReentrancyGuard::IsInsideHook() || !HasSufficientStackHeadroom()) {
        return g_origFT_Render_Glyph(slot, renderMode);
    }

    auto& state = GetHookState();
    if (!state.IsExternalFreeTypeActive()) {
        return g_origFT_Render_Glyph(slot, renderMode);
    }

    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    state.SyncEngineConfig();
    const SaeotConfig cfg = state.GetEffectiveConfig();
    const LONG gen = state.GetCurrentGeneration();
    return SafeRenderSlotWithMacOS(slot, renderMode, cfg, gen);
}

void SafeShapeOutlineBitmap(const FT_Bitmap* abitmap, const SaeotConfig& cfg, LONG gen) noexcept {
    __try {
        if (!abitmap || !abitmap->buffer) return;
        uint8_t lut[256];
        CopyEffectiveCoverageLut(cfg, gen, lut);
        ShapeExternalFreeTypeBitmapPixels(
            abitmap->buffer,
            abitmap->rows,
            abitmap->width,
            abitmap->pitch,
            abitmap->pixel_mode,
            cfg,
            lut);
        GetHookState().RecordExternalFreeTypeCall(1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        GetHookState().RecordFaultAndTripBreaker(L"ExternalFreeType_OutlineGetBitmap", GetExceptionCode());
    }
}

FT_Error Hook_FT_Outline_Get_Bitmap(FT_Library library, FT_Outline* outline, const FT_Bitmap* abitmap) {
    if (IsHookProcessTerminating() || !g_origFT_Outline_Get_Bitmap) {
        return g_origFT_Outline_Get_Bitmap ? g_origFT_Outline_Get_Bitmap(library, outline, abitmap) : 0;
    }
    const FT_Error err = g_origFT_Outline_Get_Bitmap(library, outline, abitmap);
    if (err != 0 || !abitmap || !abitmap->buffer || ReentrancyGuard::IsInsideHook()) {
        return err;
    }

    auto& state = GetHookState();
    if (!state.IsExternalFreeTypeActive()) {
        return err;
    }
    if (!VerifyHostFreeTypeAbi(library)) {
        return err;
    }

    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    state.SyncEngineConfig();
    const SaeotConfig cfg = state.GetEffectiveConfig();
    const LONG gen = state.GetCurrentGeneration();
    SafeShapeOutlineBitmap(abitmap, cfg, gen);
    return err;
}

FT_Error Hook_FT_Library_SetLcdFilter(FT_Library library, FT_LcdFilter filter) {
    if (IsHookProcessTerminating() || !g_origFT_Library_SetLcdFilter) {
        return g_origFT_Library_SetLcdFilter ? g_origFT_Library_SetLcdFilter(library, filter) : 0;
    }
    auto& state = GetHookState();
    if (ReentrancyGuard::IsInsideHook() || !state.IsExternalFreeTypeActive()) {
        return g_origFT_Library_SetLcdFilter(library, filter);
    }
    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    const SaeotConfig cfg = state.GetEffectiveConfig();
    return g_origFT_Library_SetLcdFilter(library, MapConfigLcdFilter(cfg.lcdFilterMode));
}

bool QueueExternalHook(void* target, void* detour, void** orig) noexcept {
    if (!target) return false;
    MH_STATUS st = MH_CreateHook(target, detour, orig);
    if (st != MH_OK && st != MH_ERROR_ALREADY_CREATED) {
        return false;
    }
    return MH_QueueEnableHook(target) == MH_OK;
}

} // namespace

const wchar_t* FindLoadedExternalFreeTypeModuleName() noexcept {
    for (const wchar_t* modName : kExternalFreeTypeModuleNames) {
        if (GetModuleHandleW(modName) != nullptr) {
            return modName;
        }
    }
    return nullptr;
}

bool IsExternalFreeTypeModuleLoaded() noexcept {
    return FindLoadedExternalFreeTypeModuleName() != nullptr;
}

bool IsExternalFreeTypeHookInstalled() noexcept {
    return g_extFtHookInstalled.load(std::memory_order_acquire);
}

bool InstallExternalFreeTypeHooks() {
    std::lock_guard<std::mutex> lock(g_extFtMutex);
    if (g_extFtHookInstalled.load(std::memory_order_acquire)) {
        return true;
    }

    const wchar_t* modName = FindLoadedExternalFreeTypeModuleName();
    if (!modName) return false;

    HMODULE hFt = GetModuleHandleW(modName);
    if (!hFt) return false;

    void* pLoad   = reinterpret_cast<void*>(GetProcAddress(hFt, "FT_Load_Glyph"));
    void* pRender = reinterpret_cast<void*>(GetProcAddress(hFt, "FT_Render_Glyph"));
    if (!pLoad || !pRender) {
        return false;
    }

    g_hostFT_Outline_EmboldenXY = reinterpret_cast<FnFT_Outline_EmboldenXY>(GetProcAddress(hFt, "FT_Outline_EmboldenXY"));
    g_hostFT_Outline_Embolden   = reinterpret_cast<FnFT_Outline_Embolden>(GetProcAddress(hFt, "FT_Outline_Embolden"));
    g_hostFT_Outline_Translate  = reinterpret_cast<FnFT_Outline_Translate>(GetProcAddress(hFt, "FT_Outline_Translate"));
    g_hostFT_Library_Version    = reinterpret_cast<FnFT_Library_Version>(GetProcAddress(hFt, "FT_Library_Version"));

    bool anyOk = false;
    if (QueueExternalHook(pLoad, reinterpret_cast<void*>(&Hook_FT_Load_Glyph),
                          reinterpret_cast<void**>(&g_origFT_Load_Glyph))) {
        g_targetFT_Load_Glyph = pLoad;
        anyOk = true;
    }
    if (QueueExternalHook(pRender, reinterpret_cast<void*>(&Hook_FT_Render_Glyph),
                          reinterpret_cast<void**>(&g_origFT_Render_Glyph))) {
        g_targetFT_Render_Glyph = pRender;
        anyOk = true;
    }
    if (void* pOutBmp = reinterpret_cast<void*>(GetProcAddress(hFt, "FT_Outline_Get_Bitmap"))) {
        if (QueueExternalHook(pOutBmp, reinterpret_cast<void*>(&Hook_FT_Outline_Get_Bitmap),
                              reinterpret_cast<void**>(&g_origFT_Outline_Get_Bitmap))) {
            g_targetFT_Outline_Get_Bitmap = pOutBmp;
        }
    }
    if (void* pLcd = reinterpret_cast<void*>(GetProcAddress(hFt, "FT_Library_SetLcdFilter"))) {
        if (QueueExternalHook(pLcd, reinterpret_cast<void*>(&Hook_FT_Library_SetLcdFilter),
                              reinterpret_cast<void**>(&g_origFT_Library_SetLcdFilter))) {
            g_targetFT_Library_SetLcdFilter = pLcd;
        }
    }

    if (anyOk) {
        g_hookedFtModule = hFt;
        g_extFtAbiVerified.store(0, std::memory_order_release);
        g_extFtHookInstalled.store(true, std::memory_order_release);
    }
    return anyOk;
}

void UninstallExternalFreeTypeHooks() {
    std::lock_guard<std::mutex> lock(g_extFtMutex);
    auto removeOne = [](void*& target) {
        if (target) {
            MH_DisableHook(target);
            MH_RemoveHook(target);
            target = nullptr;
        }
    };
    removeOne(g_targetFT_Library_SetLcdFilter);
    removeOne(g_targetFT_Outline_Get_Bitmap);
    removeOne(g_targetFT_Render_Glyph);
    removeOne(g_targetFT_Load_Glyph);

    g_origFT_Library_SetLcdFilter = nullptr;
    g_origFT_Outline_Get_Bitmap   = nullptr;
    g_origFT_Render_Glyph         = nullptr;
    g_origFT_Load_Glyph           = nullptr;
    g_hostFT_Outline_EmboldenXY   = nullptr;
    g_hostFT_Outline_Embolden     = nullptr;
    g_hostFT_Outline_Translate    = nullptr;
    g_hostFT_Library_Version      = nullptr;
    g_hookedFtModule              = nullptr;
    g_extFtAbiVerified.store(0, std::memory_order_release);
    g_javaFontMgrLoaded.store(-1, std::memory_order_release);
    g_extFtHookInstalled.store(false, std::memory_order_release);
}

} // namespace saeot::hook
