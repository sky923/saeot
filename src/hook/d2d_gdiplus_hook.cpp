#include "d2d_gdiplus_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_process_probe.h"
#include "../engine/macos_color_emoji.h"

#include <d2d1.h>
#include <d2d1_1.h>
#include "saeot_hook_api.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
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
using FnCreateHwndRT             = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, const D2D1_RENDER_TARGET_PROPERTIES*, const D2D1_HWND_RENDER_TARGET_PROPERTIES*, ID2D1HwndRenderTarget**);
using FnCreateDxgiRT             = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, IDXGISurface*, const D2D1_RENDER_TARGET_PROPERTIES*, ID2D1RenderTarget**);
using FnCreateDcRT               = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory*, const D2D1_RENDER_TARGET_PROPERTIES*, ID2D1DCRenderTarget**);
using FnFac1CreateDevice         = HRESULT(STDMETHODCALLTYPE*)(ID2D1Factory1*, IDXGIDevice*, ID2D1Device**);
using FnDevCreateDeviceContext   = HRESULT(STDMETHODCALLTYPE*)(ID2D1Device*, D2D1_DEVICE_CONTEXT_OPTIONS, ID2D1DeviceContext**);

static FnD2D1CreateFactory       g_origD2D1CreateFactory = nullptr;
static FnD2D1CreateDevice        g_origD2D1CreateDevice  = nullptr;
static FnD2D1CreateDeviceContext g_origD2D1CreateDevCtx  = nullptr;
static FnCreateHwndRT            g_origCreateHwndRT      = nullptr;
static FnCreateDxgiRT            g_origCreateDxgiRT      = nullptr;
static FnCreateDcRT              g_origCreateDcRT        = nullptr;
static FnFac1CreateDevice        g_origFac1CreateDevice  = nullptr;
static FnDevCreateDeviceContext  g_origDevCreateDevCtx   = nullptr;

static void* g_targetD2D1CreateFactory = nullptr;
static void* g_targetD2D1CreateDevice  = nullptr;
static void* g_targetD2D1CreateDevCtx  = nullptr;
static void* g_targetCreateHwndRT      = nullptr;
static void* g_targetCreateDxgiRT      = nullptr;
static void* g_targetCreateDcRT        = nullptr;
static void* g_targetFac1CreateDevice  = nullptr;
static void* g_targetDevCreateDevCtx   = nullptr;

static std::atomic<bool> g_d2dFactoryHooked{false};
static std::atomic<bool> g_d2dDeviceHooked{false};

// Support up to 8 distinct ID2D1RenderTarget vtable implementations
// (DCRT, HwndRT, DxgiRT, BitmapRT, DeviceContext) for SetTextAntialiasMode, DrawText & DrawTextLayout.
static constexpr size_t kMaxSetTextAASlots = 8;
static std::mutex g_setTextAAMutex;
static void* g_targetSetTextAA[kMaxSetTextAASlots]{};
static FnSetTextAntialiasMode g_origSetTextAA[kMaxSetTextAASlots]{};
static void* g_targetDrawText[kMaxSetTextAASlots]{};
static FnD2DDrawText g_origDrawText[kMaxSetTextAASlots]{};
static void* g_targetDrawTextLayout[kMaxSetTextAASlots]{};
static FnD2DDrawTextLayout g_origDrawTextLayout[kMaxSetTextAASlots]{};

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

static void Dispatch_D2DDrawText(
    size_t slot, ID2D1RenderTarget* self,
    const WCHAR* string, UINT32 stringLength, IDWriteTextFormat* textFormat,
    const D2D1_RECT_F* layoutRect, ID2D1Brush* defaultFillBrush,
    D2D1_DRAW_TEXT_OPTIONS options, DWRITE_MEASURING_MODE measuringMode)
{
    options = EnableColorFontIfEligible(self, options);
    if (g_origDrawText[slot]) {
        g_origDrawText[slot](self, string, stringLength, textFormat, layoutRect, defaultFillBrush, options, measuringMode);
    }
}

static void Dispatch_D2DDrawTextLayout(
    size_t slot, ID2D1RenderTarget* self,
    D2D1_POINT_2F origin, IDWriteTextLayout* textLayout,
    ID2D1Brush* defaultFillBrush, D2D1_DRAW_TEXT_OPTIONS options)
{
    options = EnableColorFontIfEligible(self, options);
    if (g_origDrawTextLayout[slot]) {
        g_origDrawTextLayout[slot](self, origin, textLayout, defaultFillBrush, options);
    }
}

#define SAEOT_D2D_RT_THUNKS(N) \
    static void STDMETHODCALLTYPE Hook_SetTextAA_##N(ID2D1RenderTarget* s, D2D1_TEXT_ANTIALIAS_MODE m) { Dispatch_SetTextAntialiasMode(N, s, m); } \
    static void STDMETHODCALLTYPE Hook_D2DDrawText_##N(ID2D1RenderTarget* s, const WCHAR* st, UINT32 l, IDWriteTextFormat* tf, const D2D1_RECT_F* r, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o, DWRITE_MEASURING_MODE mm) { Dispatch_D2DDrawText(N, s, st, l, tf, r, b, o, mm); } \
    static void STDMETHODCALLTYPE Hook_D2DDrawTextLayout_##N(ID2D1RenderTarget* s, D2D1_POINT_2F pt, IDWriteTextLayout* tl, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o) { Dispatch_D2DDrawTextLayout(N, s, pt, tl, b, o); }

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

template <typename FnType>
static bool QueueHookRtSlotLocked(
    void* fnPtr,
    void* (&targets)[kMaxSetTextAASlots],
    FnType (&origs)[kMaxSetTextAASlots],
    void* const (&detours)[kMaxSetTextAASlots])
{
    if (!fnPtr) return false;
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

    // Hook verified Windows 11 SDK 10.0.26100.0 d2d1.h ID2D1RenderTarget slots:
    //   slot 27 = DrawText, slot 28 = DrawTextLayout, slot 34 = SetTextAntialiasMode
    void** vtbl = *reinterpret_cast<void***>(rt);
    if (vtbl) {
        std::lock_guard<std::mutex> lock(g_setTextAAMutex);
        bool queuedAny = false;
        queuedAny |= QueueHookRtSlotLocked(vtbl[34], g_targetSetTextAA,      g_origSetTextAA,      kSetTextAADetours);
        queuedAny |= QueueHookRtSlotLocked(vtbl[27], g_targetDrawText,       g_origDrawText,       kDrawTextDetours);
        queuedAny |= QueueHookRtSlotLocked(vtbl[28], g_targetDrawTextLayout, g_origDrawTextLayout, kDrawTextLayoutDetours);
        if (queuedAny) {
            MH_ApplyQueued();
        }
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

static HRESULT STDMETHODCALLTYPE Hook_DevCreateDeviceContext(
    ID2D1Device* self,
    D2D1_DEVICE_CONTEXT_OPTIONS options,
    ID2D1DeviceContext** outCtx)
{
    HRESULT hr = g_origDevCreateDevCtx(self, options, outCtx);
    if (SUCCEEDED(hr) && outCtx && *outCtx) {
        ConfigureAndHookRenderTarget(*outCtx);
    }
    return hr;
}

static void HookD2DDeviceOnce(ID2D1Device* dev) {
    if (!dev || g_d2dDeviceHooked.exchange(true)) return;
    void** vtbl = *reinterpret_cast<void***>(dev);
    // ID2D1Device vtable: 0..2 IUnknown, 3 GetFactory, 4 CreateDeviceContext
    if (vtbl && vtbl[4]) {
        g_targetDevCreateDevCtx = vtbl[4];
        if (MH_CreateHook(g_targetDevCreateDevCtx, reinterpret_cast<void*>(&Hook_DevCreateDeviceContext),
                          reinterpret_cast<void**>(&g_origDevCreateDevCtx)) == MH_OK) {
            MH_EnableHook(g_targetDevCreateDevCtx);
        } else {
            g_targetDevCreateDevCtx = nullptr;
        }
    }
}

static HRESULT STDMETHODCALLTYPE Hook_Fac1CreateDevice(
    ID2D1Factory1* self,
    IDXGIDevice* dxgiDevice,
    ID2D1Device** outDev)
{
    HRESULT hr = g_origFac1CreateDevice(self, dxgiDevice, outDev);
    if (SUCCEEDED(hr) && outDev && *outDev) {
        HookD2DDeviceOnce(*outDev);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateHwndRT(
    ID2D1Factory* self,
    const D2D1_RENDER_TARGET_PROPERTIES* rtProps,
    const D2D1_HWND_RENDER_TARGET_PROPERTIES* hwndProps,
    ID2D1HwndRenderTarget** outRt)
{
    HRESULT hr = g_origCreateHwndRT(self, rtProps, hwndProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt) {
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
    HRESULT hr = g_origCreateDxgiRT(self, dxgiSurface, rtProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt) {
        ConfigureAndHookRenderTarget(*outRt);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateDcRT(
    ID2D1Factory* self,
    const D2D1_RENDER_TARGET_PROPERTIES* rtProps,
    ID2D1DCRenderTarget** outRt)
{
    HRESULT hr = g_origCreateDcRT(self, rtProps, outRt);
    if (SUCCEEDED(hr) && outRt && *outRt) {
        ConfigureAndHookRenderTarget(*outRt);
    }
    return hr;
}

static void HookD2DFactoryOnce(IUnknown* unk) {
    if (!unk || g_d2dFactoryHooked.exchange(true)) return;

    bool queuedAny = false;
    auto queueOne = [&](void* target, void* detour, void** orig, void*& slot) {
        if (!target || slot != nullptr) return;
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
        // 14 CreateHwndRenderTarget, 15 CreateDxgiSurfaceRenderTarget, 16 CreateDCRenderTarget
        queueOne(vtbl[14], reinterpret_cast<void*>(&Hook_CreateHwndRT), reinterpret_cast<void**>(&g_origCreateHwndRT), g_targetCreateHwndRT);
        queueOne(vtbl[15], reinterpret_cast<void*>(&Hook_CreateDxgiRT), reinterpret_cast<void**>(&g_origCreateDxgiRT), g_targetCreateDxgiRT);
        queueOne(vtbl[16], reinterpret_cast<void*>(&Hook_CreateDcRT),   reinterpret_cast<void**>(&g_origCreateDcRT),   g_targetCreateDcRT);
        fac->Release();
    }

    ID2D1Factory1* fac1 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(ID2D1Factory1), reinterpret_cast<void**>(&fac1))) && fac1) {
        void** vtbl = *reinterpret_cast<void***>(fac1);
        // Verified Windows 11 SDK d2d1_1.h: slot 17 = ID2D1Factory1::CreateDevice
        queueOne(vtbl[17], reinterpret_cast<void*>(&Hook_Fac1CreateDevice), reinterpret_cast<void**>(&g_origFac1CreateDevice), g_targetFac1CreateDevice);
        fac1->Release();
    }

    if (queuedAny) {
        MH_ApplyQueued();
    }
}

static HRESULT WINAPI Hook_D2D1CreateFactory(
    D2D1_FACTORY_TYPE factoryType,
    REFIID riid,
    const D2D1_FACTORY_OPTIONS* factoryOptions,
    void** ppIFactory)
{
    HRESULT hr = g_origD2D1CreateFactory(factoryType, riid, factoryOptions, ppIFactory);
    if (SUCCEEDED(hr) && ppIFactory && *ppIFactory) {
        HookD2DFactoryOnce(static_cast<IUnknown*>(*ppIFactory));
    }
    return hr;
}

static HRESULT WINAPI Hook_D2D1CreateDevice(
    IDXGIDevice* dxgiDevice,
    const D2D1_CREATION_PROPERTIES* creationProperties,
    ID2D1Device** d2dDevice)
{
    HRESULT hr = g_origD2D1CreateDevice(dxgiDevice, creationProperties, d2dDevice);
    if (SUCCEEDED(hr) && d2dDevice && *d2dDevice) {
        HookD2DDeviceOnce(*d2dDevice);
    }
    return hr;
}

static HRESULT WINAPI Hook_D2D1CreateDeviceContext(
    IDXGISurface* dxgiSurface,
    const D2D1_CREATION_PROPERTIES* creationProperties,
    ID2D1DeviceContext** d2dDeviceContext)
{
    HRESULT hr = g_origD2D1CreateDevCtx(dxgiSurface, creationProperties, d2dDeviceContext);
    if (SUCCEEDED(hr) && d2dDeviceContext && *d2dDeviceContext) {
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
            rem(g_targetDrawTextLayout[i]);
            g_origDrawTextLayout[i] = nullptr;
            rem(g_targetDrawText[i]);
            g_origDrawText[i] = nullptr;
            rem(g_targetSetTextAA[i]);
            g_origSetTextAA[i] = nullptr;
        }
    }
    rem(g_targetDevCreateDevCtx);
    rem(g_targetFac1CreateDevice);
    rem(g_targetCreateDcRT);
    rem(g_targetCreateDxgiRT);
    rem(g_targetCreateHwndRT);
    rem(g_targetD2D1CreateDevCtx);
    rem(g_targetD2D1CreateDevice);
    rem(g_targetD2D1CreateFactory);
    g_d2dFactoryHooked.store(false);
    g_d2dDeviceHooked.store(false);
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
    if (fmt != nullptr) {
        if (!g_pGdipGetStringFormatFlags || !g_pGdipGetStringFormatAlign || !g_pGdipGetStringFormatLineAlign) {
            return false;
        }
        INT flags = 0, hAlign = 0, vAlign = 0;
        if (g_pGdipGetStringFormatFlags(fmt, &flags) != 0) return false;
        // Reject RTL (0x0001), Vertical (0x0002), DisplayFormatControl (0x0020)
        if ((flags & (0x0001 | 0x0002 | 0x0020)) != 0) return false;
        noClip = (flags & 0x4000 /*StringFormatFlagsNoClip*/) != 0;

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

    HDC hdc = nullptr;
    if (g_pGdipGetDC(graphics, &hdc) != 0 || !hdc) return false;

    if (gpDpiX > 1.0f && gpDpiY > 1.0f) {
        const int dcDpiX = GetDeviceCaps(hdc, LOGPIXELSX);
        const int dcDpiY = GetDeviceCaps(hdc, LOGPIXELSY);
        if ((dcDpiX > 0 && std::fabs(gpDpiX - static_cast<float>(dcDpiX)) > 1.5f) ||
            (dcDpiY > 0 && std::fabs(gpDpiY - static_cast<float>(dcDpiY)) > 1.5f)) {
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
        if (layoutRect->Width > 0.0f && fmt != nullptr) {
            SIZE sz{};
            if (GetTextExtentPoint32W(hdc, str, len, &sz) && sz.cx > static_cast<LONG>(std::ceil(layoutRect->Width)) + 1) {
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

static int WINAPI Hook_GdipDrawString(
    void* graphics, const WCHAR* str, INT len, const void* font,
    const GpRectF* layoutRect, const void* fmt, const void* brush)
{
    auto& state = GetHookState();
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiPlusActive() && str) {
        int actualLen = (len < 0) ? static_cast<int>(wcslen(str)) : len;
        if (actualLen > 0 && actualLen <= 2048) {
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
    return ok;
}

void UninstallGdiPlusHooks() {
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
