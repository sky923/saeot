#include "gdi_hook.h"
#include "conhost_layout.h"
#include "hook_state.h"
#include "../common/saeot_config.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_external_freetype.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_gdi_scaling.h"
#include "../common/saeot_gsub_dlig_guard.h"
#include "../common/saeot_nfd.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_symbols_font.h"
#include "../common/saeot_titlebar_layout.h"
#include "../engine/macos_color_emoji.h"

#include <usp10.h>
#include <uxtheme.h>
#include <intrin.h>
#include "saeot_hook_api.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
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
using FnScriptStringAnalyse = HRESULT(WINAPI*)(
    HDC, const void*, int, int, int, DWORD, int,
    SCRIPT_CONTROL*, SCRIPT_STATE*, const int*, SCRIPT_TABDEF*, const BYTE*,
    SCRIPT_STRING_ANALYSIS*);
using FnScriptStringOut = HRESULT(WINAPI*)(
    SCRIPT_STRING_ANALYSIS, int, int, UINT, const RECT*, int, int, BOOL);
using FnScriptStringFree = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS*);
using FnScriptStringCPtoX = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS, int, BOOL, int*);
using FnScriptStringGetLogicalWidths = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS, int*);
using FnGetGlyphOutlineW  = DWORD(WINAPI*)(HDC, UINT, UINT, LPGLYPHMETRICS, DWORD, LPVOID, CONST MAT2*);
using FnGetGlyphOutlineA  = DWORD(WINAPI*)(HDC, UINT, UINT, LPGLYPHMETRICS, DWORD, LPVOID, CONST MAT2*);
using FnGetFontData       = DWORD(WINAPI*)(HDC, DWORD, DWORD, PVOID, DWORD);
using FnGetCharWidthI     = BOOL(WINAPI*)(HDC, UINT, UINT, LPWORD, LPINT);
using FnGetCharABCWidthsI   = BOOL(WINAPI*)(HDC, UINT, UINT, LPWORD, LPABC);
using FnGetCharWidth32W     = BOOL(WINAPI*)(HDC, UINT, UINT, LPINT);
using FnGetCharABCWidthsW   = BOOL(WINAPI*)(HDC, UINT, UINT, LPABC);
using FnGetTextExtentPoint32W = BOOL(WINAPI*)(HDC, LPCWSTR, int, LPSIZE);
using FnGetTextExtentExPointW = BOOL(WINAPI*)(HDC, LPCWSTR, int, int, LPINT, LPINT, LPSIZE);
using FnGetGlyphIndicesW    = DWORD(WINAPI*)(HDC, LPCWSTR, int, LPWORD, DWORD);
using FnCreateFontIndirectW   = HFONT(WINAPI*)(const LOGFONTW*);
using FnCreateFontIndirectA   = HFONT(WINAPI*)(const LOGFONTA*);
using FnCreateFontIndirectExW = HFONT(WINAPI*)(const ENUMLOGFONTEXDVW*);
using FnCreateFontIndirectExA = HFONT(WINAPI*)(const ENUMLOGFONTEXDVA*);
using FnCreateFontW = HFONT(WINAPI*)(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCWSTR);
using FnCreateFontA = HFONT(WINAPI*)(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCSTR);
using FnGetStockObject = HGDIOBJ(WINAPI*)(int);
using FnGetTextFaceAliasW = int(WINAPI*)(HDC, int, LPWSTR);
using FnGetTextFaceW = int(WINAPI*)(HDC, int, LPWSTR);
using FnGetTextMetricsW = BOOL(WINAPI*)(HDC, LPTEXTMETRICW);
using FnDeleteObject = BOOL(WINAPI*)(HGDIOBJ);
using FnSystemParametersInfoW      = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT);
using FnSystemParametersInfoA      = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT);
using FnSystemParametersInfoForDpi = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
using FnGetSystemMetrics           = int(WINAPI*)(int);
using FnGetThemeSysFont            = HRESULT(WINAPI*)(HANDLE, int, LOGFONTW*);
using FnGetThemeFont               = HRESULT(WINAPI*)(HANDLE, HDC, int, int, int, LOGFONTW*);
using FnGetThemeColor              = HRESULT(WINAPI*)(HANDLE, int, int, int, COLORREF*);
using FnDrawThemeTextEx            = HRESULT(WINAPI*)(HTHEME, HDC, int, int, LPCWSTR, int, DWORD, LPRECT, const DTTOPTS*);
using FnDrawThemeText              = HRESULT(WINAPI*)(HTHEME, HDC, int, int, LPCWSTR, int, DWORD, DWORD, LPCRECT);
using FnPatBlt                     = BOOL(WINAPI*)(HDC, int, int, int, int, DWORD);
using FnBitBlt                     = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, DWORD);
using FnDeleteDC                   = BOOL(WINAPI*)(HDC);
using FnFillRect                   = int(WINAPI*)(HDC, const RECT*, HBRUSH);
using FnInvertRect                 = BOOL(WINAPI*)(HDC, const RECT*);
using FnSetCaretPos                = BOOL(WINAPI*)(int, int);
using FnDispatchMessageW           = LRESULT(WINAPI*)(const MSG*);
using FnGetKeyState                = SHORT(WINAPI*)(int);
using FnCreateWindowExW            = HWND(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
using FnCreateWindowExA            = HWND(WINAPI*)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
using FnCreateDialogParamW         = HWND(WINAPI*)(HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
using FnCreateDialogParamA         = HWND(WINAPI*)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
using FnCreateDialogIndirectParamW = HWND(WINAPI*)(HINSTANCE, LPCDLGTEMPLATEW, HWND, DLGPROC, LPARAM);
using FnCreateDialogIndirectParamA = HWND(WINAPI*)(HINSTANCE, LPCDLGTEMPLATEA, HWND, DLGPROC, LPARAM);
using FnDialogBoxParamW            = INT_PTR(WINAPI*)(HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
using FnDialogBoxParamA            = INT_PTR(WINAPI*)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
using FnDialogBoxIndirectParamW    = INT_PTR(WINAPI*)(HINSTANCE, LPCDLGTEMPLATEW, HWND, DLGPROC, LPARAM);
using FnDialogBoxIndirectParamA    = INT_PTR(WINAPI*)(HINSTANCE, LPCDLGTEMPLATEA, HWND, DLGPROC, LPARAM);
using FnMessageBoxW                = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT);
using FnMessageBoxA                = int(WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);
using FnMessageBoxExW              = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT, WORD);
using FnMessageBoxExA              = int(WINAPI*)(HWND, LPCSTR, LPCSTR, UINT, WORD);
using FnMessageBoxIndirectW        = int(WINAPI*)(const MSGBOXPARAMSW*);
using FnMessageBoxIndirectA        = int(WINAPI*)(const MSGBOXPARAMSA*);
using FnGdiGetWindowDpiCtx         = DPI_AWARENESS_CONTEXT(WINAPI*)(HWND);
using FnGdiGetThreadDpiCtx         = DPI_AWARENESS_CONTEXT(WINAPI*)();
using FnGdiSetThreadDpiCtx         = DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
using FnGdiAreDpiCtxEqual          = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT, DPI_AWARENESS_CONTEXT);
using FnGdiGetDpiForMonitor        = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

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
static FnScriptStringAnalyse g_origScriptStringAnalyse   = nullptr;
static FnScriptStringOut     g_origScriptStringOut       = nullptr;
static FnScriptStringFree    g_origScriptStringFree      = nullptr;
static FnScriptStringCPtoX   g_pScriptStringCPtoX        = nullptr;
static FnScriptStringGetLogicalWidths g_pScriptStringGetLogicalWidths = nullptr;
static FnGetGlyphOutlineW    g_origGetGlyphOutlineW_Full = nullptr;
static FnGetGlyphOutlineA    g_origGetGlyphOutlineA_Full = nullptr;
static FnGetGlyphOutlineW    g_origGetGlyphOutlineW_Gdi  = nullptr;
static FnGetGlyphOutlineA    g_origGetGlyphOutlineA_Gdi  = nullptr;
static FnGetFontData         g_origGetFontData_Full      = nullptr;
static FnGetFontData         g_origGetFontData_Gdi       = nullptr;
static FnGetCharWidthI       g_origGetCharWidthI_Full    = nullptr;
static FnGetCharWidthI       g_origGetCharWidthI_Gdi     = nullptr;
static FnGetCharABCWidthsI   g_origGetCharABCWidthsI_Full = nullptr;
static FnGetCharABCWidthsI   g_origGetCharABCWidthsI_Gdi  = nullptr;
static FnGetCharWidth32W     g_origGetCharWidth32W_Full   = nullptr;
static FnGetCharWidth32W     g_origGetCharWidth32W_Gdi    = nullptr;
static FnGetCharABCWidthsW   g_origGetCharABCWidthsW_Full = nullptr;
static FnGetCharABCWidthsW   g_origGetCharABCWidthsW_Gdi  = nullptr;
static FnGetTextExtentPoint32W g_origGetTextExtentPoint32W_Full = nullptr;
static FnGetTextExtentPoint32W g_origGetTextExtentPoint32W_Gdi  = nullptr;
static FnGetTextExtentExPointW g_origGetTextExtentExPointW_Full = nullptr;
static FnGetTextExtentExPointW g_origGetTextExtentExPointW_Gdi  = nullptr;
static FnGetGlyphIndicesW      g_origGetGlyphIndicesW_Full      = nullptr;
static FnGetGlyphIndicesW      g_origGetGlyphIndicesW_Gdi       = nullptr;
static FnCreateFontIndirectW   g_origCreateFontIndirectW_Full   = nullptr;
static FnCreateFontIndirectW   g_origCreateFontIndirectW_Gdi    = nullptr;
static FnCreateFontIndirectA   g_origCreateFontIndirectA_Full   = nullptr;
static FnCreateFontIndirectA   g_origCreateFontIndirectA_Gdi    = nullptr;
static FnCreateFontIndirectExW g_origCreateFontIndirectExW_Full = nullptr;
static FnCreateFontIndirectExW g_origCreateFontIndirectExW_Gdi  = nullptr;
static FnCreateFontIndirectExA g_origCreateFontIndirectExA_Full = nullptr;
static FnCreateFontIndirectExA g_origCreateFontIndirectExA_Gdi  = nullptr;
static FnCreateFontW           g_origCreateFontW_Full           = nullptr;
static FnCreateFontW           g_origCreateFontW_Gdi            = nullptr;
static FnCreateFontA           g_origCreateFontA_Full           = nullptr;
static FnCreateFontA           g_origCreateFontA_Gdi            = nullptr;
static FnGetStockObject        g_origGetStockObject_Full        = nullptr;
static FnGetStockObject        g_origGetStockObject_Gdi         = nullptr;
static FnGetTextFaceAliasW     g_origGetTextFaceAliasW_Full     = nullptr;
static FnGetTextFaceAliasW     g_origGetTextFaceAliasW_Gdi      = nullptr;
static FnGetTextFaceW          g_origGetTextFaceW_Full          = nullptr;
static FnGetTextFaceW          g_origGetTextFaceW_Gdi           = nullptr;
static FnGetTextMetricsW       g_origGetTextMetricsW_Full       = nullptr;
static FnGetTextMetricsW       g_origGetTextMetricsW_Gdi        = nullptr;
static FnDeleteObject          g_origDeleteObject_Gdi           = nullptr;
static FnSystemParametersInfoW      g_origSystemParametersInfoW      = nullptr;
static FnSystemParametersInfoA      g_origSystemParametersInfoA      = nullptr;
static FnSystemParametersInfoForDpi g_origSystemParametersInfoForDpi = nullptr;
static FnGetSystemMetrics           g_origGetSystemMetrics           = nullptr;
static FnGetThemeSysFont            g_origGetThemeSysFont            = nullptr;
static FnGetThemeFont               g_origGetThemeFont               = nullptr;
static FnGetThemeColor              g_pGetThemeColor                 = nullptr;
static FnDrawThemeTextEx            g_origDrawThemeTextEx            = nullptr;
static FnDrawThemeText              g_origDrawThemeText              = nullptr;
static FnPatBlt                     g_origPatBlt_Full                = nullptr;
static FnPatBlt                     g_origPatBlt_Gdi                 = nullptr;
static FnBitBlt                     g_origBitBlt_Full                = nullptr;
static FnBitBlt                     g_origBitBlt_Gdi                 = nullptr;
static FnDeleteDC                   g_origDeleteDC_Gdi               = nullptr;
static FnFillRect                   g_origFillRect                   = nullptr;
static FnInvertRect                 g_origInvertRect                 = nullptr;
static FnSetCaretPos                g_origSetCaretPos                = nullptr;
static FnDispatchMessageW           g_origDispatchMessageW           = nullptr;
static FnGetKeyState                g_origGetKeyState                = nullptr;
static FnCreateWindowExW            g_origCreateWindowExW            = nullptr;
static FnCreateWindowExA            g_origCreateWindowExA            = nullptr;
static FnCreateDialogParamW         g_origCreateDialogParamW         = nullptr;
static FnCreateDialogParamA         g_origCreateDialogParamA         = nullptr;
static FnCreateDialogIndirectParamW g_origCreateDialogIndirectParamW = nullptr;
static FnCreateDialogIndirectParamA g_origCreateDialogIndirectParamA = nullptr;
static FnDialogBoxParamW            g_origDialogBoxParamW            = nullptr;
static FnDialogBoxParamA            g_origDialogBoxParamA            = nullptr;
static FnDialogBoxIndirectParamW    g_origDialogBoxIndirectParamW    = nullptr;
static FnDialogBoxIndirectParamA    g_origDialogBoxIndirectParamA    = nullptr;
static FnMessageBoxW                g_origMessageBoxW                = nullptr;
static FnMessageBoxA                g_origMessageBoxA                = nullptr;
static FnMessageBoxExW              g_origMessageBoxExW              = nullptr;
static FnMessageBoxExA              g_origMessageBoxExA              = nullptr;
static FnMessageBoxIndirectW        g_origMessageBoxIndirectW        = nullptr;
static FnMessageBoxIndirectA        g_origMessageBoxIndirectA        = nullptr;
static void*                        g_targetCreateWindowExW          = nullptr;
static void*                        g_targetCreateWindowExA          = nullptr;
static void*                        g_targetCreateDialogParamW       = nullptr;
static void*                        g_targetCreateDialogParamA       = nullptr;
static void*                        g_targetCreateDialogIndirectParamW = nullptr;
static void*                        g_targetCreateDialogIndirectParamA = nullptr;
static void*                        g_targetDialogBoxParamW          = nullptr;
static void*                        g_targetDialogBoxParamA          = nullptr;
static void*                        g_targetDialogBoxIndirectParamW  = nullptr;
static void*                        g_targetDialogBoxIndirectParamA  = nullptr;
static void*                        g_targetMessageBoxW              = nullptr;
static void*                        g_targetMessageBoxA              = nullptr;
static void*                        g_targetMessageBoxExW            = nullptr;
static void*                        g_targetMessageBoxExA            = nullptr;
static void*                        g_targetMessageBoxIndirectW      = nullptr;
static void*                        g_targetMessageBoxIndirectA      = nullptr;
static FnGdiGetWindowDpiCtx         g_pGdiGetWindowDpiCtx            = nullptr;
static FnGdiGetThreadDpiCtx         g_pGdiGetThreadDpiCtx            = nullptr;
static FnGdiSetThreadDpiCtx         g_pGdiSetThreadDpiCtx            = nullptr;
static FnGdiAreDpiCtxEqual          g_pGdiAreDpiCtxEqual             = nullptr;
static FnGdiGetDpiForMonitor        g_pGdiGetDpiForMonitor           = nullptr;
static std::atomic<bool>            g_gdiDpiApisResolved{ false };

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
static void* g_targetScriptStringAnalyse   = nullptr;
static void* g_targetScriptStringOut       = nullptr;
static void* g_targetScriptStringFree      = nullptr;
static void* g_targetGetGlyphOutlineW_Full = nullptr;
static void* g_targetGetGlyphOutlineA_Full = nullptr;
static void* g_targetGetGlyphOutlineW_Gdi  = nullptr;
static void* g_targetGetGlyphOutlineA_Gdi  = nullptr;
static void* g_targetGetFontData_Full      = nullptr;
static void* g_targetGetFontData_Gdi       = nullptr;
static void* g_targetGetCharWidthI_Full    = nullptr;
static void* g_targetGetCharWidthI_Gdi     = nullptr;
static void* g_targetGetCharABCWidthsI_Full = nullptr;
static void* g_targetGetCharABCWidthsI_Gdi  = nullptr;
static void* g_targetGetCharWidth32W_Full   = nullptr;
static void* g_targetGetCharWidth32W_Gdi    = nullptr;
static void* g_targetGetCharABCWidthsW_Full = nullptr;
static void* g_targetGetCharABCWidthsW_Gdi  = nullptr;
static void* g_targetGetTextExtentPoint32W_Full = nullptr;
static void* g_targetGetTextExtentPoint32W_Gdi  = nullptr;
static void* g_targetGetTextExtentExPointW_Full = nullptr;
static void* g_targetGetTextExtentExPointW_Gdi  = nullptr;
static void* g_targetGetGlyphIndicesW_Full      = nullptr;
static void* g_targetGetGlyphIndicesW_Gdi       = nullptr;
static void* g_targetCreateFontIndirectW_Full   = nullptr;
static void* g_targetCreateFontIndirectW_Gdi    = nullptr;
static void* g_targetCreateFontIndirectA_Full   = nullptr;
static void* g_targetCreateFontIndirectA_Gdi    = nullptr;
static void* g_targetCreateFontIndirectExW_Full = nullptr;
static void* g_targetCreateFontIndirectExW_Gdi  = nullptr;
static void* g_targetCreateFontIndirectExA_Full = nullptr;
static void* g_targetCreateFontIndirectExA_Gdi  = nullptr;
static void* g_targetCreateFontW_Full           = nullptr;
static void* g_targetCreateFontW_Gdi            = nullptr;
static void* g_targetCreateFontA_Full           = nullptr;
static void* g_targetCreateFontA_Gdi            = nullptr;
static void* g_targetGetStockObject_Full        = nullptr;
static void* g_targetGetStockObject_Gdi         = nullptr;
static void* g_targetGetTextFaceAliasW_Full     = nullptr;
static void* g_targetGetTextFaceAliasW_Gdi      = nullptr;
static void* g_targetGetTextFaceW_Full          = nullptr;
static void* g_targetGetTextFaceW_Gdi           = nullptr;
static void* g_targetGetTextMetricsW_Full       = nullptr;
static void* g_targetGetTextMetricsW_Gdi        = nullptr;
static void* g_targetDeleteObject_Gdi           = nullptr;
static void* g_targetSystemParametersInfoW      = nullptr;
static void* g_targetSystemParametersInfoA      = nullptr;
static void* g_targetSystemParametersInfoForDpi = nullptr;
static void* g_targetGetSystemMetrics           = nullptr;
static void* g_targetGetThemeSysFont            = nullptr;
static void* g_targetGetThemeFont               = nullptr;
static void* g_targetDrawThemeTextEx            = nullptr;
static void* g_targetDrawThemeText              = nullptr;
static void* g_targetPatBlt_Full                = nullptr;
static void* g_targetPatBlt_Gdi                 = nullptr;
static void* g_targetBitBlt_Full                = nullptr;
static void* g_targetBitBlt_Gdi                 = nullptr;
static void* g_targetDeleteDC_Gdi               = nullptr;
static void* g_targetFillRect                   = nullptr;
static void* g_targetInvertRect                 = nullptr;
static void* g_targetSetCaretPos                = nullptr;
static void* g_targetDispatchMessageW           = nullptr;
static void* g_targetGetKeyState                = nullptr;

static std::mutex           g_conhostLayoutMutex;
static ConhostLayoutTracker g_conhostLayout;
static std::atomic<bool>    g_conhostHasCompactedRows{ false };
static std::atomic<bool>    g_conhostHasEmojiClusters{ false };
static std::atomic<bool>    g_conhostHasActiveClusterOp{ false };
static std::atomic<bool>    g_conhostHasPendingClears{ false };
static std::atomic<int>     g_conhostSyntheticPending[7]{};

static inline void SyncConhostAtomicFlagsLocked() noexcept {
    g_conhostHasCompactedRows.store(g_conhostLayout.HasAnyCompactedRows(), std::memory_order_release);
    g_conhostHasEmojiClusters.store(g_conhostLayout.HasAnyEmojiClusters(), std::memory_order_release);
    g_conhostHasActiveClusterOp.store(g_conhostLayout.HasActiveClusterOp(), std::memory_order_release);
    g_conhostHasPendingClears.store(g_conhostLayout.HasPendingClears(), std::memory_order_release);
}

static inline int TotalConhostSyntheticPending() noexcept {
    int sum = 0;
    for (size_t i = 1u; i < 7u; ++i) {
        const int v = g_conhostSyntheticPending[i].load(std::memory_order_acquire);
        if (v > 0) sum += v;
    }
    return sum;
}

static inline bool TryConsumeConhostSyntheticKey(ConhostEditKey key) noexcept {
    const size_t slot = static_cast<size_t>(key);
    if (slot == 0u || slot >= 7u) return false;
    int cur = g_conhostSyntheticPending[slot].load(std::memory_order_acquire);
    while (cur > 0) {
        if (g_conhostSyntheticPending[slot].compare_exchange_weak(
                cur, cur - 1, std::memory_order_acq_rel, std::memory_order_acquire)) {
            return true;
        }
    }
    return false;
}

static void PostConhostSyntheticKeys(HWND hwnd, ConhostEditKey key, int count) noexcept {
    if (!hwnd || count <= 0 || count > 32) return;
    UINT vk = 0;
    bool extended = false;
    switch (key) {
        case ConhostEditKey::Left:       vk = VK_LEFT;   extended = true;  break;
        case ConhostEditKey::Right:      vk = VK_RIGHT;  extended = true;  break;
        case ConhostEditKey::Back:       vk = VK_BACK;   extended = false; break;
        case ConhostEditKey::Delete:     vk = VK_DELETE; extended = true;  break;
        case ConhostEditKey::ShiftLeft:  vk = VK_LEFT;   extended = true;  break;
        case ConhostEditKey::ShiftRight: vk = VK_RIGHT;  extended = true;  break;
        default: return;
    }
    const size_t slot = static_cast<size_t>(key);
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    const LPARAM lDown = static_cast<LPARAM>(1u | ((scan & 0xFFu) << 16) | (extended ? (1u << 24) : 0u));
    const LPARAM lUp   = static_cast<LPARAM>(1u | ((scan & 0xFFu) << 16) | (extended ? (1u << 24) : 0u) | (1u << 30) | (1u << 31));

    g_conhostSyntheticPending[slot].fetch_add(count, std::memory_order_acq_rel);
    int failed = 0;
    for (int i = 0; i < count; ++i) {
        if (!PostMessageW(hwnd, WM_KEYDOWN, static_cast<WPARAM>(vk), lDown)) {
            ++failed;
        } else {
            PostMessageW(hwnd, WM_KEYUP, static_cast<WPARAM>(vk), lUp);
        }
    }
    if (failed > 0) {
        int cur = g_conhostSyntheticPending[slot].load(std::memory_order_acquire);
        while (cur > 0) {
            const int next = (cur > failed) ? (cur - failed) : 0;
            if (g_conhostSyntheticPending[slot].compare_exchange_weak(
                    cur, next, std::memory_order_acq_rel, std::memory_order_acquire)) {
                break;
            }
        }
    }
}

static inline bool QuickHasConhostEmojiCandidate(const WCHAR* s, int len) noexcept {
    if (!s || len <= 1) return false;
    for (int i = 0; i < len; ++i) {
        const WCHAR w = s[i];
        if (w == 0x200Du || w == 0x20E3u || w == 0xFE0Fu || (w >= 0xD800u && w <= 0xDBFFu)) {
            return true;
        }
    }
    return false;
}

static bool ScanConhostEmojiClusterAt(
    const WCHAR* wStr,
    size_t uLen,
    size_t pos,
    size_t& outEndPos,
    bool& outShouldCompact,
    bool& outIsKeycap,
    bool& outIsRegionalPair) noexcept
{
    outEndPos         = pos;
    outShouldCompact  = false;
    outIsKeycap       = false;
    outIsRegionalPair = false;
    if (!wStr || pos >= uLen) return false;

    EmojiClusterScan scan{};
    if (ScanEmojiClusterUtf16(wStr, uLen, pos, scan) && scan.isMultiCodepoint && scan.endIndex > pos) {
        outEndPos         = scan.endIndex;
        outShouldCompact  = true;
        outIsKeycap       = scan.isKeycap;
        outIsRegionalPair = scan.isRegionalIndicatorPair;
        return true;
    }

    // Decode single codepoint at pos
    uint32_t cp0 = wStr[pos];
    size_t u0 = 1u;
    if (cp0 >= 0xD800u && cp0 <= 0xDBFFu && (pos + 1u) < uLen &&
        wStr[pos + 1u] >= 0xDC00u && wStr[pos + 1u] <= 0xDFFFu) {
        cp0 = 0x10000u + (((cp0 - 0xD800u) << 10) | (wStr[pos + 1u] - 0xDC00u));
        u0 = 2u;
    }

    // Emoji / symbol + U+FE0F (Variation Selector-16, e.g. ❤️, ☀️, ☁️, ✈️, ✨):
    // Takes 2 steps in cmd/powershell/pwsh and 4 cells in PowerShell 5.1!
    if ((pos + u0) < uLen && wStr[pos + u0] == 0xFE0Fu && cp0 >= 0x21u) {
        outEndPos        = pos + u0 + 1u;
        outShouldCompact = true;
        return true;
    }

    // Single-codepoint astral surrogate-pair emoji (e.g. 😀, 🚀, 🔥, 🫶):
    // Takes 2 UTF-16 steps in pwsh 7 PSReadLine (1 step in cmd/powershell -> 0 extra keys).
    if (u0 == 2u && IsEmojiCodepoint(cp0)) {
        outEndPos        = pos + 2u;
        outShouldCompact = false;
        return true;
    }
    return false;
}

static inline bool IsConhostHookProcess() noexcept {
    static std::atomic<int> s_isConhost{ -1 };
    int v = s_isConhost.load(std::memory_order_acquire);
    if (v >= 0) return v != 0;
    const bool res = IsConsoleHostProcessName(GetCurrentProcessNameLower());
    s_isConhost.store(res ? 1 : 0, std::memory_order_release);
    return res;
}

struct ScopedConhostRemapGuard {
    bool prev;
    ScopedConhostRemapGuard() noexcept : prev(GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap)) {
        SetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap, true);
    }
    ~ScopedConhostRemapGuard() noexcept {
        SetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap, prev);
    }
};

// Process-lifetime substituted stock HFONT cache (for GetStockObject(DEFAULT_GUI_FONT/SYSTEM_FONT/ANSI_*_FONT)).
// Retired handles stay alive until UninstallGdiHooks() because Win32 callers treat stock objects as immortal!
struct CachedStockSubFont {
    int          stockId = 0;
    LONG         gen     = -999999;
    std::wstring targetFace;
    HFONT        hFont   = nullptr;
};
static std::mutex g_stockFontCacheMutex;
static std::vector<CachedStockSubFont> g_stockFontCache;
static std::vector<HFONT> g_retiredStockFonts;

// Lock-free DeleteObject protection table for cached stock HFONTs:
// Win32 apps & user32 freely call DeleteObject() on stock font handles (a kernel no-op for true stock objects).
// Keeping active stock HFONTs in an atomic L1-resident array lets Hook_DeleteObject preserve them in ~2ns with zero locks!
static constexpr size_t kProtectedStockHfontSlots = 8u;
static std::atomic<bool>  g_hasProtectedStockHfonts{false};
static std::atomic<bool>  g_hasRetiredStockHfonts{false};
static std::atomic<void*> g_protectedStockHfonts[kProtectedStockHfontSlots]{};

static inline size_t StockIdToProtectedSlot(int stockId) noexcept {
    switch (stockId) {
        case DEFAULT_GUI_FONT:    return 0u;
        case ANSI_VAR_FONT:       return 1u;
        case SYSTEM_FONT:         return 2u;
        case ANSI_FIXED_FONT:     return 3u;
        case SYSTEM_FIXED_FONT:   return 4u;
        case DEVICE_DEFAULT_FONT: return 5u;
        default:                  return kProtectedStockHfontSlots;
    }
}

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
    HFONT    hFont = nullptr;
    wchar_t  realizedFace[LF_FACESIZE]{};
    uint64_t faceKey = 0;
    uint64_t lfHash = 0;
    float    ppem = 0.0f;
    float    ppemX = 0.0f;
    LONG     lfWidth = 0;
    LONG     lfWeight = 0;
    LONG     tmAveCharWidth = 0;
    BYTE     lfItalic = 0;
    BYTE     charset = DEFAULT_CHARSET;
    uint32_t synthFlags = 0;
    uint32_t origGlyphCount = 0;
    uint32_t augGlyphCount = 0;
    bool     hasAugmentedSfnt = false;
    bool     isSymbolCharset = false;
    bool     isRasterFont = false;
    bool     isSaeotSymbolsFace = false;
    bool     isSegoeUiSymbol = false;
    bool     isKbdFallbackFont = false;
    bool     isIconFont = false;
    bool     supported = false;
    LONG     preSubObservedGen = -999999;
    DWORD    preSubObservedTid = 0;
};

struct CachedGdiFaceMeta {
    uint64_t faceKey = 0;
    uint32_t origGlyphCount = 0;
    uint32_t augGlyphCount = 0;
    bool     hasAugmentedSfnt = false;
};

static inline bool IsAppendedAugmentedGlyph(const CachedGdiFontInfo& fi, uint32_t gidx) noexcept {
    return fi.hasAugmentedSfnt && gidx >= fi.origGlyphCount && gidx < fi.augGlyphCount;
}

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
static constexpr uint16_t kDynFbSentinelBase = 0xFE00u;
static constexpr uint16_t kDynFbSentinelMax  = 0xFEFFu;
static constexpr size_t   kDynFbSentinelCap  = 256u;

struct DynFallbackSentinelEntry {
    uint64_t faceKey    = 0;
    uint32_t glyphIndex = 0;
};

static std::mutex g_dynFbSentinelMutex;
static DynFallbackSentinelEntry g_dynFbSentinels[kDynFbSentinelCap]{};
static size_t g_dynFbSentinelNext = 0;

static uint16_t EncodeDynFallbackSentinel(uint64_t faceKey, uint32_t glyphIndex) {
    if (faceKey == 0 || glyphIndex == 0) return 0u;
    std::lock_guard<std::mutex> lock(g_dynFbSentinelMutex);
    for (size_t i = 0; i < kDynFbSentinelCap; ++i) {
        if (g_dynFbSentinels[i].faceKey == faceKey && g_dynFbSentinels[i].glyphIndex == glyphIndex) {
            return static_cast<uint16_t>(kDynFbSentinelBase + i);
        }
    }
    const size_t slot = g_dynFbSentinelNext % kDynFbSentinelCap;
    g_dynFbSentinelNext = (slot + 1u) % kDynFbSentinelCap;
    g_dynFbSentinels[slot] = { faceKey, glyphIndex };
    return static_cast<uint16_t>(kDynFbSentinelBase + slot);
}

static bool DecodeDynFallbackSentinel(uint32_t gidx, uint64_t& outFaceKey, uint32_t& outGlyphIndex) noexcept {
    if (gidx < kDynFbSentinelBase || gidx > kDynFbSentinelMax) return false;
    std::lock_guard<std::mutex> lock(g_dynFbSentinelMutex);
    const auto& e = g_dynFbSentinels[gidx - kDynFbSentinelBase];
    if (e.faceKey == 0 || e.glyphIndex == 0) return false;
    outFaceKey    = e.faceKey;
    outGlyphIndex = e.glyphIndex;
    return true;
}

struct SubHfontPolicyEntry {
    LONG                 gen                = -999999;
    uint64_t             lfHash             = 0;
    BYTE                 origCharSet        = DEFAULT_CHARSET;
    BYTE                 origPitchAndFamily = 0;
    wchar_t              origRequestedFace[LF_FACESIZE]{};
    RuntimeFontSubPolicy policy;
};

static std::mutex g_subHfontPolicyMutex;
static std::unordered_map<HFONT, SubHfontPolicyEntry> g_subHfontPolicies;

static inline uint64_t ComputeSubHfontLfHash(const LOGFONTW& lf) noexcept {
    const size_t faceChars = wcsnlen(lf.lfFaceName, LF_FACESIZE);
    const uint64_t salt =
        (static_cast<uint64_t>(static_cast<uint32_t>(lf.lfHeight))) ^
        (static_cast<uint64_t>(static_cast<uint32_t>(lf.lfWidth)) << 17) ^
        (static_cast<uint64_t>(static_cast<uint32_t>(lf.lfWeight)) << 33) ^
        (static_cast<uint64_t>(lf.lfItalic) << 49) ^
        (static_cast<uint64_t>(lf.lfCharSet) << 56);
    return ComputeFontKeyHash(lf.lfFaceName, faceChars * sizeof(wchar_t), salt);
}

static void RecordSubHfontPolicy(
    HFONT hf,
    LONG gen,
    const wchar_t* origRequestedFace,
    const RuntimeFontSubPolicy& policy,
    BYTE origCharSet = DEFAULT_CHARSET,
    BYTE origPitchAndFamily = 0)
{
    const bool hasOrigFace = (origRequestedFace && origRequestedFace[0] != L'\0');
    const bool hasOrigMeta = (origCharSet != DEFAULT_CHARSET) || ((origPitchAndFamily & 0xF0u) != 0u);
    if (!hf || (!policy.hasPolicy && !hasOrigFace && !hasOrigMeta)) return;
    SubHfontPolicyEntry entry{};
    entry.gen                = gen;
    entry.origCharSet        = origCharSet;
    entry.origPitchAndFamily = origPitchAndFamily;
    entry.policy             = policy;
    LOGFONTW curLf{};
    if (GetObjectW(hf, sizeof(curLf), &curLf) == sizeof(curLf)) {
        entry.lfHash = ComputeSubHfontLfHash(curLf);
    }
    if (hasOrigFace) {
        wcsncpy_s(entry.origRequestedFace, origRequestedFace, _TRUNCATE);
    }
    std::lock_guard<std::mutex> lock(g_subHfontPolicyMutex);
    if (g_subHfontPolicies.size() >= 1024u) {
        // Reclaim destroyed or stale-generation HFONTs first so live dialog/UI fonts retain their
        // GetTextFaceAliasW / GetTextFaceW / GetTextMetricsW original requested metadata!
        for (auto it = g_subHfontPolicies.begin(); it != g_subHfontPolicies.end(); ) {
            if (it->second.gen != gen || GetObjectType(it->first) != OBJ_FONT) {
                it = g_subHfontPolicies.erase(it);
            } else {
                ++it;
            }
        }
        if (g_subHfontPolicies.size() >= 2048u) {
            g_subHfontPolicies.clear();
        }
    }
    g_subHfontPolicies[hf] = std::move(entry);
}

static bool LookupSubHfontOrigFace(HFONT hf, LONG gen, wchar_t outFace[LF_FACESIZE]) {
    if (!hf || !outFace) return false;
    uint64_t expectedHash = 0;
    {
        std::lock_guard<std::mutex> lock(g_subHfontPolicyMutex);
        auto it = g_subHfontPolicies.find(hf);
        if (it == g_subHfontPolicies.end() ||
            it->second.gen != gen ||
            it->second.origRequestedFace[0] == L'\0') {
            return false;
        }
        expectedHash = it->second.lfHash;
        wcsncpy_s(outFace, LF_FACESIZE, it->second.origRequestedFace, _TRUNCATE);
    }
    // Validate HFONT handle has not been recycled into an unrelated font!
    if (expectedHash != 0) {
        LOGFONTW curLf{};
        if (GetObjectW(hf, sizeof(curLf), &curLf) != sizeof(curLf) ||
            ComputeSubHfontLfHash(curLf) != expectedHash) {
            outFace[0] = L'\0';
            return false;
        }
    }
    return outFace[0] != L'\0';
}

static bool LookupSubHfontOrigMeta(HFONT hf, LONG gen, BYTE& outOrigCharSet, BYTE& outOrigPitchAndFamily) {
    outOrigCharSet        = DEFAULT_CHARSET;
    outOrigPitchAndFamily = 0;
    if (!hf) return false;
    uint64_t expectedHash = 0;
    {
        std::lock_guard<std::mutex> lock(g_subHfontPolicyMutex);
        auto it = g_subHfontPolicies.find(hf);
        if (it == g_subHfontPolicies.end() || it->second.gen != gen) {
            return false;
        }
        expectedHash          = it->second.lfHash;
        outOrigCharSet        = it->second.origCharSet;
        outOrigPitchAndFamily = it->second.origPitchAndFamily;
    }
    if (outOrigCharSet == DEFAULT_CHARSET && (outOrigPitchAndFamily & 0xF0u) == 0u) {
        return false;
    }
    if (expectedHash != 0) {
        LOGFONTW curLf{};
        if (GetObjectW(hf, sizeof(curLf), &curLf) != sizeof(curLf) ||
            ComputeSubHfontLfHash(curLf) != expectedHash) {
            outOrigCharSet        = DEFAULT_CHARSET;
            outOrigPitchAndFamily = 0;
            return false;
        }
    }
    return true;
}

static bool LookupGdiFontSubPolicy(HFONT hf, const wchar_t* realizedFace, RuntimeFontSubPolicy& outPolicy) {
    outPolicy = RuntimeFontSubPolicy{};
    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return false;
    const LONG gen = state.GetCurrentGeneration();
    if (!HasActiveRuntimeFontSubstitution(gen)) return false;

    if (hf) {
        std::lock_guard<std::mutex> lock(g_subHfontPolicyMutex);
        auto it = g_subHfontPolicies.find(hf);
        if (it != g_subHfontPolicies.end() && it->second.gen == gen && it->second.policy.hasPolicy) {
            outPolicy = it->second.policy;
            return true;
        }
    }
    if (realizedFace && realizedFace[0] != L'\0') {
        if (LookupRuntimeFontSubPolicyForBaseFamily(realizedFace, gen, outPolicy) &&
            outPolicy.hasPolicy) {
            return true;
        }
    }
    return false;
}

// Short-lived per-thread bypass armed when Uniscribe ScriptShape* returns USP_E_SCRIPT_NOT_IN_FONT
// (0x80040200) on a substituted font whose policy allows system-default fallback: prevents our
// CreateFontIndirectW hook from hijacking ScriptStringAnalyse / LpkDrawTextEx's immediate OS
// fallback font creation (e.g. Segoe UI / Malgun Gothic / Tahoma / Leelawadee UI / Nirmala UI)
// right back into the missing-script replacement font!
// Stored in a fixed TID-keyed ring table (ZERO C++ thread_local / static PE .tls!) with a ~1ns
// lock-free atomic timestamp fast path when idle.
struct UniscribeFallbackBypassSlot {
    DWORD     tid = 0;
    ULONGLONG until = 0;
    int       hits  = 0;
    LONG      gen   = -999999;
};
static constexpr size_t kUniscribeBypassCap = 16;
static std::mutex g_uniscribeBypassMutex;
static UniscribeFallbackBypassSlot g_uniscribeBypassSlots[kUniscribeBypassCap]{};
static size_t g_uniscribeBypassCursor = 0;
static std::atomic<ULONGLONG> g_uniscribeBypassActiveUntil{ 0 };

static void ClearCurrentThreadUniscribeFallbackBypass() noexcept {
    const ULONGLONG now = GetTickCount64();
    if (g_uniscribeBypassActiveUntil.load(std::memory_order_acquire) < now) {
        return;
    }
    const DWORD tid = GetCurrentThreadId();
    std::lock_guard<std::mutex> lock(g_uniscribeBypassMutex);
    for (size_t i = 0; i < kUniscribeBypassCap; ++i) {
        if (g_uniscribeBypassSlots[i].tid == tid) {
            g_uniscribeBypassSlots[i].hits = 0;
        }
    }
}

static void ArmUniscribeFallbackCreateFontBypass(HDC hdc, SCRIPT_CACHE* psc) noexcept {
    try {
        auto& state = GetHookState();
        if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return;
        const LONG gen = state.GetCurrentGeneration();
        if (!HasActiveRuntimeFontSubstitution(gen)) return;

        // Respect explicit fallbackToSystemDefault == false (allow-missing) policies!
        ReentrancyGuard guard;
        HFONT hf = hdc ? static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT)) : nullptr;
        wchar_t realized[LF_FACESIZE]{};
        if (hdc) {
            GetTextFaceW(hdc, LF_FACESIZE, realized);
        }
        RuntimeFontSubPolicy pol{};
        if (LookupGdiFontSubPolicy(hf, realized, pol) && pol.hasPolicy && !pol.fallbackToSystemDefault) {
            return;
        }
        (void)psc;
        const ULONGLONG exp = GetTickCount64() + 25ULL;
        const DWORD tid = GetCurrentThreadId();
        std::lock_guard<std::mutex> lock(g_uniscribeBypassMutex);
        size_t idx = kUniscribeBypassCap;
        for (size_t i = 0; i < kUniscribeBypassCap; ++i) {
            if (g_uniscribeBypassSlots[i].tid == tid) {
                idx = i;
                break;
            }
        }
        if (idx == kUniscribeBypassCap) {
            idx = g_uniscribeBypassCursor++ % kUniscribeBypassCap;
        }
        g_uniscribeBypassSlots[idx] = { tid, exp, 2, gen };
        ULONGLONG prev = g_uniscribeBypassActiveUntil.load(std::memory_order_relaxed);
        if (exp > prev) {
            g_uniscribeBypassActiveUntil.store(exp, std::memory_order_release);
        }
    } catch (...) {}
}

static bool ConsumeUniscribeFallbackCreateFontBypass(LONG gen) noexcept {
    const ULONGLONG now = GetTickCount64();
    if (g_uniscribeBypassActiveUntil.load(std::memory_order_acquire) < now) {
        return false;
    }
    const DWORD tid = GetCurrentThreadId();
    std::lock_guard<std::mutex> lock(g_uniscribeBypassMutex);
    for (size_t i = 0; i < kUniscribeBypassCap; ++i) {
        auto& slot = g_uniscribeBypassSlots[i];
        if (slot.tid == tid && slot.hits > 0) {
            if (gen == slot.gen && now <= slot.until) {
                --slot.hits;
                return true;
            }
            slot.hits = 0;
            return false;
        }
    }
    return false;
}

// ============================================================================
// Per-Thread Pre-Substitution Native-Face Consistency Guard
// When saeot_hook attaches late (e.g. UAC-elevated 32-bit Inno Setup / Delphi /
// MFC / WinForms apps such as Git Setup) or Font Substitution is toggled while
// an app is already open, a UI thread may still hold live pre-substitution
// native HFONTs (e.g. WizardForm's "Tahoma") whose layout metrics (GetTextWidth)
// were already computed before hook install. Substituting only newly derived
// HFONTs on that same thread (e.g. a lazily created underlined "Tahoma" link
// label stacked over a base "Tahoma" label) causes mixed-font UIs and visibly
// split/doubled overlay text! Pinning a face family on a thread while a live
// pre-substitution native HFONT for that family is actively rendered on that
// thread keeps base + derived fonts 100% metric-aligned, while fresh threads
// (early-injected apps, new Explorer/Properties dialogs) and WM_SETTINGCHANGE
// font reloads (which delete old handles) substitute normally!
// ============================================================================
struct PostHookBypassHfontEntry {
    LONG     gen    = -999999;
    uint64_t lfHash = 0;
};

struct PreSubObservedCacheEntry {
    LONG     gen    = -999999;
    uint64_t lfHash = 0;
    DWORD    tid    = 0;
};

struct PreSubNativeFaceEntry {
    HFONT        hFont  = nullptr;
    LONG         gen    = -999999;
    uint64_t     lfHash = 0;
    std::wstring lfFaceLower;
    std::wstring realizedFaceLower;
};

static std::mutex g_preSubNativeMutex;
static std::unordered_map<HFONT, PostHookBypassHfontEntry> g_postHookBypassHfonts;
static std::unordered_map<HFONT, PreSubObservedCacheEntry> g_preSubObservedCache;
static std::unordered_map<DWORD, std::vector<PreSubNativeFaceEntry>> g_preSubNativeByThread;
static std::atomic<size_t> g_preSubNativeCount{ 0 };

static std::wstring ToLowerFaceW(const wchar_t* s) {
    if (!s || !s[0]) return {};
    const size_t len = wcsnlen(s, LF_FACESIZE);
    std::wstring out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(static_cast<wchar_t>(std::towlower(s[i])));
    }
    return out;
}

static bool AreWinLogicalFaceAliasesMatch(const std::wstring& aLower, const std::wstring& bLower) {
    if (aLower.empty() || bLower.empty()) return false;
    if (aLower == bLower) return true;
    auto isShellDlg2Group = [](const std::wstring& s) noexcept {
        return s == L"ms shell dlg 2" || s == L"tahoma";
    };
    auto isShellDlg1Group = [](const std::wstring& s) noexcept {
        return s == L"ms shell dlg" || s == L"ms sans serif" || s == L"microsoft sans serif";
    };
    if ((isShellDlg2Group(aLower) && isShellDlg2Group(bLower)) ||
        (isShellDlg1Group(aLower) && isShellDlg1Group(bLower))) {
        return true;
    }
    return AreSameFontFamilyByAlias(aLower, bLower);
}

static void RecordPostHookBypassHfont(HFONT hf, LONG gen) {
    if (!hf) return;
    LOGFONTW curLf{};
    uint64_t lfHash = 0;
    if (GetObjectW(hf, sizeof(curLf), &curLf) == sizeof(curLf)) {
        lfHash = ComputeSubHfontLfHash(curLf);
    }
    std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
    if (g_postHookBypassHfonts.size() >= 512u) {
        for (auto it = g_postHookBypassHfonts.begin(); it != g_postHookBypassHfonts.end(); ) {
            if (it->second.gen != gen || GetObjectType(it->first) != OBJ_FONT) {
                it = g_postHookBypassHfonts.erase(it);
            } else {
                ++it;
            }
        }
        if (g_postHookBypassHfonts.size() >= 1024u) {
            g_postHookBypassHfonts.clear();
        }
    }
    g_postHookBypassHfonts[hf] = { gen, lfHash };
}

static bool IsPostHookCreatedHfontAtGen(HFONT hf, LONG gen, uint64_t lfHash) {
    if (!hf) return false;
    {
        std::lock_guard<std::mutex> lock(g_subHfontPolicyMutex);
        auto it = g_subHfontPolicies.find(hf);
        if (it != g_subHfontPolicies.end() && it->second.gen == gen &&
            (it->second.lfHash == 0 || it->second.lfHash == lfHash)) {
            return true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
        auto it = g_postHookBypassHfonts.find(hf);
        if (it != g_postHookBypassHfonts.end() && it->second.gen == gen &&
            (it->second.lfHash == 0 || it->second.lfHash == lfHash)) {
            return true;
        }
    }
    return false;
}

static void RecomputePreSubNativeCountLocked() noexcept {
    size_t total = 0;
    for (const auto& kv : g_preSubNativeByThread) {
        total += kv.second.size();
    }
    g_preSubNativeCount.store(total, std::memory_order_release);
}

static void ObservePreSubNativeHfont(
    HFONT hFont,
    const LOGFONTW& lf,
    const wchar_t* realizedFace,
    bool isRasterOrIconOrSymbol,
    LONG gen)
{
    if (!hFont || isRasterOrIconOrSymbol) return;
    if (lf.lfFaceName[0] == L'\0' || lf.lfFaceName[0] == L'@') return;
    if (lf.lfCharSet == SYMBOL_CHARSET || lf.lfCharSet == OEM_CHARSET) return;
    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return;
    if (!HasActiveRuntimeFontSubstitution(gen)) return;

    const uint64_t lfHash = ComputeSubHfontLfHash(lf);
    const DWORD tid = GetCurrentThreadId();
    {
        std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
        auto cit = g_preSubObservedCache.find(hFont);
        if (cit != g_preSubObservedCache.end() &&
            cit->second.gen == gen &&
            cit->second.lfHash == lfHash &&
            cit->second.tid == tid) {
            return;
        }
        if (g_preSubObservedCache.size() >= 512u) {
            g_preSubObservedCache.clear();
        }
        g_preSubObservedCache[hFont] = { gen, lfHash, tid };
    }

    if (IsPostHookCreatedHfontAtGen(hFont, gen, lfHash)) {
        return;
    }

    const wchar_t* effFace = (realizedFace && realizedFace[0] != L'\0') ? realizedFace : lf.lfFaceName;
    if (effFace[0] == L'@') return;

    std::wstring wouldTarget;
    bool wouldSub = ResolveRuntimeFontSubstitution(lf.lfFaceName, lf.lfPitchAndFamily, gen, wouldTarget);
    if (!wouldSub && _wcsicmp(effFace, lf.lfFaceName) != 0) {
        wouldSub = ResolveRuntimeFontSubstitution(effFace, lf.lfPitchAndFamily, gen, wouldTarget);
    }
    if (!wouldSub || wouldTarget.empty()) {
        return;
    }

    std::wstring lfLower  = ToLowerFaceW(lf.lfFaceName);
    std::wstring effLower = ToLowerFaceW(effFace);
    std::wstring tgtLower = ToLowerFaceW(wouldTarget.c_str());
    if (AreWinLogicalFaceAliasesMatch(effLower, tgtLower) ||
        AreWinLogicalFaceAliasesMatch(lfLower, tgtLower)) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
    if (g_preSubNativeByThread.size() >= 64u &&
        g_preSubNativeByThread.find(tid) == g_preSubNativeByThread.end()) {
        for (auto it = g_preSubNativeByThread.begin(); it != g_preSubNativeByThread.end(); ) {
            auto& v = it->second;
            v.erase(std::remove_if(v.begin(), v.end(), [&](const PreSubNativeFaceEntry& e) {
                return e.gen != gen || GetObjectType(e.hFont) != OBJ_FONT;
            }), v.end());
            if (v.empty()) {
                it = g_preSubNativeByThread.erase(it);
            } else {
                ++it;
            }
        }
        if (g_preSubNativeByThread.size() >= 64u) {
            RecomputePreSubNativeCountLocked();
            return;
        }
    }

    auto& vec = g_preSubNativeByThread[tid];
    vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const PreSubNativeFaceEntry& e) {
        return e.gen != gen || GetObjectType(e.hFont) != OBJ_FONT;
    }), vec.end());

    for (auto& e : vec) {
        if (e.hFont == hFont && e.lfHash == lfHash && e.gen == gen) {
            RecomputePreSubNativeCountLocked();
            return;
        }
    }

    if (vec.size() >= 16u) {
        vec.erase(vec.begin());
    }
    vec.push_back(PreSubNativeFaceEntry{
        hFont, gen, lfHash, std::move(lfLower), std::move(effLower)
    });
    RecomputePreSubNativeCountLocked();
}

static void ObserveHdcPreSubNativeFont(HDC hdc, LONG gen) {
    if (!hdc) return;
    HFONT hFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    if (!hFont) return;

    LOGFONTW lf{};
    if (GetObjectW(hFont, sizeof(lf), &lf) != sizeof(lf)) return;
    if (lf.lfFaceName[0] == L'\0' || lf.lfFaceName[0] == L'@') return;
    if (lf.lfCharSet == SYMBOL_CHARSET || lf.lfCharSet == OEM_CHARSET) return;

    const uint64_t lfHash = ComputeSubHfontLfHash(lf);
    const DWORD tid = GetCurrentThreadId();
    {
        std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
        auto cit = g_preSubObservedCache.find(hFont);
        if (cit != g_preSubObservedCache.end() &&
            cit->second.gen == gen &&
            cit->second.lfHash == lfHash &&
            cit->second.tid == tid) {
            return;
        }
    }

    TEXTMETRICW tm{};
    if (!GetTextMetricsW(hdc, &tm)) return;
    const bool isRasterFont =
        ((tm.tmPitchAndFamily & TMPF_TRUETYPE) == 0 && (tm.tmPitchAndFamily & TMPF_VECTOR) == 0);
    if (isRasterFont || tm.tmCharSet == SYMBOL_CHARSET) return;

    wchar_t realizedFace[LF_FACESIZE]{};
    const wchar_t* effFace = lf.lfFaceName;
    if (GetTextFaceW(hdc, LF_FACESIZE, realizedFace) > 0 && realizedFace[0] != L'\0') {
        effFace = realizedFace;
    }
    ObservePreSubNativeHfont(hFont, lf, effFace, false, gen);
}

static bool IsFacePinnedByLivePreSubHfontOnThread(DWORD tid, const wchar_t* requestedFace, LONG gen) {
    if (g_preSubNativeCount.load(std::memory_order_acquire) == 0u) return false;
    if (!requestedFace || requestedFace[0] == L'\0') return false;

    std::wstring reqLower = ToLowerFaceW(requestedFace);
    if (reqLower.empty()) return false;

    std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
    auto it = g_preSubNativeByThread.find(tid);
    if (it == g_preSubNativeByThread.end()) return false;

    auto& vec = it->second;
    bool pruned = false;
    bool matched = false;
    for (auto vit = vec.begin(); vit != vec.end(); ) {
        bool alive = (vit->gen == gen && GetObjectType(vit->hFont) == OBJ_FONT);
        if (alive) {
            LOGFONTW curLf{};
            if (GetObjectW(vit->hFont, sizeof(curLf), &curLf) != sizeof(curLf) ||
                ComputeSubHfontLfHash(curLf) != vit->lfHash) {
                alive = false;
            }
        }
        if (!alive) {
            vit = vec.erase(vit);
            pruned = true;
            continue;
        }
        if (!matched &&
            (AreWinLogicalFaceAliasesMatch(reqLower, vit->lfFaceLower) ||
             AreWinLogicalFaceAliasesMatch(reqLower, vit->realizedFaceLower))) {
            matched = true;
        }
        ++vit;
    }
    if (vec.empty()) {
        g_preSubNativeByThread.erase(it);
        pruned = true;
    }
    if (pruned) {
        RecomputePreSubNativeCountLocked();
    }
    return matched;
}

static void ClearPreSubNativeTrackingState() {
    std::lock_guard<std::mutex> lock(g_preSubNativeMutex);
    g_postHookBypassHfonts.clear();
    g_preSubObservedCache.clear();
    g_preSubNativeByThread.clear();
    g_preSubNativeCount.store(0u, std::memory_order_release);
}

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

static INIT_ONCE g_sentinelCodecOnce = INIT_ONCE_STATIC_INIT;
static SaeotSentinelCodec* g_sentinelCodecPtr = nullptr;

static BOOL CALLBACK InitSaeotSentinelCodecOnce(PINIT_ONCE, PVOID, PVOID*) {
    g_sentinelCodecPtr = new SaeotSentinelCodec();
    return TRUE;
}

static const SaeotSentinelCodec& GetSaeotSentinelCodec() {
    InitOnceExecuteOnce(&g_sentinelCodecOnce, InitSaeotSentinelCodecOnce, nullptr, nullptr);
    return *g_sentinelCodecPtr;
}

static inline bool IsSaeotSentinelGlyph(uint32_t gidx) noexcept {
    return gidx >= kSaeotSentinelBase && gidx <= kDynFbSentinelMax;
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
static std::unordered_map<uint64_t, CachedGdiFaceMeta> g_gdiFaceKeyByMeta;
static std::unordered_map<SCRIPT_CACHE, CachedScriptFontMeta> g_scriptCacheFontMeta;

// ============================================================================
// GDI In-Memory SFNT Symbol Augmentation Cache (P4V / P4Merge / Qt 5 & Qt 6
// QWindowsFontEngine GDI + QWindowsFontDatabaseFT + HarfBuzz + Pure-GDI Apps)
// Because GDI CreateFontW always resolves system fonts to stock C:\Windows\Fonts
// (never HKCU per-user shadows), Qt's HarfBuzz / QWindowsFontEngine::getSfntTableData
// and QWindowsFontDatabaseFT read raw SFNT tables via GetFontData(). Serving a
// consistent, bounded, per-face symbol-augmented TrueType/Variable/TTC buffer
// from BOTH GetFontData() and ResolveGdiFont() makes Apple Logo, Apple Keyboard,
// Nintendo Buttons, and Linux Tux render natively across every Qt/GDI font engine
// without touching C:\Windows\Fonts or HKLM\FontLink!
// ============================================================================
struct SfntTableSlice {
    uint32_t offset = 0;
    uint32_t length = 0;
};

struct AugmentedGdiSfnt {
    std::vector<uint8_t> bytes;
    std::unordered_map<uint32_t, SfntTableSlice> tables; // big-endian SFNT tag -> slice in bytes
    int32_t  matchedFaceIndex = 0;
    uint32_t faceOffset       = 0;
    uint32_t origGlyphCount   = 0;
    uint32_t augGlyphCount    = 0;
    bool     isTtc            = false;
};

struct CachedAugSfntHfont {
    uint64_t lfHash   = 0;
    LONG     lfWeight = 0;
    BYTE     lfItalic = 0;
    std::shared_ptr<const AugmentedGdiSfnt> sfnt;
};

struct CachedAugSfntMeta {
    uint64_t lastUse = 0;
    std::shared_ptr<const AugmentedGdiSfnt> sfnt;
};

static constexpr size_t kMaxAugSfntEntries   = 16;
static constexpr size_t kMaxAugSfntTotalBytes = 48u * 1024u * 1024u;

static std::mutex g_gdiAugSfntMutex;
static std::unordered_map<HFONT, CachedAugSfntHfont> g_gdiAugSfntByHfont;
static std::unordered_map<uint64_t, CachedAugSfntMeta> g_gdiAugSfntByMeta;
static size_t   g_gdiAugSfntTotalBytes = 0;
static uint64_t g_gdiAugSfntUseSerial  = 0;
static std::atomic<bool> g_anyAugmentedGdiSfntCreated{false};

static inline uint16_t GdiReadBE16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

static inline uint32_t GdiReadBE32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

static inline uint32_t GdiSwapTagToBE(DWORD leTag) noexcept {
    return ((leTag & 0x000000FFu) << 24) |
           ((leTag & 0x0000FF00u) << 8)  |
           ((leTag & 0x00FF0000u) >> 8)  |
           ((leTag & 0xFF000000u) >> 24);
}

static inline constexpr uint32_t GdiTagBE(char a, char b, char c, char d) noexcept {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8)  |
           static_cast<uint32_t>(static_cast<uint8_t>(d));
}

static inline bool IsGdiProcessEligibleForSymbolAugment() noexcept {
    return !IsCurrentProcessWpfRuntime() &&
           !IsCurrentProcessGeckoBrowser() &&
           !IsCurrentProcessOfficeClickToRun() &&
           !IsCurrentProcessSandboxed();
}

static bool IsGdiFaceEligibleForSymbolAugment(
    const wchar_t* faceName,
    bool isSymbolCharset,
    bool isIconFont,
    bool isSaeotSymbolsFace,
    bool isSegoeUiSymbol,
    bool isRasterFont) noexcept
{
    if (!IsGdiProcessEligibleForSymbolAugment()) return false;
    if (isRasterFont || isSymbolCharset || isIconFont || isSaeotSymbolsFace || isSegoeUiSymbol) return false;
    if (!faceName || faceName[0] == L'\0' || faceName[0] == L'@') return false;

    std::wstring low(faceName);
    for (wchar_t& ch : low) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    static constexpr const wchar_t* kExcludedSubstrings[] = {
        L"emoji", L"icon", L"mdl2", L"fontawesome", L"font awesome",
        L"codicon", L"icomoon", L"nerd font", L"powerline", L"dingbat",
        L"wingding", L"webding", L"barcode", L"marlett", L"material symbols",
        L"saeot symbols", L"segoe ui symbol", L"segoe boot", L"msofp_"
    };
    for (const wchar_t* sub : kExcludedSubstrings) {
        if (low.find(sub) != std::wstring::npos) {
            return false;
        }
    }
    return true;
}

static bool ParseSfntDirectoryAt(
    const uint8_t* data,
    size_t size,
    size_t faceOff,
    std::unordered_map<uint32_t, SfntTableSlice>& outTables,
    uint32_t& outNumGlyphs)
{
    outTables.clear();
    outNumGlyphs = 0u;
    if (!data || faceOff + 12u > size) return false;
    const uint32_t sfntVer = GdiReadBE32(data + faceOff);
    if (sfntVer != 0x00010000u && sfntVer != GdiTagBE('t', 'r', 'u', 'e')) return false;
    const uint16_t numTables = GdiReadBE16(data + faceOff + 4u);
    if (numTables == 0u || numTables > 256u) return false;
    if (faceOff + 12u + static_cast<size_t>(numTables) * 16u > size) return false;

    outTables.reserve(numTables * 2u);
    for (uint16_t i = 0; i < numTables; ++i) {
        const uint8_t* rec = data + faceOff + 12u + static_cast<size_t>(i) * 16u;
        const uint32_t tag = GdiReadBE32(rec);
        const uint32_t off = GdiReadBE32(rec + 8u);
        const uint32_t len = GdiReadBE32(rec + 12u);
        if (static_cast<uint64_t>(off) + static_cast<uint64_t>(len) > size) return false;
        outTables[tag] = { off, len };
        if (tag == GdiTagBE('m', 'a', 'x', 'p') && len >= 6u) {
            outNumGlyphs = GdiReadBE16(data + off + 4u);
        }
    }
    return outNumGlyphs > 0u;
}

static int ScoreSfntNameTableForFace(
    const uint8_t* nameData,
    size_t nameLen,
    const std::wstring& targetLower)
{
    if (!nameData || nameLen < 6u || targetLower.empty()) return 0;
    const uint16_t count  = GdiReadBE16(nameData + 2u);
    const uint16_t strOff = GdiReadBE16(nameData + 4u);
    if (strOff >= nameLen) return 0;
    const size_t maxRecs = std::min<size_t>(count, (nameLen - 6u) / 12u);

    int best = 0;
    std::wstring decoded;
    for (size_t i = 0; i < maxRecs; ++i) {
        const uint8_t* r = nameData + 6u + i * 12u;
        const uint16_t platId = GdiReadBE16(r + 0u);
        const uint16_t encId  = GdiReadBE16(r + 2u);
        const uint16_t nameId = GdiReadBE16(r + 6u);
        const uint16_t len    = GdiReadBE16(r + 8u);
        const uint16_t off    = GdiReadBE16(r + 10u);
        if (platId != 3u || (encId != 1u && encId != 10u)) continue;
        if (nameId != 1u && nameId != 4u && nameId != 16u) continue;
        if (len < 2u || (len & 1u) != 0u) continue;
        if (static_cast<size_t>(strOff) + static_cast<size_t>(off) + static_cast<size_t>(len) > nameLen) continue;

        const size_t wlen = len / 2u;
        decoded.resize(wlen);
        const uint8_t* s = nameData + strOff + off;
        for (size_t k = 0; k < wlen; ++k) {
            decoded[k] = static_cast<wchar_t>(std::towlower(static_cast<wchar_t>(GdiReadBE16(s + k * 2u))));
        }
        if (decoded == targetLower) {
            best = std::max(best, 500);
        } else if (decoded.find(targetLower) != std::wstring::npos || targetLower.find(decoded) != std::wstring::npos) {
            best = std::max(best, 100);
        }
    }
    return best;
}

static bool MatchRawSfntSubFaceIndex(
    const uint8_t* data,
    size_t size,
    const uint8_t* gdiHead54,
    bool hasGdiHead,
    const wchar_t* effectiveFaceName,
    bool wantBold,
    bool wantItalic,
    bool& outIsTtc,
    int32_t& outFaceIndex,
    uint32_t& outOrigGlyphCount)
{
    outIsTtc = false;
    outFaceIndex = 0;
    outOrigGlyphCount = 0u;
    if (!data || size < 16u) return false;

    const uint32_t magic = GdiReadBE32(data);
    if (magic != GdiTagBE('t', 't', 'c', 'f')) {
        std::unordered_map<uint32_t, SfntTableSlice> tbls;
        return ParseSfntDirectoryAt(data, size, 0u, tbls, outOrigGlyphCount);
    }

    outIsTtc = true;
    const uint32_t numFonts = GdiReadBE32(data + 8u);
    if (numFonts == 0u || numFonts > 64u) return false;
    if (12u + static_cast<size_t>(numFonts) * 4u > size) return false;

    std::wstring targetLower = effectiveFaceName ? std::wstring(effectiveFaceName) : std::wstring{};
    for (wchar_t& ch : targetLower) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }

    int bestScore = -1;
    int32_t bestIdx = -1;
    uint32_t bestNumGlyphs = 0u;

    for (uint32_t fi = 0; fi < numFonts; ++fi) {
        const uint32_t fo = GdiReadBE32(data + 12u + static_cast<size_t>(fi) * 4u);
        std::unordered_map<uint32_t, SfntTableSlice> tbls;
        uint32_t ng = 0u;
        if (!ParseSfntDirectoryAt(data, size, fo, tbls, ng)) continue;

        int score = 0;
        auto itHead = tbls.find(GdiTagBE('h', 'e', 'a', 'd'));
        if (itHead != tbls.end() && itHead->second.length >= 54u) {
            const uint8_t* h = data + itHead->second.offset;
            if (hasGdiHead && gdiHead54 && std::memcmp(h, gdiHead54, 54u) == 0) {
                score += 1000;
            }
            const uint16_t macStyle = GdiReadBE16(h + 44u);
            if (((macStyle & 1u) != 0u) == wantBold)   score += 20;
            if (((macStyle & 2u) != 0u) == wantItalic) score += 10;
        }
        auto itName = tbls.find(GdiTagBE('n', 'a', 'm', 'e'));
        if (itName != tbls.end() && itName->second.length >= 6u) {
            score += ScoreSfntNameTableForFace(data + itName->second.offset, itName->second.length, targetLower);
        }
        if (score > bestScore) {
            bestScore = score;
            bestIdx = static_cast<int32_t>(fi);
            bestNumGlyphs = ng;
        }
    }

    if (bestIdx < 0 || bestNumGlyphs == 0u) return false;
    outFaceIndex = bestIdx;
    outOrigGlyphCount = bestNumGlyphs;
    return true;
}

static inline FnGetFontData GetNativeGetFontDataFn() noexcept {
    return g_origGetFontData_Full ? g_origGetFontData_Full
         : (g_origGetFontData_Gdi ? g_origGetFontData_Gdi : &GetFontData);
}

static void EvictAugmentedSfntMetaIfNeededLocked() {
    while (g_gdiAugSfntByMeta.size() > 256u) {
        // Drop oldest negative entries first
        auto negVictim = g_gdiAugSfntByMeta.end();
        uint64_t oldestNeg = UINT64_MAX;
        for (auto it = g_gdiAugSfntByMeta.begin(); it != g_gdiAugSfntByMeta.end(); ++it) {
            if (!it->second.sfnt && it->second.lastUse < oldestNeg) {
                oldestNeg = it->second.lastUse;
                negVictim = it;
            }
        }
        if (negVictim != g_gdiAugSfntByMeta.end()) {
            g_gdiAugSfntByMeta.erase(negVictim);
        } else {
            break;
        }
    }

    auto countPositive = [&]() -> size_t {
        size_t n = 0;
        for (const auto& kv : g_gdiAugSfntByMeta) {
            if (kv.second.sfnt) ++n;
        }
        return n;
    };

    while (countPositive() > kMaxAugSfntEntries || g_gdiAugSfntTotalBytes > kMaxAugSfntTotalBytes) {
        auto victim = g_gdiAugSfntByMeta.end();
        uint64_t oldest = UINT64_MAX;
        for (auto it = g_gdiAugSfntByMeta.begin(); it != g_gdiAugSfntByMeta.end(); ++it) {
            if (it->second.sfnt && it->second.lastUse < oldest) {
                oldest = it->second.lastUse;
                victim = it;
            }
        }
        if (victim == g_gdiAugSfntByMeta.end()) break;
        const size_t sz = victim->second.sfnt->bytes.size();
        g_gdiAugSfntTotalBytes = (g_gdiAugSfntTotalBytes >= sz) ? (g_gdiAugSfntTotalBytes - sz) : 0u;
        g_gdiAugSfntByMeta.erase(victim);
    }
}

static std::shared_ptr<const AugmentedGdiSfnt> ResolveOrBuildAugmentedGdiSfnt(
    HDC hdc,
    FnGetFontData origGetFontData)
{
    if (!hdc || !origGetFontData || !IsGdiProcessEligibleForSymbolAugment()) return nullptr;

    HFONT hFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    if (!hFont) return nullptr;

    TEXTMETRICW tm{};
    if (!GetTextMetricsW(hdc, &tm)) return nullptr;
    if ((tm.tmPitchAndFamily & TMPF_TRUETYPE) == 0) return nullptr;

    LOGFONTW lf{};
    if (GetObjectW(hFont, sizeof(LOGFONTW), &lf) != sizeof(LOGFONTW)) return nullptr;
    if (lf.lfFaceName[0] == L'@') return nullptr;

    const bool isSymbolCharset = (lf.lfCharSet == SYMBOL_CHARSET || tm.tmCharSet == SYMBOL_CHARSET);
    if (isSymbolCharset) return nullptr;

    const uint64_t lfHash = ComputeFontKeyHash(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE) * sizeof(wchar_t),
        static_cast<uint64_t>(lf.lfWeight) ^ (static_cast<uint64_t>(lf.lfItalic) << 32) ^
        (static_cast<uint64_t>(lf.lfCharSet) << 40) ^ (static_cast<uint64_t>(lf.lfPitchAndFamily) << 48));

    {
        std::lock_guard<std::mutex> lock(g_gdiAugSfntMutex);
        auto hit = g_gdiAugSfntByHfont.find(hFont);
        if (hit != g_gdiAugSfntByHfont.end() &&
            hit->second.lfHash == lfHash &&
            hit->second.lfWeight == lf.lfWeight &&
            hit->second.lfItalic == lf.lfItalic) {
            return hit->second.sfnt;
        }
    }

    wchar_t realizedFace[LF_FACESIZE]{};
    const wchar_t* effectiveFaceName = lf.lfFaceName;
    if (GetTextFaceW(hdc, LF_FACESIZE, realizedFace) > 0 && realizedFace[0] != L'\0') {
        if (realizedFace[0] == L'@') return nullptr;
        effectiveFaceName = realizedFace;
    }

    const bool isSaeotSym = (_wcsicmp(effectiveFaceName, kSaeotSymbolsFamilyName) == 0);
    const bool isSegUiSym = (_wcsicmp(effectiveFaceName, L"Segoe UI Symbol") == 0);
    const bool isIconFont =
        (_wcsicmp(effectiveFaceName, L"Segoe Fluent Icons") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Segoe MDL2 Assets") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Segoe Boot Semilight") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Hololens MDL2 Assets") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Marlett") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Webdings") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Wingdings") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Wingdings 2") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Wingdings 3") == 0) ||
        (_wcsicmp(effectiveFaceName, L"Symbol") == 0) ||
        (_wcsnicmp(effectiveFaceName, L"msofp_", 6) == 0);

    if (!IsGdiFaceEligibleForSymbolAugment(effectiveFaceName, isSymbolCharset, isIconFont, isSaeotSym, isSegUiSym, false)) {
        std::lock_guard<std::mutex> lock(g_gdiAugSfntMutex);
        if (g_gdiAugSfntByHfont.size() > 512u) g_gdiAugSfntByHfont.clear();
        g_gdiAugSfntByHfont[hFont] = { lfHash, lf.lfWeight, lf.lfItalic, nullptr };
        return nullptr;
    }

    constexpr DWORD kTagHead = 0x64616568u;
    uint8_t gdiHead[54]{};
    const bool hasGdiHead = (origGetFontData(hdc, kTagHead, 0, gdiHead, sizeof(gdiHead)) == sizeof(gdiHead));
    const bool wantBold   = (lf.lfWeight >= FW_SEMIBOLD);
    const bool wantItalic = (lf.lfItalic != 0);
    const LONG effWeight  = (tm.tmWeight > 0) ? tm.tmWeight : lf.lfWeight;

    uint64_t metaSalt = ComputeFontKeyHash(effectiveFaceName, wcslen(effectiveFaceName) * sizeof(wchar_t),
        (wantBold ? 1ULL : 0ULL) | (wantItalic ? 2ULL : 0ULL) | (static_cast<uint64_t>(effWeight) << 16));
    if (hasGdiHead) {
        metaSalt = ComputeFontKeyHash(gdiHead, sizeof(gdiHead), metaSalt);
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiAugSfntMutex);
        auto mit = g_gdiAugSfntByMeta.find(metaSalt);
        if (mit != g_gdiAugSfntByMeta.end()) {
            mit->second.lastUse = ++g_gdiAugSfntUseSerial;
            if (g_gdiAugSfntByHfont.size() > 512u) g_gdiAugSfntByHfont.clear();
            g_gdiAugSfntByHfont[hFont] = { lfHash, lf.lfWeight, lf.lfItalic, mit->second.sfnt };
            return mit->second.sfnt;
        }
    }

    // Slow path (once per unique physical font in the process): extract raw SFNT & augment missing Saeot Symbols
    constexpr DWORD kTagTtcf = 0x66637474u;
    DWORD tableTag = kTagTtcf;
    DWORD byteSize = origGetFontData(hdc, tableTag, 0, nullptr, 0);
    if (byteSize == GDI_ERROR || byteSize < 16u) {
        tableTag = 0u;
        byteSize = origGetFontData(hdc, 0u, 0u, nullptr, 0u);
    }

    std::shared_ptr<const AugmentedGdiSfnt> built;
    if (byteSize != GDI_ERROR && byteSize >= 128u && byteSize <= 64u * 1024u * 1024u) {
        std::vector<uint8_t> buf(byteSize);
        if (origGetFontData(hdc, tableTag, 0u, buf.data(), byteSize) == byteSize) {
            bool isTtc = false;
            int32_t matchedFaceIdx = 0;
            uint32_t origNumGlyphs = 0u;
            if (MatchRawSfntSubFaceIndex(buf.data(), buf.size(), gdiHead, hasGdiHead,
                                         effectiveFaceName, wantBold, wantItalic,
                                         isTtc, matchedFaceIdx, origNumGlyphs)) {
                uint32_t addedCps = 0u;
                if (AugmentTrueTypeBufferWithSaeotSymbols(buf, &addedCps) && addedCps > 0u) {
                    auto aug = std::make_shared<AugmentedGdiSfnt>();
                    aug->isTtc            = isTtc;
                    aug->matchedFaceIndex = matchedFaceIdx;
                    aug->origGlyphCount   = origNumGlyphs;

                    bool parsedOk = false;
                    if (isTtc) {
                        if (buf.size() >= 12u + (static_cast<size_t>(matchedFaceIdx) + 1u) * 4u &&
                            GdiReadBE32(buf.data()) == GdiTagBE('t', 't', 'c', 'f')) {
                            aug->faceOffset = GdiReadBE32(buf.data() + 12u + static_cast<size_t>(matchedFaceIdx) * 4u);
                            parsedOk = (aug->faceOffset < buf.size()) &&
                                ParseSfntDirectoryAt(buf.data(), buf.size(), aug->faceOffset, aug->tables, aug->augGlyphCount);
                        }
                    } else {
                        aug->faceOffset = 0u;
                        parsedOk = ParseSfntDirectoryAt(buf.data(), buf.size(), 0u, aug->tables, aug->augGlyphCount);
                    }

                    if (parsedOk &&
                        aug->augGlyphCount > aug->origGlyphCount &&
                        aug->augGlyphCount < kSaeotSentinelBase) {
                        aug->bytes = std::move(buf);
                        built = std::move(aug);
                        g_anyAugmentedGdiSfntCreated.store(true, std::memory_order_release);
                    }
                }
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiAugSfntMutex);
        auto existing = g_gdiAugSfntByMeta.find(metaSalt);
        if (existing != g_gdiAugSfntByMeta.end()) {
            existing->second.lastUse = ++g_gdiAugSfntUseSerial;
            built = existing->second.sfnt;
        } else {
            if (built) {
                g_gdiAugSfntTotalBytes += built->bytes.size();
            }
            g_gdiAugSfntByMeta[metaSalt] = { ++g_gdiAugSfntUseSerial, built };
            EvictAugmentedSfntMetaIfNeededLocked();
        }
        if (g_gdiAugSfntByHfont.size() > 512u) g_gdiAugSfntByHfont.clear();
        g_gdiAugSfntByHfont[hFont] = { lfHash, lf.lfWeight, lf.lfItalic, built };
    }
    return built;
}

static bool LookupCachedGdiAugRange(HDC hdc, uint32_t& outOrigCount, uint32_t& outAugCount) noexcept {
    if (!hdc || !g_anyAugmentedGdiSfntCreated.load(std::memory_order_relaxed)) return false;
    HFONT hFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    if (!hFont) return false;
    {
        std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
        auto it = g_gdiFontCache.find(hFont);
        if (it != g_gdiFontCache.end() && it->second.hasAugmentedSfnt) {
            outOrigCount = it->second.origGlyphCount;
            outAugCount  = it->second.augGlyphCount;
            return true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(g_gdiAugSfntMutex);
        auto it = g_gdiAugSfntByHfont.find(hFont);
        if (it != g_gdiAugSfntByHfont.end() && it->second.sfnt) {
            outOrigCount = it->second.sfnt->origGlyphCount;
            outAugCount  = it->second.sfnt->augGlyphCount;
            return true;
        }
    }
    return false;
}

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
        bool cacheHit = false;
        bool needPreSubObserve = false;
        LONG curGen = -999999;
        {
            std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
            auto it = g_gdiFontCache.find(hFont);
            if (it != g_gdiFontCache.end() &&
                it->second.lfHash == lfHash &&
                it->second.lfWidth == lf.lfWidth &&
                it->second.lfWeight == lf.lfWeight &&
                it->second.tmAveCharWidth == outTm.tmAveCharWidth &&
                it->second.lfItalic == lf.lfItalic &&
                it->second.isRasterFont == isRasterFont &&
                std::fabs(it->second.ppem - ppem) < 0.01f) {
                if (!it->second.supported || it->second.isRasterFont || GetGlobalEngine().HasFace(it->second.faceKey)) {
                    if (it->second.supported && !it->second.isRasterFont &&
                        !it->second.isSymbolCharset && !it->second.isIconFont) {
                        curGen = GetHookState().GetCurrentGeneration();
                        const DWORD curTid = GetCurrentThreadId();
                        if (it->second.preSubObservedGen != curGen || it->second.preSubObservedTid != curTid) {
                            it->second.preSubObservedGen = curGen;
                            it->second.preSubObservedTid = curTid;
                            needPreSubObserve = true;
                        }
                    }
                    outInfo = it->second;
                    cacheHit = true;
                }
            }
        }
        if (cacheHit) {
            if (needPreSubObserve) {
                ObservePreSubNativeHfont(hFont, lf, outInfo.realizedFace, false, curGen);
            }
            return outInfo.supported;
        }
    }

    CachedGdiFontInfo info{};
    info.hFont = hFont;
    info.ppem = ppem;
    info.ppemX = ppem;
    info.lfHash = lfHash;
    info.lfWidth = lf.lfWidth;
    info.lfWeight = lf.lfWeight;
    info.tmAveCharWidth = outTm.tmAveCharWidth;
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
    wcsncpy_s(info.realizedFace, effectiveFaceName, _TRUNCATE);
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
        (_wcsicmp(effectiveFaceName, L"Symbol") == 0) ||
        (_wcsnicmp(effectiveFaceName, L"msofp_", 6) == 0);

    {
        const LONG curGen = GetHookState().GetCurrentGeneration();
        const DWORD curTid = GetCurrentThreadId();
        if (!info.isSymbolCharset && !info.isIconFont) {
            ObservePreSubNativeHfont(hFont, lf, effectiveFaceName, false, curGen);
        }
        info.preSubObservedGen = curGen;
        info.preSubObservedTid = curTid;
    }

    // Read GDI's exact 54-byte 'head' table (~200ns, zero alloc) so TTC sub-faces (Gulim/Dotum/Batang)
    // and transient Uniscribe fallback HFONTs (e.g. Segoe UI Emoji 12.9MB / Malgun Gothic 11MB in conhost.exe)
    // match 100% deterministically without re-copying multi-megabyte font binaries!
    FnGetFontData nativeGetFontData = GetNativeGetFontDataFn();
    constexpr DWORD kTagHead = 0x64616568u; // 'head' in little-endian GDI tag format
    uint8_t gdiHead[54]{};
    const bool hasGdiHead = (nativeGetFontData(hdc, kTagHead, 0, gdiHead, sizeof(gdiHead)) == sizeof(gdiHead));

    const LONG effWeight = (outTm.tmWeight > 0) ? outTm.tmWeight : lf.lfWeight;
    // Choose the most specific face name hint for OpenType Variable Font fvar named-instance matching
    // (e.g. "Bahnschrift Condensed", "Bahnschrift SemiCondensed", "Segoe UI Variable Display").
    const wchar_t* varFaceHint = effectiveFaceName;
    const size_t effFaceLen = wcslen(effectiveFaceName);
    const size_t lfFaceLen  = wcsnlen(lf.lfFaceName, LF_FACESIZE);
    if (lfFaceLen > effFaceLen && effFaceLen > 0 && _wcsnicmp(lf.lfFaceName, effectiveFaceName, effFaceLen) == 0) {
        varFaceHint = lf.lfFaceName;
    }

    uint64_t metaSalt = ComputeFontKeyHash(varFaceHint, wcslen(varFaceHint) * sizeof(wchar_t),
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
        if (mit != g_gdiFaceKeyByMeta.end() && engine.HasFace(mit->second.faceKey)) {
            resolvedFaceKey       = mit->second.faceKey;
            info.origGlyphCount   = mit->second.origGlyphCount;
            info.augGlyphCount    = mit->second.augGlyphCount;
            info.hasAugmentedSfnt = mit->second.hasAugmentedSfnt;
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

    // Fast path 3: Symbol-augmented SFNT shared with Hook_GetFontData so Qt 5/6 (P4V/P4Merge)
    // QWindowsFontEngine GDI + HarfBuzz and ExtTextOutW/GetGlyphOutlineW share 100% identical GIDs!
    if (resolvedFaceKey == 0 &&
        IsGdiFaceEligibleForSymbolAugment(effectiveFaceName, info.isSymbolCharset, info.isIconFont,
                                          info.isSaeotSymbolsFace, info.isSegoeUiSymbol, false)) {
        if (auto aug = ResolveOrBuildAugmentedGdiSfnt(hdc, nativeGetFontData)) {
            uint64_t faceKey = ComputeFontKeyHash(aug->bytes.data(), aug->bytes.size(), metaSalt ^ 0x5AE07A06ULL);
            if (engine.RegisterOrGetFaceFromMemory(
                    faceKey, aug->bytes.data(), aug->bytes.size(), aug->matchedFaceIndex,
                    effectiveFaceName, wantBold, wantItalic, nullptr)) {
                engine.ApplyVariableFontAxesForGdi(faceKey, varFaceHint, effWeight, ppem);
                resolvedFaceKey       = faceKey;
                info.origGlyphCount   = aug->origGlyphCount;
                info.augGlyphCount    = aug->augGlyphCount;
                info.hasAugmentedSfnt = true;
            }
        }
    }

    // Slow path: Extract raw font file binary from GDI. Try 'ttcf' (0x66637474) first for TrueType Collections (.ttc).
    if (resolvedFaceKey == 0) {
        constexpr DWORD kTagTtcf = 0x66637474u;
        DWORD tableTag = kTagTtcf;
        DWORD byteSize = nativeGetFontData(hdc, tableTag, 0, nullptr, 0);
        if (byteSize == GDI_ERROR || byteSize < 16) {
            tableTag = 0;
            byteSize = nativeGetFontData(hdc, 0, 0, nullptr, 0);
        }

        if (byteSize != GDI_ERROR && byteSize >= 16 && byteSize <= 64 * 1024 * 1024) {
            std::vector<uint8_t> fontBytes(byteSize);
            if (nativeGetFontData(hdc, tableTag, 0, fontBytes.data(), byteSize) == byteSize) {
                uint64_t faceKey = ComputeFontKeyHash(fontBytes.data(), fontBytes.size(), metaSalt);
                int32_t faceIdx = (tableTag == kTagTtcf) ? -1 : 0;
                if (engine.RegisterOrGetFaceFromMemory(
                        faceKey, fontBytes.data(), fontBytes.size(), faceIdx,
                        effectiveFaceName, wantBold, wantItalic,
                        hasGdiHead ? gdiHead : nullptr)) {
                    // Apply OpenType Variable Font named instance axes (wdth/wght/opsz — e.g. Bahnschrift
                    // Condensed/SemiCondensed, Segoe UI Variable, Noto Sans KR Medium). Fast O(1) no-op on static fonts!
                    engine.ApplyVariableFontAxesForGdi(faceKey, varFaceHint, effWeight, ppem);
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
        // Ground-truth horizontal aspect calibration against live Windows GDI advances:
        // Never estimate horizontal scaling solely from lfWidth / OS/2.xAvgCharWidth (which diverges
        // wildly on CJK fonts like Noto Sans KR 0.944em, positive cell lfHeight, and Variable Fonts)!
        const bool needAspectCheck = (lf.lfWidth != 0) || engine.IsVariableFont(resolvedFaceKey);
        if (needAspectCheck && !info.isSymbolCharset) {
            static constexpr uint32_t kAsciiSamples[] = { 'H', 'O', 'M', 'n', 'a', 'g', '0', '8' };
            static constexpr uint32_t kCjkSamples[]   = { 0xAC00u, 0xB098u, 0x4E2Du, 0x65E5u, 0x3042u };

            const bool isSynthBold = (wantBold && outTm.tmWeight < FW_SEMIBOLD);
            const int boldPad = (outTm.tmOverhang > 0) ? static_cast<int>(outTm.tmOverhang) : (isSynthBold ? 1 : 0);

            auto measureGdiToFtRatio = [&](const uint32_t* cps, size_t cnt, float& outRatio, size_t& outMatched) -> bool {
                float ftAdvs[8]{};
                if (!engine.MeasureFaceNaturalAdvances(resolvedFaceKey, ppem, cps, cnt, ftAdvs)) {
                    return false;
                }
                float sumGdi = 0.0f;
                float sumFt  = 0.0f;
                size_t matched = 0;
                for (size_t k = 0; k < cnt; ++k) {
                    if (ftAdvs[k] <= 0.5f) continue;
                    INT gdiW = 0;
                    if (GetCharWidth32W(hdc, cps[k], cps[k], &gdiW) && gdiW > 0) {
                        const float adjGdi = static_cast<float>(std::max<int>(1, gdiW - boldPad));
                        sumGdi += adjGdi;
                        sumFt  += ftAdvs[k];
                        ++matched;
                    }
                }
                outMatched = matched;
                if (matched >= 2u && sumFt > 2.0f) {
                    outRatio = sumGdi / sumFt;
                    return true;
                }
                return false;
            };

            float ratio = 1.0f;
            size_t matched = 0;
            bool measured = measureGdiToFtRatio(kAsciiSamples, std::size(kAsciiSamples), ratio, matched);
            if (!measured || matched < 3u) {
                float cjkRatio = 1.0f;
                size_t cjkMatched = 0;
                if (measureGdiToFtRatio(kCjkSamples, std::size(kCjkSamples), cjkRatio, cjkMatched) && cjkMatched > matched) {
                    ratio = cjkRatio;
                    measured = true;
                }
            }
            if (!measured && lf.lfWidth != 0) {
                float natAvg = engine.GetFaceNaturalAvgWidthPixels(resolvedFaceKey, ppem);
                ratio = (natAvg > 0.5f) ? (static_cast<float>(std::abs(lf.lfWidth)) / natAvg) : 1.0f;
                measured = true;
            }
            if (measured) {
                if (std::fabs(ratio - 1.0f) <= 0.035f) {
                    info.ppemX = ppem;
                } else if (ratio >= 0.35f && ratio <= 2.75f) {
                    info.ppemX = ppem * ratio;
                } else if (lf.lfWidth != 0) {
                    aspectOk = false;
                }
            }
        } else if (lf.lfWidth != 0) {
            float natAvg = engine.GetFaceNaturalAvgWidthPixels(resolvedFaceKey, ppem);
            float ratio = (natAvg > 0.5f) ? (static_cast<float>(std::abs(lf.lfWidth)) / natAvg) : 1.0f;
            if (std::fabs(ratio - 1.0f) <= 0.035f) {
                info.ppemX = ppem;
            } else if (ratio >= 0.35f && ratio <= 2.75f) {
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
            g_gdiFaceKeyByMeta[metaSalt] = {
                resolvedFaceKey, info.origGlyphCount, info.augGlyphCount, info.hasAugmentedSfnt
            };
        }
    }

    outInfo = info;
    return outInfo.supported;
}

// Dynamic DPI awareness / monitor-DPI helpers for native physical-DPI rendering on
// DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED window DCs (zero new static DLL imports).
static void ResolveGdiDpiApisOnce() noexcept {
    if (g_gdiDpiApisResolved.exchange(true, std::memory_order_acq_rel)) return;
    if (HMODULE hUser = GetModuleHandleW(L"user32.dll")) {
        g_pGdiGetWindowDpiCtx  = reinterpret_cast<FnGdiGetWindowDpiCtx>(GetProcAddress(hUser, "GetWindowDpiAwarenessContext"));
        g_pGdiGetThreadDpiCtx  = reinterpret_cast<FnGdiGetThreadDpiCtx>(GetProcAddress(hUser, "GetThreadDpiAwarenessContext"));
        g_pGdiSetThreadDpiCtx  = reinterpret_cast<FnGdiSetThreadDpiCtx>(GetProcAddress(hUser, "SetThreadDpiAwarenessContext"));
        g_pGdiAreDpiCtxEqual   = reinterpret_cast<FnGdiAreDpiCtxEqual>(GetProcAddress(hUser, "AreDpiAwarenessContextsEqual"));
    }
    HMODULE hShcore = GetModuleHandleW(L"shcore.dll");
    if (!hShcore) hShcore = LoadLibraryW(L"shcore.dll");
    if (hShcore) {
        g_pGdiGetDpiForMonitor = reinterpret_cast<FnGdiGetDpiForMonitor>(GetProcAddress(hShcore, "GetDpiForMonitor"));
    }
}

static bool HasDisallowedGdiScalingRuntimeLoaded() noexcept {
    for (const wchar_t* mod : kGdiScalingDisallowedModules) {
        if (GetModuleHandleW(mod) != nullptr) {
            return true;
        }
    }
    return false;
}

static bool HasDialogDisallowedGdiScalingRuntimeLoaded() noexcept {
    for (const wchar_t* mod : kDialogGdiScalingDisallowedModules) {
        if (GetModuleHandleW(mod) != nullptr) {
            return true;
        }
    }
    return false;
}

static bool IsCurrentProcessShellLegacyDialogHost() noexcept {
    static std::atomic<int> s_isShellHost{ -1 };
    int v = s_isShellHost.load(std::memory_order_acquire);
    if (v >= 0) return v != 0;
    const bool res = IsWindowsShellLegacyDialogHost(GetCurrentProcessNameLower());
    s_isShellHost.store(res ? 1 : 0, std::memory_order_release);
    return res;
}

static bool HasDisallowedGdiScalingSiblingFiles() noexcept {
    wchar_t exePath[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(nullptr, exePath, _countof(exePath));
    if (len == 0 || len >= _countof(exePath)) return false;
    std::wstring dir(exePath, len);
    size_t sl = dir.find_last_of(L"\\/");
    if (sl == std::wstring::npos) return false;
    dir.resize(sl + 1);
    for (const wchar_t* sib : kGdiScalingDisallowedSiblingFiles) {
        if (GetFileAttributesW((dir + sib).c_str()) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }
    return false;
}

static bool IsCurrentProcessDisallowedForGdiScaling() noexcept {
    static std::atomic<int> s_staticCached{ -1 };
    int st = s_staticCached.load(std::memory_order_acquire);
    if (st < 0) {
        const std::wstring proc = GetCurrentProcessNameLower();
        if (proc == L"saeot_tests.exe") {
            st = 0;
        } else {
            const bool staticBlocked =
                IsGdiScalingDisallowedProcessName(proc) ||
                IsCurrentProcessOfficeClickToRun() ||
                IsConsoleHostProcessName(proc) ||
                IsMandatoryExcludedProcess(proc) ||
                (proc.size() >= 6 && proc.compare(0, 6, L"saeot_") == 0) ||
                HasDisallowedGdiScalingSiblingFiles();
            st = staticBlocked ? 1 : 0;
        }
        s_staticCached.store(st, std::memory_order_release);
    }
    if (st != 0) return true;
    return IsCurrentProcessSafeFontOnlyUi() ||
           IsCurrentProcessSkiaChromiumRuntime() ||
           IsCurrentProcessCigChromiumBrowser() ||
           IsCurrentProcessGeckoBrowser() ||
           IsCurrentProcessWpfRuntime();
}

// Always-on detector: returns the true physical monitor DPI (> 96) if and only if `hdc` is a
// real window DC (`OBJ_DC`) belonging to a window running in `DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED`.
// Returns 96 for memory DCs (`OBJ_MEMDC`), normal DPI-aware windows, and 100% displays.
static uint32_t QueryGdiScalingMonitorDpi(HDC hdc, DWORD objType) noexcept {
    if (objType != OBJ_DC || !hdc) return 96u;
    if (!g_pGdiGetWindowDpiCtx || !g_pGdiAreDpiCtxEqual || !g_pGdiGetDpiForMonitor) return 96u;

    HWND hwnd = WindowFromDC(hdc);
    if (!hwnd) return 96u;

    DPI_AWARENESS_CONTEXT winCtx = g_pGdiGetWindowDpiCtx(hwnd);
    DPI_AWARENESS_CONTEXT gdiScaledCtx = reinterpret_cast<DPI_AWARENESS_CONTEXT>(-5); // DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED
    if (!winCtx || !g_pGdiAreDpiCtxEqual(winCtx, gdiScaledCtx)) {
        return 96u;
    }

    // Temporarily query MonitorFromWindow + GetDpiForMonitor under PMv2 so Windows returns
    // the true physical monitor DPI rather than the virtualized 96 DPI reported to UNAWARE threads.
    DPI_AWARENESS_CONTEXT prevCtx = nullptr;
    if (g_pGdiSetThreadDpiCtx) {
        prevCtx = g_pGdiSetThreadDpiCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4)); // PER_MONITOR_AWARE_V2
    }
    UINT dpiX = 96u, dpiY = 96u;
    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (hMon) {
        if (FAILED(g_pGdiGetDpiForMonitor(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &dpiX, &dpiY))) {
            dpiX = 96u;
        }
    }
    if (prevCtx && g_pGdiSetThreadDpiCtx) {
        g_pGdiSetThreadDpiCtx(prevCtx);
    }
    return (dpiX > 96u && dpiX <= 576u) ? static_cast<uint32_t>(dpiX) : 96u;
}

static bool IsDialogTemplateChildStyleSafe(LPCDLGTEMPLATEW lpTemplate) noexcept {
    if (!lpTemplate) return false;
    __try {
        const auto* words = reinterpret_cast<const uint16_t*>(lpTemplate);
        DWORD style = 0;
        if (words[0] == 1u && words[1] == 0xFFFFu) {
            // DLGTEMPLATEEX: dlgVer(2) + signature(2) + helpID(4) + exStyle(4) + style(4) => offset 12
            style = *reinterpret_cast<const DWORD*>(reinterpret_cast<const uint8_t*>(lpTemplate) + 12);
        } else {
            style = lpTemplate->style;
        }
        return (style & WS_CHILD) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool IsDialogResourceChildStyleW(HINSTANCE hInst, LPCWSTR lpTemplateName) noexcept {
    if (!lpTemplateName) return false;
    const DWORD savedErr = GetLastError();
    bool isChild = false;
    HRSRC hRes = FindResourceW(hInst, lpTemplateName, MAKEINTRESOURCEW(5) /*RT_DIALOG*/);
    if (hRes) {
        HGLOBAL hMem = LoadResource(hInst, hRes);
        if (hMem) {
            const void* ptr = LockResource(hMem);
            if (ptr) {
                isChild = IsDialogTemplateChildStyleSafe(reinterpret_cast<LPCDLGTEMPLATEW>(ptr));
            }
        }
    }
    SetLastError(savedErr);
    return isChild;
}

static bool IsDialogResourceChildStyleA(HINSTANCE hInst, LPCSTR lpTemplateName) noexcept {
    if (!lpTemplateName) return false;
    const DWORD savedErr = GetLastError();
    bool isChild = false;
    HRSRC hRes = FindResourceA(hInst, lpTemplateName, MAKEINTRESOURCEA(5) /*RT_DIALOG*/);
    if (hRes) {
        HGLOBAL hMem = LoadResource(hInst, hRes);
        if (hMem) {
            const void* ptr = LockResource(hMem);
            if (ptr) {
                isChild = IsDialogTemplateChildStyleSafe(reinterpret_cast<LPCDLGTEMPLATEW>(ptr));
            }
        }
    }
    SetLastError(savedErr);
    return isChild;
}

// Fast ~5ns RAII guard promoting top-level windows, Win32 #32770 dialogs (e.g. fontext.dll
// "Installing Fonts" in explorer.exe / dllhost.exe), and MessageBoxes created on a
// DPI_AWARENESS_CONTEXT_UNAWARE (-1) thread to DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED (-5).
// Preserves TEB->LastErrorValue across entry & exit and leaves PMv2/SystemAware threads untouched!
struct ScopedPerWindowGdiScalingGuard {
    DPI_AWARENESS_CONTEXT prevCtx = nullptr;
    DWORD savedEntryErr = 0;

    explicit ScopedPerWindowGdiScalingGuard(bool eligible, bool isDialogOrMsgBox) noexcept
        : savedEntryErr(GetLastError())
    {
        if (!eligible || !g_pGdiGetThreadDpiCtx || !g_pGdiSetThreadDpiCtx || !g_pGdiAreDpiCtxEqual) {
            return;
        }
        DPI_AWARENESS_CONTEXT curCtx = g_pGdiGetThreadDpiCtx();
        if (!curCtx || !g_pGdiAreDpiCtxEqual(curCtx, reinterpret_cast<DPI_AWARENESS_CONTEXT>(-1))) {
            return;
        }
        auto& state = GetHookState();
        if (!state.IsGdiActive() ||
            (state.shared.IsValid() && !state.shared.IsAutoGdiScalingEnabled())) {
            return;
        }
        if (!IsCurrentProcessShellLegacyDialogHost()) {
            if (IsCurrentProcessDisallowedForGdiScaling()) return;
            if (isDialogOrMsgBox) {
                if (HasDialogDisallowedGdiScalingRuntimeLoaded()) return;
            } else {
                if (HasDisallowedGdiScalingRuntimeLoaded()) return;
            }
        }
        prevCtx = g_pGdiSetThreadDpiCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-5));
        SetLastError(savedEntryErr);
    }

    ~ScopedPerWindowGdiScalingGuard() noexcept {
        if (prevCtx && g_pGdiSetThreadDpiCtx) {
            const DWORD callErr = GetLastError();
            g_pGdiSetThreadDpiCtx(prevCtx);
            SetLastError(callErr);
        }
    }

    ScopedPerWindowGdiScalingGuard(const ScopedPerWindowGdiScalingGuard&) = delete;
    ScopedPerWindowGdiScalingGuard& operator=(const ScopedPerWindowGdiScalingGuard&) = delete;
};

static bool IsDialogClassNameW(LPCWSTR lpClassName) noexcept {
    if (!lpClassName) return false;
    if (IS_INTRESOURCE(lpClassName)) {
        return reinterpret_cast<ULONG_PTR>(lpClassName) == 32770u;
    }
    return wcscmp(lpClassName, L"#32770") == 0;
}

static bool IsDialogClassNameA(LPCSTR lpClassName) noexcept {
    if (!lpClassName) return false;
    if (IS_INTRESOURCE(lpClassName)) {
        return reinterpret_cast<ULONG_PTR>(lpClassName) == 32770u;
    }
    return strcmp(lpClassName, "#32770") == 0;
}

static HWND WINAPI Hook_CreateWindowExW(
    DWORD dwExStyle, LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle,
    int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam)
{
    if (IsHookProcessTerminating()) {
        return g_origCreateWindowExW
            ? g_origCreateWindowExW(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam)
            : nullptr;
    }
    const bool isDlg = IsDialogClassNameW(lpClassName);
    const bool eligible = (hWndParent != HWND_MESSAGE) &&
                          IsEligibleTopLevelWindowStyleForGdiScaling(dwStyle, isDlg);
    ScopedPerWindowGdiScalingGuard guard(eligible, isDlg);
    return g_origCreateWindowExW
        ? g_origCreateWindowExW(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam)
        : nullptr;
}

static HWND WINAPI Hook_CreateWindowExA(
    DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
    int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam)
{
    if (IsHookProcessTerminating()) {
        return g_origCreateWindowExA
            ? g_origCreateWindowExA(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam)
            : nullptr;
    }
    const bool isDlg = IsDialogClassNameA(lpClassName);
    const bool eligible = (hWndParent != HWND_MESSAGE) &&
                          IsEligibleTopLevelWindowStyleForGdiScaling(dwStyle, isDlg);
    ScopedPerWindowGdiScalingGuard guard(eligible, isDlg);
    return g_origCreateWindowExA
        ? g_origCreateWindowExA(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam)
        : nullptr;
}

static HWND WINAPI Hook_CreateDialogParamW(
    HINSTANCE hInstance, LPCWSTR lpTemplateName, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origCreateDialogParamW
            ? g_origCreateDialogParamW(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
            : nullptr;
    }
    const bool eligible = !IsDialogResourceChildStyleW(hInstance, lpTemplateName);
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origCreateDialogParamW
        ? g_origCreateDialogParamW(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
        : nullptr;
}

static HWND WINAPI Hook_CreateDialogParamA(
    HINSTANCE hInstance, LPCSTR lpTemplateName, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origCreateDialogParamA
            ? g_origCreateDialogParamA(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
            : nullptr;
    }
    const bool eligible = !IsDialogResourceChildStyleA(hInstance, lpTemplateName);
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origCreateDialogParamA
        ? g_origCreateDialogParamA(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
        : nullptr;
}

static HWND WINAPI Hook_CreateDialogIndirectParamW(
    HINSTANCE hInstance, LPCDLGTEMPLATEW lpTemplate, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origCreateDialogIndirectParamW
            ? g_origCreateDialogIndirectParamW(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
            : nullptr;
    }
    const bool eligible = !IsDialogTemplateChildStyleSafe(lpTemplate);
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origCreateDialogIndirectParamW
        ? g_origCreateDialogIndirectParamW(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
        : nullptr;
}

static HWND WINAPI Hook_CreateDialogIndirectParamA(
    HINSTANCE hInstance, LPCDLGTEMPLATEA lpTemplate, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origCreateDialogIndirectParamA
            ? g_origCreateDialogIndirectParamA(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
            : nullptr;
    }
    const bool eligible = !IsDialogTemplateChildStyleSafe(reinterpret_cast<LPCDLGTEMPLATEW>(lpTemplate));
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origCreateDialogIndirectParamA
        ? g_origCreateDialogIndirectParamA(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
        : nullptr;
}

static INT_PTR WINAPI Hook_DialogBoxParamW(
    HINSTANCE hInstance, LPCWSTR lpTemplateName, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origDialogBoxParamW
            ? g_origDialogBoxParamW(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
            : -1;
    }
    const bool eligible = !IsDialogResourceChildStyleW(hInstance, lpTemplateName);
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origDialogBoxParamW
        ? g_origDialogBoxParamW(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
        : -1;
}

static INT_PTR WINAPI Hook_DialogBoxParamA(
    HINSTANCE hInstance, LPCSTR lpTemplateName, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origDialogBoxParamA
            ? g_origDialogBoxParamA(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
            : -1;
    }
    const bool eligible = !IsDialogResourceChildStyleA(hInstance, lpTemplateName);
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origDialogBoxParamA
        ? g_origDialogBoxParamA(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam)
        : -1;
}

static INT_PTR WINAPI Hook_DialogBoxIndirectParamW(
    HINSTANCE hInstance, LPCDLGTEMPLATEW lpTemplate, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origDialogBoxIndirectParamW
            ? g_origDialogBoxIndirectParamW(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
            : -1;
    }
    const bool eligible = !IsDialogTemplateChildStyleSafe(lpTemplate);
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origDialogBoxIndirectParamW
        ? g_origDialogBoxIndirectParamW(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
        : -1;
}

static INT_PTR WINAPI Hook_DialogBoxIndirectParamA(
    HINSTANCE hInstance, LPCDLGTEMPLATEA lpTemplate, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam)
{
    if (IsHookProcessTerminating()) {
        return g_origDialogBoxIndirectParamA
            ? g_origDialogBoxIndirectParamA(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
            : -1;
    }
    const bool eligible = !IsDialogTemplateChildStyleSafe(reinterpret_cast<LPCDLGTEMPLATEW>(lpTemplate));
    ScopedPerWindowGdiScalingGuard guard(eligible, true);
    return g_origDialogBoxIndirectParamA
        ? g_origDialogBoxIndirectParamA(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam)
        : -1;
}

static int WINAPI Hook_MessageBoxW(HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType) {
    if (IsHookProcessTerminating()) {
        return g_origMessageBoxW ? g_origMessageBoxW(hWnd, lpText, lpCaption, uType) : 0;
    }
    ScopedPerWindowGdiScalingGuard guard(true, true);
    return g_origMessageBoxW ? g_origMessageBoxW(hWnd, lpText, lpCaption, uType) : 0;
}

static int WINAPI Hook_MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    if (IsHookProcessTerminating()) {
        return g_origMessageBoxA ? g_origMessageBoxA(hWnd, lpText, lpCaption, uType) : 0;
    }
    ScopedPerWindowGdiScalingGuard guard(true, true);
    return g_origMessageBoxA ? g_origMessageBoxA(hWnd, lpText, lpCaption, uType) : 0;
}

static int WINAPI Hook_MessageBoxExW(HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType, WORD wLanguageId) {
    if (IsHookProcessTerminating()) {
        return g_origMessageBoxExW ? g_origMessageBoxExW(hWnd, lpText, lpCaption, uType, wLanguageId) : 0;
    }
    ScopedPerWindowGdiScalingGuard guard(true, true);
    return g_origMessageBoxExW ? g_origMessageBoxExW(hWnd, lpText, lpCaption, uType, wLanguageId) : 0;
}

static int WINAPI Hook_MessageBoxExA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType, WORD wLanguageId) {
    if (IsHookProcessTerminating()) {
        return g_origMessageBoxExA ? g_origMessageBoxExA(hWnd, lpText, lpCaption, uType, wLanguageId) : 0;
    }
    ScopedPerWindowGdiScalingGuard guard(true, true);
    return g_origMessageBoxExA ? g_origMessageBoxExA(hWnd, lpText, lpCaption, uType, wLanguageId) : 0;
}

static int WINAPI Hook_MessageBoxIndirectW(const MSGBOXPARAMSW* lpmbp) {
    if (IsHookProcessTerminating()) {
        return g_origMessageBoxIndirectW ? g_origMessageBoxIndirectW(lpmbp) : 0;
    }
    ScopedPerWindowGdiScalingGuard guard(true, true);
    return g_origMessageBoxIndirectW ? g_origMessageBoxIndirectW(lpmbp) : 0;
}

static int WINAPI Hook_MessageBoxIndirectA(const MSGBOXPARAMSA* lpmbp) {
    if (IsHookProcessTerminating()) {
        return g_origMessageBoxIndirectA ? g_origMessageBoxIndirectA(lpmbp) : 0;
    }
    ScopedPerWindowGdiScalingGuard guard(true, true);
    return g_origMessageBoxIndirectA ? g_origMessageBoxIndirectA(lpmbp) : 0;
}

// Resolves the best face + glyph index for an upgraded Saeot Symbol codepoint in GDI/Uniscribe:
// Prefers the host font's own augmented symbol glyph (already 1-cell monospace-fitted and centered
// when the host font is monospaced!) before falling back to standalone proportional "Saeot Symbols".
static bool ResolveUpgradedSaeotSymbolFaceAndGlyph(
    MacOSFreeTypeEngine& engine,
    const CachedGdiFontInfo& fontInfo,
    uint32_t cp,
    uint64_t& symFaceCache,
    uint64_t& outFace,
    uint32_t& outGidx) noexcept
{
    outFace = 0u;
    outGidx = 0u;
    if (fontInfo.hasAugmentedSfnt && !fontInfo.isSegoeUiSymbol && !fontInfo.isKbdFallbackFont &&
        !fontInfo.isIconFont && !fontInfo.isSaeotSymbolsFace && fontInfo.faceKey != 0u) {
        const uint32_t hostGidx = engine.GetGlyphIndex(fontInfo.faceKey, cp);
        if (hostGidx != 0u && hostGidx >= fontInfo.origGlyphCount && hostGidx < fontInfo.augGlyphCount) {
            outFace = fontInfo.faceKey;
            outGidx = hostGidx;
            return true;
        }
    }
    if (symFaceCache == 0u) {
        symFaceCache = engine.EnsureSaeotSymbolsFallbackFace();
    }
    if (symFaceCache != 0u) {
        const uint32_t symGidx = engine.GetGlyphIndex(symFaceCache, cp);
        if (symGidx != 0u) {
            outFace = symFaceCache;
            outGidx = symGidx;
            return true;
        }
    }
    return false;
}

// When a non-augmented (e.g. OTF/CFF) monospace host font falls back to standalone "Saeot Symbols"
// in GDI/Uniscribe, computes the isotropic scale factor (and host 1-cell pixel advance) needed so
// the symbol fits cleanly within 1 monospace cell.
static float ComputeGdiMonospaceSymbolFitScale(
    MacOSFreeTypeEngine& engine,
    const CachedGdiFontInfo& fontInfo,
    float effPpemX,
    float effPpemY,
    uint64_t symFace,
    uint32_t symGidx,
    float* outMonoCellPx = nullptr) noexcept
{
    if (outMonoCellPx) *outMonoCellPx = 0.0f;
    if (fontInfo.faceKey == 0u || fontInfo.isRasterFont || fontInfo.isIconFont ||
        fontInfo.isSaeotSymbolsFace || symFace == 0u || symFace == fontInfo.faceKey ||
        symGidx == 0u || effPpemX < 2.0f || effPpemY < 2.0f) {
        return 1.0f;
    }

    static constexpr uint32_t kSamples[6] = { 'A', 'M', 'W', 'i', 'l', '0' };
    int cnt = 0;
    int32_t minAdv = INT32_MAX;
    int32_t maxAdv = 0;
    int64_t sumAdv = 0;
    for (uint32_t cp : kSamples) {
        const uint32_t g = engine.GetGlyphIndex(fontInfo.faceKey, cp);
        if (g == 0u) continue;
        auto cg = engine.RasterizeGlyph(fontInfo.faceKey, g, effPpemX, effPpemY, 0.0f, kSynthNone, false);
        if (!cg || cg->advanceX26_6 <= 0) continue;
        minAdv = std::min(minAdv, cg->advanceX26_6);
        maxAdv = std::max(maxAdv, cg->advanceX26_6);
        sumAdv += cg->advanceX26_6;
        ++cnt;
    }
    if (cnt < 5 || (maxAdv - minAdv) > 64) {
        return 1.0f;
    }
    const float monoCellPx = (static_cast<float>(sumAdv) / static_cast<float>(cnt)) / 64.0f;
    if (outMonoCellPx) *outMonoCellPx = monoCellPx;

    auto symCg = engine.RasterizeGlyph(symFace, symGidx, effPpemX, effPpemY, 0.0f, kSynthNone, false);
    if (!symCg || symCg->advanceX26_6 <= 0) {
        return 1.0f;
    }
    const float symAdvPx = static_cast<float>(symCg->advanceX26_6) / 64.0f;
    return ComputeMonospaceSymbolFallbackScale(monoCellPx / effPpemX, symAdvPx / effPpemX);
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
    const GOFFSET* pGoffset,
    const INT* lpOrigAdv = nullptr);

// ============================================================================
// GDI/Uniscribe NFD -> NFC Glyph-Run Ring Cache (for 1px micro-dotted marker)
// ============================================================================
struct NfdGdiGlyphRunEntry {
    HFONT                hFont = nullptr;
    std::vector<WORD>    glyphs;
    std::vector<uint8_t> isNfd;
};

static constexpr size_t    kNfdGdiRingCap = 256u;
static std::atomic<bool>   g_anyGdiNfdRunRecorded{ false };
static std::mutex          g_gdiNfdRingMutex;
static NfdGdiGlyphRunEntry g_gdiNfdRing[kNfdGdiRingCap];
static size_t              g_gdiNfdRingHead = 0u;

static void RecordGdiNfdGlyphRun(
    HFONT hFont,
    const WORD* glyphs,
    int count,
    const std::vector<uint8_t>& isNfd)
{
    if (!glyphs || count <= 0 || count > 4096 || isNfd.size() != static_cast<size_t>(count)) return;
    bool anyNfd = false;
    for (uint8_t v : isNfd) {
        if (v != 0u) { anyNfd = true; break; }
    }
    if (!anyNfd) return;
    std::lock_guard<std::mutex> lock(g_gdiNfdRingMutex);
    auto& slot = g_gdiNfdRing[g_gdiNfdRingHead];
    slot.hFont = hFont;
    slot.glyphs.assign(glyphs, glyphs + count);
    slot.isNfd = isNfd;
    g_gdiNfdRingHead = (g_gdiNfdRingHead + 1u) % kNfdGdiRingCap;
    g_anyGdiNfdRunRecorded.store(true, std::memory_order_release);
}

static bool LookupGdiNfdGlyphRun(
    HFONT hFont,
    const WORD* glyphs,
    UINT count,
    std::vector<uint8_t>& outIsNfd)
{
    if (!g_anyGdiNfdRunRecorded.load(std::memory_order_acquire)) return false;
    if (!glyphs || count == 0u || count > 4096u) return false;
    std::lock_guard<std::mutex> lock(g_gdiNfdRingMutex);
    for (size_t step = 0u; step < kNfdGdiRingCap; ++step) {
        const size_t idx = (g_gdiNfdRingHead + kNfdGdiRingCap - 1u - step) % kNfdGdiRingCap;
        const auto& e = g_gdiNfdRing[idx];
        if (e.hFont != nullptr && hFont != nullptr && e.hFont != hFont) continue;
        if (e.glyphs.size() < count) continue;
        if (count == 1u && e.glyphs.size() != 1u) continue;
        const size_t maxOff = e.glyphs.size() - count;
        for (size_t off = 0u; off <= maxOff; ++off) {
            if (std::memcmp(e.glyphs.data() + off, glyphs, static_cast<size_t>(count) * sizeof(WORD)) == 0) {
                bool anyNfd = false;
                for (UINT k = 0u; k < count; ++k) {
                    if (e.isNfd[off + k] != 0u) { anyNfd = true; break; }
                }
                if (anyNfd) {
                    outIsNfd.assign(e.isNfd.begin() + static_cast<ptrdiff_t>(off),
                                    e.isNfd.begin() + static_cast<ptrdiff_t>(off + count));
                    return true;
                }
            }
        }
    }
    return false;
}

static bool RenderGdiTextCore_Impl(
    HDC hdc,
    int x,
    int y,
    UINT options,
    const RECT* lprect,
    LPCWSTR lpString,
    UINT c,
    const INT* lpDx,
    const GOFFSET* pGoffset,
    const INT* lpOrigAdv)
{
    if (!hdc) return false;

    // Only intercept display / truecolor memory bitmap DCs (never printers, metafiles, info DCs,
    // 1-bit monochrome masks such as Office Font Dropdown preview bitmaps, or <16bpp palettized bitmaps).
    // Blitting a 32-bit DIB with A=0xFF onto a 1bpp monochrome DC maps every pixel != GetBkColor(0x00FFFFFF)
    // to solid black ink (0), turning the entire text rect into a solid dark bar!
    DWORD objType = GetObjectType(hdc);
    if (objType != OBJ_DC && objType != OBJ_MEMDC) return false;
    if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY) return false;
    HBITMAP hDstMemBmp = nullptr;
    if (objType == OBJ_MEMDC) {
        hDstMemBmp = static_cast<HBITMAP>(GetCurrentObject(hdc, OBJ_BITMAP));
        BITMAP dstBm{};
        if (!hDstMemBmp || GetObjectW(hDstMemBmp, sizeof(dstBm), &dstBm) != sizeof(dstBm) ||
            dstBm.bmBitsPixel < 16) {
            return false;
        }
    }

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

    // Always-on native physical-DPI rendering for Windows GDI Scaling (UNAWARE_GDISCALED) window DCs:
    // Windows gives UNAWARE_GDISCALED windows a physical-resolution backing surface while exposing
    // 96-DPI logical coordinates. Rasterizing FreeType at physical monitor DPI and transferring via
    // exact 1:1 physical StretchBlt eliminates 1.25x/1.5x/2x blur completely!
    uint32_t gdiScaleDpi = fontInfo.isRasterFont ? 96u : QueryGdiScalingMonitorDpi(hdc, objType);
    const bool isGdiScaledDc = (gdiScaleDpi > 96u);
    const float gdiDpiScale = isGdiScaledDc ? (static_cast<float>(gdiScaleDpi) / 96.0f) : 1.0f;
    if (isGdiScaledDc) {
        scaleX   *= gdiDpiScale;
        scaleY   *= gdiDpiScale;
        shearM21 *= gdiDpiScale;
    }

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
        ? (static_cast<float>(x) * scaleX + logBaselineY * shearM21 + worldXf.eDx * gdiDpiScale)
        : (static_cast<float>(x) * gdiDpiScale);
    const float baselineY = hasWorldXform
        ? (logBaselineY * scaleY + worldXf.eDy * gdiDpiScale)
        : (logBaselineY * gdiDpiScale);
    const float scaledAscent  = static_cast<float>(tm.tmAscent) * scaleY;
    const float scaledDescent = static_cast<float>(tm.tmDescent) * scaleY;
    const bool useSubpixelY = (hasWorldXform || isGdiScaledDc) &&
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
        float cellAdvPx = 0.0f;
        bool  isNfdOrigin = false;
    };

    // Transparent NFD -> NFC composition for GDI UTF-16 text (including conhost.exe plain-text runs!)
    // and glyph-index lookup for Uniscribe runs.
    const SaeotNfdRenderMode nfdMode = state.GetNfdRenderMode();
    NfdComposeResult gdiNfdRes{};
    std::vector<INT> gdiNfdCollapsedDx;
    std::vector<uint8_t> gdiNfdGlyphMask;
    if (nfdMode != kNfdRenderOff && !isGlyphIndex && lpString && c >= 2u && c <= 16384u &&
        MightContainNfdSequence(lpString, c))
    {
        if (ComposeNfdToNfcWithClusters(lpString, c, gdiNfdRes) && gdiNfdRes.changed && !gdiNfdRes.nfcText.empty()) {
            const size_t nfcLen = gdiNfdRes.nfcText.size();
            const bool conhostCompactDx = IsConhostHookProcess() && lpDx != nullptr && !isPdy;
            int conhostCellW = 0;
            if (conhostCompactDx) {
                int minPos = 0;
                for (UINT k = 0u; k < c; ++k) {
                    if (lpDx[k] > 0 && (minPos == 0 || lpDx[k] < minPos)) minPos = lpDx[k];
                }
                conhostCellW = (minPos > 0 && tm.tmAveCharWidth > 0 && minPos <= tm.tmAveCharWidth + 2)
                    ? minPos
                    : static_cast<int>(tm.tmAveCharWidth);
            }
            if (lpDx) {
                if (isPdy) {
                    gdiNfdCollapsedDx.assign(nfcLen * 2u, 0);
                    for (size_t k = 0u; k < c; ++k) {
                        const uint32_t j = gdiNfdRes.origToNfcIdx[k];
                        gdiNfdCollapsedDx[j * 2u]      += lpDx[k * 2u];
                        gdiNfdCollapsedDx[j * 2u + 1u] += lpDx[k * 2u + 1u];
                    }
                } else {
                    gdiNfdCollapsedDx.assign(nfcLen, 0);
                    for (size_t k = 0u; k < c; ++k) {
                        const uint32_t j = gdiNfdRes.origToNfcIdx[k];
                        gdiNfdCollapsedDx[j] += lpDx[k];
                    }
                    if (conhostCompactDx && conhostCellW > 0) {
                        for (size_t j = 0u; j < nfcLen; ++j) {
                            if (gdiNfdRes.nfcWasComposedFromNfd[j] != 0u) {
                                const int targetW = ComputeConhostNfcClusterWidth(&gdiNfdRes.nfcText[j], 1u, conhostCellW);
                                if (targetW > 0 && gdiNfdCollapsedDx[j] > targetW) {
                                    gdiNfdCollapsedDx[j] = targetW;
                                }
                            }
                        }
                    }
                }
                lpDx = gdiNfdCollapsedDx.data();
            }
            lpString = gdiNfdRes.nfcText.data();
            c = static_cast<UINT>(nfcLen);
            if (nfdMode == kNfdRenderNfcDotted) {
                gdiNfdGlyphMask = gdiNfdRes.nfcWasComposedFromNfd;
            }
        }
    } else if (nfdMode == kNfdRenderNfcDotted && isGlyphIndex && !isSingleGlyphAlphaMask &&
               lpString && c > 0u && c <= 4096u && g_anyGdiNfdRunRecorded.load(std::memory_order_acquire))
    {
        LookupGdiNfdGlyphRun(fontInfo.hFont, reinterpret_cast<const WORD*>(lpString), c, gdiNfdGlyphMask);
    }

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
    const int rawCharExtra = (!lpDx) ? GetTextCharacterExtra(hdc) : 0;
    const float charExtraPx = (!lpDx && rawCharExtra != 0 && rawCharExtra != static_cast<int>(0x80000000u))
        ? (static_cast<float>(rawCharExtra) * scaleX)
        : 0.0f;

    // Detect OpenType GPOS composite multi-glyph color emoji clusters (e.g. Segoe UI Emoji
    // family 👨‍👩‍👧‍👦 [adv=11,9,0,0 du=+3,0,-17,-9], couple 👩‍❤️‍👨 [adv=0,0,22], handshake 🫱🏻‍🫲🏿 [adv=0,22]).
    // Grouping them preserves true OpenType relative offsets & uniform scaling even when conhost.exe
    // or justified Uniscribe runs pass per-glyph piJustify overrides or tight cell widths!
    std::vector<uint8_t> compositeMergeEdge;
    const INT* compositeRefAdv = nullptr;
    if (isGlyphIndex && allowColor && faceIsColor && c > 1u && lpDx && !isPdy) {
        compositeRefAdv = lpOrigAdv ? lpOrigAdv : lpDx;
        std::vector<int> origPen(static_cast<size_t>(c) + 1u, 0);
        for (UINT k = 0; k < c; ++k) {
            origPen[k + 1u] = origPen[k] + std::max<int>(0, compositeRefAdv[k]);
        }
        bool anyMerged = false;
        compositeMergeEdge.assign(c, 0u);
        for (UINT k = 0; k < c; ++k) {
            const int adv = compositeRefAdv[k];
            const int du  = pGoffset ? pGoffset[k].du : 0;
            if (adv == 0 && du >= 0 && (k + 1u) < c) {
                // Leading zero-advance overlay onto following glyph (couples, kisses, handshakes, holding hands)
                compositeMergeEdge[k] = 1u;
                anyMerged = true;
            } else if (du < 0 && k > 0u) {
                // Backward GPOS attachment (family children/members positioned back over parent glyphs)
                const int targetX = origPen[k] + du;
                UINT anchor = 0u;
                for (UINT j = k; j > 0u; --j) {
                    if (origPen[j - 1u] <= targetX) {
                        anchor = j - 1u;
                        break;
                    }
                }
                for (UINT m = anchor; m < k; ++m) {
                    compositeMergeEdge[m] = 1u;
                }
                anyMerged = true;
            } else if (adv == 0 && du == 0 && k > 0u && (k + 1u) == c) {
                // Trailing zero-advance overlay at run end
                compositeMergeEdge[k - 1u] = 1u;
                anyMerged = true;
            }
        }
        if (!anyMerged) {
            compositeMergeEdge.clear();
        }
    }

    for (UINT i = 0; i < c; ++i) {
        // Handle multi-glyph OpenType GPOS composite color emoji cluster as one cohesive unit!
        if (isGlyphIndex && !compositeMergeEdge.empty() && (i + 1u) < c && compositeMergeEdge[i] != 0u) {
            UINT clEnd = i + 1u;
            while (clEnd < c && compositeMergeEdge[clEnd - 1u] != 0u) {
                ++clEnd;
            }
            const UINT clLen = clEnd - i;
            float clusterSlotW = 0.0f;
            for (UINT k = i; k < clEnd; ++k) {
                clusterSlotW += static_cast<float>(lpDx[k]) * scaleX;
            }

            struct SubGlyphItem {
                uint32_t gidx = 0;
                float    relX = 0.0f;
                float    relY = 0.0f;
                std::shared_ptr<const CachedGlyph> cg;
            };
            std::vector<SubGlyphItem> items;
            items.reserve(clLen);

            float relPen = 0.0f;
            float uMinX = 1e9f, uMaxX = -1e9f, uMinY = 1e9f, uMaxY = -1e9f;
            for (UINT k = i; k < clEnd; ++k) {
                SubGlyphItem it{};
                it.gidx = static_cast<uint32_t>(lpString[k]);
                const float du = pGoffset ? static_cast<float>(pGoffset[k].du) : 0.0f;
                const float dv = pGoffset ? static_cast<float>(pGoffset[k].dv) : 0.0f;
                it.relX = relPen + du * scaleX - dv * shearM21;
                it.relY = -dv * scaleY;
                relPen += static_cast<float>(compositeRefAdv[k]) * scaleX;
                it.cg = engine.RasterizeGlyph(fontInfo.faceKey, it.gidx, effPpemX, effPpemY,
                                              pageOriginX + penX + it.relX, kSynthNone, allowColor, fgR, fgG, fgB,
                                              useSubpixelY ? (baselineY + penY + it.relY) : 0.0f, skewX);
                if (it.cg && it.cg->width > 0 && it.cg->height > 0) {
                    const float gx0 = it.relX + static_cast<float>(it.cg->bearingX);
                    const float gy0 = it.relY - static_cast<float>(it.cg->bearingY);
                    uMinX = std::min(uMinX, gx0);
                    uMaxX = std::max(uMaxX, gx0 + static_cast<float>(it.cg->width));
                    uMinY = std::min(uMinY, gy0);
                    uMaxY = std::max(uMaxY, gy0 + static_cast<float>(it.cg->height));
                }
                items.push_back(std::move(it));
            }

            const float lineH = scaledAscent + scaledDescent;
            float fitScale = 1.0f;
            if (uMaxX > uMinX && uMaxY > uMinY) {
                const float uW = uMaxX - uMinX;
                const float uH = uMaxY - uMinY;
                if (clusterSlotW >= 6.0f && uW > clusterSlotW + 1.0f) {
                    fitScale = std::min(fitScale, clusterSlotW / uW);
                }
                if (lineH >= 6.0f && uH > lineH + 1.0f) {
                    fitScale = std::min(fitScale, lineH / uH);
                }
                if (fitScale < 0.94f) {
                    const float fitPpemX = std::max(static_cast<float>(cfg.minPpem), effPpemX * fitScale);
                    const float fitPpemY = std::max(static_cast<float>(cfg.minPpem), effPpemY * fitScale);
                    const float realScaleX = (effPpemX > 0.1f) ? (fitPpemX / effPpemX) : fitScale;
                    const float realScaleY = (effPpemY > 0.1f) ? (fitPpemY / effPpemY) : fitScale;
                    uMinX = 1e9f; uMaxX = -1e9f; uMinY = 1e9f; uMaxY = -1e9f;
                    for (auto& it : items) {
                        it.relX *= realScaleX;
                        it.relY *= realScaleY;
                        if (auto fitted = engine.RasterizeGlyph(fontInfo.faceKey, it.gidx, fitPpemX, fitPpemY,
                                                                pageOriginX + penX + it.relX, kSynthNone, allowColor,
                                                                fgR, fgG, fgB, 0.0f, 0.0f)) {
                            it.cg = std::move(fitted);
                        }
                        if (it.cg && it.cg->width > 0 && it.cg->height > 0) {
                            const float gx0 = it.relX + static_cast<float>(it.cg->bearingX);
                            const float gy0 = it.relY - static_cast<float>(it.cg->bearingY);
                            uMinX = std::min(uMinX, gx0);
                            uMaxX = std::max(uMaxX, gx0 + static_cast<float>(it.cg->width));
                            uMinY = std::min(uMinY, gy0);
                            uMaxY = std::max(uMaxY, gy0 + static_cast<float>(it.cg->height));
                        }
                    }
                }
            }

            float shiftX = 0.0f;
            float shiftY = 0.0f;
            if (uMaxX > uMinX && uMaxY > uMinY) {
                const float uW = uMaxX - uMinX;
                if (clusterSlotW >= 6.0f && (fitScale < 0.94f || (lpOrigAdv != nullptr && clusterSlotW <= lineH * 1.6f))) {
                    shiftX = (clusterSlotW - uW) * 0.5f - uMinX;
                }
                if (lineH >= 6.0f) {
                    if (uMinY < -scaledAscent) {
                        shiftY = -scaledAscent - uMinY;
                    } else if (uMaxY > scaledDescent) {
                        shiftY = scaledDescent - uMaxY;
                    }
                }
            }

            for (auto& it : items) {
                if (it.cg) {
                    glyphs.push_back({ std::move(it.cg), fontInfo.faceKey, it.gidx, kSynthNone,
                                       penX + it.relX + shiftX, penY + it.relY + shiftY });
                }
            }
            penX += clusterSlotW;
            prevGidx = 0;
            prevFace = fontInfo.faceKey;
            i = clEnd - 1u;
            continue;
        }

        // Raw UTF-16 multi-codepoint emoji clusters (ZWJ, Fitzpatrick skin-tone, keycap, family, couple, handshake):
        // shape via OpenType GSUB/GPOS into authentic composed color emojis instead of dropping ZWJ/skin modifiers!
        if (!isGlyphIndex && allowColor && !fontInfo.isSymbolCharset) {
            EmojiClusterScan eScan{};
            if (ScanEmojiClusterUtf16(lpString, c, i, eScan) &&
                eScan.isMultiCodepoint && !eScan.isRegionalIndicatorPair) {
                uint64_t emFace = 0;
                std::vector<ShapedEmojiGlyph> shaped;
                if (engine.ShapeEmojiCluster(lpString + i, eScan.endIndex - i, effPpemX, effPpemY, emFace, shaped)) {
                    const UINT clEnd = static_cast<UINT>(eScan.endIndex);
                    float clusterSlotW = 0.0f;
                    float clusterSlotY = 0.0f;
                    if (lpDx) {
                        for (UINT k = i; k < clEnd; ++k) {
                            if (isPdy) {
                                clusterSlotW += static_cast<float>(lpDx[k * 2]) * scaleX + static_cast<float>(lpDx[k * 2 + 1]) * shearM21;
                                clusterSlotY += static_cast<float>(lpDx[k * 2 + 1]) * scaleY;
                            } else {
                                clusterSlotW += static_cast<float>(lpDx[k]) * scaleX;
                            }
                        }
                    }

                    struct RawEmojiSub {
                        uint32_t gidx = 0;
                        float    relX = 0.0f;
                        float    relY = 0.0f;
                        std::shared_ptr<const CachedGlyph> cg;
                    };
                    std::vector<RawEmojiSub> items;
                    items.reserve(shaped.size());

                    float relPen = 0.0f;
                    float uMinX = 1e9f, uMaxX = -1e9f, uMinY = 1e9f, uMaxY = -1e9f;
                    for (const auto& sg : shaped) {
                        RawEmojiSub it{};
                        it.gidx = sg.glyphIndex;
                        it.relX = relPen + sg.offsetX;
                        it.relY = -sg.offsetY;
                        relPen += sg.advanceX;
                        it.cg = engine.RasterizeGlyph(emFace, it.gidx, effPpemX, effPpemY,
                                                      pageOriginX + penX + it.relX, kSynthNone, true, fgR, fgG, fgB,
                                                      useSubpixelY ? (baselineY + penY + it.relY) : 0.0f, skewX);
                        if (it.cg && it.cg->width > 0 && it.cg->height > 0) {
                            const float gx0 = it.relX + static_cast<float>(it.cg->bearingX);
                            const float gy0 = it.relY - static_cast<float>(it.cg->bearingY);
                            uMinX = std::min(uMinX, gx0);
                            uMaxX = std::max(uMaxX, gx0 + static_cast<float>(it.cg->width));
                            uMinY = std::min(uMinY, gy0);
                            uMaxY = std::max(uMaxY, gy0 + static_cast<float>(it.cg->height));
                        }
                        items.push_back(std::move(it));
                    }

                    const float lineH = scaledAscent + scaledDescent;
                    float fitScale = 1.0f;
                    if (lpDx && uMaxX > uMinX && uMaxY > uMinY) {
                        const float uW = uMaxX - uMinX;
                        const float uH = uMaxY - uMinY;
                        if (clusterSlotW >= 6.0f && uW > clusterSlotW + 1.0f) {
                            fitScale = std::min(fitScale, clusterSlotW / uW);
                        }
                        if (lineH >= 6.0f && uH > lineH + 1.0f) {
                            fitScale = std::min(fitScale, lineH / uH);
                        }
                        if (fitScale < 0.94f) {
                            const float fitPpemX = std::max(static_cast<float>(cfg.minPpem), effPpemX * fitScale);
                            const float fitPpemY = std::max(static_cast<float>(cfg.minPpem), effPpemY * fitScale);
                            const float realScaleX = (effPpemX > 0.1f) ? (fitPpemX / effPpemX) : fitScale;
                            const float realScaleY = (effPpemY > 0.1f) ? (fitPpemY / effPpemY) : fitScale;
                            uMinX = 1e9f; uMaxX = -1e9f; uMinY = 1e9f; uMaxY = -1e9f;
                            for (auto& it : items) {
                                it.relX *= realScaleX;
                                it.relY *= realScaleY;
                                if (auto fitted = engine.RasterizeGlyph(emFace, it.gidx, fitPpemX, fitPpemY,
                                                                        pageOriginX + penX + it.relX, kSynthNone, true,
                                                                        fgR, fgG, fgB, 0.0f, 0.0f)) {
                                    it.cg = std::move(fitted);
                                }
                                if (it.cg && it.cg->width > 0 && it.cg->height > 0) {
                                    const float gx0 = it.relX + static_cast<float>(it.cg->bearingX);
                                    const float gy0 = it.relY - static_cast<float>(it.cg->bearingY);
                                    uMinX = std::min(uMinX, gx0);
                                    uMaxX = std::max(uMaxX, gx0 + static_cast<float>(it.cg->width));
                                    uMinY = std::min(uMinY, gy0);
                                    uMaxY = std::max(uMaxY, gy0 + static_cast<float>(it.cg->height));
                                }
                            }
                        }
                    }

                    float shiftX = 0.0f;
                    float shiftY = 0.0f;
                    if (lpDx && uMaxX > uMinX && uMaxY > uMinY) {
                        const float uW = uMaxX - uMinX;
                        if (clusterSlotW >= 6.0f && (fitScale < 0.94f || clusterSlotW <= lineH * 1.6f)) {
                            shiftX = (clusterSlotW - uW) * 0.5f - uMinX;
                        }
                        if (lineH >= 6.0f) {
                            if (uMinY < -scaledAscent) {
                                shiftY = -scaledAscent - uMinY;
                            } else if (uMaxY > scaledDescent) {
                                shiftY = scaledDescent - uMaxY;
                            }
                        }
                    }

                    for (auto& it : items) {
                        if (it.cg) {
                            glyphs.push_back({ std::move(it.cg), emFace, it.gidx, kSynthNone,
                                               penX + it.relX + shiftX, penY + it.relY + shiftY });
                        }
                    }
                    penX += lpDx ? clusterSlotW : relPen;
                    penY += lpDx ? clusterSlotY : 0.0f;
                    prevGidx = 0;
                    prevFace = emFace;
                    i = clEnd - 1u;
                    continue;
                }
            }
        }

        uint64_t activeFace = fontInfo.faceKey;
        uint32_t gidx = 0;
        uint32_t resolvedCp = 0;
        bool isSaeotSymGlyph = fontInfo.isSaeotSymbolsFace;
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
                resolvedCp = sentinelCp;
                uint64_t symFaceCache = 0u;
                uint64_t resolvedFace = 0u;
                uint32_t resolvedGidx = 0u;
                if (ResolveUpgradedSaeotSymbolFaceAndGlyph(
                        engine, fontInfo, sentinelCp, symFaceCache, resolvedFace, resolvedGidx)) {
                    activeFace = resolvedFace;
                    gidx = resolvedGidx;
                    isSaeotSymGlyph = true;
                } else {
                    gidx = 0;
                }
            } else {
                uint64_t dynFace = 0;
                uint32_t dynGidx = 0;
                if (DecodeDynFallbackSentinel(gidx, dynFace, dynGidx)) {
                    activeFace = dynFace;
                    gidx = dynGidx;
                } else if (fontInfo.hasAugmentedSfnt && IsAppendedAugmentedGlyph(fontInfo, static_cast<WORD>(gidx))) {
                    isSaeotSymGlyph = true;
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

            // 3. Upgrade pre-shaped Uniscribe/DrawTextW/Qt monochrome fallback glyphs:
            //    - Segoe UI Symbol: overlaps 60 Nintendo PUA + 28 Apple Keyboard codepoints -> upgrade ALL!
            //    - Cambria Math / MS Gothic / Yu Gothic / Segoe UI Emoji: upgrade the 28 Apple Keyboard symbols!
            //    (Monochrome Saeot Symbols matches GetGlyphOutlineW metrics 1:1 even in single-glyph alpha masks!)
            if (activeFace == fontInfo.faceKey && (fontInfo.isSegoeUiSymbol || fontInfo.isKbdFallbackFont) &&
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
                            resolvedCp = symCp;
                            isSaeotSymGlyph = true;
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
            resolvedCp = cp;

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
                        penX += charExtraPx;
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
                            isSaeotSymGlyph = true;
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
                                isSaeotSymGlyph = true;
                            }
                        }
                    } else if (preferSaeotSymbol && fontInfo.hasAugmentedSfnt &&
                               IsAppendedAugmentedGlyph(fontInfo, static_cast<WORD>(gidx))) {
                        isSaeotSymGlyph = true;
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
                    if (gidx == 0) {
                        RuntimeFontSubPolicy subPolicy{};
                        if (LookupGdiFontSubPolicy(fontInfo.hFont, fontInfo.realizedFace, subPolicy) &&
                            subPolicy.hasPolicy) {
                            uint64_t fbFace = 0;
                            uint32_t fbGidx = 0;
                            bool suppressed = false;
                            if (engine.ResolvePolicyFallbackGlyph(
                                    subPolicy, cp, nullptr, fontInfo.charset, fontInfo.faceKey, fbFace, fbGidx, suppressed)) {
                                activeFace = fbFace;
                                gidx = fbGidx;
                            } else if (!suppressed && cp >= 0x80 && cp != 0x00A0u && cp != 0x3000u) {
                                return false;
                            }
                            // When suppressed == true (fallbackToSystemDefault == false & no companion font),
                            // intentionally keep gidx = 0 (.notdef) instead of letting Windows GDI FontLink rescue it!
                        } else if (cp >= 0x20u) {
                            // Multi-script GDI FontLink fallback cascade (+ Saeot Symbols for Apple/Nintendo/Linux icons)
                            uint64_t fbFace = 0;
                            uint32_t fbGidx = 0;
                            if (engine.ResolveSystemFallbackGlyph(cp, fontInfo.charset, fontInfo.faceKey, fbFace, fbGidx)) {
                                activeFace = fbFace;
                                gidx = fbGidx;
                            } else if (cp >= 0x80 && cp != 0x00A0u && cp != 0x3000u) {
                                // Only if no installed system fallback covers this codepoint, let native GDI handle it cleanly
                                return false;
                            }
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
            ? ((fontInfo.isRasterFont && activeFace != emojiFallbackKey && !engine.IsColorFont(activeFace)) ? fontInfo.synthFlags : kSynthNone)
            : fontInfo.synthFlags;
        auto cg = engine.RasterizeGlyph(activeFace, gidx, effPpemX, effPpemY,
                                        pageOriginX + drawX, effSynth, allowColor, fgR, fgG, fgB,
                                        useSubpixelY ? (baselineY + drawY) : 0.0f, skewX);

        // Monospace terminal / fixed-cell fitting (conhost.exe, grid editors & Raster Fonts fallback):
        // - For color emojis (any font) AND non-ASCII fallback glyphs inside Raster Fonts ('Terminal' 6x8..12x16),
        //   proportionally fit oversized bitmaps into [cellAdvX x lineH] and center horizontally inside wide cells!
        // - For conhost.exe 1-cell macOS special characters & Saeot Symbols (e.g. Apple Logo  U+F8FF, ⌘, ⌥,
        //   and narrow Latin/punctuation/math symbols under DBCS fonts like GulimChe), optically fit and
        //   center inside the 1-cell slot so kerning and rhythm against following characters stay natural!
        const bool isConhostNarrowSym =
            IsConhostHookProcess() && cg && cg->width > 0 && cg->height > 0 &&
            lpDx && !cg->isColorBgra && (!fontInfo.isRasterFont || isSaeotSymGlyph) && cellAdvX >= 4.0f &&
            (isSaeotSymGlyph || (resolvedCp != 0u && IsConhostNarrowMacOptionChar(resolvedCp)));
        const bool fitToCell = cg && cg->width > 0 && cg->height > 0 && lpDx &&
            ((cg->isColorBgra && cellAdvX >= 6.0f) || (fontInfo.isRasterFont && cellAdvX >= 4.0f));
        if (isConhostNarrowSym) {
            const float lineH = scaledAscent + scaledDescent;
            const float fitScale = ComputeConhostNarrowSymbolFitScale(
                cellAdvX, lineH, static_cast<float>(cg->width), static_cast<float>(cg->height));
            if (fitScale < 0.96f) {
                const float fitPpemX = std::max(static_cast<float>(cfg.minPpem), effPpemX * fitScale);
                const float fitPpemY = std::max(static_cast<float>(cfg.minPpem), effPpemY * fitScale);
                if (auto fitted = engine.RasterizeGlyph(activeFace, gidx, fitPpemX, fitPpemY,
                                                        pageOriginX + drawX, effSynth, allowColor, fgR, fgG, fgB,
                                                        useSubpixelY ? (baselineY + drawY) : 0.0f, skewX)) {
                    cg = std::move(fitted);
                    drawX += (cellAdvX - static_cast<float>(cg->width)) * 0.5f - static_cast<float>(cg->bearingX);
                    // Gentle optical vertical lift when scaled strongly so narrow-cell Apple Logo aligns
                    // naturally with surrounding uppercase/lowercase letters instead of sitting low.
                    if (isSaeotSymGlyph && fitScale < 0.85f && scaledAscent >= 6.0f) {
                        const float targetTop = scaledAscent * 0.68f;
                        const float curTop    = static_cast<float>(cg->bearingY);
                        if (curTop < targetTop) {
                            drawY -= (targetTop - curTop) * 0.35f;
                        }
                    }
                }
            } else if (isSaeotSymGlyph ||
                       static_cast<float>(cg->bearingX) < 0.0f ||
                       static_cast<float>(cg->bearingX + cg->width) > cellAdvX) {
                drawX += (cellAdvX - static_cast<float>(cg->width)) * 0.5f - static_cast<float>(cg->bearingX);
            }
            if (lineH >= 6.0f && cg->height > 0) {
                const float topOff = -static_cast<float>(cg->bearingY);
                const float botOff = topOff + static_cast<float>(cg->height);
                if (topOff < -scaledAscent) {
                    drawY += (-scaledAscent - topOff);
                } else if (botOff > scaledDescent) {
                    drawY -= (botOff - scaledDescent);
                }
            }
        } else if (fitToCell) {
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
        } else if (isSaeotSymGlyph && activeFace != fontInfo.faceKey && !fontInfo.isRasterFont &&
                   cg && cg->width > 0 && cg->height > 0) {
            float monoCellPx = 0.0f;
            const float monoFit = ComputeGdiMonospaceSymbolFitScale(
                engine, fontInfo, effPpemX, effPpemY, activeFace, gidx, &monoCellPx);
            if (monoFit < 0.96f && monoCellPx >= 3.0f) {
                const float fitPpemX = std::max(static_cast<float>(cfg.minPpem), effPpemX * monoFit);
                const float fitPpemY = std::max(static_cast<float>(cfg.minPpem), effPpemY * monoFit);
                if (auto fitted = engine.RasterizeGlyph(activeFace, gidx, fitPpemX, fitPpemY,
                                                        pageOriginX + drawX, effSynth, allowColor, fgR, fgG, fgB,
                                                        useSubpixelY ? (baselineY + drawY) : 0.0f, skewX)) {
                    cg = std::move(fitted);
                    const float targetSlot = (lpDx && cellAdvX >= 3.0f) ? cellAdvX : monoCellPx;
                    drawX += (targetSlot - static_cast<float>(cg->width)) * 0.5f - static_cast<float>(cg->bearingX);
                }
            }
        }

        const bool glyphIsNfd = (i < gdiNfdGlyphMask.size() && gdiNfdGlyphMask[i] != 0u);
        float glyphStepX = 0.0f;
        if (lpDx) {
            if (isPdy) {
                glyphStepX = static_cast<float>(lpDx[i * 2]) * scaleX + static_cast<float>(lpDx[i * 2 + 1]) * shearM21;
                if (consumedSurrogate && (i + 1) < c) {
                    glyphStepX += static_cast<float>(lpDx[(i + 1) * 2]) * scaleX + static_cast<float>(lpDx[(i + 1) * 2 + 1]) * shearM21;
                }
            } else {
                glyphStepX = static_cast<float>(lpDx[i]) * scaleX;
                if (consumedSurrogate && (i + 1) < c) {
                    glyphStepX += static_cast<float>(lpDx[i + 1]) * scaleX;
                }
            }
        } else if (cg) {
            glyphStepX = static_cast<float>(cg->advanceX26_6) / 64.0f + charExtraPx;
        }

        if (cg) {
            glyphs.push_back({cg, activeFace, gidx, effSynth, drawX, drawY, glyphStepX, glyphIsNfd});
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
            penX += static_cast<float>(cg->advanceX26_6) / 64.0f + charExtraPx;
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

    const SaeotNfdIndicatorConfig gdiNfdIndCfg = state.GetNfdIndicatorConfig();
    const uint8_t gdiTextAlpha = GetActiveGdiTextAlpha();
    const uint8_t gdiEffNfdAlpha = ComputeNfdIndicatorEffectiveAlpha(gdiNfdIndCfg, gdiTextAlpha);
    bool hasGdiNfdMarkers = false;
    for (const auto& pg : glyphs) {
        int32_t gx0 = static_cast<int32_t>(std::floor(startX + pg.posX)) + pg.glyph->bearingX;
        int32_t gy0 = (useSubpixelY
            ? static_cast<int32_t>(std::floor(baselineY + pg.posY))
            : static_cast<int32_t>(std::floor(baselineY + pg.posY + 0.5f))) - pg.glyph->bearingY;
        minX = std::min(minX, gx0);
        minY = std::min(minY, gy0);
        maxX = std::max(maxX, gx0 + pg.glyph->width);
        maxY = std::max(maxY, gy0 + pg.glyph->height);
        if (pg.isNfdOrigin && gdiEffNfdAlpha > 0u) {
            const int32_t cLeft  = static_cast<int32_t>(std::lround(startX + pg.posX));
            const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround(startX + pg.posX + std::max(pg.cellAdvPx, 2.0f))));
            const int32_t cTop   = static_cast<int32_t>(std::floor(baselineY + pg.posY - scaledAscent));
            const int32_t cBot   = static_cast<int32_t>(std::ceil(baselineY + pg.posY + scaledDescent));
            const NfdIndicatorBounds ib = ComputeNfdIndicatorCellBounds(gdiNfdIndCfg, cLeft, cTop, cRight, cBot);
            if (ib.right > ib.left && ib.bottom > ib.top) {
                minX = std::min(minX, ib.left);
                maxX = std::max(maxX, ib.right);
                minY = std::min(minY, ib.top);
                maxY = std::max(maxY, ib.bottom);
                hasGdiNfdMarkers = true;
            }
        }
    }

    RECT pageRect{};
    const RECT* effRect = lprect;
    if (lprect && hasWorldXform) {
        const float xs[4] = {
            lprect->left  * scaleX + lprect->top    * shearM21 + worldXf.eDx * gdiDpiScale,
            lprect->right * scaleX + lprect->top    * shearM21 + worldXf.eDx * gdiDpiScale,
            lprect->left  * scaleX + lprect->bottom * shearM21 + worldXf.eDx * gdiDpiScale,
            lprect->right * scaleX + lprect->bottom * shearM21 + worldXf.eDx * gdiDpiScale
        };
        const float yTop = lprect->top    * scaleY + worldXf.eDy * gdiDpiScale;
        const float yBot = lprect->bottom * scaleY + worldXf.eDy * gdiDpiScale;
        pageRect.left   = static_cast<LONG>(std::floor(std::min({ xs[0], xs[1], xs[2], xs[3] })));
        pageRect.right  = static_cast<LONG>(std::ceil (std::max({ xs[0], xs[1], xs[2], xs[3] })));
        pageRect.top    = static_cast<LONG>(std::floor(std::min(yTop, yBot)));
        pageRect.bottom = static_cast<LONG>(std::ceil (std::max(yTop, yBot)));
        effRect = &pageRect;
    } else if (lprect && isGdiScaledDc) {
        pageRect.left   = ScaleLogicalToPhysicalFloor(lprect->left,   gdiScaleDpi);
        pageRect.top    = ScaleLogicalToPhysicalFloor(lprect->top,    gdiScaleDpi);
        pageRect.right  = ScaleLogicalToPhysicalFloor(lprect->right,  gdiScaleDpi);
        pageRect.bottom = ScaleLogicalToPhysicalFloor(lprect->bottom, gdiScaleDpi);
        effRect = &pageRect;
    }

    RECT drawRect{ minX, minY, maxX, maxY };
    if (tm.tmUnderlined || tm.tmStruckOut) {
        const int lineThick = std::max<int>(1, static_cast<int>(effPpemY / 14.0f));
        const LONG lx0 = static_cast<LONG>(std::floor(startX));
        const LONG lx1 = static_cast<LONG>(std::ceil(startX + totalAdvanceX));
        if (lx1 > lx0) {
            drawRect.left  = std::min(drawRect.left, lx0);
            drawRect.right = std::max(drawRect.right, lx1);
            if (tm.tmUnderlined) {
                const LONG uy = static_cast<LONG>(std::lround(baselineY)) +
                    std::max<LONG>(1, static_cast<LONG>(scaledDescent / 3.0f));
                drawRect.top    = std::min(drawRect.top, uy);
                drawRect.bottom = std::max(drawRect.bottom, uy + lineThick);
            }
            if (tm.tmStruckOut) {
                const LONG sy = static_cast<LONG>(std::lround(baselineY)) -
                    static_cast<LONG>(scaledAscent / 3.0f);
                drawRect.top    = std::min(drawRect.top, sy);
                drawRect.bottom = std::max(drawRect.bottom, sy + lineThick);
            }
        }
    }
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

    RECT cpuClip = drawRect;
    GdiScalingBlitGeometry gdiGeom{};
    if (isGdiScaledDc) {
        if (clipType != SIMPLEREGION && clipType != COMPLEXREGION) {
            return false;
        }
        gdiGeom = ComputeGdiScalingBlitGeometry(drawRect, clipBox, gdiScaleDpi);
        if (!gdiGeom.valid) {
            return true;
        }
        drawRect = gdiGeom.physBlitRect;
        cpuClip  = gdiGeom.physClipRect;
    } else if (clipType == SIMPLEREGION || clipType == COMPLEXREGION) {
        if (!IntersectRect(&drawRect, &drawRect, &clipBox)) {
            return true;
        }
        cpuClip = drawRect;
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
    if (objType == OBJ_MEMDC && hDstMemBmp) {
        if (GetObjectW(hDstMemBmp, sizeof(DIBSECTION), &dstDs) == sizeof(DIBSECTION) &&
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
            IntersectRect(&fillRc, &cpuClip, effRect);
        } else {
            RECT textBg{
                static_cast<LONG>(std::floor(startX)),
                static_cast<LONG>(std::floor(baselineY - scaledAscent)),
                static_cast<LONG>(std::ceil(startX + totalAdvanceX)),
                static_cast<LONG>(std::ceil(baselineY + scaledDescent))
            };
            IntersectRect(&fillRc, &cpuClip, &textBg);
        }
        fullOpaqueCoverage =
            (fillRc.left <= drawRect.left && fillRc.top <= drawRect.top &&
             fillRc.right >= drawRect.right && fillRc.bottom >= drawRect.bottom);
    }

    // PERFORMANCE OPTIMIZATION: Skip expensive GPU-to-CPU BitBlt readback whenever the opaque fill
    // completely covers drawRect! Saves huge frame latency on lists, menus, editors, and status bars.
    if (!fullOpaqueCoverage) {
        BOOL rbOk = FALSE;
        if (isGdiScaledDc) {
            const int prevScrMode = SetStretchBltMode(dibScratch.memDC, COLORONCOLOR);
            rbOk = StretchBlt(
                dibScratch.memDC, 0, 0, boxW, boxH,
                hdc, gdiGeom.logBlitRect.left, gdiGeom.logBlitRect.top,
                gdiGeom.logBlitRect.right - gdiGeom.logBlitRect.left,
                gdiGeom.logBlitRect.bottom - gdiGeom.logBlitRect.top,
                SRCCOPY);
            SetStretchBltMode(dibScratch.memDC, prevScrMode);
        } else {
            rbOk = BitBlt(dibScratch.memDC, 0, 0, boxW, boxH, hdc, drawRect.left, drawRect.top, SRCCOPY);
        }
        if (!rbOk) {
            DWORD err = GetLastError();
            LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_bitblt_readback_failed", L"RenderGdiTextCore_Impl",
                L"BitBlt readback from target HDC failed (" + std::to_wstring(boxW) + L"x" + std::to_wstring(boxH) +
                L", objType=" + std::to_wstring(objType) + L"); fell back to native GDI",
                err, 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
            return false;
        }
    }

    // Classify 32-bit DIB alpha contract BEFORE overwriting fillRc:
    //  - isPremulArgbSurface: all-zero 0x00000000 layered/UxTheme DIB or genuine premultiplied ARGB
    //    (every sampled pixel satisfies R,G,B <= A, with 0 < A < 255 or mixed 0/non-zero A).
    //    CRITICAL: Win32/MFC/PotPlayer/skin 32-bit XRGB backbuffer DIBs commonly mix GDI-filled
    //    0x00FFFFFF backgrounds (A=0, R=G=B=255 -> violates R,G,B <= A!) with theme/skin-drawn
    //    0xFF...... borders inside drawRect. Misclassifying such a mixed XRGB DIB as premultiplied
    //    ARGB causes BlendPremultipliedBGRA to clamp edge RGB <= outA, turning anti-aliased glyph
    //    edges into dark-gray/black speckles (#060606..#888888)!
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
        bool anyNonPremulPixel = false;

        auto samplePx = [&](uint32_t px) noexcept {
            if (px != 0u) allZero = false;
            const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
            const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
            const uint8_t a = static_cast<uint8_t>(px >> 24);
            if (r > a || g > a || b > a) {
                anyNonPremulPixel = true;
            }
            if (a == 0u) anyZeroAlpha = true;
            else {
                anyNonZeroAlpha = true;
                if (a < 255u) anyPartialAlpha = true;
            }
        };

        if (!fullOpaqueCoverage) {
            const bool fullScan = (static_cast<int64_t>(boxW) * static_cast<int64_t>(boxH) <= 16384LL);
            const int32_t stepX = fullScan ? 1 : std::max<int32_t>(1, boxW / 16);
            const int32_t stepY = fullScan ? 1 : std::max<int32_t>(1, boxH / 16);
            bool earlyDone = false;
            for (int32_t sy = 0; sy < boxH && !earlyDone; sy += stepY) {
                const uint32_t* row32 = reinterpret_cast<const uint32_t*>(
                    dibBits + static_cast<size_t>(sy) * static_cast<size_t>(stride));
                for (int32_t sx = 0; sx < boxW; sx += stepX) {
                    samplePx(row32[sx]);
                    if (anyNonPremulPixel && anyNonZeroAlpha) {
                        earlyDone = true;
                        break;
                    }
                }
                if (!earlyDone && !fullScan) {
                    samplePx(row32[boxW - 1]);
                    if (anyNonPremulPixel && anyNonZeroAlpha) earlyDone = true;
                }
            }
            if (!earlyDone && !fullScan) {
                const uint32_t* lastRow = reinterpret_cast<const uint32_t*>(
                    dibBits + static_cast<size_t>(boxH - 1) * static_cast<size_t>(stride));
                samplePx(lastRow[0]);
                samplePx(lastRow[boxW - 1]);
            }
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
        } else if (!hasOpaqueFill && !anyNonPremulPixel && anyNonZeroAlpha && (anyPartialAlpha || anyZeroAlpha)) {
            isPremulArgbSurface = true;
        } else if (!anyNonZeroAlpha && !GetHookTlsFlag2(HookTlsFlag2::InCompositedThemeText)) {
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

    const int32_t clipMinX = std::max<int32_t>(0, cpuClip.left - drawRect.left);
    const int32_t clipMinY = std::max<int32_t>(0, cpuClip.top  - drawRect.top);
    const int32_t clipMaxX = std::min<int32_t>(boxW, cpuClip.right  - drawRect.left);
    const int32_t clipMaxY = std::min<int32_t>(boxH, cpuClip.bottom - drawRect.top);

    for (const auto& pg : glyphs) {
        const auto& g = *pg.glyph;
        if (g.width <= 0 || g.height <= 0 || g.pixels.empty()) continue;

        int32_t gx0 = static_cast<int32_t>(std::floor(startX + pg.posX)) + g.bearingX - drawRect.left;
        int32_t gy0 = (useSubpixelY
            ? static_cast<int32_t>(std::floor(baselineY + pg.posY))
            : static_cast<int32_t>(std::floor(baselineY + pg.posY + 0.5f))) - g.bearingY - drawRect.top;

        for (int32_t row = 0; row < g.height; ++row) {
            int32_t dy = gy0 + row;
            if (dy < clipMinY || dy >= clipMaxY) continue;

            uint8_t* dstRow = dibBits + static_cast<size_t>(dy) * static_cast<size_t>(stride);
            const uint8_t* srcRow = g.pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(g.pitch);

            for (int32_t col = 0; col < g.width; ++col) {
                int32_t dx = gx0 + col;
                if (dx < clipMinX || dx >= clipMaxX) continue;

                uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 4;
                // Per-pixel premultiplied-alpha invariant guard: never clamp a GDI-written XRGB
                // destination pixel (R/G/B > A, e.g. 0x00FFFFFF) down to outA!
                const bool pixelUsePremul = isPremulArgbSurface &&
                    (dstPx[0] <= dstPx[3] && dstPx[1] <= dstPx[3] && dstPx[2] <= dstPx[3]);
                if (g.isColorBgra) {
                    const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                    if (pixelUsePremul) {
                        blender->BlendPremultipliedBGRA(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                    } else {
                        blender->BlendPremultipliedBGRAOverOpaque(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                    }
                } else if (pixelUsePremul) {
                    if (g.isLcd) {
                        const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                        const uint8_t avgCov = static_cast<uint8_t>((static_cast<uint32_t>(rgb[0]) + rgb[1] + rgb[2] + 1u) / 3u);
                        blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, avgCov);
                    } else {
                        blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                    }
                } else if (g.isLcd) {
                    const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                    blender->BlendLcdBGRA(dstPx, fgR, fgG, fgB, rgb[0], rgb[1], rgb[2]);
                } else {
                    blender->BlendGrayscaleBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                }
                if (preserveZeroAlphaXrgb) {
                    dstPx[3] = 0;
                }
            }
        }
    }

    // Configurable micro-dotted NFD origin indicator (Line H/V or Box) in GDI/Uniscribe/GDI+:
    // Clamps character box cleanly inside ETO_CLIPPED bounds so tight 1-line controls never clip it!
    if (hasGdiNfdMarkers && gdiEffNfdAlpha > 0u) {
        const int32_t absClipTop = drawRect.top + clipMinY;
        const int32_t absClipBot = drawRect.top + clipMaxY;
        const int32_t dotPx = static_cast<int32_t>(gdiNfdIndCfg.dotSizePx);
        for (size_t gi = 0u; gi < glyphs.size(); ++gi) {
            const auto& pg = glyphs[gi];
            if (!pg.isNfdOrigin) continue;
            if (pg.cellAdvPx <= 0.01f && gi > 0u && glyphs[gi - 1u].isNfdOrigin) continue;
            const int32_t cLeft  = static_cast<int32_t>(std::lround(startX + pg.posX));
            const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround(startX + pg.posX + std::max(pg.cellAdvPx, 2.0f))));
            int32_t cTop = static_cast<int32_t>(std::floor(baselineY + pg.posY - scaledAscent));
            int32_t cBot = static_cast<int32_t>(std::ceil(baselineY + pg.posY + scaledDescent));
            if (absClipBot > absClipTop + dotPx) {
                cTop = std::max(cTop, absClipTop);
                cBot = std::min(cBot, absClipBot);
                if (cBot < cTop + dotPx) cBot = std::min(absClipBot, cTop + dotPx);
            }
            ForEachNfdIndicatorRect(gdiNfdIndCfg, cLeft, cTop, cRight, cBot,
                [&](int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1) noexcept {
                    for (int32_t absY = ry0; absY < ry1; ++absY) {
                        const int32_t dy = absY - drawRect.top;
                        if (dy < clipMinY || dy >= clipMaxY) continue;
                        uint8_t* dstRow = dibBits + static_cast<size_t>(dy) * static_cast<size_t>(stride);
                        for (int32_t absX = rx0; absX < rx1; ++absX) {
                            const int32_t dx = absX - drawRect.left;
                            if (dx < clipMinX || dx >= clipMaxX) continue;
                            uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 4;
                            const bool pixelUsePremul = isPremulArgbSurface &&
                                (dstPx[0] <= dstPx[3] && dstPx[1] <= dstPx[3] && dstPx[2] <= dstPx[3]);
                            if (pixelUsePremul) {
                                BlendNfdIndicatorPixelPremulBGRA(dstPx, fgR, fgG, fgB, gdiEffNfdAlpha);
                            } else {
                                BlendNfdIndicatorPixelOpaqueBGRA(dstPx, fgR, fgG, fgB, gdiEffNfdAlpha);
                            }
                            if (preserveZeroAlphaXrgb) {
                                dstPx[3] = 0;
                            }
                        }
                    }
                });
        }
    }

    // On premultiplied ARGB surfaces (UxTheme/layered/GDI+ PARGB), draw underline & strikeout
    // directly into dibBits with A=255 before BitBlt (GDI LineTo zeroes the alpha byte and erases
    // both the line and crossed descenders!).
    bool drewLinesInDib = false;
    if (isPremulArgbSurface && (tm.tmUnderlined || tm.tmStruckOut)) {
        const int lineThick = std::max<int>(1, static_cast<int>(effPpemY / 14.0f));
        const int32_t lx0 = std::max<int32_t>(clipMinX, static_cast<int32_t>(std::lround(startX)) - drawRect.left);
        const int32_t lx1 = std::min<int32_t>(clipMaxX, static_cast<int32_t>(std::lround(startX + totalAdvanceX)) - drawRect.left);
        auto fillPremulBar = [&](int32_t yTop) {
            if (lx1 <= lx0) return;
            for (int32_t row = 0; row < lineThick; ++row) {
                const int32_t dy = yTop + row;
                if (dy < clipMinY || dy >= clipMaxY) continue;
                uint8_t* dstRow = dibBits + static_cast<size_t>(dy) * static_cast<size_t>(stride);
                for (int32_t dx = lx0; dx < lx1; ++dx) {
                    uint8_t* px = dstRow + static_cast<size_t>(dx) * 4;
                    px[0] = fgB;
                    px[1] = fgG;
                    px[2] = fgR;
                    px[3] = 255u;
                }
            }
        };
        if (tm.tmUnderlined) {
            const int32_t uy = static_cast<int32_t>(std::lround(baselineY)) +
                std::max<int32_t>(1, static_cast<int32_t>(scaledDescent / 3.0f)) - drawRect.top;
            fillPremulBar(uy);
        }
        if (tm.tmStruckOut) {
            const int32_t sy = static_cast<int32_t>(std::lround(baselineY)) -
                static_cast<int32_t>(scaledAscent / 3.0f) - drawRect.top;
            fillPremulBar(sy);
        }
        drewLinesInDib = true;
    }

    BOOL wbOk = FALSE;
    if (isGdiScaledDc) {
        const int prevDstMode = SetStretchBltMode(hdc, COLORONCOLOR);
        wbOk = StretchBlt(
            hdc, gdiGeom.logBlitRect.left, gdiGeom.logBlitRect.top,
            gdiGeom.logBlitRect.right - gdiGeom.logBlitRect.left,
            gdiGeom.logBlitRect.bottom - gdiGeom.logBlitRect.top,
            dibScratch.memDC, 0, 0, boxW, boxH,
            SRCCOPY);
        SetStretchBltMode(hdc, prevDstMode);
    } else {
        wbOk = BitBlt(hdc, drawRect.left, drawRect.top, boxW, boxH, dibScratch.memDC, 0, 0, SRCCOPY);
    }
    if (!wbOk) {
        DWORD err = GetLastError();
        LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_bitblt_writeback_failed", L"RenderGdiTextCore_Impl",
            L"BitBlt writeback to target HDC failed (" + std::to_wstring(boxW) + L"x" + std::to_wstring(boxH) + L")",
            err, 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
    }

    if (!drewLinesInDib && (tm.tmUnderlined || tm.tmStruckOut)) {
        const float invGdi = 1.0f / gdiDpiScale;
        HPEN pen = CreatePen(PS_SOLID, std::max<int>(1, static_cast<int>((effPpemY * invGdi) / 14.0f)), tc);
        if (pen) {
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            int x0 = static_cast<int>(std::lround(startX * invGdi));
            int x1 = static_cast<int>(std::lround((startX + totalAdvanceX) * invGdi));
            if (tm.tmUnderlined) {
                int uy = static_cast<int>(std::lround(baselineY * invGdi)) + std::max<int>(1, static_cast<int>((scaledDescent * invGdi) / 3.0f));
                MoveToEx(hdc, x0, uy, nullptr);
                LineTo(hdc, x1, uy);
            }
            if (tm.tmStruckOut) {
                int sy = static_cast<int>(std::lround(baselineY * invGdi)) - static_cast<int>((scaledAscent * invGdi) / 3.0f);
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
    const INT* lpDx, const GOFFSET* pGoffset, DWORD* outCode, const INT* lpOrigAdv = nullptr)
{
    if (!HasSufficientStackHeadroom(kMinFreeTypeStackHeadroomBytes)) {
        return false;
    }
    __try {
        return RenderGdiTextCore_Impl(hdc, x, y, options, lprect, lpString, c, lpDx, pGoffset, lpOrigAdv);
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
    if (IsHookProcessTerminating()) {
        return origFn(hdc, x, y, options, lprect, lpString, c, lpDx);
    }
    auto& state = GetHookState();
    RECT conhostAdjRc{};
    bool enteredConhostRemap = false;
    if (IsConhostHookProcess() &&
        !ReentrancyGuard::IsInsideHook() &&
        !GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) &&
        state.IsGdiActive() &&
        hdc)
    {
        const bool hasTracked =
            g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
            g_conhostHasActiveClusterOp.load(std::memory_order_acquire);
        const bool hasPlainEmojiCand =
            (c >= 2u && c <= 8192u && lpString != nullptr &&
             (options & ETO_GLYPH_INDEX) == 0 &&
             state.GetEffectiveConfig().enableColorEmoji != 0 &&
             QuickHasConhostEmojiCandidate(lpString, static_cast<int>(c)));
        const bool hasPlainNfdCand =
            (c >= 2u && c <= 8192u && lpString != nullptr &&
             (options & ETO_GLYPH_INDEX) == 0 &&
             state.GetNfdRenderMode() != kNfdRenderOff &&
             MightContainNfdSequence(lpString, static_cast<size_t>(c)));

        if (hasTracked || hasPlainEmojiCand || hasPlainNfdCand) {
            const uintptr_t dcKey = reinterpret_cast<uintptr_t>(hdc);
            const uint32_t bkCol = static_cast<uint32_t>(GetBkColor(hdc));
            if (c > 0 && lpString != nullptr) {
                int runLogicalRight = x + 1;
                if (lprect && lprect->right > x) {
                    runLogicalRight = lprect->right;
                } else if (lpDx && c <= 8192u) {
                    int sum = 0;
                    for (UINT i = 0; i < c; ++i) sum += lpDx[i];
                    if (sum > 0) runLogicalRight = x + sum;
                }
                bool allSpaces = false;
                if ((options & ETO_GLYPH_INDEX) == 0 && c <= 512u) {
                    allSpaces = true;
                    for (UINT i = 0; i < c; ++i) {
                        if (lpString[i] != L' ') {
                            allSpaces = false;
                            break;
                        }
                    }
                }

                std::vector<ConhostCompactSpan>  localCompactSpans;
                std::vector<ConhostEmojiCluster> localClusters;
                int cellW = 0;
                int cellH = 0;
                if (hasPlainEmojiCand || hasPlainNfdCand) {
                    int minPosDx = 0;
                    if (lpDx) {
                        for (UINT k = 0; k < c; ++k) {
                            if (lpDx[k] > 0 && (minPosDx == 0 || lpDx[k] < minPosDx)) minPosDx = lpDx[k];
                        }
                    }
                    TEXTMETRICW tm{};
                    if (GetTextMetricsW(hdc, &tm) && tm.tmAveCharWidth > 0) {
                        cellW = (minPosDx > 0 && minPosDx <= tm.tmAveCharWidth + 2)
                            ? minPosDx
                            : static_cast<int>(tm.tmAveCharWidth);
                        cellH = static_cast<int>(tm.tmHeight);
                    } else {
                        cellW = minPosDx;
                    }
                    NfdComposeResult plainNfdRes{};
                    const bool plainNfdComposed = hasPlainNfdCand &&
                        ComposeNfdToNfcWithClusters(lpString, static_cast<size_t>(c), plainNfdRes) &&
                        plainNfdRes.changed && !plainNfdRes.nfcText.empty();
                    const size_t uLen = static_cast<size_t>(c);
                    int curLocalX = 0;
                    for (size_t pos = 0; pos < uLen; ++pos) {
                        if (plainNfdComposed && pos < plainNfdRes.origToNfcIdx.size()) {
                            const uint32_t nfcIdx = plainNfdRes.origToNfcIdx[pos];
                            if (nfcIdx < plainNfdRes.nfcWasComposedFromNfd.size() &&
                                plainNfdRes.nfcWasComposedFromNfd[nfcIdx] != 0u &&
                                plainNfdRes.nfcOrigStart[nfcIdx] == pos &&
                                plainNfdRes.nfcOrigLen[nfcIdx] >= 2u)
                            {
                                const size_t endPos = std::min(uLen, pos + static_cast<size_t>(plainNfdRes.nfcOrigLen[nfcIdx]));
                                size_t nfcEnd = nfcIdx + 1u;
                                while (nfcEnd < plainNfdRes.nfcOrigStart.size() && plainNfdRes.nfcOrigStart[nfcEnd] == pos) {
                                    ++nfcEnd;
                                }
                                auto cl = BuildConhostEmojiCluster(lpString, pos, endPos, lpDx, curLocalX, cellW);
                                const int origSumDx = cl.LogicalWidth();
                                if (cl.utf16Units >= 2u && origSumDx > 0) {
                                    localClusters.push_back(cl);
                                }
                                const int targetW = (cellW > 0)
                                    ? ComputeConhostNfcClusterWidth(plainNfdRes.nfcText.data() + nfcIdx, nfcEnd - nfcIdx, cellW)
                                    : 0;
                                if (targetW > 0 && origSumDx > targetW) {
                                    localCompactSpans.push_back(ConhostCompactSpan{ curLocalX, curLocalX + origSumDx, targetW });
                                }
                                curLocalX += origSumDx;
                                pos = endPos - 1u;
                                continue;
                            }
                        }
                        size_t endPos = pos;
                        bool shouldCompact = false, isKeycap = false, isRegional = false;
                        if (hasPlainEmojiCand && ScanConhostEmojiClusterAt(lpString, uLen, pos, endPos, shouldCompact, isKeycap, isRegional)) {
                            auto cl = BuildConhostEmojiCluster(lpString, pos, endPos, lpDx, curLocalX, cellW);
                            if (cl.utf16Units >= 2u && cl.LogicalWidth() > 0) {
                                localClusters.push_back(cl);
                            }
                            curLocalX += cl.LogicalWidth();
                            pos = endPos - 1u;
                        } else {
                            curLocalX += lpDx ? lpDx[pos] : cellW;
                        }
                    }
                }

                int shiftBefore = 0;
                {
                    std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                    shiftBefore = g_conhostLayout.OnTextRun(
                        dcKey, y, cellW, cellH, x, runLogicalRight,
                        localCompactSpans,
                        localClusters.empty() ? nullptr : &localClusters,
                        (options & ETO_GLYPH_INDEX) ? nullptr : lpString,
                        (options & ETO_GLYPH_INDEX) ? 0u : static_cast<size_t>(c),
                        lpDx,
                        bkCol);
                    SyncConhostAtomicFlagsLocked();
                }
                const bool hasOwnCompaction = !localCompactSpans.empty();
                if (shiftBefore > 0 || hasOwnCompaction) {
                    x -= shiftBefore;
                    if (lprect) {
                        conhostAdjRc = *lprect;
                        conhostAdjRc.left -= shiftBefore;
                        if (!allSpaces && !hasOwnCompaction) {
                            conhostAdjRc.right -= shiftBefore;
                        }
                        lprect = &conhostAdjRc;
                    }
                    enteredConhostRemap = true;
                }
            } else if (c == 0 && (options & ETO_OPAQUE) != 0 && lprect != nullptr && hasTracked) {
                ConhostRectTransformResult tr{};
                {
                    std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                    tr = g_conhostLayout.TransformOpaqueFillRect(
                        dcKey, lprect->left, lprect->top, lprect->right, lprect->bottom, bkCol);
                    SyncConhostAtomicFlagsLocked();
                }
                if (tr.modified) {
                    conhostAdjRc.left   = tr.left;
                    conhostAdjRc.top    = tr.top;
                    conhostAdjRc.right  = tr.right;
                    conhostAdjRc.bottom = tr.bottom;
                    lprect = &conhostAdjRc;
                    enteredConhostRemap = true;
                }
            }
        }
    }

    const bool prevRemap = enteredConhostRemap ? GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) : false;
    if (enteredConhostRemap) SetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap, true);
    auto restoreRemap = [&]() noexcept {
        if (enteredConhostRemap) SetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap, prevRemap);
    };

    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive()) {
        ReentrancyGuard guard;
        DWORD exCode = 0;
        if (SafeInvokeGdiRender(hdc, x, y, options, lprect, lpString, c, lpDx, nullptr, &exCode)) {
            restoreRemap();
            return TRUE;
        }
        if (exCode != 0) {
            state.RecordFaultAndTripBreaker(L"GDI::ExtTextOutW", exCode);
        }
    }
    // Never pass Saeot sentinel GIDs [0xFD00..0xFDFE] OR appended augmented SFNT GIDs [orig..aug)
    // to native GDI if saeot was toggled OFF or RenderGdiTextCore_Impl fell back (e.g. metafile/printer/rotated DC)!
    if ((options & ETO_GLYPH_INDEX) && lpString && c > 0 && c <= 8192) {
        const WORD* raw = reinterpret_cast<const WORD*>(lpString);
        uint32_t augOrig = 0u, augTotal = 0u;
        const bool hasAug = LookupCachedGdiAugRange(hdc, augOrig, augTotal);
        bool needSanitize = false;
        for (UINT i = 0; i < c; ++i) {
            const WORD g = raw[i];
            if (IsSaeotSentinelGlyph(g) || (hasAug && g >= augOrig && g < augTotal)) {
                needSanitize = true;
                break;
            }
        }
        if (needSanitize) {
            std::vector<WORD> sanitized(c);
            for (UINT i = 0; i < c; ++i) {
                const WORD g = raw[i];
                sanitized[i] = (IsSaeotSentinelGlyph(g) || (hasAug && g >= augOrig && g < augTotal)) ? 0u : g;
            }
            BOOL ok = origFn(hdc, x, y, options, lprect, reinterpret_cast<LPCWSTR>(sanitized.data()), c, lpDx);
            restoreRemap();
            return ok;
        }
    }
    BOOL ok = origFn(hdc, x, y, options, lprect, lpString, c, lpDx);
    restoreRemap();
    return ok;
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
    if (IsHookProcessTerminating()) {
        return origFnA(hdc, x, y, options, lprect, lpString, c, lpDx);
    }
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
    if (IsHookProcessTerminating()) {
        return origFn(hdc, x, y, lpString, c);
    }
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
    if (IsHookProcessTerminating()) {
        return origFn(hdc, x, y, lpString, c);
    }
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
    if (IsHookProcessTerminating()) {
        return origFn(hdc, ppt, nstrings);
    }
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

static bool RunContainsAnyEmoji(const WCHAR* chars, int cChars) noexcept {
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
        if (cp == 0xFE0Fu || (!IsSaeotSymbolCodepoint(cp) && IsEmojiCodepoint(cp))) return true;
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

    RuntimeFontSubPolicy activeSubPolicy{};
    const bool hasCustomPolicy = hasMeta &&
        LookupGdiFontSubPolicy(meta.fontInfo.hFont, meta.fontInfo.realizedFace, activeSubPolicy) &&
        activeSubPolicy.hasPolicy;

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

        const WORD g0 = pwLogClust[i];
        if (g0 >= static_cast<WORD>(cGlyphs)) {
            if (unitLen == 2) ++i;
            continue;
        }

        const bool nextIsEmojiVS = ((i + unitLen) < cChars && pwcChars[i + unitLen] == 0xFE0Fu);
        const bool nextIsTextVS  = ((i + unitLen) < cChars && pwcChars[i + unitLen] == 0xFE0Eu);

        auto patchMissingGlyphWithDynFace = [&](uint64_t fbFace, uint32_t fbGidx) {
            const uint16_t dynSent = EncodeDynFallbackSentinel(fbFace, fbGidx);
            if (dynSent != 0u) {
                pwOutGlyphs[g0] = dynSent;
                if (psva)        psva[g0].fZeroWidth = 0;
                if (pGlyphProps) pGlyphProps[g0].sva.fZeroWidth = 0;
                if (unitLen == 2) {
                    const WORD g1 = pwLogClust[i + 1];
                    if (g1 != g0 && g1 < static_cast<WORD>(cGlyphs) && pwOutGlyphs[g1] == 0u) {
                        pwOutGlyphs[g1] = kSaeotSentinelZero;
                        if (psva)        psva[g1].fZeroWidth = 1;
                        if (pGlyphProps) pGlyphProps[g1].sva.fZeroWidth = 1;
                    }
                }
            }
        };

        const SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
        const bool isExplicitEmojiKeyboard = (cat == SaeotSymbolCategory::AppleKeyboard && nextIsEmojiVS);
        if (cat == SaeotSymbolCategory::None || isExplicitEmojiKeyboard) {
            if (hasMeta && pwOutGlyphs[g0] == 0u) {
                // Always rescue missing color emojis via the system color emoji font FIRST —
                // even when a substitution rule pairs a monochrome SymbolsPunct companion font
                // or disables system-default fallback!
                bool rescued = false;
                if (!engine.IsColorFont(meta.fontInfo.faceKey) && !nextIsTextVS &&
                    (isExplicitEmojiKeyboard || IsEmojiCodepoint(cp) || nextIsEmojiVS)) {
                    uint64_t emFace = engine.EnsureSystemEmojiFace();
                    if (emFace != 0u && emFace != meta.fontInfo.faceKey) {
                        uint32_t emGidx = engine.GetGlyphIndex(emFace, cp);
                        if (emGidx != 0u && (engine.HasColorGlyph(emFace, emGidx) || cp >= 0x1F000u || nextIsEmojiVS)) {
                            patchMissingGlyphWithDynFace(emFace, emGidx);
                            rescued = true;
                        }
                    }
                }
                // Per-region companion fallback & system-default rescue for missing glyphs on substituted HFONTs!
                if (!rescued && hasCustomPolicy) {
                    uint64_t fbFace = 0;
                    uint32_t fbGidx = 0;
                    bool suppressed = false;
                    if (engine.ResolvePolicyFallbackGlyph(
                            activeSubPolicy, cp, nullptr, meta.fontInfo.charset, meta.fontInfo.faceKey,
                            fbFace, fbGidx, suppressed)) {
                        patchMissingGlyphWithDynFace(fbFace, fbGidx);
                    }
                }
            }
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
            if (hasMeta && meta.effPpemX > 0.5f && meta.effPpemY > 0.5f) {
                uint64_t useFace = 0u;
                uint32_t useGidx = 0u;
                if (ResolveUpgradedSaeotSymbolFaceAndGlyph(engine, meta.fontInfo, cp, symFace, useFace, useGidx)) {
                    const float monoFit = (useFace != meta.fontInfo.faceKey)
                        ? ComputeGdiMonospaceSymbolFitScale(engine, meta.fontInfo, meta.effPpemX, meta.effPpemY, useFace, useGidx)
                        : 1.0f;
                    const float mPpemX = meta.effPpemX * monoFit;
                    const float mPpemY = meta.effPpemY * monoFit;
                    if (auto cg = engine.RasterizeGlyph(useFace, useGidx, mPpemX, mPpemY,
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
        } else {
            uint64_t dynFace = 0;
            uint32_t dynGidx = 0;
            if (hasMeta && meta.effPpemX > 0.5f && meta.effPpemY > 0.5f &&
                DecodeDynFallbackSentinel(g, dynFace, dynGidx)) {
                const bool dynIsColor = engine.IsColorFont(dynFace);
                const uint32_t dynSynth = (dynIsColor || dynFace == symFace) ? kSynthNone : meta.fontInfo.synthFlags;
                if (auto cg = engine.RasterizeGlyph(dynFace, dynGidx, meta.effPpemX, meta.effPpemY,
                                                    0.0f, dynSynth, dynIsColor)) {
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

static bool RunHasAnyMissingGlyph(const WORD* glyphs, int cGlyphs) noexcept {
    if (!glyphs || cGlyphs <= 0) return false;
    for (int i = 0; i < cGlyphs; ++i) {
        if (glyphs[i] == 0u) return true;
    }
    return false;
}

static HRESULT WINAPI Hook_ScriptShape(
    HDC hdc, SCRIPT_CACHE* psc, const WCHAR* pwcChars, int cChars, int cMaxGlyphs,
    SCRIPT_ANALYSIS* psa, WORD* pwOutGlyphs, WORD* pwLogClust, SCRIPT_VISATTR* psva, int* pcGlyphs)
{
    if (IsHookProcessTerminating()) {
        return g_origScriptShape(hdc, psc, pwcChars, cChars, cMaxGlyphs, psa, pwOutGlyphs, pwLogClust, psva, pcGlyphs);
    }

    // Transparent NFD -> NFC shaping for Uniscribe (Explorer legacy views, Win32 file dialogs, DrawTextW & conhost.exe):
    // Composes NFD clusters and preserves exact 1:N pwLogClust so selection, caret & hit-testing stay 100% intact!
    if (!ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive() &&
        pwcChars && cChars >= 2 && cChars <= 8192)
    {
        const SaeotNfdRenderMode nfdMode = GetHookState().GetNfdRenderMode();
        if (nfdMode != kNfdRenderOff && MightContainNfdSequence(pwcChars, static_cast<size_t>(cChars))) {
            NfdComposeResult nfdRes{};
            if (ComposeNfdToNfcWithClusters(pwcChars, static_cast<size_t>(cChars), nfdRes) &&
                nfdRes.changed && !nfdRes.nfcText.empty())
            {
                const int nfcLen = static_cast<int>(nfdRes.nfcText.size());
                std::vector<WORD> tmpLogClust(static_cast<size_t>(nfcLen), 0u);
                HRESULT hrNfd = g_origScriptShape(
                    hdc, psc, nfdRes.nfcText.data(), nfcLen, cMaxGlyphs,
                    psa, pwOutGlyphs, tmpLogClust.data(), psva, pcGlyphs);
                if (SUCCEEDED(hrNfd) && pcGlyphs && *pcGlyphs > 0) {
                    // Verify none of the composed NFC clusters mapped to missing glyph 0 (.notdef)
                    bool allComposedSupported = true;
                    for (int ej = 0; ej < nfcLen; ++ej) {
                        if (nfdRes.nfcWasComposedFromNfd[static_cast<size_t>(ej)] != 0u) {
                            const WORD g = tmpLogClust[static_cast<size_t>(ej)];
                            if (g >= static_cast<WORD>(*pcGlyphs) || pwOutGlyphs[g] == 0u) {
                                allComposedSupported = false;
                                break;
                            }
                        }
                    }
                    if (allComposedSupported) {
                        ClearCurrentThreadUniscribeFallbackBypass();
                        if (pwLogClust) {
                            for (int i = 0; i < cChars; ++i) {
                                pwLogClust[i] = tmpLogClust[nfdRes.origToNfcIdx[static_cast<size_t>(i)]];
                            }
                        }
                        if (nfdMode == kNfdRenderNfcDotted) {
                            std::vector<uint8_t> glyphIsNfd(static_cast<size_t>(*pcGlyphs), 0u);
                            for (int ej = 0; ej < nfcLen; ++ej) {
                                if (nfdRes.nfcWasComposedFromNfd[static_cast<size_t>(ej)] == 0u) continue;
                                const WORD g = tmpLogClust[static_cast<size_t>(ej)];
                                if (g < static_cast<WORD>(*pcGlyphs)) {
                                    glyphIsNfd[g] = 1u;
                                }
                            }
                            HFONT hF = hdc ? static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT)) : nullptr;
                            RecordGdiNfdGlyphRun(hF, pwOutGlyphs, *pcGlyphs, glyphIsNfd);
                        }
                        return hrNfd;
                    }
                }
            }
        }
    }

    HRESULT hr = g_origScriptShape(hdc, psc, pwcChars, cChars, cMaxGlyphs, psa, pwOutGlyphs, pwLogClust, psva, pcGlyphs);
    if (SUCCEEDED(hr)) {
        ClearCurrentThreadUniscribeFallbackBypass();
    }
    if (hr == USP_E_SCRIPT_NOT_IN_FONT && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive()) {
        ReentrancyGuard guard;
        ArmUniscribeFallbackCreateFontBypass(hdc, psc);
    } else if (SUCCEEDED(hr) && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive() &&
        pcGlyphs && *pcGlyphs > 0 &&
        (RunContainsAnySaeotSymbol(pwcChars, cChars) || RunHasAnyMissingGlyph(pwOutGlyphs, *pcGlyphs))) {
        ReentrancyGuard guard;
        if (RunContainsAnySaeotSymbol(pwcChars, cChars) ||
            HasActiveRuntimeFontSubstitution(GetHookState().GetCurrentGeneration()) ||
            RunContainsAnyEmoji(pwcChars, cChars)) {
            SafePatchScriptShape(hdc, psc, pwcChars, cChars, psa, pwOutGlyphs, pwLogClust, psva, nullptr, *pcGlyphs);
        }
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

struct CachedGdiDligGuardEntry {
    DWORD gsubSize = 0;
    bool hasCjkSqDlig = false;
};
static std::mutex g_gdiDligGuardMutex;
static std::unordered_map<HFONT, CachedGdiDligGuardEntry> g_gdiDligGuardCache;

static bool HdcFontHasCjkSquareUnitDlig(HDC hdc) noexcept {
    if (!hdc) return false;
    HFONT hFont = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    if (!hFont) return false;

    FnGetFontData nativeGetFontData = GetNativeGetFontDataFn();
    if (!nativeGetFontData) return false;

    constexpr DWORD kTagGsub = static_cast<DWORD>('G') |
                               (static_cast<DWORD>('S') << 8) |
                               (static_cast<DWORD>('U') << 16) |
                               (static_cast<DWORD>('B') << 24);
    const DWORD gsubSize = nativeGetFontData(hdc, kTagGsub, 0u, nullptr, 0u);
    if (gsubSize == GDI_ERROR || gsubSize < 10u || gsubSize > 16u * 1024u * 1024u) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiDligGuardMutex);
        auto it = g_gdiDligGuardCache.find(hFont);
        if (it != g_gdiDligGuardCache.end() && it->second.gsubSize == gsubSize) {
            return it->second.hasCjkSqDlig;
        }
    }

    bool result = false;
    wchar_t sentinelW[kCjkSquareUnitDligSentinelCount]{};
    for (size_t i = 0; i < kCjkSquareUnitDligSentinelCount; ++i) {
        sentinelW[i] = static_cast<wchar_t>(kCjkSquareUnitDligSentinels[i]);
    }
    WORD sentinelGids[kCjkSquareUnitDligSentinelCount]{};
    const DWORD giRes = GetGlyphIndicesW(
        hdc, sentinelW, static_cast<int>(kCjkSquareUnitDligSentinelCount),
        sentinelGids, GGI_MARK_NONEXISTING_GLYPHS);
    if (giRes != GDI_ERROR) {
        bool anyPresent = false;
        for (size_t i = 0; i < kCjkSquareUnitDligSentinelCount; ++i) {
            if (sentinelGids[i] == 0xFFFFu) {
                sentinelGids[i] = 0u;
            } else if (sentinelGids[i] != 0u) {
                anyPresent = true;
            }
        }
        if (anyPresent) {
            std::vector<uint8_t> gsubBuf(gsubSize);
            if (nativeGetFontData(hdc, kTagGsub, 0u, gsubBuf.data(), gsubSize) == gsubSize) {
                result = SfntGsubHasCjkSquareUnitDlig(
                    gsubBuf.data(), gsubBuf.size(),
                    sentinelGids, kCjkSquareUnitDligSentinelCount);
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiDligGuardMutex);
        if (g_gdiDligGuardCache.size() > 512u) {
            g_gdiDligGuardCache.clear();
        }
        g_gdiDligGuardCache[hFont] = { gsubSize, result };
    }
    return result;
}

static HRESULT WINAPI Hook_ScriptShapeOpenType(
    HDC hdc, SCRIPT_CACHE* psc, SCRIPT_ANALYSIS* psa, OPENTYPE_TAG tagScript, OPENTYPE_TAG tagLangSys,
    int* rcRangeChars, TEXTRANGE_PROPERTIES** rpRangeProperties, int cRanges,
    const WCHAR* pwcChars, int cChars, int cMaxGlyphs,
    WORD* pwLogClust, SCRIPT_CHARPROP* pCharProps, WORD* pwOutGlyphs, SCRIPT_GLYPHPROP* pOutGlyphProps, int* pcGlyphs)
{
    if (IsHookProcessTerminating()) {
        return g_origScriptShapeOpenType(
            hdc, psc, psa, tagScript, tagLangSys, rcRangeChars, rpRangeProperties, cRanges,
            pwcChars, cChars, cMaxGlyphs, pwLogClust, pCharProps, pwOutGlyphs, pOutGlyphProps, pcGlyphs);
    }
    TEXTRANGE_PROPERTIES** effectiveRangeProps = rpRangeProperties;
    std::vector<OPENTYPE_FEATURE_RECORD> modRecords;
    std::vector<TEXTRANGE_PROPERTIES> modProps;
    std::vector<TEXTRANGE_PROPERTIES*> modPropPtrs;

    if (rpRangeProperties && cRanges > 0 && hdc &&
        !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive()) {
        constexpr OPENTYPE_TAG kTagDlig = static_cast<OPENTYPE_TAG>('d') |
                                          (static_cast<OPENTYPE_TAG>('l') << 8) |
                                          (static_cast<OPENTYPE_TAG>('i') << 16) |
                                          (static_cast<OPENTYPE_TAG>('g') << 24);
        bool hasActiveDlig = false;
        size_t totalRecs = 0;
        for (int r = 0; r < cRanges; ++r) {
            const TEXTRANGE_PROPERTIES* rp = rpRangeProperties[r];
            if (!rp || !rp->potfRecords || rp->cotfRecords <= 0) continue;
            totalRecs += static_cast<size_t>(rp->cotfRecords);
            if (!hasActiveDlig) {
                for (int fi = 0; fi < rp->cotfRecords; ++fi) {
                    if (rp->potfRecords[fi].tagFeature == kTagDlig &&
                        rp->potfRecords[fi].lParameter != 0) {
                        hasActiveDlig = true;
                        break;
                    }
                }
            }
        }
        if (hasActiveDlig && totalRecs <= 4096u) {
            ReentrancyGuard guard;
            if (HdcFontHasCjkSquareUnitDlig(hdc)) {
                modRecords.reserve(totalRecs);
                modProps.resize(static_cast<size_t>(cRanges));
                modPropPtrs.assign(static_cast<size_t>(cRanges), nullptr);
                for (int r = 0; r < cRanges; ++r) {
                    const TEXTRANGE_PROPERTIES* rp = rpRangeProperties[r];
                    if (!rp) continue;
                    const size_t baseIdx = modRecords.size();
                    if (rp->potfRecords && rp->cotfRecords > 0) {
                        for (int fi = 0; fi < rp->cotfRecords; ++fi) {
                            OPENTYPE_FEATURE_RECORD rec = rp->potfRecords[fi];
                            if (rec.tagFeature == kTagDlig) {
                                rec.lParameter = 0;
                            }
                            modRecords.push_back(rec);
                        }
                        modProps[static_cast<size_t>(r)].potfRecords = modRecords.data() + baseIdx;
                        modProps[static_cast<size_t>(r)].cotfRecords = rp->cotfRecords;
                    } else {
                        modProps[static_cast<size_t>(r)].potfRecords = nullptr;
                        modProps[static_cast<size_t>(r)].cotfRecords = 0;
                    }
                    modPropPtrs[static_cast<size_t>(r)] = &modProps[static_cast<size_t>(r)];
                }
                effectiveRangeProps = modPropPtrs.data();
            }
        }
    }

    // Transparent NFD -> NFC shaping for ScriptShapeOpenType (preserving exact 1:N pwLogClust & pCharProps, including conhost.exe!)
    if (!ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive() &&
        pwcChars && cChars >= 2 && cChars <= 8192)
    {
        const SaeotNfdRenderMode nfdMode = GetHookState().GetNfdRenderMode();
        if (nfdMode != kNfdRenderOff && MightContainNfdSequence(pwcChars, static_cast<size_t>(cChars))) {
            NfdComposeResult nfdRes{};
            if (ComposeNfdToNfcWithClusters(pwcChars, static_cast<size_t>(cChars), nfdRes) &&
                nfdRes.changed && !nfdRes.nfcText.empty())
            {
                const int nfcLen = static_cast<int>(nfdRes.nfcText.size());
                std::vector<int> adjRangeChars;
                int* effRcRangeChars = rcRangeChars;
                if (rcRangeChars && cRanges > 0) {
                    adjRangeChars.assign(static_cast<size_t>(cRanges), 0);
                    int origPos = 0;
                    int prevNfcEnd = 0;
                    for (int r = 0; r < cRanges; ++r) {
                        const int origEnd = std::min(cChars, origPos + rcRangeChars[r]);
                        int nfcEnd = prevNfcEnd;
                        if (origEnd >= cChars) {
                            nfcEnd = nfcLen;
                        } else if (origEnd > origPos) {
                            nfcEnd = std::min(nfcLen, static_cast<int>(nfdRes.origToNfcIdx[static_cast<size_t>(origEnd - 1)]) + 1);
                        }
                        adjRangeChars[static_cast<size_t>(r)] = std::max(0, nfcEnd - prevNfcEnd);
                        prevNfcEnd = nfcEnd;
                        origPos = origEnd;
                    }
                    effRcRangeChars = adjRangeChars.data();
                }

                std::vector<WORD> tmpLogClust(static_cast<size_t>(nfcLen), 0u);
                std::vector<SCRIPT_CHARPROP> tmpCharProps(static_cast<size_t>(nfcLen));
                HRESULT hrNfd = g_origScriptShapeOpenType(
                    hdc, psc, psa, tagScript, tagLangSys, effRcRangeChars, effectiveRangeProps, cRanges,
                    nfdRes.nfcText.data(), nfcLen, cMaxGlyphs,
                    tmpLogClust.data(), tmpCharProps.data(), pwOutGlyphs, pOutGlyphProps, pcGlyphs);
                if (SUCCEEDED(hrNfd) && pcGlyphs && *pcGlyphs > 0) {
                    bool allComposedSupported = true;
                    for (int ej = 0; ej < nfcLen; ++ej) {
                        if (nfdRes.nfcWasComposedFromNfd[static_cast<size_t>(ej)] != 0u) {
                            const WORD g = tmpLogClust[static_cast<size_t>(ej)];
                            if (g >= static_cast<WORD>(*pcGlyphs) || pwOutGlyphs[g] == 0u) {
                                allComposedSupported = false;
                                break;
                            }
                        }
                    }
                    if (allComposedSupported) {
                        ClearCurrentThreadUniscribeFallbackBypass();
                        for (int i = 0; i < cChars; ++i) {
                            const uint32_t ej = nfdRes.origToNfcIdx[static_cast<size_t>(i)];
                            if (pwLogClust) pwLogClust[i] = tmpLogClust[ej];
                            if (pCharProps) pCharProps[i] = tmpCharProps[ej];
                        }
                        if (nfdMode == kNfdRenderNfcDotted) {
                            std::vector<uint8_t> glyphIsNfd(static_cast<size_t>(*pcGlyphs), 0u);
                            for (int ej = 0; ej < nfcLen; ++ej) {
                                if (nfdRes.nfcWasComposedFromNfd[static_cast<size_t>(ej)] == 0u) continue;
                                const WORD g = tmpLogClust[static_cast<size_t>(ej)];
                                if (g < static_cast<WORD>(*pcGlyphs)) {
                                    glyphIsNfd[g] = 1u;
                                }
                            }
                            HFONT hF = hdc ? static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT)) : nullptr;
                            RecordGdiNfdGlyphRun(hF, pwOutGlyphs, *pcGlyphs, glyphIsNfd);
                        }
                        return hrNfd;
                    }
                }
            }
        }
    }

    HRESULT hr = g_origScriptShapeOpenType(
        hdc, psc, psa, tagScript, tagLangSys, rcRangeChars, effectiveRangeProps, cRanges,
        pwcChars, cChars, cMaxGlyphs, pwLogClust, pCharProps, pwOutGlyphs, pOutGlyphProps, pcGlyphs);
    if (SUCCEEDED(hr)) {
        ClearCurrentThreadUniscribeFallbackBypass();
    }
    if (hr == USP_E_SCRIPT_NOT_IN_FONT && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive()) {
        ReentrancyGuard guard;
        ArmUniscribeFallbackCreateFontBypass(hdc, psc);
    } else if (SUCCEEDED(hr) && !ReentrancyGuard::IsInsideHook() && GetHookState().IsGdiActive() &&
        pcGlyphs && *pcGlyphs > 0 &&
        (RunContainsAnySaeotSymbol(pwcChars, cChars) || RunHasAnyMissingGlyph(pwOutGlyphs, *pcGlyphs))) {
        ReentrancyGuard guard;
        if (RunContainsAnySaeotSymbol(pwcChars, cChars) ||
            HasActiveRuntimeFontSubstitution(GetHookState().GetCurrentGeneration()) ||
            RunContainsAnyEmoji(pwcChars, cChars)) {
            SafePatchScriptShape(hdc, psc, pwcChars, cChars, psa, pwOutGlyphs, pwLogClust, nullptr, pOutGlyphProps, *pcGlyphs);
        }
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
    if (IsHookProcessTerminating()) {
        return g_origScriptPlace(hdc, psc, pwGlyphs, cGlyphs, psva, psa, piAdvance, pGoffset, pABC);
    }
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
    if (IsHookProcessTerminating()) {
        return g_origScriptPlaceOpenType(
            hdc, psc, psa, tagScript, tagLangSys, rcRangeChars, rpRangeProperties, cRanges,
            pwcChars, pwLogClust, pCharProps, cChars, pwGlyphs, pGlyphProps, cGlyphs,
            piAdvance, pGoffset, pABC);
    }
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
    if (IsHookProcessTerminating()) {
        return g_origScriptFreeCache(psc);
    }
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
    if (IsHookProcessTerminating()) {
        return g_origScriptTextOut(hdc, psc, x, y, fuOptions, lprc, psa, pwcReserved,
                                   iReserved, pwGlyphs, cGlyphs, piAdvance, piJustify, pGoffset);
    }
    auto& state = GetHookState();
    // Skip logical-order RTL runs (let Uniscribe reorder them safely); handle all visual/LTR/CJK/Emoji runs!
    bool isLogicalRtl = (psa && psa->fRTL && psa->fLogicalOrder);
    const bool noGlyphIndex = (psa && psa->fNoGlyphIndex != 0);
    if (!ReentrancyGuard::IsInsideHook() && state.IsGdiActive() &&
        hdc && psa && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192 && !isLogicalRtl)
    {
        ReentrancyGuard guard;
        DWORD exCode = 0;
        const INT* adv     = piJustify ? piJustify : piAdvance;
        const INT* origAdv = (piJustify && piAdvance && piJustify != piAdvance) ? piAdvance : nullptr;
        // CRITICAL: When psa->fNoGlyphIndex is set (e.g. Batang/Dotum/Gulim/legacy CJK fonts and
        // SCRIPT_UNDEFINED runs in ChooseFont / SQL Server Profiler / MFC / Win32 controls),
        // pwGlyphs holds RAW UTF-16 character codes rather than glyph indices! Never set ETO_GLYPH_INDEX then.
        UINT opts = (fuOptions & ~(ETO_PDY | ETO_GLYPH_INDEX)) | (noGlyphIndex ? 0u : ETO_GLYPH_INDEX);
        if (SafeInvokeGdiRender(hdc, x, y, opts, lprc,
                                reinterpret_cast<LPCWSTR>(pwGlyphs),
                                static_cast<UINT>(cGlyphs),
                                adv, pGoffset, &exCode, origAdv)) {
            return S_OK;
        }
        if (exCode != 0) {
            state.RecordFaultAndTripBreaker(L"Uniscribe::ScriptTextOut", exCode);
        }
    }
    if (!noGlyphIndex && pwGlyphs && cGlyphs > 0 && cGlyphs <= 8192) {
        uint32_t augOrig = 0u, augTotal = 0u;
        const bool hasAug = LookupCachedGdiAugRange(hdc, augOrig, augTotal);
        bool needSanitize = false;
        for (int i = 0; i < cGlyphs; ++i) {
            const WORD g = pwGlyphs[i];
            if (IsSaeotSentinelGlyph(g) || (hasAug && g >= augOrig && g < augTotal)) {
                needSanitize = true;
                break;
            }
        }
        if (needSanitize) {
            std::vector<WORD> sanitized(static_cast<size_t>(cGlyphs));
            for (int i = 0; i < cGlyphs; ++i) {
                const WORD g = pwGlyphs[i];
                sanitized[i] = (IsSaeotSentinelGlyph(g) || (hasAug && g >= augOrig && g < augTotal)) ? 0u : g;
            }
            return g_origScriptTextOut(hdc, psc, x, y, fuOptions, lprc, psa, pwcReserved,
                                       iReserved, sanitized.data(), cGlyphs, piAdvance, piJustify, pGoffset);
        }
    }
    return g_origScriptTextOut(hdc, psc, x, y, fuOptions, lprc, psa, pwcReserved,
                               iReserved, pwGlyphs, cGlyphs, piAdvance, piJustify, pGoffset);
}

// ============================================================================
// Uniscribe ScriptStringAnalyse / ScriptStringOut / ScriptStringFree Hooks
// 1. In conhost.exe / OpenConsole.exe, legacy cell allocation assigns 4–11 columns
//    per ZWJ / skin-tone / keycap / regional-indicator emoji cluster, inflating piDx
//    into huge empty voids. Compacting multi-codepoint emoji piDx back to standard
//    2-cell width restores crisp uniform console spacing!
// 2. For keycap emojis ([0-9#*] + optional U+FE0F + U+20E3) with piDx, Uniscribe
//    keeps the base digit in the monospace font and falls back U+FE0F+U+20E3 to a
//    Microsoft Sans Serif .notdef tofu box. Substituting length-preserving spaces
//    during layout and drawing the shaped full-color keycap in ScriptStringOut
//    eliminates tofu boxes and renders authentic 0️⃣..9️⃣ / #️⃣ / *️⃣ color emojis!
// ============================================================================
struct SsaKeycapOverlay {
    int          cpStart = 0;
    int          slotW   = 0;
    std::wstring seq;
};
struct SsaKeycapRecord {
    HDC hdc      = nullptr;
    int cellW    = 0;
    int cellH    = 0;
    int origRunW = 0;
    std::vector<SsaKeycapOverlay>    overlays;
    std::vector<ConhostCompactSpan>  compactSpans;
    std::vector<ConhostEmojiCluster> clusters;
    std::wstring                     rawText;
    std::vector<int>                 origDx;
};

static std::mutex g_ssaKeycapMutex;
static std::unordered_map<SCRIPT_STRING_ANALYSIS, SsaKeycapRecord> g_ssaKeycapMap;
static std::atomic<size_t> g_ssaKeycapCount{ 0 };

static bool QuickHasMultiCodepointEmojiCandidate(const WCHAR* s, int len) noexcept {
    if (!s || len <= 1) return false;
    for (int i = 0; i < len; ++i) {
        const WCHAR w = s[i];
        if (w == 0x200Du || w == 0x20E3u || w == 0xD83Cu || w == 0xDB40u) {
            return true;
        }
    }
    return false;
}

static inline bool QuickHasAnySaeotSymbol(const WCHAR* s, int len) noexcept {
    if (!s || len <= 0) return false;
    for (int i = 0; i < len; ++i) {
        const uint16_t w = static_cast<uint16_t>(s[i]);
        if (w >= 0xE000u && w <= 0xF8FFu) {
            if (ClassifySaeotSymbol(w) != SaeotSymbolCategory::None) return true;
        } else if (w >= 0x21E7u && w <= 0x2713u) {
            if (ClassifySaeotSymbol(w) != SaeotSymbolCategory::None) return true;
        } else if (w == 0xDB80u && (i + 1) < len) {
            const uint16_t lo = static_cast<uint16_t>(s[i + 1]);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                const uint32_t cp = 0x10000u + ((static_cast<uint32_t>(w - 0xD800u) << 10) | (lo - 0xDC00u));
                if (ClassifySaeotSymbol(cp) != SaeotSymbolCategory::None) return true;
            }
        }
    }
    return false;
}

static inline bool RangeMayContainBmpSaeotSymbol(UINT first, UINT last) noexcept {
    if (last < first) return false;
    return (first <= 0xF8FFu && last >= 0xE000u) ||
           (first <= 0x2713u && last >= 0x21E7u);
}

struct GdiSaeotMetricCtx {
    CachedGdiFontInfo fontInfo{};
    uint64_t symFace = 0;
    float scaleX = 1.0f;
    float effPpemX = 0.0f;
    float effPpemY = 0.0f;
    bool ready = false;
};

static bool PrepareGdiSaeotMetricCtx(HDC hdc, GdiSaeotMetricCtx& ctx) noexcept {
    if (!hdc) return false;
    TEXTMETRICW tm{};
    if (!ResolveGdiFont(hdc, ctx.fontInfo, tm)) return false;
    const auto& fi = ctx.fontInfo;
    if (!fi.supported || fi.isRasterFont || fi.isIconFont || fi.isSaeotSymbolsFace ||
        fi.ppemX < 1.0f || fi.ppem < 1.0f) {
        return false;
    }
    auto& engine = GetGlobalEngine();
    if (engine.GetFaceGlyphCount(fi.faceKey) >= kSaeotSentinelBase) return false;
    ctx.symFace = engine.EnsureSaeotSymbolsFallbackFace();
    if (ctx.symFace == 0u) return false;

    float sx = 1.0f, sy = 1.0f;
    if (GetGraphicsMode(hdc) == GM_ADVANCED) {
        XFORM xf{};
        if (GetWorldTransform(hdc, &xf) && xf.eM11 > 0.001f && xf.eM22 > 0.001f) {
            sx = xf.eM11;
            sy = xf.eM22;
        }
    }
    ctx.scaleX   = sx;
    ctx.effPpemX = fi.ppemX * sx;
    ctx.effPpemY = fi.ppem  * sy;
    ctx.ready    = (ctx.effPpemX > 0.5f && ctx.effPpemY > 0.5f);
    return ctx.ready;
}

static bool TryComputeUpgradedSaeotSymbolMetrics(
    const GdiSaeotMetricCtx& ctx,
    uint32_t cp,
    bool nextIsEmojiVS,
    int& outAdv,
    ABC* outAbc = nullptr) noexcept
{
    if (!ctx.ready || nextIsEmojiVS) return false;
    const SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
    if (cat == SaeotSymbolCategory::None) return false;

    auto& engine = GetGlobalEngine();
    const auto& fi = ctx.fontInfo;
    // NOTE: ResolveGdiFont loads a symbol-augmented SFNT (hasAugmentedSfnt=true) for eligible
    // GDI processes where appended Saeot Symbols live at GID >= origGlyphCount, while Windows
    // kernel GDI (win32k) still uses the un-augmented system font where those glyphs are missing!
    const uint32_t hostGidx = engine.GetGlyphIndex(fi.faceKey, cp);
    const bool missingInKernelGdi =
        (hostGidx == 0u) ||
        (fi.hasAugmentedSfnt && hostGidx >= fi.origGlyphCount);
    const bool shouldUpgrade =
        missingInKernelGdi ||
        fi.isSegoeUiSymbol ||
        (fi.isKbdFallbackFont && cat == SaeotSymbolCategory::AppleKeyboard);
    if (!shouldUpgrade) return false;

    uint64_t symFaceCache = ctx.symFace;
    uint64_t useFace = 0u;
    uint32_t useGidx = 0u;
    if (!ResolveUpgradedSaeotSymbolFaceAndGlyph(engine, fi, cp, symFaceCache, useFace, useGidx)) {
        return false;
    }
    const float monoFit = (useFace != fi.faceKey)
        ? ComputeGdiMonospaceSymbolFitScale(engine, fi, ctx.effPpemX, ctx.effPpemY, useFace, useGidx)
        : 1.0f;
    auto cg = engine.RasterizeGlyph(useFace, useGidx, ctx.effPpemX * monoFit, ctx.effPpemY * monoFit, 0.0f, kSynthNone, false);
    if (!cg) return false;

    const int adv = std::max(1, static_cast<int>(std::lround(
        (static_cast<float>(cg->advanceX26_6) / 64.0f) / ctx.scaleX)));
    outAdv = adv;
    if (outAbc) {
        const int a  = static_cast<int>(std::lround(static_cast<float>(cg->bearingX) / ctx.scaleX));
        const UINT b = static_cast<UINT>(std::max(0, static_cast<int>(std::lround(static_cast<float>(cg->width) / ctx.scaleX))));
        const int c  = adv - a - static_cast<int>(b);
        *outAbc = { a, b, c };
    }
    return true;
}

struct SsaSymbolWidthAdj {
    int idx = 0;
    int unitLen = 1;
    int adv = 0;
};

static bool CollectSsaSymbolWidthAdjustments(
    HDC hdc,
    const WCHAR* wStr,
    int cString,
    std::vector<SsaSymbolWidthAdj>& outAdjs) noexcept
{
    outAdjs.clear();
    GdiSaeotMetricCtx ctx{};
    if (!PrepareGdiSaeotMetricCtx(hdc, ctx)) return false;

    for (int i = 0; i < cString; ++i) {
        uint32_t cp = static_cast<uint32_t>(wStr[i]);
        int unitLen = 1;
        if (cp >= 0xD800u && cp <= 0xDBFFu && (i + 1) < cString) {
            const uint32_t lo = static_cast<uint32_t>(wStr[i + 1]);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                unitLen = 2;
            }
        }
        const bool nextIsEmojiVS = ((i + unitLen) < cString && wStr[i + unitLen] == 0xFE0Fu);
        int symAdv = 0;
        if (TryComputeUpgradedSaeotSymbolMetrics(ctx, cp, nextIsEmojiVS, symAdv)) {
            outAdjs.push_back({ i, unitLen, symAdv });
        }
        if (unitLen == 2) ++i;
    }
    return !outAdjs.empty();
}

static HRESULT WINAPI Hook_ScriptStringAnalyse(
    HDC hdc,
    const void* pString,
    int cString,
    int cGlyphs,
    int iCharset,
    DWORD dwFlags,
    int iReqWidth,
    SCRIPT_CONTROL* psControl,
    SCRIPT_STATE* psState,
    const int* piDx,
    SCRIPT_TABDEF* pTabdef,
    const BYTE* pbInClass,
    SCRIPT_STRING_ANALYSIS* pssa)
{
    if (IsHookProcessTerminating()) {
        return g_origScriptStringAnalyse(
            hdc, pString, cString, cGlyphs, iCharset, dwFlags, iReqWidth,
            psControl, psState, piDx, pTabdef, pbInClass, pssa);
    }
    auto& state = GetHookState();
    if (hdc && !ReentrancyGuard::IsInsideHook() && state.IsGdiActive() && !IsCurrentProcessWpfRuntime()) {
        LastErrorGuard leGuard;
        ReentrancyGuard guard;
        const LONG curGen = state.GetCurrentGeneration();
        if (HasActiveRuntimeFontSubstitution(curGen)) {
            ObserveHdcPreSubNativeFont(hdc, curGen);
        }
    }

    // Proper Uniscribe metric propagation for Saeot Symbols (Apple Logo U+F8FF, Apple Keyboard,
    // Nintendo, Linux Tux): Windows 11 gdi32full!ScriptStringAnalyse calls exported ScriptShape
    // (which upgrades missing symbols to 0xFD00..0xFDFF sentinels) but calls its INTERNAL placement
    // routine rather than exported ScriptPlace/GetCharWidthI, causing win32k to measure unknown
    // sentinels using the host font's .notdef width (e.g. 18px in Noto Sans KR -> trailing fake
    // space, or 9px in Segoe UI -> clipping/overlap!). Reading OS logical widths via official
    // ScriptStringGetLogicalWidths, substituting ONLY the upgraded Saeot Symbol slots with exact
    // Saeot Symbols hmtx advances, and passing official piDx keeps DrawTextExW, Desktop icons,
    // menus, SSA_FIT ellipsis, ScriptString_pSize, CPtoX & XtoCP 100% consistent!
    if (!GetHookTlsFlag2(HookTlsFlag2::InSsaSymbolDxPass) &&
        !ReentrancyGuard::IsInsideHook() &&
        state.IsGdiActive() &&
        hdc && pString && pssa && piDx == nullptr &&
        iCharset == -1 &&
        cString >= 1 && cString <= 4096 &&
        (dwFlags & SSA_GLYPHS) != 0 &&
        (dwFlags & SSA_PASSWORD) == 0 &&
        g_pScriptStringGetLogicalWidths != nullptr &&
        g_origScriptStringFree != nullptr)
    {
        const WCHAR* wStr = static_cast<const WCHAR*>(pString);
        if (QuickHasAnySaeotSymbol(wStr, cString)) {
            bool skipSpecial = false;
            if ((dwFlags & SSA_TAB) != 0) {
                for (int k = 0; k < cString; ++k) {
                    if (wStr[k] == L'\t') { skipSpecial = true; break; }
                }
            }
            if (!skipSpecial && (dwFlags & (SSA_HOTKEY | SSA_HIDEHOTKEY)) != 0) {
                for (int k = 0; k < cString; ++k) {
                    if (wStr[k] == L'&') { skipSpecial = true; break; }
                }
            }
            if (!skipSpecial) {
                std::vector<SsaSymbolWidthAdj> adjs;
                {
                    LastErrorGuard leGuard;
                    ReentrancyGuard guard;
                    state.SyncEngineConfig();
                    CollectSsaSymbolWidthAdjustments(hdc, wStr, cString, adjs);
                }
                if (!adjs.empty()) {
                    SetHookTlsFlag2(HookTlsFlag2::InSsaSymbolDxPass, true);
                    const DWORD probeFlags = dwFlags & ~(SSA_FIT | SSA_CLIP);
                    SCRIPT_STRING_ANALYSIS probeSsa = nullptr;
                    HRESULT probeHr = g_origScriptStringAnalyse(
                        hdc, pString, cString, cGlyphs, iCharset, probeFlags, 0,
                        psControl, psState, nullptr, pTabdef, pbInClass, &probeSsa);
                    if (SUCCEEDED(probeHr) && probeSsa) {
                        std::vector<int> logicalWidths(static_cast<size_t>(cString), 0);
                        const HRESULT lwHr = g_pScriptStringGetLogicalWidths(probeSsa, logicalWidths.data());
                        if (SUCCEEDED(lwHr)) {
                            bool anyChanged = false;
                            for (const auto& a : adjs) {
                                if (a.idx >= 0 && a.idx < cString) {
                                    if (logicalWidths[static_cast<size_t>(a.idx)] != a.adv) {
                                        logicalWidths[static_cast<size_t>(a.idx)] = a.adv;
                                        anyChanged = true;
                                    }
                                    if (a.unitLen == 2 && (a.idx + 1) < cString &&
                                        logicalWidths[static_cast<size_t>(a.idx + 1)] != 0) {
                                        logicalWidths[static_cast<size_t>(a.idx + 1)] = 0;
                                        anyChanged = true;
                                    }
                                }
                            }
                            if (!anyChanged && probeFlags == dwFlags) {
                                *pssa = probeSsa;
                                SetHookTlsFlag2(HookTlsFlag2::InSsaSymbolDxPass, false);
                                return probeHr;
                            }
                            g_origScriptStringFree(&probeSsa);
                            if (anyChanged) {
                                int effLen = cString;
                                DWORD effFlags = dwFlags;
                                int effReqWidth = iReqWidth;
                                if ((dwFlags & SSA_CLIP) != 0) {
                                    // Stock Uniscribe computes SSA_CLIP truncation from raw unadjusted
                                    // glyph advances BEFORE applying piDx, which would overflow when the
                                    // host .notdef is narrower than Saeot Symbols (e.g. Segoe UI 9px vs 15px)
                                    // or clip prematurely when .notdef is wider (e.g. Noto Sans KR 18px vs 15px).
                                    // Compute the exact cluster-safe prefix length from patched logicalWidths
                                    // and pass that prefix cleanly through official ScriptStringAnalyse.
                                    int sum = 0;
                                    int clipLen = 0;
                                    if (iReqWidth > 0) {
                                        while (clipLen < cString) {
                                            int stepLen = 1;
                                            int stepW = logicalWidths[static_cast<size_t>(clipLen)];
                                            if (clipLen + 1 < cString &&
                                                wStr[clipLen] >= 0xD800u && wStr[clipLen] <= 0xDBFFu &&
                                                wStr[clipLen + 1] >= 0xDC00u && wStr[clipLen + 1] <= 0xDFFFu) {
                                                stepLen = 2;
                                                stepW += logicalWidths[static_cast<size_t>(clipLen + 1)];
                                            }
                                            if (sum + stepW > iReqWidth) {
                                                break;
                                            }
                                            sum += stepW;
                                            clipLen += stepLen;
                                        }
                                    }
                                    if (clipLen == 0) {
                                        effReqWidth = 0;
                                    } else {
                                        effLen = clipLen;
                                        effFlags = dwFlags & ~SSA_CLIP;
                                        if ((effFlags & SSA_FIT) == 0) {
                                            effReqWidth = 0;
                                        }
                                    }
                                }
                                HRESULT hr2 = g_origScriptStringAnalyse(
                                    hdc, pString, effLen, cGlyphs, iCharset, effFlags, effReqWidth,
                                    psControl, psState, logicalWidths.data(), pTabdef, pbInClass, pssa);
                                SetHookTlsFlag2(HookTlsFlag2::InSsaSymbolDxPass, false);
                                return hr2;
                            }
                        } else {
                            g_origScriptStringFree(&probeSsa);
                        }
                    }
                    SetHookTlsFlag2(HookTlsFlag2::InSsaSymbolDxPass, false);
                }
            }
        }
    }

    const bool isConhost = IsConhostHookProcess();
    const bool emojiEnabled = (state.GetEffectiveConfig().enableColorEmoji != 0);
    const bool nfdConhostEnabled = isConhost && (state.GetNfdRenderMode() != kNfdRenderOff);
    const bool eligible =
        !ReentrancyGuard::IsInsideHook() &&
        state.IsGdiActive() &&
        hdc && pString && piDx && pssa &&
        iCharset == -1 &&
        cString >= 1 && cString <= 8192 &&
        (dwFlags & SSA_GLYPHS) != 0 &&
        (emojiEnabled || nfdConhostEnabled);

    if (eligible) {
        const WCHAR* wStr = static_cast<const WCHAR*>(pString);
        const bool hasEmojiCand = emojiEnabled && (cString > 1) &&
            (isConhost ? QuickHasConhostEmojiCandidate(wStr, cString)
                       : QuickHasMultiCodepointEmojiCandidate(wStr, cString));
        const bool hasNfdCand = nfdConhostEnabled && (cString > 1) &&
            MightContainNfdSequence(wStr, static_cast<size_t>(cString));
        const bool hasCandidate = hasEmojiCand || hasNfdCand;
        const bool needConhostTrack = isConhost &&
            (hasCandidate ||
             g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
             g_conhostHasActiveClusterOp.load(std::memory_order_acquire));

        if (hasCandidate || needConhostTrack) {
            int cellW = 0;
            int cellH = 0;
            int origRunW = 0;
            if (isConhost) {
                int minPosDx = 0;
                for (int k = 0; k < cString; ++k) {
                    origRunW += piDx[k];
                    if (piDx[k] > 0 && (minPosDx == 0 || piDx[k] < minPosDx)) {
                        minPosDx = piDx[k];
                    }
                }
                TEXTMETRICW tm{};
                if (GetTextMetricsW(hdc, &tm) && tm.tmAveCharWidth > 0) {
                    cellW = (minPosDx > 0 && minPosDx <= tm.tmAveCharWidth + 2)
                        ? minPosDx
                        : static_cast<int>(tm.tmAveCharWidth);
                    cellH = static_cast<int>(tm.tmHeight);
                } else {
                    cellW = minPosDx;
                }
            }

            bool modifiedStr = false;
            bool modifiedDx  = false;
            std::vector<WCHAR> modStr;
            std::vector<int>   modDx;
            std::vector<SsaKeycapOverlay>    keycaps;
            std::vector<ConhostCompactSpan>  compactSpans;
            std::vector<ConhostEmojiCluster> clusters;

            if (hasCandidate) {
                NfdComposeResult nfdRes{};
                const bool hasComposedNfd = hasNfdCand &&
                    ComposeNfdToNfcWithClusters(wStr, static_cast<size_t>(cString), nfdRes) &&
                    nfdRes.changed && !nfdRes.nfcText.empty();

                const size_t uLen = static_cast<size_t>(cString);
                int curLogicalX = 0;
                for (size_t pos = 0; pos < uLen; ++pos) {
                    // 1. Transparent conhost.exe NFD cluster compaction (Hangul Jamo, Kana Dakuten, Latin/Vietnamese diacritics):
                    //    Collapses inflated multi-cell NFD piDx (e.g. 4 cells for 3-Jamo '한' -> 2 cells) and records
                    //    ConhostCompactSpan + ConhostEmojiCluster so cmd.exe & pwsh.exe spacing and caret stay exact!
                    if (hasComposedNfd && pos < nfdRes.origToNfcIdx.size()) {
                        const uint32_t nfcIdx = nfdRes.origToNfcIdx[pos];
                        if (nfcIdx < nfdRes.nfcWasComposedFromNfd.size() &&
                            nfdRes.nfcWasComposedFromNfd[nfcIdx] != 0u &&
                            nfdRes.nfcOrigStart[nfcIdx] == pos &&
                            nfdRes.nfcOrigLen[nfcIdx] >= 2u)
                        {
                            const size_t endPos = std::min(uLen, pos + static_cast<size_t>(nfdRes.nfcOrigLen[nfcIdx]));
                            size_t nfcEnd = nfcIdx + 1u;
                            while (nfcEnd < nfdRes.nfcOrigStart.size() && nfdRes.nfcOrigStart[nfcEnd] == pos) {
                                ++nfcEnd;
                            }
                            int origSumDx = 0;
                            for (size_t k = pos; k < endPos; ++k) {
                                origSumDx += piDx[k];
                            }
                            auto cl = BuildConhostEmojiCluster(wStr, pos, endPos, piDx, curLogicalX, cellW);
                            if (cl.utf16Units >= 2u && cl.LogicalWidth() > 0) {
                                clusters.push_back(cl);
                            }
                            const int targetW = (cellW > 0)
                                ? ComputeConhostNfcClusterWidth(nfdRes.nfcText.data() + nfcIdx, nfcEnd - nfcIdx, cellW)
                                : 0;
                            if (cellW > 0 && targetW > 0 && origSumDx > targetW) {
                                if (!modifiedDx) {
                                    modDx.assign(piDx, piDx + cString);
                                    modifiedDx = true;
                                }
                                modDx[pos] = targetW;
                                for (size_t k = pos + 1u; k < endPos; ++k) {
                                    modDx[k] = 0;
                                }
                                compactSpans.push_back(ConhostCompactSpan{ curLogicalX, curLogicalX + origSumDx, targetW });
                            }
                            curLogicalX += origSumDx;
                            pos = endPos - 1u;
                            continue;
                        }
                    }

                    if (!hasEmojiCand) {
                        curLogicalX += piDx[pos];
                        continue;
                    }

                    size_t endPos = pos;
                    bool shouldCompact = false;
                    bool isKeycap = false;
                    bool isRegionalPair = false;
                    if (isConhost) {
                        if (!ScanConhostEmojiClusterAt(wStr, uLen, pos, endPos, shouldCompact, isKeycap, isRegionalPair)) {
                            curLogicalX += piDx[pos];
                            continue;
                        }
                    } else {
                        EmojiClusterScan scan{};
                        if (!ScanEmojiClusterUtf16(wStr, uLen, pos, scan) || !scan.isMultiCodepoint) {
                            curLogicalX += piDx[pos];
                            continue;
                        }
                        endPos         = scan.endIndex;
                        shouldCompact  = true;
                        isKeycap       = scan.isKeycap;
                        isRegionalPair = scan.isRegionalIndicatorPair;
                    }

                    int origSumDx = 0;
                    for (size_t k = pos; k < endPos; ++k) {
                        origSumDx += piDx[k];
                    }

                    if (isConhost) {
                        auto cl = BuildConhostEmojiCluster(wStr, pos, endPos, piDx, curLogicalX, cellW);
                        if (cl.utf16Units >= 2u && cl.LogicalWidth() > 0) {
                            clusters.push_back(cl);
                        }
                    }

                    if (isKeycap) {
                        if (!modifiedStr) {
                            modStr.assign(wStr, wStr + cString);
                            modifiedStr = true;
                        }
                        if (!modifiedDx) {
                            modDx.assign(piDx, piDx + cString);
                            modifiedDx = true;
                        }
                        const int slotW = (isConhost && cellW > 0 && origSumDx > 2 * cellW)
                            ? (2 * cellW)
                            : std::max(origSumDx, (cellW > 0 ? 2 * cellW : 0));
                        for (size_t k = pos; k < endPos; ++k) {
                            modStr[k] = L' ';
                            modDx[k]  = 0;
                        }
                        modDx[pos] = slotW;
                        if (isConhost && origSumDx > slotW) {
                            compactSpans.push_back(ConhostCompactSpan{ curLogicalX, curLogicalX + origSumDx, slotW });
                        }
                        SsaKeycapOverlay ov{};
                        ov.cpStart = static_cast<int>(pos);
                        ov.slotW   = slotW;
                        ov.seq.assign(wStr + pos, endPos - pos);
                        keycaps.push_back(std::move(ov));
                    } else if (isConhost && shouldCompact && cellW > 0 && origSumDx > 2 * cellW) {
                        if (!modifiedDx) {
                            modDx.assign(piDx, piDx + cString);
                            modifiedDx = true;
                        }
                        const int targetW = 2 * cellW;
                        if (isRegionalPair && (endPos - pos) == 4u) {
                            modDx[pos + 0u] = cellW;
                            modDx[pos + 1u] = 0;
                            modDx[pos + 2u] = cellW;
                            modDx[pos + 3u] = 0;
                        } else {
                            modDx[pos] = targetW;
                            for (size_t k = pos + 1u; k < endPos; ++k) {
                                modDx[k] = 0;
                            }
                        }
                        compactSpans.push_back(ConhostCompactSpan{ curLogicalX, curLogicalX + origSumDx, targetW });
                    }
                    curLogicalX += origSumDx;
                    pos = endPos - 1u;
                }
            }

            const bool shouldRecord = !keycaps.empty() || !compactSpans.empty() || !clusters.empty() ||
                                      (isConhost && (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
                                                     g_conhostHasActiveClusterOp.load(std::memory_order_acquire)));
            if (modifiedStr || modifiedDx || shouldRecord) {
                const void* effStr = modifiedStr ? static_cast<const void*>(modStr.data()) : pString;
                const int*  effDx  = modifiedDx  ? modDx.data() : piDx;
                HRESULT hr = g_origScriptStringAnalyse(
                    hdc, effStr, cString, cGlyphs, iCharset, dwFlags, iReqWidth,
                    psControl, psState, effDx, pTabdef, pbInClass, pssa);
                if (SUCCEEDED(hr) && *pssa && shouldRecord) {
                    SsaKeycapRecord rec{};
                    rec.hdc          = hdc;
                    rec.cellW        = cellW;
                    rec.cellH        = cellH;
                    rec.origRunW     = origRunW;
                    rec.overlays     = std::move(keycaps);
                    rec.compactSpans = std::move(compactSpans);
                    rec.clusters     = std::move(clusters);
                    if (isConhost) {
                        rec.rawText.assign(wStr, static_cast<size_t>(cString));
                        rec.origDx.assign(piDx, piDx + cString);
                    }
                    std::lock_guard<std::mutex> lock(g_ssaKeycapMutex);
                    if (g_ssaKeycapMap.size() >= 256u) {
                        g_ssaKeycapMap.clear();
                    }
                    g_ssaKeycapMap[*pssa] = std::move(rec);
                    g_ssaKeycapCount.store(g_ssaKeycapMap.size(), std::memory_order_relaxed);
                }
                return hr;
            }
        }
    }

    return g_origScriptStringAnalyse(
        hdc, pString, cString, cGlyphs, iCharset, dwFlags, iReqWidth,
        psControl, psState, piDx, pTabdef, pbInClass, pssa);
}

static HRESULT WINAPI Hook_ScriptStringOut(
    SCRIPT_STRING_ANALYSIS ssa,
    int iX,
    int iY,
    UINT uOptions,
    const RECT* prc,
    int iMinSel,
    int iMaxSel,
    BOOL fDisabled)
{
    if (IsHookProcessTerminating()) {
        return g_origScriptStringOut(ssa, iX, iY, uOptions, prc, iMinSel, iMaxSel, fDisabled);
    }
    SsaKeycapRecord rec{};
    bool foundRec = false;
    if (ssa && !(uOptions & ETO_RTLREADING) &&
        g_ssaKeycapCount.load(std::memory_order_relaxed) > 0u &&
        !ReentrancyGuard::IsInsideHook() &&
        GetHookState().IsGdiActive())
    {
        std::lock_guard<std::mutex> lock(g_ssaKeycapMutex);
        auto it = g_ssaKeycapMap.find(ssa);
        if (it != g_ssaKeycapMap.end()) {
            rec = it->second;
            foundRec = true;
        }
    }

    int effX = iX;
    RECT effRc{};
    const RECT* effPrc = prc;
    bool didConhostRemap = false;

    if (foundRec && IsConhostHookProcess() && rec.hdc && !GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap)) {
        const int runLogicalLeft  = iX;
        const int runLogicalRight = (prc && prc->right > iX)
            ? prc->right
            : (iX + std::max(rec.origRunW, 1));
        const int effCellH = (prc && prc->bottom > prc->top)
            ? std::max(rec.cellH, static_cast<int>(prc->bottom - prc->top))
            : rec.cellH;
        const uint32_t bkCol = static_cast<uint32_t>(GetBkColor(rec.hdc));
        int shiftBefore = 0;
        {
            std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
            shiftBefore = g_conhostLayout.OnTextRun(
                reinterpret_cast<uintptr_t>(rec.hdc),
                iY, rec.cellW, effCellH,
                runLogicalLeft, runLogicalRight,
                rec.compactSpans,
                rec.clusters.empty() ? nullptr : &rec.clusters,
                rec.rawText.empty() ? nullptr : rec.rawText.data(),
                rec.rawText.size(),
                rec.origDx.empty() ? nullptr : rec.origDx.data(),
                bkCol);
            SyncConhostAtomicFlagsLocked();
        }
        const bool hasOwnCompaction = !rec.compactSpans.empty();
        if (shiftBefore > 0 || hasOwnCompaction) {
            effX = iX - shiftBefore;
            if (prc) {
                effRc = *prc;
                effRc.left = prc->left - shiftBefore;
                if (!hasOwnCompaction) {
                    effRc.right = prc->right - shiftBefore;
                }
                effPrc = &effRc;
            }
            didConhostRemap = true;
        }
    }

    HRESULT hr = S_OK;
    {
        const bool needRemap = (didConhostRemap || (foundRec && IsConhostHookProcess()));
        const bool prevRemap = needRemap ? GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) : false;
        if (needRemap) {
            SetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap, true);
        }
        hr = g_origScriptStringOut(ssa, effX, iY, uOptions, effPrc, iMinSel, iMaxSel, fDisabled);
        if (needRemap) {
            SetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap, prevRemap);
        }
    }

    if (SUCCEEDED(hr) && foundRec && rec.hdc && !rec.overlays.empty() &&
        g_pScriptStringCPtoX != nullptr)
    {
        const DWORD objType = GetObjectType(rec.hdc);
        if (objType == OBJ_DC || objType == OBJ_MEMDC) {
            ReentrancyGuard guard;
            const int savedBkMode = SetBkMode(rec.hdc, TRANSPARENT);
            const UINT ovOpts = (uOptions & ETO_CLIPPED);
            for (const auto& ov : rec.overlays) {
                int x0 = 0;
                if (SUCCEEDED(g_pScriptStringCPtoX(ssa, ov.cpStart, FALSE, &x0)) && !ov.seq.empty()) {
                    std::vector<INT> dxBuf(ov.seq.size(), 0);
                    dxBuf[0] = ov.slotW;
                    DWORD exCode = 0;
                    SafeInvokeGdiRender(rec.hdc, effX + x0, iY, ovOpts, effPrc,
                                        ov.seq.c_str(), static_cast<UINT>(ov.seq.size()),
                                        dxBuf.data(), nullptr, &exCode, nullptr);
                }
            }
            if (savedBkMode != 0) {
                SetBkMode(rec.hdc, savedBkMode);
            }
        }
    }
    return hr;
}

static HRESULT WINAPI Hook_ScriptStringFree(SCRIPT_STRING_ANALYSIS* pssa) {
    if (IsHookProcessTerminating()) {
        return g_origScriptStringFree(pssa);
    }
    if (pssa && *pssa && g_ssaKeycapCount.load(std::memory_order_relaxed) > 0u) {
        std::lock_guard<std::mutex> lock(g_ssaKeycapMutex);
        if (g_ssaKeycapMap.erase(*pssa) > 0u) {
            g_ssaKeycapCount.store(g_ssaKeycapMap.size(), std::memory_order_relaxed);
        }
    }
    return g_origScriptStringFree(pssa);
}

// ============================================================================
// Conhost-Only Caret / Selection / Background / Scroll / BitBlt Synchronization
// Installed strictly inside conhost.exe / OpenConsole.exe (zero hooks in any
// other process!). Keeps the blinking cursor, mouse selection, IME popup, and
// dirty-rect BitBlt writebacks pixel-aligned with compacted composite emojis!
// ============================================================================
static BOOL WINAPI Dispatch_ConhostPatBlt(
    FnPatBlt origFn, HDC hdc, int x, int y, int w, int h, DWORD rop)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdc, x, y, w, h, rop);
    }
    if (hdc && w > 0 && h > 0 &&
        (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
         g_conhostHasActiveClusterOp.load(std::memory_order_acquire)) &&
        !ReentrancyGuard::IsInsideHook() &&
        !GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) &&
        GetHookState().IsGdiActive())
    {
        const uintptr_t dcKey = reinterpret_cast<uintptr_t>(hdc);
        ConhostRectTransformResult tr{};
        if (rop == DSTINVERT || rop == PATINVERT) {
            std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
            tr = g_conhostLayout.TransformInvertRect(dcKey, x, y, x + w, y + h, /*isSelectionInvert=*/false);
            SyncConhostAtomicFlagsLocked();
        } else if (rop == PATCOPY || rop == BLACKNESS || rop == WHITENESS) {
            std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
            tr = g_conhostLayout.TransformOpaqueFillRect(dcKey, x, y, x + w, y + h);
            SyncConhostAtomicFlagsLocked();
        }
        if (tr.modified) {
            ScopedConhostRemapGuard guard;
            return origFn(hdc, tr.left, tr.top, tr.right - tr.left, tr.bottom - tr.top, rop);
        }
    }
    return origFn(hdc, x, y, w, h, rop);
}

static BOOL WINAPI Hook_PatBlt_Full(HDC hdc, int x, int y, int w, int h, DWORD rop) {
    return Dispatch_ConhostPatBlt(g_origPatBlt_Full, hdc, x, y, w, h, rop);
}

static BOOL WINAPI Hook_PatBlt_Gdi(HDC hdc, int x, int y, int w, int h, DWORD rop) {
    return Dispatch_ConhostPatBlt(g_origPatBlt_Gdi, hdc, x, y, w, h, rop);
}

static BOOL WINAPI Dispatch_ConhostBitBlt(
    FnBitBlt origFn, HDC hdcDst, int xDst, int yDst, int cx, int cy,
    HDC hdcSrc, int xSrc, int ySrc, DWORD rop)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdcDst, xDst, yDst, cx, cy, hdcSrc, xSrc, ySrc, rop);
    }
    const bool trackActive =
        hdcDst && hdcSrc && rop == SRCCOPY && cx > 0 && cy > 0 &&
        !ReentrancyGuard::IsInsideHook() &&
        !GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) &&
        GetHookState().IsGdiActive();

    BOOL blitOk = FALSE;
    bool didBlit = false;
    if (trackActive &&
        (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
         g_conhostHasActiveClusterOp.load(std::memory_order_acquire)))
    {
        if (hdcDst == hdcSrc && yDst != ySrc) {
            std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
            g_conhostLayout.OnVerticalScroll(reinterpret_cast<uintptr_t>(hdcSrc), ySrc, yDst, cy);
            SyncConhostAtomicFlagsLocked();
        } else if (hdcDst != hdcSrc && xDst == xSrc && yDst == ySrc && xSrc > 0 &&
                   g_conhostHasCompactedRows.load(std::memory_order_acquire))
        {
            int newX = xSrc, newCx = cx;
            bool expanded = false;
            {
                std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                expanded = g_conhostLayout.ComputeExpandedBlitLeft(
                    reinterpret_cast<uintptr_t>(hdcSrc), xSrc, ySrc, cx, cy, newX, newCx);
            }
            if (expanded) {
                ScopedConhostRemapGuard guard;
                blitOk = origFn(hdcDst, newX, yDst, newCx, cy, hdcSrc, newX, ySrc, rop);
                didBlit = true;
            }
        }
    }

    if (!didBlit) {
        blitOk = origFn(hdcDst, xDst, yDst, cx, cy, hdcSrc, xSrc, ySrc, rop);
    }

    // Flush deferred single-row FillRect clears & run closed-loop atomic stepping right after
    // GdiEngine::EndPaint() commits the completed frame to the window!
    if (trackActive && hdcDst != hdcSrc) {
        const bool hasPendingClears = g_conhostHasPendingClears.load(std::memory_order_acquire);
        const bool hasActiveOp      = g_conhostHasActiveClusterOp.load(std::memory_order_acquire);
        if (hasPendingClears || hasActiveOp) {
            ConhostFrameDecision dec{};
            HWND targetHwnd = nullptr;
            {
                std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                if (hasPendingClears) {
                    g_conhostLayout.FlushPendingClears(reinterpret_cast<uintptr_t>(hdcSrc));
                }
                if (g_conhostLayout.HasActiveClusterOp()) {
                    targetHwnd = reinterpret_cast<HWND>(g_conhostLayout.ActiveClusterOpHwnd());
                    const int pendingSyn = TotalConhostSyntheticPending();
                    dec = g_conhostLayout.OnFrameCommitted(
                        reinterpret_cast<uintptr_t>(hdcSrc), GetTickCount64(), pendingSyn);
                }
                SyncConhostAtomicFlagsLocked();
            }
            if (targetHwnd && IsWindow(targetHwnd)) {
                if (dec.keyToPost != ConhostEditKey::None && dec.countToPost > 0) {
                    PostConhostSyntheticKeys(targetHwnd, dec.keyToPost, dec.countToPost);
                }
                if (dec.invalidateRow && dec.invRowBottom > dec.invRowTop) {
                    RECT clientRc{};
                    if (GetClientRect(targetHwnd, &clientRc)) {
                        RECT rowRc{ 0, dec.invRowTop, clientRc.right, dec.invRowBottom };
                        InvalidateRect(targetHwnd, &rowRc, FALSE);
                    }
                }
            }
        }
    }

    return blitOk;
}

static BOOL WINAPI Hook_BitBlt_Full(
    HDC hdcDst, int xDst, int yDst, int cx, int cy, HDC hdcSrc, int xSrc, int ySrc, DWORD rop)
{
    return Dispatch_ConhostBitBlt(g_origBitBlt_Full, hdcDst, xDst, yDst, cx, cy, hdcSrc, xSrc, ySrc, rop);
}

static BOOL WINAPI Hook_BitBlt_Gdi(
    HDC hdcDst, int xDst, int yDst, int cx, int cy, HDC hdcSrc, int xSrc, int ySrc, DWORD rop)
{
    return Dispatch_ConhostBitBlt(g_origBitBlt_Gdi, hdcDst, xDst, yDst, cx, cy, hdcSrc, xSrc, ySrc, rop);
}

static BOOL WINAPI Hook_DeleteDC_Gdi(HDC hdc) {
    if (IsHookProcessTerminating()) {
        return g_origDeleteDC_Gdi(hdc);
    }
    if (hdc && (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
                g_conhostHasActiveClusterOp.load(std::memory_order_acquire)))
    {
        std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
        g_conhostLayout.ClearDc(reinterpret_cast<uintptr_t>(hdc));
        SyncConhostAtomicFlagsLocked();
    }
    return g_origDeleteDC_Gdi(hdc);
}

static int WINAPI Hook_ConhostFillRect(HDC hdc, const RECT* lprc, HBRUSH hbr) {
    if (IsHookProcessTerminating()) {
        return g_origFillRect(hdc, lprc, hbr);
    }
    if (hdc && lprc &&
        (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
         g_conhostHasActiveClusterOp.load(std::memory_order_acquire)) &&
        !ReentrancyGuard::IsInsideHook() &&
        !GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) &&
        GetHookState().IsGdiActive())
    {
        uint32_t brushCol = 0xFFFFFFFFu;
        LOGBRUSH lb{};
        if (hbr && GetObjectW(hbr, sizeof(lb), &lb) == sizeof(lb) && lb.lbStyle == BS_SOLID) {
            brushCol = static_cast<uint32_t>(lb.lbColor);
        }
        ConhostRectTransformResult tr{};
        {
            std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
            tr = g_conhostLayout.TransformOpaqueFillRect(
                reinterpret_cast<uintptr_t>(hdc), lprc->left, lprc->top, lprc->right, lprc->bottom, brushCol);
            SyncConhostAtomicFlagsLocked();
        }
        if (tr.modified) {
            RECT adj{ tr.left, tr.top, tr.right, tr.bottom };
            ScopedConhostRemapGuard guard;
            return g_origFillRect(hdc, &adj, hbr);
        }
    }
    ScopedConhostRemapGuard guard;
    return g_origFillRect(hdc, lprc, hbr);
}

static BOOL WINAPI Hook_ConhostInvertRect(HDC hdc, const RECT* lprc) {
    if (IsHookProcessTerminating()) {
        return g_origInvertRect(hdc, lprc);
    }
    if (hdc && lprc &&
        (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
         g_conhostHasActiveClusterOp.load(std::memory_order_acquire)) &&
        !ReentrancyGuard::IsInsideHook() &&
        !GetHookTlsFlag2(HookTlsFlag2::InConhostCoordRemap) &&
        GetHookState().IsGdiActive())
    {
        ConhostRectTransformResult tr{};
        {
            std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
            tr = g_conhostLayout.TransformInvertRect(
                reinterpret_cast<uintptr_t>(hdc), lprc->left, lprc->top, lprc->right, lprc->bottom,
                /*isSelectionInvert=*/true);
            SyncConhostAtomicFlagsLocked();
        }
        if (tr.modified) {
            RECT adj{ tr.left, tr.top, tr.right, tr.bottom };
            ScopedConhostRemapGuard guard;
            return g_origInvertRect(hdc, &adj);
        }
    }
    ScopedConhostRemapGuard guard;
    return g_origInvertRect(hdc, lprc);
}

static BOOL WINAPI Hook_ConhostSetCaretPos(int x, int y) {
    if (IsHookProcessTerminating()) {
        return g_origSetCaretPos(x, y);
    }
    if (x >= 0 &&
        (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
         g_conhostHasActiveClusterOp.load(std::memory_order_acquire)) &&
        !ReentrancyGuard::IsInsideHook() &&
        GetHookState().IsGdiActive())
    {
        std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
        x = g_conhostLayout.MapCaretX(x, y);
    }
    return g_origSetCaretPos(x, y);
}

static inline bool IsConhostConsoleWindowHwnd(HWND hwnd) noexcept {
    wchar_t cls[32]{};
    return hwnd && GetClassNameW(hwnd, cls, _countof(cls)) > 0 && wcscmp(cls, L"ConsoleWindowClass") == 0;
}

static SHORT WINAPI Hook_ConhostGetKeyState(int nVirtKey) {
    if (IsHookProcessTerminating()) {
        return g_origGetKeyState(nVirtKey);
    }
    if (GetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown) && (nVirtKey == VK_SHIFT || nVirtKey == VK_LSHIFT)) {
        return static_cast<SHORT>(0x8001);
    }
    return g_origGetKeyState(nVirtKey);
}

static LRESULT WINAPI Hook_ConhostDispatchMessageW(const MSG* lpMsg) {
    if (IsHookProcessTerminating()) {
        return g_origDispatchMessageW(lpMsg);
    }
    if (lpMsg && lpMsg->hwnd &&
        !ReentrancyGuard::IsInsideHook() &&
        GetHookState().IsGdiActive() &&
        (g_conhostHasEmojiClusters.load(std::memory_order_acquire) ||
         g_conhostHasActiveClusterOp.load(std::memory_order_acquire)))
    {
        const UINT msgId = lpMsg->message;

        // 1) Mouse drag selection remapping (visual X -> logical X + whole emoji cluster snapping)
        if ((msgId == WM_LBUTTONDOWN || msgId == WM_MOUSEMOVE ||
             msgId == WM_LBUTTONUP || msgId == WM_LBUTTONDBLCLK) &&
            IsConhostConsoleWindowHwnd(lpMsg->hwnd))
        {
            const int visX = static_cast<int>(static_cast<short>(LOWORD(lpMsg->lParam)));
            const int visY = static_cast<int>(static_cast<short>(HIWORD(lpMsg->lParam)));
            ConhostMouseRemapResult mr{};
            {
                std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                if (msgId == WM_LBUTTONDOWN || msgId == WM_LBUTTONDBLCLK) {
                    g_conhostLayout.CancelActiveClusterOp();
                }
                mr = g_conhostLayout.OnMouseMessage(
                    reinterpret_cast<uintptr_t>(lpMsg->hwnd),
                    msgId,
                    static_cast<uint32_t>(lpMsg->wParam),
                    visX,
                    visY);
                SyncConhostAtomicFlagsLocked();
            }
            if (mr.needReAnchor) {
                MSG anchorMsg = *lpMsg;
                anchorMsg.message = WM_LBUTTONDOWN;
                anchorMsg.wParam  = MK_LBUTTON;
                anchorMsg.lParam  = MAKELPARAM(
                    static_cast<short>(std::clamp(mr.reAnchorX, -32768, 32767)),
                    static_cast<short>(std::clamp(mr.reAnchorY, -32768, 32767)));
                g_origDispatchMessageW(&anchorMsg);
            }
            LRESULT mrRet = 0;
            if (mr.modified) {
                MSG patched = *lpMsg;
                patched.lParam = MAKELPARAM(
                    static_cast<short>(std::clamp(mr.logicalX, -32768, 32767)),
                    static_cast<short>(std::clamp(visY, -32768, 32767)));
                mrRet = g_origDispatchMessageW(&patched);
            } else {
                mrRet = g_origDispatchMessageW(lpMsg);
            }
            if (mr.needExtendCluster) {
                MSG extMsg = *lpMsg;
                extMsg.message = WM_MOUSEMOVE;
                extMsg.wParam  = MK_LBUTTON;
                extMsg.lParam  = MAKELPARAM(
                    static_cast<short>(std::clamp(mr.extendClusterX, -32768, 32767)),
                    static_cast<short>(std::clamp(visY, -32768, 32767)));
                g_origDispatchMessageW(&extMsg);
            }
            return mrRet;
        }

        // 2) Keyboard caret movement, deletion & Shift+Arrow selection
        if (msgId == WM_KEYDOWN || msgId == WM_SYSKEYDOWN || msgId == WM_CHAR) {
            // Note: conhost.exe's message loop calls user32!TranslateMessageEx(), which rewrites
            // character-producing WM_KEYDOWN (such as VK_BACK == 0x08) in-place into WM_CHAR with
            // bit 31 of lParam == 0 (down) and WM_KEYUP into WM_CHAR with bit 31 == 1 (up)!
            static std::atomic<intptr_t> s_lastBackKeyDownLParam{ 0 };
            static std::atomic<uint64_t> s_lastBackKeyDownMs{ 0 };

            const bool isCharMsg  = (msgId == WM_CHAR);
            const bool isKeyUpBit = ((static_cast<uint32_t>(lpMsg->lParam) & 0x80000000u) != 0u);
            if (isCharMsg && isKeyUpBit) {
                return g_origDispatchMessageW(lpMsg);
            }

            const UINT code = static_cast<UINT>(lpMsg->wParam);

            // Check synthetic Shift+Left / Shift+Right FIRST (even if user already released Shift!)
            if (msgId == WM_KEYDOWN) {
                if (code == VK_LEFT && TryConsumeConhostSyntheticKey(ConhostEditKey::ShiftLeft)) {
                    const bool prev = GetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown);
                    SetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown, true);
                    const LRESULT r = g_origDispatchMessageW(lpMsg);
                    SetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown, prev);
                    return r;
                }
                if (code == VK_RIGHT && TryConsumeConhostSyntheticKey(ConhostEditKey::ShiftRight)) {
                    const bool prev = GetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown);
                    SetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown, true);
                    const LRESULT r = g_origDispatchMessageW(lpMsg);
                    SetHookTlsFlag2(HookTlsFlag2::ForceConhostShiftDown, prev);
                    return r;
                }
            }

            const bool shiftDown = ((GetKeyState(VK_SHIFT) & 0x8000) != 0);
            const bool nonShiftMod =
                ((GetKeyState(VK_CONTROL) & 0x8000) != 0) ||
                ((GetKeyState(VK_MENU)    & 0x8000) != 0) ||
                (((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0);

            ConhostEditKey editKey = ConhostEditKey::None;
            if (msgId == WM_KEYDOWN) {
                if (code == VK_LEFT)        editKey = shiftDown ? ConhostEditKey::ShiftLeft  : ConhostEditKey::Left;
                else if (code == VK_RIGHT)  editKey = shiftDown ? ConhostEditKey::ShiftRight : ConhostEditKey::Right;
                else if (code == VK_DELETE && !shiftDown) editKey = ConhostEditKey::Delete;
                else if (code == VK_BACK && !shiftDown) {
                    editKey = ConhostEditKey::Back;
                    s_lastBackKeyDownLParam.store(static_cast<intptr_t>(lpMsg->lParam), std::memory_order_relaxed);
                    s_lastBackKeyDownMs.store(GetTickCount64(), std::memory_order_release);
                }
            } else if (isCharMsg && code == VK_BACK && !shiftDown) {
                // Defensive dedup if a message loop ever dispatches both WM_KEYDOWN(VK_BACK) and WM_CHAR(0x08)
                const uint64_t nowMs = GetTickCount64();
                const uint64_t prevMs = s_lastBackKeyDownMs.load(std::memory_order_acquire);
                if (prevMs != 0 &&
                    static_cast<intptr_t>(lpMsg->lParam) == s_lastBackKeyDownLParam.load(std::memory_order_relaxed) &&
                    (nowMs - prevMs) <= 5u)
                {
                    return g_origDispatchMessageW(lpMsg);
                }
                editKey = ConhostEditKey::Back;
            }

            if (editKey != ConhostEditKey::None &&
                editKey != ConhostEditKey::ShiftLeft &&
                editKey != ConhostEditKey::ShiftRight &&
                TryConsumeConhostSyntheticKey(editKey))
            {
                return g_origDispatchMessageW(lpMsg);
            }

            if (editKey != ConhostEditKey::None && !nonShiftMod && IsConhostConsoleWindowHwnd(lpMsg->hwnd)) {
                std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                g_conhostLayout.OnUserKeyDown(
                    reinterpret_cast<uintptr_t>(lpMsg->hwnd), editKey, GetTickCount64());
                SyncConhostAtomicFlagsLocked();
            } else {
                const bool isModifierOnly = !isCharMsg &&
                    (code == VK_SHIFT || code == VK_CONTROL || code == VK_MENU || code == VK_LWIN || code == VK_RWIN);
                if (!isModifierOnly) {
                    std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
                    if (g_conhostLayout.HasActiveClusterOp()) {
                        g_conhostLayout.CancelActiveClusterOp();
                    }
                    if (code == VK_ESCAPE || code == VK_RETURN || (isCharMsg && code == 0x03u /*Ctrl+C*/)) {
                        g_conhostLayout.ClearNativeSelectionState();
                    }
                    SyncConhostAtomicFlagsLocked();
                }
            }
        }
    }
    return g_origDispatchMessageW(lpMsg);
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
        if (gidx == 0 && !fontInfo.isSymbolCharset && uChar >= 0x20u) {
            RuntimeFontSubPolicy subPolicy{};
            if (LookupGdiFontSubPolicy(fontInfo.hFont, fontInfo.realizedFace, subPolicy) &&
                subPolicy.hasPolicy) {
                uint64_t fbFace = 0;
                uint32_t fbGidx = 0;
                bool suppressed = false;
                if (engine.ResolvePolicyFallbackGlyph(
                        subPolicy, static_cast<uint32_t>(uChar), nullptr, fontInfo.charset, fontInfo.faceKey, fbFace, fbGidx, suppressed)) {
                    activeFace = fbFace;
                    gidx = fbGidx;
                } else if (suppressed) {
                    // Explicit fallbackToSystemDefault == false: render .notdef from target font
                    return false;
                }
            } else {
                uint64_t fbFace = 0;
                uint32_t fbGidx = 0;
                if (engine.ResolveSystemFallbackGlyph(static_cast<uint32_t>(uChar), fontInfo.charset, fontInfo.faceKey, fbFace, fbGidx)) {
                    activeFace = fbFace;
                    gidx = fbGidx;
                }
            }
        }
        if (gidx == 0 && uChar >= 0x20u) {
            // Let native GDI handle missing glyph / FontLink fallback
            return false;
        }
    }

    // Preserve exact native cell increments (gmCellIncX/Y) for original host glyphs so Qt/app layout
    // spacing never drifts; for fallback / Saeot Symbols glyphs (including sentinels AND appended
    // augmented-SFNT GIDs where native Windows GDI would return GDI_ERROR), compute accurate cell
    // increments directly from FreeType's rasterized glyph advance!
    const bool isAppendedAugGid =
        ((fuFormat & GGO_GLYPH_INDEX) != 0) &&
        activeFace == fontInfo.faceKey &&
        IsAppendedAugmentedGlyph(fontInfo, gidx);
    const bool useFtAdvance = (activeFace != fontInfo.faceKey) || isAppendedAugGid;

    short cellIncX = 0;
    short cellIncY = 0;
    DWORD nativeMetricsRes = 0;
    if (!useFtAdvance) {
        GLYPHMETRICS nativeGm{};
        const UINT metricsFmt = (fuFormat & (GGO_GLYPH_INDEX | GGO_UNHINTED)) | GGO_METRICS;
        nativeMetricsRes = origFn(hdc, uChar, metricsFmt, &nativeGm, 0, nullptr, lpmat2);
        if (nativeMetricsRes == GDI_ERROR) {
            return false;
        }
        cellIncX = nativeGm.gmCellIncX;
        cellIncY = nativeGm.gmCellIncY;
    }

    const uint32_t effSynth = useFtAdvance ? kSynthNone : fontInfo.synthFlags;
    const float skewArg = (std::fabs(totalSkew) > 0.001f) ? totalSkew : 0.0f;
    auto cg = engine.RasterizeGlyph(
        activeFace, gidx, effPpemX, effPpemY,
        0.0f, effSynth, /*allowColor=*/false, 0, 0, 0, 0.0f, skewArg);
    if (!cg) {
        return false;
    }

    if (useFtAdvance) {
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
    if (!HasSufficientStackHeadroom(kMinFreeTypeStackHeadroomBytes)) {
        return false;
    }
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
    if (IsHookProcessTerminating()) {
        return origFn(hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
    }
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
    if (fuFormat & GGO_GLYPH_INDEX) {
        if (IsSaeotSentinelGlyph(uChar)) {
            uChar = 0u;
        } else {
            uint32_t augOrig = 0u, augTotal = 0u;
            if (LookupCachedGdiAugRange(hdc, augOrig, augTotal) && uChar >= augOrig && uChar < augTotal) {
                uChar = 0u;
            }
        }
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
    if (IsHookProcessTerminating()) {
        return origFnA(hdc, uChar, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
    }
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
    if (fuFormat & GGO_GLYPH_INDEX) {
        if (IsSaeotSentinelGlyph(uChar)) {
            uChar = 0u;
        } else {
            uint32_t augOrig = 0u, augTotal = 0u;
            if (LookupCachedGdiAugRange(hdc, augOrig, augTotal) && uChar >= augOrig && uChar < augTotal) {
                uChar = 0u;
            }
        }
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

static bool ServeAugmentedGetFontData_Impl(
    FnGetFontData origFn, HDC hdc, DWORD dwTable, DWORD dwOffset, PVOID pvBuffer, DWORD cjBuffer,
    DWORD* outResult)
{
    if (!hdc || !origFn || !outResult) return false;
    DWORD objType = GetObjectType(hdc);
    if (objType != OBJ_DC && objType != OBJ_MEMDC) return false;
    if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY) return false;

    auto aug = ResolveOrBuildAugmentedGdiSfnt(hdc, origFn);
    if (!aug) return false;

    constexpr DWORD kTagTtcf = 0x66637474u;
    const uint8_t* slicePtr = nullptr;
    size_t sliceLen = 0u;

    if (dwTable == kTagTtcf) {
        if (!aug->isTtc) {
            *outResult = GDI_ERROR;
            return true;
        }
        slicePtr = aug->bytes.data();
        sliceLen = aug->bytes.size();
    } else if (dwTable == 0u) {
        if (aug->isTtc) {
            if (aug->faceOffset >= aug->bytes.size()) {
                *outResult = GDI_ERROR;
                return true;
            }
            slicePtr = aug->bytes.data() + aug->faceOffset;
            sliceLen = aug->bytes.size() - aug->faceOffset;
        } else {
            slicePtr = aug->bytes.data();
            sliceLen = aug->bytes.size();
        }
    } else {
        const uint32_t tagBE = GdiSwapTagToBE(dwTable);
        auto it = aug->tables.find(tagBE);
        if (it == aug->tables.end() ||
            static_cast<size_t>(it->second.offset) + static_cast<size_t>(it->second.length) > aug->bytes.size()) {
            *outResult = GDI_ERROR;
            return true;
        }
        slicePtr = aug->bytes.data() + it->second.offset;
        sliceLen = it->second.length;
    }

    if (dwOffset > sliceLen) {
        *outResult = GDI_ERROR;
        return true;
    }
    const DWORD avail = static_cast<DWORD>(sliceLen - dwOffset);
    if (!pvBuffer || cjBuffer == 0u) {
        *outResult = avail;
        return true;
    }
    const DWORD toCopy = std::min<DWORD>(cjBuffer, avail);
    if (toCopy > 0u) {
        std::memcpy(pvBuffer, slicePtr + dwOffset, toCopy);
    }
    *outResult = toCopy;
    return true;
}

static bool SafeServeAugmentedGetFontData(
    FnGetFontData origFn, HDC hdc, DWORD dwTable, DWORD dwOffset, PVOID pvBuffer, DWORD cjBuffer,
    DWORD* outResult, DWORD* outCode)
{
    __try {
        return ServeAugmentedGetFontData_Impl(origFn, hdc, dwTable, dwOffset, pvBuffer, cjBuffer, outResult);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

static DWORD WINAPI Dispatch_GetFontData(
    FnGetFontData origFn, HDC hdc, DWORD dwTable, DWORD dwOffset, PVOID pvBuffer, DWORD cjBuffer)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdc, dwTable, dwOffset, pvBuffer, cjBuffer);
    }
    if (!ReentrancyGuard::IsInsideHook()) {
        auto& state = GetHookState();
        if (state.IsGdiActive()) {
            if (IsGdiEbdtTableTag(dwTable) && state.GetEffectiveConfig().ignoreEmbeddedBitmaps != 0) {
                return GDI_ERROR;
            }
            if (hdc && IsGdiProcessEligibleForSymbolAugment()) {
                LastErrorGuard leGuard;
                ReentrancyGuard guard;
                DWORD result = GDI_ERROR;
                DWORD exCode = 0;
                if (SafeServeAugmentedGetFontData(origFn, hdc, dwTable, dwOffset, pvBuffer, cjBuffer, &result, &exCode)) {
                    return result;
                }
                if (exCode != 0) {
                    state.RecordFaultAndTripBreaker(L"GDI::GetFontData", exCode);
                }
            }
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

// ============================================================================
// GetCharWidthI / GetCharABCWidthsI / GetGlyphIndicesW Hooks (gdi32 + gdi32full)
// Supplies exact FreeType logical advance widths, ABC sidebearings, and glyph
// indices for appended Saeot Symbol GIDs [origGlyphCount..augGlyphCount) and
// Uniscribe sentinels so Qt 5/6 QWindowsFontEngine (P4V/P4Merge) and pure-GDI
// apps lay out Apple Logo / Apple Keyboard / Nintendo / Linux Tux seamlessly!
// ============================================================================
static bool PatchGetCharWidthI_Impl(
    FnGetCharWidthI origFn, HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPINT piWidths, BOOL* outResult)
{
    if (!hdc || !origFn || !piWidths || !outResult || cgi == 0u || cgi > 8192u) return false;
    auto& state = GetHookState();
    const bool gdiActive = state.IsGdiActive();

    CachedGdiFontInfo fontInfo{};
    bool hasFontInfo = false;
    if (gdiActive) {
        TEXTMETRICW tm{};
        hasFontInfo = ResolveGdiFont(hdc, fontInfo, tm);
    } else {
        uint32_t origCnt = 0u, augCnt = 0u;
        if (LookupCachedGdiAugRange(hdc, origCnt, augCnt)) {
            fontInfo.hasAugmentedSfnt = true;
            fontInfo.origGlyphCount   = origCnt;
            fontInfo.augGlyphCount    = augCnt;
            hasFontInfo = true;
        }
    }

    auto glyphAt = [&](UINT k) noexcept -> WORD {
        return pgi ? pgi[k] : static_cast<WORD>(giFirst + k);
    };

    bool anySpecial = false;
    for (UINT k = 0; k < cgi; ++k) {
        const WORD g = glyphAt(k);
        if (IsSaeotSentinelGlyph(g) || (hasFontInfo && IsAppendedAugmentedGlyph(fontInfo, g))) {
            anySpecial = true;
            break;
        }
    }
    if (!anySpecial) return false;

    std::vector<WORD> cleanPgi(cgi);
    for (UINT k = 0; k < cgi; ++k) {
        const WORD g = glyphAt(k);
        cleanPgi[k] = (IsSaeotSentinelGlyph(g) || (hasFontInfo && IsAppendedAugmentedGlyph(fontInfo, g))) ? 0u : g;
    }

    const BOOL ok = origFn(hdc, 0u, cgi, cleanPgi.data(), piWidths);
    *outResult = ok;
    if (!ok || !gdiActive || !hasFontInfo || !fontInfo.supported || fontInfo.isRasterFont ||
        fontInfo.ppemX < 1.0f || fontInfo.ppem < 1.0f) {
        return true;
    }

    state.SyncEngineConfig();
    auto& engine = GetGlobalEngine();
    uint64_t symFace = 0u;

    for (UINT k = 0; k < cgi; ++k) {
        const WORD g = glyphAt(k);
        if (g == kSaeotSentinelZero) {
            piWidths[k] = 0;
            continue;
        }
        uint64_t activeFace = 0u;
        uint32_t gidx = 0u;
        bool isUpgradedSym = false;
        if (uint32_t cp = DecodeSaeotSentinelGlyph(g)) {
            isUpgradedSym = ResolveUpgradedSaeotSymbolFaceAndGlyph(engine, fontInfo, cp, symFace, activeFace, gidx);
        } else if (DecodeDynFallbackSentinel(g, activeFace, gidx)) {
            // Resolved dynamic policy fallback sentinel
        } else if (IsAppendedAugmentedGlyph(fontInfo, g)) {
            activeFace = fontInfo.faceKey;
            gidx = g;
        }
        if (activeFace != 0u && gidx != 0u) {
            const float monoFit = (isUpgradedSym && activeFace != fontInfo.faceKey)
                ? ComputeGdiMonospaceSymbolFitScale(engine, fontInfo, fontInfo.ppemX, fontInfo.ppem, activeFace, gidx)
                : 1.0f;
            if (auto cg = engine.RasterizeGlyph(activeFace, gidx, fontInfo.ppemX * monoFit, fontInfo.ppem * monoFit,
                                                0.0f, kSynthNone, false)) {
                piWidths[k] = std::max(1, static_cast<int>(std::lround(static_cast<float>(cg->advanceX26_6) / 64.0f)));
            }
        }
    }
    return true;
}

static bool SafePatchGetCharWidthI(
    FnGetCharWidthI origFn, HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPINT piWidths,
    BOOL* outResult, DWORD* outCode)
{
    __try {
        return PatchGetCharWidthI_Impl(origFn, hdc, giFirst, cgi, pgi, piWidths, outResult);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

static BOOL WINAPI Dispatch_GetCharWidthI(
    FnGetCharWidthI origFn, HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPINT piWidths)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdc, giFirst, cgi, pgi, piWidths);
    }
    if (!ReentrancyGuard::IsInsideHook() && hdc && piWidths && cgi > 0u && cgi <= 8192u &&
        (g_anyAugmentedGdiSfntCreated.load(std::memory_order_relaxed) ||
         (pgi && HasAnySaeotSentinel(pgi, static_cast<int>(cgi))) ||
         (!pgi && giFirst <= kDynFbSentinelMax && (giFirst + cgi) > kSaeotSentinelBase))) {
        ReentrancyGuard guard;
        BOOL res = FALSE;
        DWORD exCode = 0;
        if (SafePatchGetCharWidthI(origFn, hdc, giFirst, cgi, pgi, piWidths, &res, &exCode)) {
            return res;
        }
        if (exCode != 0) {
            GetHookState().RecordFaultAndTripBreaker(L"GDI::GetCharWidthI", exCode);
        }
    }
    return origFn(hdc, giFirst, cgi, pgi, piWidths);
}

static BOOL WINAPI Hook_GetCharWidthI_Full(HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPINT piWidths) {
    return Dispatch_GetCharWidthI(g_origGetCharWidthI_Full, hdc, giFirst, cgi, pgi, piWidths);
}

static BOOL WINAPI Hook_GetCharWidthI_Gdi(HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPINT piWidths) {
    return Dispatch_GetCharWidthI(g_origGetCharWidthI_Gdi, hdc, giFirst, cgi, pgi, piWidths);
}

static bool PatchGetCharABCWidthsI_Impl(
    FnGetCharABCWidthsI origFn, HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPABC pabc, BOOL* outResult)
{
    if (!hdc || !origFn || !pabc || !outResult || cgi == 0u || cgi > 8192u) return false;
    auto& state = GetHookState();
    const bool gdiActive = state.IsGdiActive();

    CachedGdiFontInfo fontInfo{};
    bool hasFontInfo = false;
    if (gdiActive) {
        TEXTMETRICW tm{};
        hasFontInfo = ResolveGdiFont(hdc, fontInfo, tm);
    } else {
        uint32_t origCnt = 0u, augCnt = 0u;
        if (LookupCachedGdiAugRange(hdc, origCnt, augCnt)) {
            fontInfo.hasAugmentedSfnt = true;
            fontInfo.origGlyphCount   = origCnt;
            fontInfo.augGlyphCount    = augCnt;
            hasFontInfo = true;
        }
    }

    auto glyphAt = [&](UINT k) noexcept -> WORD {
        return pgi ? pgi[k] : static_cast<WORD>(giFirst + k);
    };

    bool anySpecial = false;
    for (UINT k = 0; k < cgi; ++k) {
        const WORD g = glyphAt(k);
        if (IsSaeotSentinelGlyph(g) || (hasFontInfo && IsAppendedAugmentedGlyph(fontInfo, g))) {
            anySpecial = true;
            break;
        }
    }
    if (!anySpecial) return false;

    std::vector<WORD> cleanPgi(cgi);
    for (UINT k = 0; k < cgi; ++k) {
        const WORD g = glyphAt(k);
        cleanPgi[k] = (IsSaeotSentinelGlyph(g) || (hasFontInfo && IsAppendedAugmentedGlyph(fontInfo, g))) ? 0u : g;
    }

    const BOOL ok = origFn(hdc, 0u, cgi, cleanPgi.data(), pabc);
    *outResult = ok;
    if (!ok || !gdiActive || !hasFontInfo || !fontInfo.supported || fontInfo.isRasterFont ||
        fontInfo.ppemX < 1.0f || fontInfo.ppem < 1.0f) {
        return true;
    }

    state.SyncEngineConfig();
    auto& engine = GetGlobalEngine();
    uint64_t symFace = 0u;

    for (UINT k = 0; k < cgi; ++k) {
        const WORD g = glyphAt(k);
        if (g == kSaeotSentinelZero) {
            pabc[k] = { 0, 0u, 0 };
            continue;
        }
        uint64_t activeFace = 0u;
        uint32_t gidx = 0u;
        bool isUpgradedSym = false;
        if (uint32_t cp = DecodeSaeotSentinelGlyph(g)) {
            isUpgradedSym = ResolveUpgradedSaeotSymbolFaceAndGlyph(engine, fontInfo, cp, symFace, activeFace, gidx);
        } else if (DecodeDynFallbackSentinel(g, activeFace, gidx)) {
            // Resolved dynamic policy fallback sentinel
        } else if (IsAppendedAugmentedGlyph(fontInfo, g)) {
            activeFace = fontInfo.faceKey;
            gidx = g;
        }
        if (activeFace != 0u && gidx != 0u) {
            const float monoFit = (isUpgradedSym && activeFace != fontInfo.faceKey)
                ? ComputeGdiMonospaceSymbolFitScale(engine, fontInfo, fontInfo.ppemX, fontInfo.ppem, activeFace, gidx)
                : 1.0f;
            if (auto cg = engine.RasterizeGlyph(activeFace, gidx, fontInfo.ppemX * monoFit, fontInfo.ppem * monoFit,
                                                0.0f, kSynthNone, false)) {
                const int adv = std::max(1, static_cast<int>(std::lround(static_cast<float>(cg->advanceX26_6) / 64.0f)));
                const int a   = cg->bearingX;
                const UINT b  = static_cast<UINT>(std::max<int32_t>(0, cg->width));
                const int c   = adv - a - static_cast<int>(b);
                pabc[k] = { a, b, c };
            }
        }
    }
    return true;
}

static bool SafePatchGetCharABCWidthsI(
    FnGetCharABCWidthsI origFn, HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPABC pabc,
    BOOL* outResult, DWORD* outCode)
{
    __try {
        return PatchGetCharABCWidthsI_Impl(origFn, hdc, giFirst, cgi, pgi, pabc, outResult);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

static BOOL WINAPI Dispatch_GetCharABCWidthsI(
    FnGetCharABCWidthsI origFn, HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPABC pabc)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdc, giFirst, cgi, pgi, pabc);
    }
    if (!ReentrancyGuard::IsInsideHook() && hdc && pabc && cgi > 0u && cgi <= 8192u &&
        (g_anyAugmentedGdiSfntCreated.load(std::memory_order_relaxed) ||
         (pgi && HasAnySaeotSentinel(pgi, static_cast<int>(cgi))) ||
         (!pgi && giFirst <= kDynFbSentinelMax && (giFirst + cgi) > kSaeotSentinelBase))) {
        ReentrancyGuard guard;
        BOOL res = FALSE;
        DWORD exCode = 0;
        if (SafePatchGetCharABCWidthsI(origFn, hdc, giFirst, cgi, pgi, pabc, &res, &exCode)) {
            return res;
        }
        if (exCode != 0) {
            GetHookState().RecordFaultAndTripBreaker(L"GDI::GetCharABCWidthsI", exCode);
        }
    }
    return origFn(hdc, giFirst, cgi, pgi, pabc);
}

static BOOL WINAPI Hook_GetCharABCWidthsI_Full(HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPABC pabc) {
    return Dispatch_GetCharABCWidthsI(g_origGetCharABCWidthsI_Full, hdc, giFirst, cgi, pgi, pabc);
}

static BOOL WINAPI Hook_GetCharABCWidthsI_Gdi(HDC hdc, UINT giFirst, UINT cgi, LPWORD pgi, LPABC pabc) {
    return Dispatch_GetCharABCWidthsI(g_origGetCharABCWidthsI_Gdi, hdc, giFirst, cgi, pgi, pabc);
}

static void PatchGetGlyphIndicesW_Impl(HDC hdc, LPCWSTR lpstr, int c, LPWORD pgi) {
    CachedGdiFontInfo fontInfo{};
    TEXTMETRICW tm{};
    if (!ResolveGdiFont(hdc, fontInfo, tm) || !fontInfo.hasAugmentedSfnt || fontInfo.faceKey == 0u) {
        return;
    }
    auto& engine = GetGlobalEngine();
    for (int i = 0; i < c; ++i) {
        if (pgi[i] != 0xFFFFu && pgi[i] != 0u) continue;
        const uint32_t cp = static_cast<uint32_t>(lpstr[i]);
        if (!IsSaeotSymbolCodepoint(cp)) continue;
        const uint32_t gid = engine.GetGlyphIndex(fontInfo.faceKey, cp);
        if (gid != 0u && gid < fontInfo.augGlyphCount && gid < 0xFFFFu) {
            pgi[i] = static_cast<WORD>(gid);
        }
    }
}

static void SafePatchGetGlyphIndicesW(HDC hdc, LPCWSTR lpstr, int c, LPWORD pgi) noexcept {
    __try {
        PatchGetGlyphIndicesW_Impl(hdc, lpstr, c, pgi);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static DWORD WINAPI Dispatch_GetGlyphIndicesW(
    FnGetGlyphIndicesW origFn, HDC hdc, LPCWSTR lpstr, int c, LPWORD pgi, DWORD fl)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdc, lpstr, c, pgi, fl);
    }
    DWORD res = origFn(hdc, lpstr, c, pgi, fl);
    if (res != GDI_ERROR && !ReentrancyGuard::IsInsideHook() && hdc && lpstr && pgi && c > 0 && c <= 8192 &&
        GetHookState().IsGdiActive() && IsGdiProcessEligibleForSymbolAugment()) {
        bool anyMissingSym = false;
        for (int i = 0; i < c; ++i) {
            if ((pgi[i] == 0xFFFFu || pgi[i] == 0u) && IsSaeotSymbolCodepoint(static_cast<uint32_t>(lpstr[i]))) {
                anyMissingSym = true;
                break;
            }
        }
        if (anyMissingSym) {
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            SafePatchGetGlyphIndicesW(hdc, lpstr, c, pgi);
        }
    }
    return res;
}

static DWORD WINAPI Hook_GetGlyphIndicesW_Full(HDC hdc, LPCWSTR lpstr, int c, LPWORD pgi, DWORD fl) {
    return Dispatch_GetGlyphIndicesW(g_origGetGlyphIndicesW_Full, hdc, lpstr, c, pgi, fl);
}

static DWORD WINAPI Hook_GetGlyphIndicesW_Gdi(HDC hdc, LPCWSTR lpstr, int c, LPWORD pgi, DWORD fl) {
    return Dispatch_GetGlyphIndicesW(g_origGetGlyphIndicesW_Gdi, hdc, lpstr, c, pgi, fl);
}

// ============================================================================
// Pure GDI Direct Character / String Measurement Hooks
// (GetCharWidth32W, GetCharABCWidthsW, GetTextExtentPoint32W, GetTextExtentExPointW)
// Fast-rejects 99.99% of calls in ~2ns when no Saeot Symbol codepoint is present;
// when an upgraded Saeot Symbol (e.g. Apple Logo U+F8FF) IS present, supplies the
// exact Saeot Symbols advance/ABC metrics matching ScriptPlace & ScriptStringAnalyse!
// Guarded with HookTlsFlag2::InGdiMetricHook so gdi32.dll -> gdi32full.dll forwarding never
// applies the metric adjustment twice! (Dynamic TlsAlloc — zero static PE .tls!)
// ============================================================================
struct ScopedGdiMetricHookGuard {
    bool prev;
    ScopedGdiMetricHookGuard() noexcept : prev(GetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook)) {
        SetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook, true);
    }
    ~ScopedGdiMetricHookGuard() noexcept {
        SetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook, prev);
    }
};

static inline bool IsConhostNarrowSpecialChar(uint32_t cp) noexcept {
    return IsConhostNarrowMacOptionChar(cp) || IsSaeotSymbolCodepoint(cp);
}

static inline bool RangeMayContainConhostNarrowSpecialChar(UINT first, UINT last) noexcept {
    if (last < first) return false;
    if (first == last) return IsConhostNarrowSpecialChar(first);
    return (first <= 0xFB02u && last >= 0x00A1u);
}

static int QueryConhostMonospaceCellWidth(HDC hdc) noexcept {
    if (!hdc) return 0;
    ABC abc{};
    FnGetCharABCWidthsW abcFn = g_origGetCharABCWidthsW_Full
        ? g_origGetCharABCWidthsW_Full : g_origGetCharABCWidthsW_Gdi;
    if (abcFn && abcFn(hdc, L'0', L'0', &abc)) {
        const int tot = abc.abcA + static_cast<int>(abc.abcB) + abc.abcC;
        if (tot > 0) return tot;
    }
    int w0 = 0;
    FnGetCharWidth32W wFn = g_origGetCharWidth32W_Full
        ? g_origGetCharWidth32W_Full : g_origGetCharWidth32W_Gdi;
    if (wFn && wFn(hdc, L'0', L'0', &w0) && w0 > 0) {
        return w0;
    }
    TEXTMETRICW tm{};
    if (GetTextMetricsW(hdc, &tm) && tm.tmAveCharWidth > 0) {
        return static_cast<int>(tm.tmAveCharWidth);
    }
    return 0;
}

static BOOL WINAPI Dispatch_GetCharWidth32W(
    FnGetCharWidth32W origFn, HDC hdc, UINT iFirst, UINT iLast, LPINT lpBuffer)
{
    if (IsHookProcessTerminating() ||
        GetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook) || ReentrancyGuard::IsInsideHook() ||
        !lpBuffer || !hdc || iLast < iFirst || (iLast - iFirst) > 8192u ||
        !GetHookState().IsGdiActive()) {
        return origFn(hdc, iFirst, iLast, lpBuffer);
    }
    if (IsConhostHookProcess()) {
        if (!RangeMayContainConhostNarrowSpecialChar(iFirst, iLast)) {
            return origFn(hdc, iFirst, iLast, lpBuffer);
        }
        ScopedGdiMetricHookGuard metricGuard;
        const BOOL ok = origFn(hdc, iFirst, iLast, lpBuffer);
        if (ok) {
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            const int cellW = QueryConhostMonospaceCellWidth(hdc);
            if (cellW > 0) {
                for (UINT cp = iFirst; cp <= iLast; ++cp) {
                    if (IsConhostNarrowSpecialChar(cp)) {
                        int& w = lpBuffer[cp - iFirst];
                        if (w > cellW || IsSaeotSymbolCodepoint(cp)) {
                            w = cellW;
                        }
                    }
                }
            }
        }
        return ok;
    }
    if (!RangeMayContainBmpSaeotSymbol(iFirst, iLast)) {
        return origFn(hdc, iFirst, iLast, lpBuffer);
    }
    ScopedGdiMetricHookGuard metricGuard;
    const BOOL ok = origFn(hdc, iFirst, iLast, lpBuffer);
    if (ok) {
        LastErrorGuard leGuard;
        ReentrancyGuard guard;
        GetHookState().SyncEngineConfig();
        GdiSaeotMetricCtx ctx{};
        if (PrepareGdiSaeotMetricCtx(hdc, ctx)) {
            for (UINT cp = iFirst; cp <= iLast; ++cp) {
                int symAdv = 0;
                if (TryComputeUpgradedSaeotSymbolMetrics(ctx, cp, false, symAdv)) {
                    lpBuffer[cp - iFirst] = symAdv;
                }
            }
        }
    }
    return ok;
}

static BOOL WINAPI Hook_GetCharWidth32W_Full(HDC hdc, UINT iFirst, UINT iLast, LPINT lpBuffer) {
    return Dispatch_GetCharWidth32W(g_origGetCharWidth32W_Full, hdc, iFirst, iLast, lpBuffer);
}

static BOOL WINAPI Hook_GetCharWidth32W_Gdi(HDC hdc, UINT iFirst, UINT iLast, LPINT lpBuffer) {
    return Dispatch_GetCharWidth32W(g_origGetCharWidth32W_Gdi, hdc, iFirst, iLast, lpBuffer);
}

static BOOL WINAPI Dispatch_GetCharABCWidthsW(
    FnGetCharABCWidthsW origFn, HDC hdc, UINT uFirst, UINT uLast, LPABC lpABC)
{
    if (IsHookProcessTerminating() ||
        GetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook) || ReentrancyGuard::IsInsideHook() ||
        !lpABC || !hdc || uLast < uFirst || (uLast - uFirst) > 8192u ||
        !GetHookState().IsGdiActive()) {
        return origFn(hdc, uFirst, uLast, lpABC);
    }
    if (IsConhostHookProcess()) {
        if (!RangeMayContainConhostNarrowSpecialChar(uFirst, uLast)) {
            return origFn(hdc, uFirst, uLast, lpABC);
        }
        ScopedGdiMetricHookGuard metricGuard;
        const BOOL ok = origFn(hdc, uFirst, uLast, lpABC);
        if (ok) {
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            const int cellW = QueryConhostMonospaceCellWidth(hdc);
            if (cellW > 0) {
                for (UINT cp = uFirst; cp <= uLast; ++cp) {
                    if (IsConhostNarrowSpecialChar(cp)) {
                        ABC& a = lpABC[cp - uFirst];
                        const int origTot = a.abcA + static_cast<int>(a.abcB) + a.abcC;
                        if (origTot > cellW || IsSaeotSymbolCodepoint(cp)) {
                            a = { 0, static_cast<UINT>(cellW), 0 };
                        }
                    }
                }
            }
        }
        return ok;
    }
    if (!RangeMayContainBmpSaeotSymbol(uFirst, uLast)) {
        return origFn(hdc, uFirst, uLast, lpABC);
    }
    ScopedGdiMetricHookGuard metricGuard;
    const BOOL ok = origFn(hdc, uFirst, uLast, lpABC);
    if (ok) {
        LastErrorGuard leGuard;
        ReentrancyGuard guard;
        GetHookState().SyncEngineConfig();
        GdiSaeotMetricCtx ctx{};
        if (PrepareGdiSaeotMetricCtx(hdc, ctx)) {
            for (UINT cp = uFirst; cp <= uLast; ++cp) {
                int symAdv = 0;
                ABC symAbc{};
                if (TryComputeUpgradedSaeotSymbolMetrics(ctx, cp, false, symAdv, &symAbc)) {
                    lpABC[cp - uFirst] = symAbc;
                }
            }
        }
    }
    return ok;
}

static BOOL WINAPI Hook_GetCharABCWidthsW_Full(HDC hdc, UINT uFirst, UINT uLast, LPABC lpABC) {
    return Dispatch_GetCharABCWidthsW(g_origGetCharABCWidthsW_Full, hdc, uFirst, uLast, lpABC);
}

static BOOL WINAPI Hook_GetCharABCWidthsW_Gdi(HDC hdc, UINT uFirst, UINT uLast, LPABC lpABC) {
    return Dispatch_GetCharABCWidthsW(g_origGetCharABCWidthsW_Gdi, hdc, uFirst, uLast, lpABC);
}

static BOOL WINAPI Dispatch_GetTextExtentPoint32W(
    FnGetTextExtentPoint32W origFn, HDC hdc, LPCWSTR lpString, int c, LPSIZE lpSize)
{
    if (IsHookProcessTerminating() ||
        GetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook) || ReentrancyGuard::IsInsideHook() || IsConhostHookProcess() ||
        !lpSize || !hdc || !lpString || c <= 0 || c > 8192 || !GetHookState().IsGdiActive()) {
        return origFn(hdc, lpString, c, lpSize);
    }

    // Transparent NFD -> NFC extent measurement so Win32 listviews/tooltips/dialogs size composed NFC cleanly!
    NfdComposeResult nfdRes{};
    LPCWSTR effStr = lpString;
    int effLen = c;
    if (c >= 2 && GetHookState().GetNfdRenderMode() != kNfdRenderOff &&
        MightContainNfdSequence(lpString, static_cast<size_t>(c)) &&
        ComposeNfdToNfcWithClusters(lpString, static_cast<size_t>(c), nfdRes) &&
        nfdRes.changed && !nfdRes.nfcText.empty())
    {
        effStr = nfdRes.nfcText.data();
        effLen = static_cast<int>(nfdRes.nfcText.size());
    }

    if (effStr == lpString && !QuickHasAnySaeotSymbol(lpString, c)) {
        return origFn(hdc, lpString, c, lpSize);
    }
    ScopedGdiMetricHookGuard metricGuard;
    const BOOL ok = origFn(hdc, effStr, effLen, lpSize);
    if (ok && QuickHasAnySaeotSymbol(effStr, effLen)) {
        LastErrorGuard leGuard;
        ReentrancyGuard guard;
        GetHookState().SyncEngineConfig();
        std::vector<SsaSymbolWidthAdj> adjs;
        if (CollectSsaSymbolWidthAdjustments(hdc, effStr, effLen, adjs)) {
            const int charExtra = GetTextCharacterExtra(hdc);
            int totalDelta = 0;
            for (const auto& a : adjs) {
                SIZE origSlice{};
                if (origFn(hdc, effStr + a.idx, a.unitLen, &origSlice)) {
                    // Preserve any active SetTextCharacterExtra spacing per codepoint
                    const int wantSlice = a.adv + ((charExtra != 0x80000000) ? charExtra : 0);
                    totalDelta += (wantSlice - static_cast<int>(origSlice.cx));
                }
            }
            if (totalDelta != 0) {
                lpSize->cx = std::max<LONG>(0, lpSize->cx + totalDelta);
            }
        }
    }
    return ok;
}

static BOOL WINAPI Hook_GetTextExtentPoint32W_Full(HDC hdc, LPCWSTR lpString, int c, LPSIZE lpSize) {
    return Dispatch_GetTextExtentPoint32W(g_origGetTextExtentPoint32W_Full, hdc, lpString, c, lpSize);
}

static BOOL WINAPI Hook_GetTextExtentPoint32W_Gdi(HDC hdc, LPCWSTR lpString, int c, LPSIZE lpSize) {
    return Dispatch_GetTextExtentPoint32W(g_origGetTextExtentPoint32W_Gdi, hdc, lpString, c, lpSize);
}

static BOOL WINAPI Dispatch_GetTextExtentExPointW(
    FnGetTextExtentExPointW origFn,
    HDC hdc, LPCWSTR lpszString, int cchString, int nMaxExtent,
    LPINT lpnFit, LPINT lpnDx, LPSIZE lpSize)
{
    if (IsHookProcessTerminating()) {
        return origFn(hdc, lpszString, cchString, nMaxExtent, lpnFit, lpnDx, lpSize);
    }
    if (!GetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook) && !ReentrancyGuard::IsInsideHook() && !IsConhostHookProcess() &&
        hdc && lpszString && cchString >= 2 && cchString <= 8192 &&
        GetHookState().IsGdiActive() && GetHookState().GetNfdRenderMode() != kNfdRenderOff &&
        MightContainNfdSequence(lpszString, static_cast<size_t>(cchString)) &&
        !QuickHasAnySaeotSymbol(lpszString, cchString))
    {
        NfdComposeResult nfdRes{};
        if (ComposeNfdToNfcWithClusters(lpszString, static_cast<size_t>(cchString), nfdRes) &&
            nfdRes.changed && !nfdRes.nfcText.empty())
        {
            ScopedGdiMetricHookGuard metricGuard;
            LastErrorGuard leGuard;
            const int nfcLen = static_cast<int>(nfdRes.nfcText.size());
            std::vector<int> nfcDx(static_cast<size_t>(nfcLen), 0);
            int nfcFit = 0;
            SIZE nfcSize{};
            const BOOL ok = origFn(
                hdc, nfdRes.nfcText.data(), nfcLen, nMaxExtent,
                lpnFit ? &nfcFit : nullptr,
                lpnDx ? nfcDx.data() : nullptr,
                &nfcSize);
            if (ok) {
                int origFit = cchString;
                if (lpnFit) {
                    if (nfcFit <= 0) {
                        origFit = 0;
                    } else {
                        const size_t lastIdx = std::min<size_t>(static_cast<size_t>(nfcFit), nfdRes.nfcText.size()) - 1u;
                        origFit = static_cast<int>(nfdRes.nfcOrigStart[lastIdx] + nfdRes.nfcOrigLen[lastIdx]);
                        origFit = std::min(origFit, cchString);
                    }
                    *lpnFit = origFit;
                }
                if (lpnDx) {
                    const int copyCount = lpnFit ? origFit : cchString;
                    for (int k = 0; k < copyCount; ++k) {
                        const uint32_t ej = nfdRes.origToNfcIdx[static_cast<size_t>(k)];
                        lpnDx[k] = (ej < static_cast<uint32_t>(nfcLen)) ? nfcDx[ej] : 0;
                    }
                }
                if (lpSize) *lpSize = nfcSize;
                return TRUE;
            }
        }
    }
    if (!GetHookTlsFlag2(HookTlsFlag2::InGdiMetricHook) && !ReentrancyGuard::IsInsideHook() && !IsConhostHookProcess() &&
        hdc && lpszString && cchString > 0 && cchString <= 8192 &&
        GetHookState().IsGdiActive() && QuickHasAnySaeotSymbol(lpszString, cchString))
    {
        ScopedGdiMetricHookGuard metricGuard;
        LastErrorGuard leGuard;
        ReentrancyGuard guard;
        GetHookState().SyncEngineConfig();
        std::vector<SsaSymbolWidthAdj> adjs;
        if (CollectSsaSymbolWidthAdjustments(hdc, lpszString, cchString, adjs)) {
            std::vector<int> fullDx(static_cast<size_t>(cchString), 0);
            int dummyFit = 0;
            SIZE fullSize{};
            // Query full unclipped cumulative extents so shorter symbol advances (e.g. 18->15px)
            // accurately increase *lpnFit and adjust every subsequent entry in lpnDx!
            const BOOL ok = origFn(
                hdc, lpszString, cchString,
                (lpnFit != nullptr) ? INT_MAX : nMaxExtent,
                (lpnFit != nullptr) ? &dummyFit : nullptr,
                fullDx.data(),
                &fullSize);
            if (!ok || (lpnFit != nullptr && dummyFit != cchString)) {
                return origFn(hdc, lpszString, cchString, nMaxExtent, lpnFit, lpnDx, lpSize);
            }

            // Compute exact per-index delta from the native cumulative extents array
            std::vector<int> deltaAt(static_cast<size_t>(cchString), 0);
            const int charExtra = GetTextCharacterExtra(hdc);
            const int extraAdd = (charExtra != 0x80000000) ? charExtra : 0;
            for (const auto& a : adjs) {
                const int prevCum = (a.idx > 0) ? fullDx[static_cast<size_t>(a.idx - 1)] : 0;
                const int endIdx = std::min(cchString - 1, a.idx + a.unitLen - 1);
                const int origAdvance = fullDx[static_cast<size_t>(endIdx)] - prevCum;
                const int wantAdvance = a.adv + extraAdd;
                deltaAt[static_cast<size_t>(a.idx)] += (wantAdvance - origAdvance);
                if (a.unitLen == 2 && (a.idx + 1) < cchString) {
                    // Place the entire glyph width on the lead surrogate; trailing surrogate has 0 advance
                    const int midOrig = fullDx[static_cast<size_t>(a.idx)] - prevCum;
                    const int tailOrig = fullDx[static_cast<size_t>(a.idx + 1)] - fullDx[static_cast<size_t>(a.idx)];
                    deltaAt[static_cast<size_t>(a.idx)]     = (wantAdvance - midOrig);
                    deltaAt[static_cast<size_t>(a.idx + 1)] = (0 - tailOrig);
                }
            }

            int runningDelta = 0;
            int fitCount = 0;
            for (int k = 0; k < cchString; ++k) {
                runningDelta += deltaAt[static_cast<size_t>(k)];
                const int adjCum = std::max(0, fullDx[static_cast<size_t>(k)] + runningDelta);
                fullDx[static_cast<size_t>(k)] = adjCum;
                if (lpnFit && adjCum <= nMaxExtent) {
                    fitCount = k + 1;
                }
            }

            if (lpnFit) *lpnFit = fitCount;
            if (lpnDx) {
                const int copyCount = lpnFit ? fitCount : cchString;
                for (int k = 0; k < copyCount; ++k) {
                    lpnDx[k] = fullDx[static_cast<size_t>(k)];
                }
            }
            if (lpSize) {
                fullSize.cx = std::max<LONG>(0, fullSize.cx + runningDelta);
                *lpSize = fullSize;
            }
            return TRUE;
        }
    }
    return origFn(hdc, lpszString, cchString, nMaxExtent, lpnFit, lpnDx, lpSize);
}

static BOOL WINAPI Hook_GetTextExtentExPointW_Full(
    HDC hdc, LPCWSTR lpszString, int cchString, int nMaxExtent,
    LPINT lpnFit, LPINT lpnDx, LPSIZE lpSize)
{
    return Dispatch_GetTextExtentExPointW(
        g_origGetTextExtentExPointW_Full, hdc, lpszString, cchString, nMaxExtent, lpnFit, lpnDx, lpSize);
}

static BOOL WINAPI Hook_GetTextExtentExPointW_Gdi(
    HDC hdc, LPCWSTR lpszString, int cchString, int nMaxExtent,
    LPINT lpnFit, LPINT lpnDx, LPSIZE lpSize)
{
    return Dispatch_GetTextExtentExPointW(
        g_origGetTextExtentExPointW_Gdi, hdc, lpszString, cchString, nMaxExtent, lpnFit, lpnDx, lpSize);
}

// ============================================================================
// GDI Font Substitution Hooks (CreateFontIndirectW/A/ExW & CreateFontW/A)
// Substitutes requested GDI fonts at HFONT creation time so layout metrics,
// Uniscribe shaping, Qt GetFontData, and FreeType glyph indices stay 100%
// consistent with zero clipping or drift!
// ============================================================================
static inline bool TryResolveGdiFontSubWithPolicy(
    const wchar_t* faceName, BYTE charSet, BYTE pitchAndFamily,
    std::wstring& outTarget, RuntimeFontSubPolicy& outPolicy, LONG& outGen,
    bool allowUniscribeBypass = false,
    bool* outConsumedUniscribeBypass = nullptr,
    bool* outPinnedNative = nullptr)
{
    outTarget.clear();
    outPolicy = RuntimeFontSubPolicy{};
    outGen = -999999;
    if (outConsumedUniscribeBypass) *outConsumedUniscribeBypass = false;
    if (outPinnedNative) *outPinnedNative = false;
    if (!faceName || faceName[0] == L'\0' || faceName[0] == L'@') return false;
    if (charSet == SYMBOL_CHARSET || charSet == OEM_CHARSET) return false;
    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return false;
    const LONG gen = state.GetCurrentGeneration();
    if (allowUniscribeBypass && ConsumeUniscribeFallbackCreateFontBypass(gen)) {
        outGen = gen;
        if (outConsumedUniscribeBypass) *outConsumedUniscribeBypass = true;
        return false;
    }
    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    if (!HasActiveRuntimeFontSubstitution(gen)) return false;
    if (IsFacePinnedByLivePreSubHfontOnThread(GetCurrentThreadId(), faceName, gen)) {
        outGen = gen;
        if (outPinnedNative) *outPinnedNative = true;
        return false;
    }
    if (ResolveRuntimeFontSubstitutionWithPolicy(faceName, pitchAndFamily, gen, outPolicy) &&
        !outPolicy.targetFont.empty() && outPolicy.targetFont.size() < LF_FACESIZE) {
        outTarget = outPolicy.targetFont;
        outGen = gen;
        return true;
    }
    return false;
}

static inline bool ShouldClearGdiLogFontWidth(
    const wchar_t* faceName,
    BYTE charSet,
    LONG lfWidth,
    bool consumedUniscribeBypass) noexcept
{
    if (lfWidth == 0) return false;
    if (charSet == SYMBOL_CHARSET) return false;
    if (IsConhostHookProcess()) return false;
    if (consumedUniscribeBypass) return true;
    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return false;
    const LONG gen = state.GetCurrentGeneration();
    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    return ShouldSanitizeLogFontWidthForRuntimeSub(faceName, gen);
}

// Returns true when the GDI CreateFont* caller resides inside console.dll (the conhost.exe
// Properties / Defaults dialog). console.dll enumerates candidate console fonts via
// CreateFontIndirectW + GetTextMetricsW and filters point sizes by tm.tmCharSet; substituting
// fonts inside console.dll breaks DBCS charset matching and triggers "Point size should be
// between 5 and 72" when changing fonts!
static bool IsCallerInConsoleDll(void* callerAddr) noexcept {
    if (!callerAddr || !IsConhostHookProcess()) return false;
    HMODULE hMod = GetModuleHandleW(L"console.dll");
    if (!hMod) return false;
    const auto base = reinterpret_cast<uintptr_t>(hMod);
    const auto addr = reinterpret_cast<uintptr_t>(callerAddr);
    if (addr < base) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hMod);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + static_cast<uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const uintptr_t end = base + static_cast<uintptr_t>(nt->OptionalHeader.SizeOfImage);
    return addr < end;
}

static std::mutex g_subCharsetCacheMutex;
static LONG g_subCharsetCacheGen = -999999;
static std::unordered_map<std::wstring, bool> g_subCharsetCache;

// Preserves concrete requested charsets (ANSI_CHARSET 0x00, HANGEUL_CHARSET 0x81,
// SHIFTJIS_CHARSET 0x80, GB2312_CHARSET 0x86, CHINESEBIG5_CHARSET 0x88, EASTEUROPE/RUSSIAN/etc.)
// on substituted LOGFONTs whenever the target font natively supports that charset, avoiding GDI
// mapping DEFAULT_CHARSET (1) -> tmCharSet=0xFE (254) which breaks CJK DBCS font-charset filters
// (conhost.exe) AND Microsoft Excel's GdiFontInit -> FindFontComparator font-table identity check
// (preventing 620-deep EXCEL.EXE <-> RICHED20.DLL Formula Bar stack overflows!).
// Caller MUST hold ReentrancyGuard before invoking this helper!
static BYTE ResolveSubLogFontCharSet(const wchar_t* targetFace, BYTE origCharSet, LONG gen) noexcept {
    if (!targetFace || targetFace[0] == L'\0' ||
        origCharSet == DEFAULT_CHARSET ||
        origCharSet == SYMBOL_CHARSET ||
        origCharSet == OEM_CHARSET) {
        return DEFAULT_CHARSET;
    }
    std::wstring key;
    key.reserve(wcslen(targetFace) + 4u);
    for (const wchar_t* p = targetFace; *p; ++p) {
        key.push_back(static_cast<wchar_t>(towlower(*p)));
    }
    key.push_back(L'#');
    key.push_back(static_cast<wchar_t>(origCharSet));

    {
        std::lock_guard<std::mutex> lock(g_subCharsetCacheMutex);
        if (g_subCharsetCacheGen != gen) {
            g_subCharsetCache.clear();
            g_subCharsetCacheGen = gen;
        }
        auto it = g_subCharsetCache.find(key);
        if (it != g_subCharsetCache.end()) {
            return it->second ? origCharSet : DEFAULT_CHARSET;
        }
    }

    struct EnumCsProbe { bool found = false; };
    auto cb = [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) -> int {
        reinterpret_cast<EnumCsProbe*>(lp)->found = true;
        return 0;
    };
    EnumCsProbe probe{};
    if (HDC scrDc = GetDC(nullptr)) {
        LOGFONTW qlf{};
        qlf.lfCharSet = origCharSet;
        wcsncpy_s(qlf.lfFaceName, targetFace, _TRUNCATE);
        EnumFontFamiliesExW(scrDc, &qlf, cb, reinterpret_cast<LPARAM>(&probe), 0);
        ReleaseDC(nullptr, scrDc);
    }

    {
        std::lock_guard<std::mutex> lock(g_subCharsetCacheMutex);
        if (g_subCharsetCacheGen != gen) {
            g_subCharsetCache.clear();
            g_subCharsetCacheGen = gen;
        }
        if (g_subCharsetCache.size() >= 256u) {
            g_subCharsetCache.clear();
        }
        g_subCharsetCache[key] = probe.found;
    }
    return probe.found ? origCharSet : DEFAULT_CHARSET;
}

static HFONT WINAPI Dispatch_CreateFontIndirectW(FnCreateFontIndirectW origFn, const LOGFONTW* lplf, void* callerAddr) {
    if (IsHookProcessTerminating()) {
        return origFn(lplf);
    }
    if (!ReentrancyGuard::IsInsideHook() && lplf) {
        if (IsCallerInConsoleDll(callerAddr)) {
            ReentrancyGuard guard;
            return origFn(lplf);
        }
        std::wstring target;
        RuntimeFontSubPolicy policy{};
        LONG gen = -999999;
        bool consumedBypass = false;
        bool pinnedNative = false;
        if (TryResolveGdiFontSubWithPolicy(lplf->lfFaceName, lplf->lfCharSet, lplf->lfPitchAndFamily, target, policy, gen, true, &consumedBypass, &pinnedNative)) {
            LOGFONTW sub = *lplf;
            wcsncpy_s(sub.lfFaceName, target.c_str(), _TRUNCATE);
            // Never carry font A's lfWidth onto substituted font B: GDI scales width by lfWidth / OS2.xAvgCharWidth,
            // so e.g. Malgun Gothic (0.46em) -> Noto Sans KR (0.94em) would squish glyphs to ~50% width!
            sub.lfWidth = 0;
            ReentrancyGuard guard;
            sub.lfCharSet = ResolveSubLogFontCharSet(target.c_str(), lplf->lfCharSet, gen);
            HFONT hf = origFn(&sub);
            if (hf) RecordSubHfontPolicy(hf, gen, lplf->lfFaceName, policy, lplf->lfCharSet, lplf->lfPitchAndFamily);
            return hf;
        }
        if (!pinnedNative && ShouldClearGdiLogFontWidth(lplf->lfFaceName, lplf->lfCharSet, lplf->lfWidth, consumedBypass)) {
            LOGFONTW clean = *lplf;
            clean.lfWidth = 0;
            ReentrancyGuard guard;
            HFONT hf = origFn(&clean);
            if (hf && consumedBypass) RecordPostHookBypassHfont(hf, gen);
            return hf;
        }
        ReentrancyGuard guard;
        HFONT hf = origFn(lplf);
        if (hf && consumedBypass) RecordPostHookBypassHfont(hf, gen);
        return hf;
    }
    return origFn(lplf);
}

static HFONT WINAPI Hook_CreateFontIndirectW_Full(const LOGFONTW* lplf) {
    return Dispatch_CreateFontIndirectW(g_origCreateFontIndirectW_Full, lplf, _ReturnAddress());
}

static HFONT WINAPI Hook_CreateFontIndirectW_Gdi(const LOGFONTW* lplf) {
    return Dispatch_CreateFontIndirectW(g_origCreateFontIndirectW_Gdi, lplf, _ReturnAddress());
}

static HFONT WINAPI Dispatch_CreateFontIndirectExW(FnCreateFontIndirectExW origFn, const ENUMLOGFONTEXDVW* penumlfex, void* callerAddr) {
    if (IsHookProcessTerminating()) {
        return origFn(penumlfex);
    }
    if (!ReentrancyGuard::IsInsideHook() && penumlfex) {
        if (IsCallerInConsoleDll(callerAddr)) {
            ReentrancyGuard guard;
            return origFn(penumlfex);
        }
        const LOGFONTW& lf = penumlfex->elfEnumLogfontEx.elfLogFont;
        std::wstring target;
        RuntimeFontSubPolicy policy{};
        LONG gen = -999999;
        bool consumedBypass = false;
        bool pinnedNative = false;
        if (TryResolveGdiFontSubWithPolicy(lf.lfFaceName, lf.lfCharSet, lf.lfPitchAndFamily, target, policy, gen, true, &consumedBypass, &pinnedNative)) {
            ENUMLOGFONTEXDVW sub = *penumlfex;
            wcsncpy_s(sub.elfEnumLogfontEx.elfLogFont.lfFaceName, target.c_str(), _TRUNCATE);
            sub.elfEnumLogfontEx.elfLogFont.lfWidth   = 0;
            sub.elfDesignVector.dvNumAxes             = 0;
            wcsncpy_s(sub.elfEnumLogfontEx.elfFullName, target.c_str(), _TRUNCATE);
            ReentrancyGuard guard;
            sub.elfEnumLogfontEx.elfLogFont.lfCharSet = ResolveSubLogFontCharSet(target.c_str(), lf.lfCharSet, gen);
            HFONT hf = origFn(&sub);
            if (hf) RecordSubHfontPolicy(hf, gen, lf.lfFaceName, policy, lf.lfCharSet, lf.lfPitchAndFamily);
            return hf;
        }
        if (!pinnedNative && ShouldClearGdiLogFontWidth(lf.lfFaceName, lf.lfCharSet, lf.lfWidth, consumedBypass)) {
            ENUMLOGFONTEXDVW clean = *penumlfex;
            clean.elfEnumLogfontEx.elfLogFont.lfWidth = 0;
            ReentrancyGuard guard;
            HFONT hf = origFn(&clean);
            if (hf && consumedBypass) RecordPostHookBypassHfont(hf, gen);
            return hf;
        }
        ReentrancyGuard guard;
        HFONT hf = origFn(penumlfex);
        if (hf && consumedBypass) RecordPostHookBypassHfont(hf, gen);
        return hf;
    }
    return origFn(penumlfex);
}

static HFONT WINAPI Hook_CreateFontIndirectExW_Full(const ENUMLOGFONTEXDVW* penumlfex) {
    return Dispatch_CreateFontIndirectExW(g_origCreateFontIndirectExW_Full, penumlfex, _ReturnAddress());
}

static HFONT WINAPI Hook_CreateFontIndirectExW_Gdi(const ENUMLOGFONTEXDVW* penumlfex) {
    return Dispatch_CreateFontIndirectExW(g_origCreateFontIndirectExW_Gdi, penumlfex, _ReturnAddress());
}

static HFONT WINAPI Dispatch_CreateFontIndirectExA(FnCreateFontIndirectExA origFn, const ENUMLOGFONTEXDVA* penumlfex, void* callerAddr) {
    if (IsHookProcessTerminating()) {
        return origFn(penumlfex);
    }
    if (!ReentrancyGuard::IsInsideHook() && penumlfex) {
        if (IsCallerInConsoleDll(callerAddr)) {
            ReentrancyGuard guard;
            return origFn(penumlfex);
        }
        const LOGFONTA& lf = penumlfex->elfEnumLogfontEx.elfLogFont;
        wchar_t wFace[LF_FACESIZE]{};
        const bool hasFace = (lf.lfFaceName[0] != '\0' &&
                              MultiByteToWideChar(CP_ACP, 0, lf.lfFaceName, -1, wFace, LF_FACESIZE) > 0);
        bool pinnedNative = false;
        if (hasFace && lf.lfCharSet != SYMBOL_CHARSET && lf.lfCharSet != OEM_CHARSET) {
            std::wstring target;
            RuntimeFontSubPolicy policy{};
            LONG gen = -999999;
            if (TryResolveGdiFontSubWithPolicy(wFace, lf.lfCharSet, lf.lfPitchAndFamily, target, policy, gen, false, nullptr, &pinnedNative)) {
                FnCreateFontIndirectW createW = g_origCreateFontIndirectW_Full
                    ? g_origCreateFontIndirectW_Full : g_origCreateFontIndirectW_Gdi;
                if (createW) {
                    LOGFONTW sub{};
                    sub.lfHeight         = lf.lfHeight;
                    sub.lfWidth          = 0;
                    sub.lfEscapement     = lf.lfEscapement;
                    sub.lfOrientation    = lf.lfOrientation;
                    sub.lfWeight         = lf.lfWeight;
                    sub.lfItalic         = lf.lfItalic;
                    sub.lfUnderline      = lf.lfUnderline;
                    sub.lfStrikeOut      = lf.lfStrikeOut;
                    sub.lfOutPrecision   = lf.lfOutPrecision;
                    sub.lfClipPrecision  = lf.lfClipPrecision;
                    sub.lfQuality        = lf.lfQuality;
                    sub.lfPitchAndFamily = lf.lfPitchAndFamily;
                    wcsncpy_s(sub.lfFaceName, target.c_str(), _TRUNCATE);
                    ReentrancyGuard guard;
                    sub.lfCharSet        = ResolveSubLogFontCharSet(target.c_str(), lf.lfCharSet, gen);
                    HFONT hf = createW(&sub);
                    if (hf) RecordSubHfontPolicy(hf, gen, wFace, policy, lf.lfCharSet, lf.lfPitchAndFamily);
                    return hf;
                }
            }
        }
        if (!pinnedNative && ShouldClearGdiLogFontWidth(hasFace ? wFace : L"", lf.lfCharSet, lf.lfWidth, false)) {
            ENUMLOGFONTEXDVA clean = *penumlfex;
            clean.elfEnumLogfontEx.elfLogFont.lfWidth = 0;
            ReentrancyGuard guard;
            return origFn(&clean);
        }
        ReentrancyGuard guard;
        return origFn(penumlfex);
    }
    return origFn(penumlfex);
}

static HFONT WINAPI Hook_CreateFontIndirectExA_Full(const ENUMLOGFONTEXDVA* penumlfex) {
    return Dispatch_CreateFontIndirectExA(g_origCreateFontIndirectExA_Full, penumlfex, _ReturnAddress());
}

static HFONT WINAPI Hook_CreateFontIndirectExA_Gdi(const ENUMLOGFONTEXDVA* penumlfex) {
    return Dispatch_CreateFontIndirectExA(g_origCreateFontIndirectExA_Gdi, penumlfex, _ReturnAddress());
}

static HGDIOBJ WINAPI Dispatch_GetStockObject(FnGetStockObject origFn, int i) {
    if (IsHookProcessTerminating()) {
        return origFn(i);
    }
    // Only intercept legacy Win32 UI font stock objects (never brushes/pens/palettes or OEM_FIXED_FONT raster!)
    const bool isGuiVarFont = (i == DEFAULT_GUI_FONT || i == ANSI_VAR_FONT || i == SYSTEM_FONT || i == DEVICE_DEFAULT_FONT);
    const bool isFixedFont  = (i == ANSI_FIXED_FONT || i == SYSTEM_FIXED_FONT);
    if ((!isGuiVarFont && !isFixedFont) || ReentrancyGuard::IsInsideHook()) {
        return origFn(i);
    }

    // Hold ReentrancyGuard across origFn(i) so gdi32!GetStockObject -> gdi32full!GetStockObject never double-hooks!
    ReentrancyGuard guard;
    HGDIOBJ origObj = origFn(i);
    if (!origObj) return origObj;

    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return origObj;
    const LONG gen = state.GetCurrentGeneration();
    if (!HasActiveRuntimeFontSubstitution(gen)) return origObj;

    LastErrorGuard leGuard;

    LOGFONTW lf{};
    if (GetObjectW(origObj, sizeof(lf), &lf) != sizeof(lf)) return origObj;

    std::wstring origFace(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE));
    if (IsFacePinnedByLivePreSubHfontOnThread(GetCurrentThreadId(), origFace.c_str(), gen)) {
        return origObj;
    }
    std::wstring target;
    RuntimeFontSubPolicy stockPolicy{};
    if (isGuiVarFont) {
        // DEFAULT_GUI_FONT ("MS Shell Dlg") & ANSI_VAR_FONT ("MS Sans Serif") -> Message (fallback SystemUi -> Common)
        // SYSTEM_FONT ("System") -> SystemUi -> Common
        if (ResolveRuntimeFontSubstitutionWithPolicy(origFace.c_str(), lf.lfPitchAndFamily, gen, stockPolicy) &&
            !stockPolicy.targetFont.empty()) {
            target = stockPolicy.targetFont;
        } else {
            const WinUiFontComponent comp = (i == SYSTEM_FONT || i == DEVICE_DEFAULT_FONT)
                ? WinUiFontComponent::SystemUi : WinUiFontComponent::Message;
            if (ResolveRuntimeWinUiComponentFontWithPolicy(comp, origFace.c_str(), gen, stockPolicy) &&
                !stockPolicy.targetFont.empty()) {
                target = stockPolicy.targetFont;
            }
        }
    } else {
        if (ResolveRuntimeFontSubstitutionWithPolicy(origFace.c_str(), FIXED_PITCH | FF_MODERN, gen, stockPolicy) &&
            !stockPolicy.targetFont.empty()) {
            target = stockPolicy.targetFont;
        }
    }

    if (target.empty() || target.size() >= LF_FACESIZE || AreSameFontFamilyByAlias(target, origFace)) {
        return origObj;
    }

    auto makeStockSubLogFont = [&]() -> LOGFONTW {
        LOGFONTW sub = lf;
        wcsncpy_s(sub.lfFaceName, target.c_str(), _TRUNCATE);
        // Clear legacy raster .FON lfWidth (e.g. SYSTEM_FONT w=7/9, ANSI_VAR_FONT w=9) & raster precision
        // so scalable CJK/proportional TrueType targets never get horizontally squished!
        sub.lfWidth          = 0;
        sub.lfCharSet        = ResolveSubLogFontCharSet(target.c_str(), lf.lfCharSet, gen);
        sub.lfOutPrecision   = OUT_DEFAULT_PRECIS;
        sub.lfPitchAndFamily = isFixedFont
            ? static_cast<BYTE>(FIXED_PITCH | FF_MODERN)
            : static_cast<BYTE>(DEFAULT_PITCH | FF_DONTCARE);
        if (isGuiVarFont && sub.lfHeight != 0) {
            const WinUiFontComponent szComp = (i == SYSTEM_FONT || i == DEVICE_DEFAULT_FONT)
                ? WinUiFontComponent::SystemUi : WinUiFontComponent::Message;
            const int szPt = ResolveRuntimeWinUiComponentFontSizePt(szComp, gen);
            if (szPt > 0) {
                const int nativePt = std::max(6, ResolveRuntimeWinUiComponentNativeSizePt(szComp, gen));
                if (szPt != nativePt) {
                    const double scaled = static_cast<double>(sub.lfHeight) *
                        (static_cast<double>(szPt) / static_cast<double>(nativePt));
                    LONG newH = static_cast<LONG>(scaled >= 0.0 ? (scaled + 0.5) : (scaled - 0.5));
                    if (newH == 0) newH = (sub.lfHeight < 0) ? -1 : 1;
                    sub.lfHeight = newH;
                }
            }
        }
        return sub;
    };

    auto protectStockHfontLocked = [&](HFONT hf) {
        const size_t slot = StockIdToProtectedSlot(i);
        if (hf && slot < kProtectedStockHfontSlots) {
            g_protectedStockHfonts[slot].store(hf, std::memory_order_release);
            g_hasProtectedStockHfonts.store(true, std::memory_order_release);
        }
    };

    std::lock_guard<std::mutex> lock(g_stockFontCacheMutex);
    for (auto& entry : g_stockFontCache) {
        if (entry.stockId == i) {
            if (entry.gen == gen && _wcsicmp(entry.targetFace.c_str(), target.c_str()) == 0 &&
                entry.hFont && GetObjectType(entry.hFont) == OBJ_FONT) {
                return entry.hFont;
            }
            // Target changed (or handle invalidated) -> retire previous handle safely (never DeleteObject while live)
            if (entry.hFont && GetObjectType(entry.hFont) == OBJ_FONT) {
                g_retiredStockFonts.push_back(entry.hFont);
                g_hasRetiredStockHfonts.store(true, std::memory_order_release);
            }
            entry.hFont = nullptr;
            LOGFONTW sub = makeStockSubLogFont();
            FnCreateFontIndirectW createW = g_origCreateFontIndirectW_Full
                ? g_origCreateFontIndirectW_Full : g_origCreateFontIndirectW_Gdi;
            entry.hFont      = createW ? createW(&sub) : CreateFontIndirectW(&sub);
            entry.gen        = gen;
            entry.targetFace = target;
            if (entry.hFont) {
                protectStockHfontLocked(entry.hFont);
                RecordSubHfontPolicy(entry.hFont, gen, origFace.c_str(), stockPolicy, lf.lfCharSet, lf.lfPitchAndFamily);
            }
            return entry.hFont ? static_cast<HGDIOBJ>(entry.hFont) : origObj;
        }
    }

    LOGFONTW sub = makeStockSubLogFont();
    FnCreateFontIndirectW createW = g_origCreateFontIndirectW_Full
        ? g_origCreateFontIndirectW_Full : g_origCreateFontIndirectW_Gdi;
    HFONT hf = createW ? createW(&sub) : CreateFontIndirectW(&sub);
    if (!hf) return origObj;
    protectStockHfontLocked(hf);
    RecordSubHfontPolicy(hf, gen, origFace.c_str(), stockPolicy, lf.lfCharSet, lf.lfPitchAndFamily);
    g_stockFontCache.push_back(CachedStockSubFont{ i, gen, target, hf });
    return hf;
}

static HGDIOBJ WINAPI Hook_GetStockObject_Full(int i) {
    return Dispatch_GetStockObject(g_origGetStockObject_Full, i);
}

static HGDIOBJ WINAPI Hook_GetStockObject_Gdi(int i) {
    return Dispatch_GetStockObject(g_origGetStockObject_Gdi, i);
}

// Mirrors Windows kernel HKLM\...\FontSubstitutes semantics for GDI32!GetTextFaceAliasW:
// user32!CreateDialogFont calls GetTextFaceAliasW() after CreateFontIndirectW() on every non-"MS Shell Dlg"
// dialog template (such as ko-KR comctl32/shell32 "맑은 고딕" Properties sheets!) and rejects/deletes the font
// (falling back to SYSTEM_FONT!) if GetTextFaceAliasW() does not match the template's requested face name!
static int WINAPI Dispatch_GetTextFaceAliasW(FnGetTextFaceAliasW origFn, HDC hdc, int c, LPWSTR lpName) {
    if (IsHookProcessTerminating()) {
        return origFn(hdc, c, lpName);
    }
    if (!ReentrancyGuard::IsInsideHook() && hdc) {
        auto& state = GetHookState();
        if (state.IsGdiActive() && !IsCurrentProcessWpfRuntime()) {
            const LONG gen = state.GetCurrentGeneration();
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            if (HasActiveRuntimeFontSubstitution(gen)) {
                HFONT hf = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
                wchar_t origFace[LF_FACESIZE]{};
                if (hf && LookupSubHfontOrigFace(hf, gen, origFace)) {
                    const int need = static_cast<int>(wcslen(origFace)) + 1;
                    if (!lpName) {
                        return need;
                    }
                    if (c <= 0) {
                        return 0;
                    }
                    const int copyChars = std::min(c - 1, need - 1);
                    if (copyChars > 0) {
                        std::memcpy(lpName, origFace, static_cast<size_t>(copyChars) * sizeof(wchar_t));
                    }
                    lpName[copyChars] = L'\0';
                    return copyChars + 1;
                }
            }
            return origFn(hdc, c, lpName);
        }
    }
    return origFn(hdc, c, lpName);
}

static int WINAPI Hook_GetTextFaceAliasW_Full(HDC hdc, int c, LPWSTR lpName) {
    return Dispatch_GetTextFaceAliasW(g_origGetTextFaceAliasW_Full, hdc, c, lpName);
}

static int WINAPI Hook_GetTextFaceAliasW_Gdi(HDC hdc, int c, LPWSTR lpName) {
    return Dispatch_GetTextFaceAliasW(g_origGetTextFaceAliasW_Gdi, hdc, c, lpName);
}

// Conhost & Microsoft Office GetTextFaceW parity hook:
// - conhost.exe!GdiEngine::_DoUpdateFont calls GetTextFaceW after CreateFontIndirectW to store its
//   realized console face name and pass it to console.dll.
// - Microsoft Excel (GdiFontInit -> CompareLogFont) calls GetTextFaceW right after CreateFontIndirectW
//   and enters a 5-retry ANSI/OEM/SYMBOL fallback loop if GetTextFaceW does not match the requested
//   face name.
// Returning the original requested face name for substituted HFONTs satisfies both apps while saeot's
// internal ResolveGdiFont (inside ReentrancyGuard) continues seeing the true physical substituted font!
static int WINAPI Dispatch_GetTextFaceW_OrigParity(FnGetTextFaceW origFn, HDC hdc, int c, LPWSTR lpName) {
    if (IsHookProcessTerminating()) {
        return origFn(hdc, c, lpName);
    }
    if (!ReentrancyGuard::IsInsideHook() && hdc) {
        auto& state = GetHookState();
        if (state.IsGdiActive()) {
            const LONG gen = state.GetCurrentGeneration();
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            if (HasActiveRuntimeFontSubstitution(gen)) {
                HFONT hf = reinterpret_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
                wchar_t origFace[LF_FACESIZE]{};
                if (hf && LookupSubHfontOrigFace(hf, gen, origFace)) {
                    const int need = static_cast<int>(wcslen(origFace)) + 1;
                    if (!lpName || c == 0) {
                        return need;
                    }
                    if (c < 0) {
                        return 0;
                    }
                    const int copyChars = std::min(c - 1, need - 1);
                    if (copyChars > 0) {
                        std::memcpy(lpName, origFace, static_cast<size_t>(copyChars) * sizeof(wchar_t));
                    }
                    lpName[copyChars] = L'\0';
                    return copyChars + 1;
                }
            }
            return origFn(hdc, c, lpName);
        }
    }
    return origFn(hdc, c, lpName);
}

static int WINAPI Hook_GetTextFaceW_Full(HDC hdc, int c, LPWSTR lpName) {
    return Dispatch_GetTextFaceW_OrigParity(g_origGetTextFaceW_Full, hdc, c, lpName);
}

static int WINAPI Hook_GetTextFaceW_Gdi(HDC hdc, int c, LPWSTR lpName) {
    return Dispatch_GetTextFaceW_OrigParity(g_origGetTextFaceW_Gdi, hdc, c, lpName);
}

// Microsoft Office GetTextMetricsW metadata parity hook:
// Preserves originally requested tmCharSet and upper family nibble of tmPitchAndFamily for substituted
// HFONTs so Excel's GdiFontInit -> FindFontComparator always matches the table entry it just created
// (even when a DBCS source font substitutes to a Latin-only target or FF_SWISS substitutes to FF_DONTCARE),
// preventing 620-deep EXCEL.EXE <-> RICHED20.DLL Formula Bar stack overflows while keeping all geometric
// metrics (tmHeight/tmAscent/tmDescent/tmAveCharWidth/etc.) 100% authentic from the substituted font.
static BOOL WINAPI Dispatch_GetTextMetricsW_OfficeParity(FnGetTextMetricsW origFn, HDC hdc, LPTEXTMETRICW lptm) {
    if (IsHookProcessTerminating() || ReentrancyGuard::IsInsideHook()) {
        return origFn(hdc, lptm);
    }
    ReentrancyGuard guard;
    const BOOL ok = origFn(hdc, lptm);
    if (ok && lptm && hdc) {
        auto& state = GetHookState();
        if (state.IsGdiActive()) {
            const LONG gen = state.GetCurrentGeneration();
            LastErrorGuard leGuard;
            if (HasActiveRuntimeFontSubstitution(gen)) {
                HFONT hf = reinterpret_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
                BYTE origCharSet = DEFAULT_CHARSET;
                BYTE origPitchAndFamily = 0;
                if (hf && LookupSubHfontOrigMeta(hf, gen, origCharSet, origPitchAndFamily)) {
                    ApplyOfficeSubFontTextMetricsParity(
                        lptm->tmCharSet, lptm->tmPitchAndFamily, origCharSet, origPitchAndFamily);
                }
            }
        }
    }
    return ok;
}

static BOOL WINAPI Hook_GetTextMetricsW_Full(HDC hdc, LPTEXTMETRICW lptm) {
    return Dispatch_GetTextMetricsW_OfficeParity(g_origGetTextMetricsW_Full, hdc, lptm);
}

static BOOL WINAPI Hook_GetTextMetricsW_Gdi(HDC hdc, LPTEXTMETRICW lptm) {
    return Dispatch_GetTextMetricsW_OfficeParity(g_origGetTextMetricsW_Gdi, hdc, lptm);
}

// Preserves Win32's stock-object DeleteObject() no-op contract for substituted GetStockObject() HFONTs.
// Fast path: 1 atomic acquire load when no stock font was substituted; 8 L1-resident pointer checks otherwise (zero locks!).
static BOOL WINAPI Hook_DeleteObject_Gdi(HGDIOBJ ho) {
    if (IsHookProcessTerminating()) {
        return g_origDeleteObject_Gdi(ho);
    }
    if (ho && g_hasProtectedStockHfonts.load(std::memory_order_acquire)) {
        for (size_t k = 0; k < kProtectedStockHfontSlots; ++k) {
            if (g_protectedStockHfonts[k].load(std::memory_order_relaxed) == ho) {
                return TRUE;
            }
        }
        if (g_hasRetiredStockHfonts.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(g_stockFontCacheMutex);
            for (HFONT rhf : g_retiredStockFonts) {
                if (static_cast<HGDIOBJ>(rhf) == ho) {
                    return TRUE;
                }
            }
        }
    }
    return g_origDeleteObject_Gdi(ho);
}

static HFONT WINAPI Dispatch_CreateFontW(
    FnCreateFontW origFn,
    int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight,
    DWORD bItalic, DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet,
    DWORD iOutPrecision, DWORD iClipPrecision, DWORD iQuality, DWORD iPitchAndFamily,
    LPCWSTR pszFaceName, void* callerAddr)
{
    if (IsHookProcessTerminating()) {
        return origFn(cHeight, cWidth, cEscapement, cOrientation, cWeight,
                      bItalic, bUnderline, bStrikeOut, iCharSet,
                      iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
    }
    if (!ReentrancyGuard::IsInsideHook()) {
        if (IsCallerInConsoleDll(callerAddr)) {
            ReentrancyGuard guard;
            return origFn(cHeight, cWidth, cEscapement, cOrientation, cWeight,
                          bItalic, bUnderline, bStrikeOut, iCharSet,
                          iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
        }
        std::wstring target;
        RuntimeFontSubPolicy policy{};
        LONG gen = -999999;
        bool consumedBypass = false;
        bool pinnedNative = false;
        if (pszFaceName &&
            TryResolveGdiFontSubWithPolicy(pszFaceName, static_cast<BYTE>(iCharSet), static_cast<BYTE>(iPitchAndFamily), target, policy, gen, false, &consumedBypass, &pinnedNative)) {
            ReentrancyGuard guard;
            const DWORD effCs = ResolveSubLogFontCharSet(target.c_str(), static_cast<BYTE>(iCharSet), gen);
            HFONT hf = origFn(cHeight, 0, cEscapement, cOrientation, cWeight,
                              bItalic, bUnderline, bStrikeOut, effCs,
                              iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, target.c_str());
            if (hf) RecordSubHfontPolicy(hf, gen, pszFaceName, policy,
                                         static_cast<BYTE>(iCharSet), static_cast<BYTE>(iPitchAndFamily));
            return hf;
        }
        const int effWidth = (!pinnedNative && ShouldClearGdiLogFontWidth(pszFaceName, static_cast<BYTE>(iCharSet), cWidth, consumedBypass)) ? 0 : cWidth;
        ReentrancyGuard guard;
        return origFn(cHeight, effWidth, cEscapement, cOrientation, cWeight,
                      bItalic, bUnderline, bStrikeOut, iCharSet,
                      iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
    }
    return origFn(cHeight, cWidth, cEscapement, cOrientation, cWeight,
                  bItalic, bUnderline, bStrikeOut, iCharSet,
                  iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
}

static HFONT WINAPI Hook_CreateFontW_Full(
    int h, int w, int e, int o, int wt, DWORD it, DWORD ul, DWORD so,
    DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, LPCWSTR face) {
    return Dispatch_CreateFontW(g_origCreateFontW_Full, h, w, e, o, wt, it, ul, so, cs, op, cp, q, pf, face, _ReturnAddress());
}

static HFONT WINAPI Hook_CreateFontW_Gdi(
    int h, int w, int e, int o, int wt, DWORD it, DWORD ul, DWORD so,
    DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, LPCWSTR face) {
    return Dispatch_CreateFontW(g_origCreateFontW_Gdi, h, w, e, o, wt, it, ul, so, cs, op, cp, q, pf, face, _ReturnAddress());
}

static HFONT WINAPI Dispatch_CreateFontIndirectA(FnCreateFontIndirectA origFn, const LOGFONTA* lplf, void* callerAddr) {
    if (IsHookProcessTerminating()) {
        return origFn(lplf);
    }
    if (!ReentrancyGuard::IsInsideHook() && lplf) {
        if (IsCallerInConsoleDll(callerAddr)) {
            ReentrancyGuard guard;
            return origFn(lplf);
        }
        wchar_t wFace[LF_FACESIZE]{};
        const bool hasFace = (lplf->lfFaceName[0] != '\0' &&
                              MultiByteToWideChar(CP_ACP, 0, lplf->lfFaceName, -1, wFace, LF_FACESIZE) > 0);
        bool pinnedNative = false;
        if (hasFace && lplf->lfCharSet != SYMBOL_CHARSET) {
            std::wstring target;
            RuntimeFontSubPolicy policy{};
            LONG gen = -999999;
            if (TryResolveGdiFontSubWithPolicy(wFace, lplf->lfCharSet, lplf->lfPitchAndFamily, target, policy, gen, false, nullptr, &pinnedNative)) {
                FnCreateFontIndirectW createW = g_origCreateFontIndirectW_Full
                    ? g_origCreateFontIndirectW_Full : g_origCreateFontIndirectW_Gdi;
                if (createW) {
                    LOGFONTW sub{};
                    sub.lfHeight         = lplf->lfHeight;
                    sub.lfWidth          = 0;
                    sub.lfEscapement     = lplf->lfEscapement;
                    sub.lfOrientation    = lplf->lfOrientation;
                    sub.lfWeight         = lplf->lfWeight;
                    sub.lfItalic         = lplf->lfItalic;
                    sub.lfUnderline      = lplf->lfUnderline;
                    sub.lfStrikeOut      = lplf->lfStrikeOut;
                    sub.lfOutPrecision   = lplf->lfOutPrecision;
                    sub.lfClipPrecision  = lplf->lfClipPrecision;
                    sub.lfQuality        = lplf->lfQuality;
                    sub.lfPitchAndFamily = lplf->lfPitchAndFamily;
                    wcsncpy_s(sub.lfFaceName, target.c_str(), _TRUNCATE);
                    ReentrancyGuard guard;
                    sub.lfCharSet        = ResolveSubLogFontCharSet(target.c_str(), lplf->lfCharSet, gen);
                    HFONT hf = createW(&sub);
                    if (hf) RecordSubHfontPolicy(hf, gen, wFace, policy, lplf->lfCharSet, lplf->lfPitchAndFamily);
                    return hf;
                }
            }
        }
        if (!pinnedNative && ShouldClearGdiLogFontWidth(hasFace ? wFace : L"", lplf->lfCharSet, lplf->lfWidth, false)) {
            LOGFONTA clean = *lplf;
            clean.lfWidth = 0;
            ReentrancyGuard guard;
            return origFn(&clean);
        }
        ReentrancyGuard guard;
        return origFn(lplf);
    }
    return origFn(lplf);
}

static HFONT WINAPI Hook_CreateFontIndirectA_Full(const LOGFONTA* lplf) {
    return Dispatch_CreateFontIndirectA(g_origCreateFontIndirectA_Full, lplf, _ReturnAddress());
}

static HFONT WINAPI Hook_CreateFontIndirectA_Gdi(const LOGFONTA* lplf) {
    return Dispatch_CreateFontIndirectA(g_origCreateFontIndirectA_Gdi, lplf, _ReturnAddress());
}

static HFONT WINAPI Dispatch_CreateFontA(
    FnCreateFontA origFn,
    int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight,
    DWORD bItalic, DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet,
    DWORD iOutPrecision, DWORD iClipPrecision, DWORD iQuality, DWORD iPitchAndFamily,
    LPCSTR pszFaceName, void* callerAddr)
{
    if (IsHookProcessTerminating()) {
        return origFn(cHeight, cWidth, cEscapement, cOrientation, cWeight,
                      bItalic, bUnderline, bStrikeOut, iCharSet,
                      iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
    }
    if (!ReentrancyGuard::IsInsideHook()) {
        if (IsCallerInConsoleDll(callerAddr)) {
            ReentrancyGuard guard;
            return origFn(cHeight, cWidth, cEscapement, cOrientation, cWeight,
                          bItalic, bUnderline, bStrikeOut, iCharSet,
                          iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
        }
        wchar_t wFace[LF_FACESIZE]{};
        const bool hasFace = (pszFaceName && pszFaceName[0] != '\0' &&
                              MultiByteToWideChar(CP_ACP, 0, pszFaceName, -1, wFace, LF_FACESIZE) > 0);
        bool pinnedNative = false;
        if (hasFace && iCharSet != SYMBOL_CHARSET) {
            std::wstring target;
            RuntimeFontSubPolicy policy{};
            LONG gen = -999999;
            if (TryResolveGdiFontSubWithPolicy(wFace, static_cast<BYTE>(iCharSet), static_cast<BYTE>(iPitchAndFamily), target, policy, gen, false, nullptr, &pinnedNative)) {
                FnCreateFontW createW = g_origCreateFontW_Full ? g_origCreateFontW_Full : g_origCreateFontW_Gdi;
                if (createW) {
                    ReentrancyGuard guard;
                    const DWORD effCs = ResolveSubLogFontCharSet(target.c_str(), static_cast<BYTE>(iCharSet), gen);
                    HFONT hf = createW(cHeight, 0, cEscapement, cOrientation, cWeight,
                                       bItalic, bUnderline, bStrikeOut, effCs,
                                       iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, target.c_str());
                    if (hf) RecordSubHfontPolicy(hf, gen, wFace, policy,
                                                 static_cast<BYTE>(iCharSet), static_cast<BYTE>(iPitchAndFamily));
                    return hf;
                }
            }
        }
        const int effWidth = (!pinnedNative && ShouldClearGdiLogFontWidth(hasFace ? wFace : L"", static_cast<BYTE>(iCharSet), cWidth, false)) ? 0 : cWidth;
        ReentrancyGuard guard;
        return origFn(cHeight, effWidth, cEscapement, cOrientation, cWeight,
                      bItalic, bUnderline, bStrikeOut, iCharSet,
                      iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
    }
    return origFn(cHeight, cWidth, cEscapement, cOrientation, cWeight,
                  bItalic, bUnderline, bStrikeOut, iCharSet,
                  iOutPrecision, iClipPrecision, iQuality, iPitchAndFamily, pszFaceName);
}

static HFONT WINAPI Hook_CreateFontA_Full(
    int h, int w, int e, int o, int wt, DWORD it, DWORD ul, DWORD so,
    DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, LPCSTR face) {
    return Dispatch_CreateFontA(g_origCreateFontA_Full, h, w, e, o, wt, it, ul, so, cs, op, cp, q, pf, face, _ReturnAddress());
}

static HFONT WINAPI Hook_CreateFontA_Gdi(
    int h, int w, int e, int o, int wt, DWORD it, DWORD ul, DWORD so,
    DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, LPCSTR face) {
    return Dispatch_CreateFontA(g_origCreateFontA_Gdi, h, w, e, o, wt, it, ul, so, cs, op, cp, q, pf, face, _ReturnAddress());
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

static UINT ResolveMetricPatchDpi(UINT explicitDpi) noexcept {
    if (explicitDpi >= 72u && explicitDpi <= 576u) return explicitDpi;
    using PFN_GetDpiForSystem = UINT(WINAPI*)();
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    auto pGetSysDpi = hUser ? reinterpret_cast<PFN_GetDpiForSystem>(GetProcAddress(hUser, "GetDpiForSystem")) : nullptr;
    UINT dpi = pGetSysDpi ? pGetSysDpi() : 96u;
    if (dpi < 72u || dpi > 576u) dpi = 96u;
    return dpi;
}

static UINT ResolveThemeDcDpi(HDC hdc) noexcept {
    if (!hdc) return 0u;
    const DWORD objType = GetObjectType(hdc);
    if (objType == OBJ_DC) {
        HWND hwnd = WindowFromDC(hdc);
        if (hwnd) {
            using PFN_GetDpiForWindow = UINT(WINAPI*)(HWND);
            HMODULE hUser = GetModuleHandleW(L"user32.dll");
            auto pGetWinDpi = hUser ? reinterpret_cast<PFN_GetDpiForWindow>(GetProcAddress(hUser, "GetDpiForWindow")) : nullptr;
            if (pGetWinDpi) {
                const UINT winDpi = pGetWinDpi(hwnd);
                if (winDpi >= 72u && winDpi <= 576u) return winDpi;
            }
        }
        // GetDeviceCaps(screenDC, LOGPIXELSY) always returns primary system DPI on Windows;
        // return 0u so proportional scaling preserves uxtheme.dll's per-monitor DPI baked into pFont->lfHeight!
        return 0u;
    }
    const int dcDpi = GetDeviceCaps(hdc, LOGPIXELSY);
    return (dcDpi >= 72 && dcDpi <= 576) ? static_cast<UINT>(dcDpi) : 0u;
}

// Returns true strictly for the main UI browser process of CSD-tabs-in-titlebar browsers
// (Firefox without -contentproc, Chrome/Edge/Brave/Vivaldi/Opera/Whale without --type=).
// Web content renderers ALWAYS return false so web pages are never altered.
static bool IsCurrentProcessCsdBrowserMainUi() noexcept {
    static std::atomic<int> s_cached{ -1 };
    int st = s_cached.load(std::memory_order_acquire);
    if (st >= 0) return st != 0;

    const wchar_t* cmd = GetCommandLineW();
    std::wstring cmdLow;
    if (cmd) {
        cmdLow.assign(cmd);
        for (wchar_t& c : cmdLow) c = static_cast<wchar_t>(std::towlower(c));
    }
    const bool isSubproc =
        cmdLow.find(L"-contentproc") != std::wstring::npos ||
        cmdLow.find(L"--type=") != std::wstring::npos;
    if (isSubproc) {
        s_cached.store(0, std::memory_order_release);
        return false;
    }

    const std::wstring proc = GetCurrentProcessNameLower();
    const bool isBrowserExe =
        proc == L"firefox.exe" || proc == L"waterfox.exe" || proc == L"librewolf.exe" ||
        proc == L"zen.exe" || proc == L"floorp.exe" || proc == L"thunderbird.exe" ||
        proc == L"chrome.exe" || proc == L"msedge.exe" || proc == L"brave.exe" ||
        proc == L"vivaldi.exe" || proc == L"opera.exe" || proc == L"whale.exe" ||
        proc == L"chromium.exe" || proc == L"arc.exe" || proc == L"thorium.exe" ||
        IsCurrentProcessGeckoBrowser() || IsCurrentProcessCigChromiumBrowser();
    s_cached.store(isBrowserExe ? 1 : 0, std::memory_order_release);
    return isBrowserExe;
}

// Resolves effective SPI_GETNONCLIENTMETRICS font size in points for `comp`.
// In CSD-titlebar browsers (Firefox `:root { font: message-box; }` and Chrome `SystemFont::kMessage`),
// the tab strip sits inside the titlebar instead of using Win32 `lfCaptionFont`. When the user
// explicitly customizes `Caption` (Titlebar) size while leaving `Message`/`Menu` at Auto, propagate
// `Caption` size into `lfMessageFont`/`lfMenuFont` inside the main browser UI process only!
static int ResolveSpiComponentFontSizePt(WinUiFontComponent comp, LONG gen) noexcept {
    if (IsCurrentProcessCsdBrowserMainUi() &&
        (comp == WinUiFontComponent::Message || comp == WinUiFontComponent::Menu)) {
        const int explicitOwn = ResolveRuntimeWinUiComponentExplicitFontSizePt(comp, gen);
        if (explicitOwn > 0) return explicitOwn;
        const int explicitCaption = ResolveRuntimeWinUiComponentExplicitFontSizePt(WinUiFontComponent::Caption, gen);
        if (explicitCaption > 0) return explicitCaption;
    }
    return ResolveRuntimeWinUiComponentFontSizePt(comp, gen);
}

static bool PatchLogFontWForWinUiComponent(LOGFONTW& lf, WinUiFontComponent comp, LONG gen, UINT explicitDpi = 0u) {
    bool modified = false;
    std::wstring origFace(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE));
    std::wstring target;
    if (ResolveRuntimeWinUiComponentFont(comp, origFace.c_str(), gen, target) &&
        !target.empty() && target.size() < LF_FACESIZE) {
        wcsncpy_s(lf.lfFaceName, target.c_str(), _TRUNCATE);
        lf.lfWidth   = 0;
        lf.lfCharSet = ResolveSubLogFontCharSet(target.c_str(), lf.lfCharSet, gen);
        modified = true;
    } else if (lf.lfWidth != 0 && ShouldSanitizeLogFontWidthForRuntimeSub(origFace.c_str(), gen)) {
        lf.lfWidth = 0;
        modified = true;
    }
    const int sizePt = ResolveSpiComponentFontSizePt(comp, gen);
    if (sizePt > 0) {
        const int nativePt = ResolveRuntimeWinUiComponentNativeSizePt(comp, gen);
        const UINT sysDpi  = ResolveMetricPatchDpi(0u);
        const LONG newH    = ComputePerMonitorMetricFontHeight(lf.lfHeight, sizePt, nativePt, explicitDpi, sysDpi);
        if (newH != 0 && lf.lfHeight != newH) {
            lf.lfHeight = newH;
            lf.lfWidth  = 0;
            modified = true;
        }
    }
    return modified;
}

static bool PatchLogFontAForWinUiComponent(LOGFONTA& lf, WinUiFontComponent comp, LONG gen, UINT explicitDpi = 0u) {
    bool modified = false;
    int wlen = MultiByteToWideChar(CP_ACP, 0, lf.lfFaceName, static_cast<int>(strnlen(lf.lfFaceName, LF_FACESIZE)), nullptr, 0);
    std::wstring origFace;
    if (wlen > 0 && wlen < LF_FACESIZE) {
        origFace.resize(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_ACP, 0, lf.lfFaceName, static_cast<int>(strnlen(lf.lfFaceName, LF_FACESIZE)), origFace.data(), wlen);
    }
    std::wstring target;
    if (ResolveRuntimeWinUiComponentFont(comp, origFace.c_str(), gen, target) && !target.empty()) {
        char ansiBuf[LF_FACESIZE]{};
        int alen = WideCharToMultiByte(CP_ACP, 0, target.c_str(), -1, ansiBuf, LF_FACESIZE, nullptr, nullptr);
        if (alen > 1) {
            strncpy_s(lf.lfFaceName, ansiBuf, _TRUNCATE);
            lf.lfWidth   = 0;
            lf.lfCharSet = ResolveSubLogFontCharSet(target.c_str(), lf.lfCharSet, gen);
            modified = true;
        }
    } else if (lf.lfWidth != 0 && ShouldSanitizeLogFontWidthForRuntimeSub(origFace.c_str(), gen)) {
        lf.lfWidth = 0;
        modified = true;
    }
    const int sizePt = ResolveSpiComponentFontSizePt(comp, gen);
    if (sizePt > 0) {
        const int nativePt = ResolveRuntimeWinUiComponentNativeSizePt(comp, gen);
        const UINT sysDpi  = ResolveMetricPatchDpi(0u);
        const LONG newH    = ComputePerMonitorMetricFontHeight(lf.lfHeight, sizePt, nativePt, explicitDpi, sysDpi);
        if (newH != 0 && lf.lfHeight != newH) {
            lf.lfHeight = newH;
            lf.lfWidth  = 0;
            modified = true;
        }
    }
    return modified;
}

static bool PatchJavaFontSmoothingSpi(UINT uiAction, PVOID pvParam) noexcept {
    if (!pvParam) return false;
    if (uiAction != SPI_GETFONTSMOOTHING && uiAction != SPI_GETFONTSMOOTHINGTYPE) {
        return false;
    }
    // Only applies inside Java AWT/Swing/JetBrains Runtime processes (awt.dll loaded).
    // When saeot disables system ClearType (FE_FONTSMOOTHINGSTANDARD), OpenJDK WDesktopProperties
    // maps standard smoothing to VALUE_TEXT_ANTIALIAS_GASP, which disables alpha-blending for
    // Arial/Gulim/Tahoma/Verdana at 9-17px (forcing 1-bit monochrome in JetBrains Patch Updater!).
    // Reporting FE_FONTSMOOTHINGCLEARTYPE activates Java2D's 8-bit antialiased pipeline for every
    // font and size while our external FreeType hook (freetype_hook.cpp) renders fringe-free macOS
    // grayscale (or configured Light LCD) with unhinted outlines, stem darkening & optical LUT!
    if (!GetModuleHandleW(L"awt.dll")) {
        return false;
    }
    auto& state = GetHookState();
    if (!state.IsExternalFreeTypeActive()) {
        return false;
    }
    const SaeotConfig cfg = state.GetEffectiveConfig();
    if (!ShouldPresentClearTypeToJavaAwt(cfg)) {
        return false;
    }
    if (uiAction == SPI_GETFONTSMOOTHING) {
        *reinterpret_cast<BOOL*>(pvParam) = TRUE;
        return true;
    }
    if (uiAction == SPI_GETFONTSMOOTHINGTYPE) {
        *reinterpret_cast<UINT*>(pvParam) = FE_FONTSMOOTHINGCLEARTYPE;
        return true;
    }
    return false;
}

static void PatchSpiOutputW(UINT uiAction, PVOID pvParam, UINT explicitDpi = 0u) {
    if (!pvParam || ReentrancyGuard::IsInsideHook()) return;
    if (PatchJavaFontSmoothingSpi(uiAction, pvParam)) return;
    if (uiAction != SPI_GETNONCLIENTMETRICS && uiAction != SPI_GETICONTITLELOGFONT) return;
    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return;
    const LONG gen = state.GetCurrentGeneration();
    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    if (!HasActiveRuntimeWinUiFontSubstitution(gen)) return;

    if (uiAction == SPI_GETNONCLIENTMETRICS) {
        auto* ncm = reinterpret_cast<NONCLIENTMETRICSW*>(pvParam);
        constexpr size_t kMinNcmSize = offsetof(NONCLIENTMETRICSW, lfMessageFont) + sizeof(LOGFONTW);
        if (ncm->cbSize >= kMinNcmSize) {
            PatchLogFontWForWinUiComponent(ncm->lfCaptionFont,   WinUiFontComponent::Caption,      gen, explicitDpi);
            PatchLogFontWForWinUiComponent(ncm->lfSmCaptionFont, WinUiFontComponent::SmallCaption, gen, explicitDpi);
            PatchLogFontWForWinUiComponent(ncm->lfMenuFont,      WinUiFontComponent::Menu,         gen, explicitDpi);
            PatchLogFontWForWinUiComponent(ncm->lfStatusFont,    WinUiFontComponent::Status,       gen, explicitDpi);
            PatchLogFontWForWinUiComponent(ncm->lfMessageFont,   WinUiFontComponent::Message,      gen, explicitDpi);
        }
    } else if (uiAction == SPI_GETICONTITLELOGFONT) {
        auto* lf = reinterpret_cast<LOGFONTW*>(pvParam);
        PatchLogFontWForWinUiComponent(*lf, WinUiFontComponent::Icon, gen, explicitDpi);
    }
}

static void PatchSpiOutputA(UINT uiAction, PVOID pvParam, UINT explicitDpi = 0u) {
    if (!pvParam || ReentrancyGuard::IsInsideHook()) return;
    if (PatchJavaFontSmoothingSpi(uiAction, pvParam)) return;
    if (uiAction != SPI_GETNONCLIENTMETRICS && uiAction != SPI_GETICONTITLELOGFONT) return;
    auto& state = GetHookState();
    if (!state.IsGdiActive() || IsCurrentProcessWpfRuntime()) return;
    const LONG gen = state.GetCurrentGeneration();
    LastErrorGuard leGuard;
    ReentrancyGuard guard;
    if (!HasActiveRuntimeWinUiFontSubstitution(gen)) return;

    if (uiAction == SPI_GETNONCLIENTMETRICS) {
        auto* ncm = reinterpret_cast<NONCLIENTMETRICSA*>(pvParam);
        constexpr size_t kMinNcmSize = offsetof(NONCLIENTMETRICSA, lfMessageFont) + sizeof(LOGFONTA);
        if (ncm->cbSize >= kMinNcmSize) {
            PatchLogFontAForWinUiComponent(ncm->lfCaptionFont,   WinUiFontComponent::Caption,      gen, explicitDpi);
            PatchLogFontAForWinUiComponent(ncm->lfSmCaptionFont, WinUiFontComponent::SmallCaption, gen, explicitDpi);
            PatchLogFontAForWinUiComponent(ncm->lfMenuFont,      WinUiFontComponent::Menu,         gen, explicitDpi);
            PatchLogFontAForWinUiComponent(ncm->lfStatusFont,    WinUiFontComponent::Status,       gen, explicitDpi);
            PatchLogFontAForWinUiComponent(ncm->lfMessageFont,   WinUiFontComponent::Message,      gen, explicitDpi);
        }
    } else if (uiAction == SPI_GETICONTITLELOGFONT) {
        auto* lf = reinterpret_cast<LOGFONTA*>(pvParam);
        PatchLogFontAForWinUiComponent(*lf, WinUiFontComponent::Icon, gen, explicitDpi);
    }
}

static BOOL WINAPI Hook_SystemParametersInfoW(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni) {
    if (IsHookProcessTerminating()) {
        return g_origSystemParametersInfoW(uiAction, uiParam, pvParam, fWinIni);
    }
    BOOL ok = g_origSystemParametersInfoW(uiAction, uiParam, pvParam, fWinIni);
    if (ok) {
        PatchSpiOutputW(uiAction, pvParam, 0u);
    }
    return ok;
}

static BOOL WINAPI Hook_SystemParametersInfoA(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni) {
    if (IsHookProcessTerminating()) {
        return g_origSystemParametersInfoA(uiAction, uiParam, pvParam, fWinIni);
    }
    BOOL ok = g_origSystemParametersInfoA(uiAction, uiParam, pvParam, fWinIni);
    if (ok) {
        PatchSpiOutputA(uiAction, pvParam, 0u);
    }
    return ok;
}

static BOOL WINAPI Hook_SystemParametersInfoForDpi(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni, UINT dpi) {
    if (IsHookProcessTerminating()) {
        return g_origSystemParametersInfoForDpi(uiAction, uiParam, pvParam, fWinIni, dpi);
    }
    BOOL ok = g_origSystemParametersInfoForDpi(uiAction, uiParam, pvParam, fWinIni, dpi);
    if (ok) {
        PatchSpiOutputW(uiAction, pvParam, dpi);
    }
    return ok;
}

static bool IsOfficeFontDropdownBitmapCacheInitStack() noexcept {
    HMODULE hMso98 = GetModuleHandleW(L"mso98win32client.dll");
    HMODULE hMso40 = GetModuleHandleW(L"mso40uiwin32client.dll");
    if (!hMso98 || !hMso40) return false;

    void* frames[12]{};
    const USHORT n = CaptureStackBackTrace(1, static_cast<DWORD>(_countof(frames)), frames, nullptr);
    if (n == 0) return false;

    const void* frameMods[12]{};
    for (USHORT i = 0; i < n; ++i) {
        HMODULE hMod = nullptr;
        if (frames[i] &&
            GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCWSTR>(frames[i]), &hMod)) {
            frameMods[i] = hMod;
        }
    }
    return ShouldBypassOfficeFontBitmapCacheFromStack(frameMods, n, hMso98, hMso40);
}

// Microsoft Office's Font Dropdown (Excel/Word/PowerPoint/Outlook/OneNote/etc. via mso98win32client.dll)
// caches local font previews in a legacy 1-bit monochrome bitmap (`CreateBitmap(390, 30, 1, 1)` + `fbc*.tmp`)
// unless `GetSystemMetrics(SM_REMOTESESSION)` is non-zero, in which case Office switches to its built-in
// 32-bit direct-draw `ExtTextOutW(destDC, ...)` path. Scoping this hook strictly to Office processes AND
// verifying the `mso98win32client.dll` <- `mso40uiwin32client.dll` NetUI paint call stack upgrades every
// local font name in the Font Dropdown from jagged 1-bit bi-level pixels to crisp anti-aliased FreeType
// rendering with zero impact on Office tooltips, animations, or non-Office processes.
static int WINAPI Hook_GetSystemMetrics(int nIndex) {
    if (nIndex == SM_REMOTESESSION &&
        !IsHookProcessTerminating() &&
        GetHookState().IsGdiActive() &&
        !ReentrancyGuard::IsInsideHook()) {
        LastErrorGuard leGuard;
        ReentrancyGuard guard;
        if (IsOfficeFontDropdownBitmapCacheInitStack()) {
            return 1;
        }
    }
    return g_origGetSystemMetrics ? g_origGetSystemMetrics(nIndex) : 0;
}

static HRESULT WINAPI Hook_GetThemeSysFont(HANDLE hTheme, int iFontId, LOGFONTW* plf) {
    if (IsHookProcessTerminating()) {
        return g_origGetThemeSysFont(hTheme, iFontId, plf);
    }
    HRESULT hr = g_origGetThemeSysFont(hTheme, iFontId, plf);
    if (SUCCEEDED(hr) && plf && !ReentrancyGuard::IsInsideHook()) {
        WinUiFontComponent comp = WinUiFontComponent::Message;
        bool mapped = true;
        switch (iFontId) {
            case 801 /*TMT_CAPTIONFONT*/:      comp = WinUiFontComponent::Caption;      break;
            case 802 /*TMT_SMALLCAPTIONFONT*/: comp = WinUiFontComponent::SmallCaption; break;
            case 803 /*TMT_MENUFONT*/:         comp = WinUiFontComponent::Menu;         break;
            case 804 /*TMT_STATUSFONT*/:       comp = WinUiFontComponent::Status;       break;
            case 805 /*TMT_MSGBOXFONT*/:       comp = WinUiFontComponent::Message;      break;
            case 806 /*TMT_ICONTITLEFONT*/:    comp = WinUiFontComponent::Icon;         break;
            default:                           mapped = false;                          break;
        }
        if (mapped) {
            auto& state = GetHookState();
            if (state.IsGdiActive() && !IsCurrentProcessWpfRuntime()) {
                const LONG gen = state.GetCurrentGeneration();
                LastErrorGuard leGuard;
                ReentrancyGuard guard;
                if (HasActiveRuntimeWinUiFontSubstitution(gen)) {
                    PatchLogFontWForWinUiComponent(*plf, comp, gen);
                }
            }
        }
    }
    return hr;
}

static HRESULT WINAPI Hook_GetThemeFont(HANDLE hTheme, HDC hdc, int iPartId, int iStateId, int iPropId, LOGFONTW* pFont) {
    if (IsHookProcessTerminating()) {
        return g_origGetThemeFont(hTheme, hdc, iPartId, iStateId, iPropId, pFont);
    }
    HRESULT hr = g_origGetThemeFont(hTheme, hdc, iPartId, iStateId, iPropId, pFont);
    // NEVER touch TMT_GLYPHFONT (2600 = Marlett / icon glyph fonts)!
    if (SUCCEEDED(hr) && pFont && iPropId != 2600 /*TMT_GLYPHFONT*/ && !ReentrancyGuard::IsInsideHook()) {
        auto& state = GetHookState();
        if (state.IsGdiActive() && !IsCurrentProcessWpfRuntime()) {
            const LONG gen = state.GetCurrentGeneration();
            LastErrorGuard leGuard;
            ReentrancyGuard guard;
            if (HasActiveRuntimeFontSubstitution(gen)) {
                WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                bool mappedSysProp = true;
                switch (iPropId) {
                    case 801 /*TMT_CAPTIONFONT*/:      comp = WinUiFontComponent::Caption;      break;
                    case 802 /*TMT_SMALLCAPTIONFONT*/: comp = WinUiFontComponent::SmallCaption; break;
                    case 803 /*TMT_MENUFONT*/:         comp = WinUiFontComponent::Menu;         break;
                    case 804 /*TMT_STATUSFONT*/:       comp = WinUiFontComponent::Status;       break;
                    case 805 /*TMT_MSGBOXFONT*/:       comp = WinUiFontComponent::Message;      break;
                    case 806 /*TMT_ICONTITLEFONT*/:    comp = WinUiFontComponent::Icon;         break;
                    default:                           mappedSysProp = false;                   break;
                }
                const UINT themeDpi = ResolveThemeDcDpi(hdc);
                if (mappedSysProp) {
                    PatchLogFontWForWinUiComponent(*pFont, comp, gen, themeDpi);
                } else if (pFont->lfCharSet != SYMBOL_CHARSET && pFont->lfCharSet != OEM_CHARSET &&
                           pFont->lfFaceName[0] != L'\0' && pFont->lfFaceName[0] != L'@') {
                    std::wstring origFace(pFont->lfFaceName, wcsnlen(pFont->lfFaceName, LF_FACESIZE));
                    if (!IsFacePinnedByLivePreSubHfontOnThread(GetCurrentThreadId(), origFace.c_str(), gen)) {
                        std::wstring target;
                        if (ResolveRuntimeFontSubstitution(origFace.c_str(), pFont->lfPitchAndFamily, gen, target) &&
                            !target.empty() && target.size() < LF_FACESIZE) {
                            wcsncpy_s(pFont->lfFaceName, target.c_str(), _TRUNCATE);
                            pFont->lfWidth   = 0;
                            pFont->lfCharSet = ResolveSubLogFontCharSet(target.c_str(), pFont->lfCharSet, gen);
                        } else if (pFont->lfWidth != 0 && ShouldSanitizeLogFontWidthForRuntimeSub(origFace.c_str(), gen)) {
                            pFont->lfWidth = 0;
                        }
                        // Honor optional SystemUi font size override proportionally on UxTheme UI fonts
                        const int sysUiSz = ResolveRuntimeWinUiComponentFontSizePt(WinUiFontComponent::SystemUi, gen);
                        if (sysUiSz > 0 && pFont->lfHeight != 0) {
                            const int nativePt = std::max(6, ResolveRuntimeWinUiComponentNativeSizePt(WinUiFontComponent::SystemUi, gen));
                            if (sysUiSz != nativePt) {
                                const double scaled = static_cast<double>(pFont->lfHeight) * (static_cast<double>(sysUiSz) / static_cast<double>(nativePt));
                                LONG newH = static_cast<LONG>(scaled >= 0.0 ? (scaled + 0.5) : (scaled - 0.5));
                                if (newH == 0) newH = (pFont->lfHeight < 0) ? -1 : 1;
                                pFont->lfHeight = newH;
                                pFont->lfWidth  = 0;
                            }
                        }
                    }
                }
            }
        }
    }
    return hr;
}

// ============================================================================
// UxTheme DrawThemeTextEx / DrawThemeText Color Emoji Preservation Hooks
// Windows uxtheme.dll implements DTT_COMPOSITED (and CompositedWindow::Window)
// text by drawing white text onto a temporary black mask DIB and re-tinting the
// entire mask with solid crText — flattening full-color emojis in Explorer /
// Common File Dialog Breadcrumb Bars (ToolbarWindow32), Search Boxes (DirectUI),
// Ribbons, and Task Dialogs into monochrome silhouettes!
// When the string contains color emojis (and has no glow/shadow/border/callback/
// calcrect/modifystring flags), rendering directly via DrawTextExW preserves
// 100% exact theme font, theme color, layout flags, premultiplied ARGB alpha,
// AND vibrant full-color emojis + Saeot Symbols!
// ============================================================================
struct ScopedThemeTextGuards {
    bool prevComposited = false;
    ScopedThemeTextGuards(bool composited) noexcept
        : prevComposited(GetHookTlsFlag2(HookTlsFlag2::InCompositedThemeText))
    {
        AdjustDrawThemeTextDepth(+1);
        SetHookTlsFlag2(HookTlsFlag2::InCompositedThemeText, composited);
    }
    ~ScopedThemeTextGuards() noexcept {
        SetHookTlsFlag2(HookTlsFlag2::InCompositedThemeText, prevComposited);
        AdjustDrawThemeTextDepth(-1);
    }
};

static bool TryRenderThemeTextWithColorEmoji(
    HTHEME hTheme, HDC hdc, int iPartId, int iStateId,
    LPCWSTR pszText, int cchText, DWORD dwTextFlags,
    const RECT* pRect, const DTTOPTS* pOptions, DWORD legacyFlags2)
{
    if (GetDrawThemeTextDepth() > 0 || ReentrancyGuard::IsInsideHook()) return false;
    if (!hTheme || !hdc || !pRect) return false;
    if ((dwTextFlags & (DT_CALCRECT | DT_MODIFYSTRING)) != 0) return false;

    auto& state = GetHookState();
    if (!state.IsGdiActive()) return false;
    const SaeotConfig cfg = state.GetEffectiveConfig();

    DWORD optFlags = 0;
    bool isCompositedCallback = false;
    if (pOptions) {
        if (pOptions->dwSize < offsetof(DTTOPTS, fApplyOverlay)) return false;
        optFlags = pOptions->dwFlags;
        if ((optFlags & DTT_CALCRECT) != 0) return false;
        if ((optFlags & DTT_SHADOWTYPE) != 0 && pOptions->iTextShadowType != 0) return false;
        if ((optFlags & DTT_BORDERSIZE) != 0 && pOptions->iBorderSize > 0) return false;
        if ((optFlags & DTT_GLOWSIZE) != 0 &&
            pOptions->dwSize >= offsetof(DTTOPTS, iGlowSize) + sizeof(pOptions->iGlowSize) &&
            pOptions->iGlowSize > 0) {
            return false;
        }
        if ((optFlags & DTT_CALLBACK) != 0) {
            // Non-composited DTT_CALLBACK draws directly onto hdc (our GDI hooks already handle it).
            // Composited DTT_CALLBACK (e.g. Explorer / Common File Dialog Search Box in explorerframe.dll!)
            // routes the callback through uxtheme's monochrome black-on-white mask DIB, stripping color
            // from emojis even when pszText is empty and the real text lives inside lParam!
            if ((optFlags & DTT_COMPOSITED) == 0 ||
                cfg.enableColorEmoji == 0 ||
                pOptions->dwSize < sizeof(DTTOPTS) ||
                pOptions->pfnDrawTextCallback == nullptr) {
                return false;
            }
            isCompositedCallback = true;
        }
    }

    int actualLen = 0;
    if (!isCompositedCallback) {
        if (!pszText) return false;
        actualLen = (cchText < 0)
            ? static_cast<int>(wcsnlen(pszText, 4096))
            : std::min<int>(cchText, 4096);
        if (actualLen <= 0) return false;
        const bool hasEmoji = (cfg.enableColorEmoji != 0) && RunContainsAnyEmoji(pszText, actualLen);
        const bool hasSaeot = RunContainsAnySaeotSymbol(pszText, actualLen);
        if (!hasEmoji && !hasSaeot) {
            return false;
        }
    }

    const int effState = (pOptions && (optFlags & DTT_STATEID)) ? pOptions->iStateId : iStateId;
    COLORREF crText = CLR_INVALID;
    if (pOptions && (optFlags & DTT_TEXTCOLOR)) {
        crText = pOptions->crText;
    } else if (!pOptions && (legacyFlags2 & DTT_GRAYED) != 0) {
        crText = GetSysColor(COLOR_GRAYTEXT);
    } else if (g_pGetThemeColor) {
        const int colorProp = (pOptions && (optFlags & DTT_COLORPROP)) ? pOptions->iColorPropId : 3803 /*TMT_TEXTCOLOR*/;
        COLORREF themeCol = 0;
        if (SUCCEEDED(g_pGetThemeColor(hTheme, iPartId, effState, colorProp, &themeCol))) {
            crText = themeCol;
        }
    }
    if (crText == CLR_INVALID) {
        crText = GetTextColor(hdc);
    }

    HFONT tempFont = nullptr;
    HGDIOBJ oldFont = nullptr;
    if (pOptions && (optFlags & DTT_FONTPROP) && g_origGetThemeFont) {
        LOGFONTW lf{};
        if (SUCCEEDED(Hook_GetThemeFont(hTheme, hdc, iPartId, effState, pOptions->iFontPropId, &lf)) &&
            lf.lfFaceName[0] != L'\0') {
            tempFont = CreateFontIndirectW(&lf);
            if (tempFont) {
                oldFont = SelectObject(hdc, tempFont);
            }
        }
    }

    const bool isComposited = (pOptions && (optFlags & DTT_COMPOSITED) != 0);
    RECT drawRc = *pRect;
    bool handled = false;
    if (isCompositedCallback) {
        const int savedDc = SaveDC(hdc);
        IntersectClipRect(hdc, pRect->left, pRect->top, pRect->right, pRect->bottom);
        SetTextColor(hdc, crText);
        SetBkMode(hdc, TRANSPARENT);
        {
            ScopedThemeTextGuards themeGuard(true);
            pOptions->pfnDrawTextCallback(
                hdc,
                const_cast<LPWSTR>(pszText ? pszText : L""),
                cchText,
                &drawRc,
                dwTextFlags,
                pOptions->lParam);
        }
        if (savedDc != 0) {
            RestoreDC(hdc, savedDc);
        }
        handled = true;
    } else {
        const COLORREF oldColor = SetTextColor(hdc, crText);
        const int oldBk = SetBkMode(hdc, TRANSPARENT);
        int drawnH = 0;
        {
            ScopedThemeTextGuards themeGuard(isComposited);
            drawnH = DrawTextExW(hdc, const_cast<LPWSTR>(pszText), actualLen, &drawRc, dwTextFlags, nullptr);
        }
        SetBkMode(hdc, oldBk);
        SetTextColor(hdc, oldColor);
        handled = (drawnH != 0);
    }

    if (tempFont) {
        SelectObject(hdc, oldFont);
        DeleteObject(tempFont);
    }
    return handled;
}

static HRESULT WINAPI Hook_DrawThemeTextEx(
    HTHEME hTheme, HDC hdc, int iPartId, int iStateId,
    LPCWSTR pszText, int cchText, DWORD dwTextFlags, LPRECT pRect, const DTTOPTS* pOptions)
{
    if (IsHookProcessTerminating()) {
        return g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId, pszText, cchText, dwTextFlags, pRect, pOptions);
    }
    if (TryRenderThemeTextWithColorEmoji(hTheme, hdc, iPartId, iStateId, pszText, cchText, dwTextFlags, pRect, pOptions, 0u)) {
        return S_OK;
    }
    return g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId, pszText, cchText, dwTextFlags, pRect, pOptions);
}

static HRESULT WINAPI Hook_DrawThemeText(
    HTHEME hTheme, HDC hdc, int iPartId, int iStateId,
    LPCWSTR pszText, int cchText, DWORD dwTextFlags, DWORD dwTextFlags2, LPCRECT pRect)
{
    if (IsHookProcessTerminating()) {
        return g_origDrawThemeText(hTheme, hdc, iPartId, iStateId, pszText, cchText, dwTextFlags, dwTextFlags2, pRect);
    }
    if (TryRenderThemeTextWithColorEmoji(hTheme, hdc, iPartId, iStateId, pszText, cchText, dwTextFlags, pRect, nullptr, dwTextFlags2)) {
        return S_OK;
    }
    return g_origDrawThemeText(hTheme, hdc, iPartId, iStateId, pszText, cchText, dwTextFlags, dwTextFlags2, pRect);
}

bool IsScriptTextOutHookInstalled() noexcept {
    return g_targetScriptTextOut != nullptr;
}

bool IsThemeSysFontHookInstalled() noexcept {
    return g_targetGetThemeSysFont != nullptr &&
           g_targetGetThemeFont != nullptr &&
           g_targetDrawThemeTextEx != nullptr;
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
        CreateAndEnableHook(GetProcAddress(hFull, "GetCharWidthI"), &Hook_GetCharWidthI_Full,
                            reinterpret_cast<void**>(&g_origGetCharWidthI_Full), g_targetGetCharWidthI_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetCharABCWidthsI"), &Hook_GetCharABCWidthsI_Full,
                            reinterpret_cast<void**>(&g_origGetCharABCWidthsI_Full), g_targetGetCharABCWidthsI_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetCharWidth32W"), &Hook_GetCharWidth32W_Full,
                            reinterpret_cast<void**>(&g_origGetCharWidth32W_Full), g_targetGetCharWidth32W_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetCharABCWidthsW"), &Hook_GetCharABCWidthsW_Full,
                            reinterpret_cast<void**>(&g_origGetCharABCWidthsW_Full), g_targetGetCharABCWidthsW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetTextExtentPoint32W"), &Hook_GetTextExtentPoint32W_Full,
                            reinterpret_cast<void**>(&g_origGetTextExtentPoint32W_Full), g_targetGetTextExtentPoint32W_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetTextExtentExPointW"), &Hook_GetTextExtentExPointW_Full,
                            reinterpret_cast<void**>(&g_origGetTextExtentExPointW_Full), g_targetGetTextExtentExPointW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetGlyphIndicesW"), &Hook_GetGlyphIndicesW_Full,
                            reinterpret_cast<void**>(&g_origGetGlyphIndicesW_Full), g_targetGetGlyphIndicesW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "CreateFontIndirectW"), &Hook_CreateFontIndirectW_Full,
                            reinterpret_cast<void**>(&g_origCreateFontIndirectW_Full), g_targetCreateFontIndirectW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "CreateFontIndirectA"), &Hook_CreateFontIndirectA_Full,
                            reinterpret_cast<void**>(&g_origCreateFontIndirectA_Full), g_targetCreateFontIndirectA_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "CreateFontIndirectExW"), &Hook_CreateFontIndirectExW_Full,
                            reinterpret_cast<void**>(&g_origCreateFontIndirectExW_Full), g_targetCreateFontIndirectExW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "CreateFontIndirectExA"), &Hook_CreateFontIndirectExA_Full,
                            reinterpret_cast<void**>(&g_origCreateFontIndirectExA_Full), g_targetCreateFontIndirectExA_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "CreateFontW"), &Hook_CreateFontW_Full,
                            reinterpret_cast<void**>(&g_origCreateFontW_Full), g_targetCreateFontW_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "CreateFontA"), &Hook_CreateFontA_Full,
                            reinterpret_cast<void**>(&g_origCreateFontA_Full), g_targetCreateFontA_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetStockObject"), &Hook_GetStockObject_Full,
                            reinterpret_cast<void**>(&g_origGetStockObject_Full), g_targetGetStockObject_Full);
        CreateAndEnableHook(GetProcAddress(hFull, "GetTextFaceAliasW"), &Hook_GetTextFaceAliasW_Full,
                            reinterpret_cast<void**>(&g_origGetTextFaceAliasW_Full), g_targetGetTextFaceAliasW_Full);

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
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptStringAnalyse"), &Hook_ScriptStringAnalyse,
                            reinterpret_cast<void**>(&g_origScriptStringAnalyse), g_targetScriptStringAnalyse);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptStringOut"), &Hook_ScriptStringOut,
                            reinterpret_cast<void**>(&g_origScriptStringOut), g_targetScriptStringOut);
        CreateAndEnableHook(GetProcAddress(hFull, "ScriptStringFree"), &Hook_ScriptStringFree,
                            reinterpret_cast<void**>(&g_origScriptStringFree), g_targetScriptStringFree);
        if (!g_pScriptStringCPtoX) {
            g_pScriptStringCPtoX = reinterpret_cast<FnScriptStringCPtoX>(GetProcAddress(hFull, "ScriptStringCPtoX"));
        }
        if (!g_pScriptStringGetLogicalWidths) {
            g_pScriptStringGetLogicalWidths = reinterpret_cast<FnScriptStringGetLogicalWidths>(
                GetProcAddress(hFull, "ScriptStringGetLogicalWidths"));
        }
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
        hookIfDistinct      ("GetCharWidthI",    g_targetGetCharWidthI_Full,    &Hook_GetCharWidthI_Gdi,    reinterpret_cast<void**>(&g_origGetCharWidthI_Gdi),    g_targetGetCharWidthI_Gdi);
        hookIfDistinct      ("GetCharABCWidthsI", g_targetGetCharABCWidthsI_Full, &Hook_GetCharABCWidthsI_Gdi, reinterpret_cast<void**>(&g_origGetCharABCWidthsI_Gdi), g_targetGetCharABCWidthsI_Gdi);
        hookIfDistinct      ("GetCharWidth32W",  g_targetGetCharWidth32W_Full,  &Hook_GetCharWidth32W_Gdi,  reinterpret_cast<void**>(&g_origGetCharWidth32W_Gdi),  g_targetGetCharWidth32W_Gdi);
        hookIfDistinct      ("GetCharABCWidthsW", g_targetGetCharABCWidthsW_Full, &Hook_GetCharABCWidthsW_Gdi, reinterpret_cast<void**>(&g_origGetCharABCWidthsW_Gdi), g_targetGetCharABCWidthsW_Gdi);
        hookIfDistinct      ("GetTextExtentPoint32W", g_targetGetTextExtentPoint32W_Full, &Hook_GetTextExtentPoint32W_Gdi, reinterpret_cast<void**>(&g_origGetTextExtentPoint32W_Gdi), g_targetGetTextExtentPoint32W_Gdi);
        hookIfDistinct      ("GetTextExtentExPointW", g_targetGetTextExtentExPointW_Full, &Hook_GetTextExtentExPointW_Gdi, reinterpret_cast<void**>(&g_origGetTextExtentExPointW_Gdi), g_targetGetTextExtentExPointW_Gdi);
        hookIfDistinct      ("GetGlyphIndicesW", g_targetGetGlyphIndicesW_Full, &Hook_GetGlyphIndicesW_Gdi, reinterpret_cast<void**>(&g_origGetGlyphIndicesW_Gdi), g_targetGetGlyphIndicesW_Gdi);
        hookIfDistinct      ("CreateFontIndirectW", g_targetCreateFontIndirectW_Full, &Hook_CreateFontIndirectW_Gdi, reinterpret_cast<void**>(&g_origCreateFontIndirectW_Gdi), g_targetCreateFontIndirectW_Gdi);
        hookIfDistinct      ("CreateFontIndirectA", g_targetCreateFontIndirectA_Full, &Hook_CreateFontIndirectA_Gdi, reinterpret_cast<void**>(&g_origCreateFontIndirectA_Gdi), g_targetCreateFontIndirectA_Gdi);
        hookIfDistinct      ("CreateFontIndirectExW", g_targetCreateFontIndirectExW_Full, &Hook_CreateFontIndirectExW_Gdi, reinterpret_cast<void**>(&g_origCreateFontIndirectExW_Gdi), g_targetCreateFontIndirectExW_Gdi);
        hookIfDistinct      ("CreateFontIndirectExA", g_targetCreateFontIndirectExA_Full, &Hook_CreateFontIndirectExA_Gdi, reinterpret_cast<void**>(&g_origCreateFontIndirectExA_Gdi), g_targetCreateFontIndirectExA_Gdi);
        hookIfDistinct      ("CreateFontW", g_targetCreateFontW_Full, &Hook_CreateFontW_Gdi, reinterpret_cast<void**>(&g_origCreateFontW_Gdi), g_targetCreateFontW_Gdi);
        hookIfDistinct      ("CreateFontA", g_targetCreateFontA_Full, &Hook_CreateFontA_Gdi, reinterpret_cast<void**>(&g_origCreateFontA_Gdi), g_targetCreateFontA_Gdi);
        hookIfDistinct      ("GetStockObject", g_targetGetStockObject_Full, &Hook_GetStockObject_Gdi, reinterpret_cast<void**>(&g_origGetStockObject_Gdi), g_targetGetStockObject_Gdi);
        hookIfDistinct      ("GetTextFaceAliasW", g_targetGetTextFaceAliasW_Full, &Hook_GetTextFaceAliasW_Gdi, reinterpret_cast<void**>(&g_origGetTextFaceAliasW_Gdi), g_targetGetTextFaceAliasW_Gdi);
        CreateAndEnableHook (GetProcAddress(hGdi, "DeleteObject"), &Hook_DeleteObject_Gdi, reinterpret_cast<void**>(&g_origDeleteObject_Gdi), g_targetDeleteObject_Gdi);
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
        if (!g_targetScriptStringAnalyse) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptStringAnalyse"), &Hook_ScriptStringAnalyse,
                                reinterpret_cast<void**>(&g_origScriptStringAnalyse), g_targetScriptStringAnalyse);
        }
        if (!g_targetScriptStringOut) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptStringOut"), &Hook_ScriptStringOut,
                                reinterpret_cast<void**>(&g_origScriptStringOut), g_targetScriptStringOut);
        }
        if (!g_targetScriptStringFree) {
            CreateAndEnableHook(GetProcAddress(hUsp, "ScriptStringFree"), &Hook_ScriptStringFree,
                                reinterpret_cast<void**>(&g_origScriptStringFree), g_targetScriptStringFree);
        }
        if (!g_pScriptStringCPtoX) {
            g_pScriptStringCPtoX = reinterpret_cast<FnScriptStringCPtoX>(GetProcAddress(hUsp, "ScriptStringCPtoX"));
        }
        if (!g_pScriptStringGetLogicalWidths) {
            g_pScriptStringGetLogicalWidths = reinterpret_cast<FnScriptStringGetLogicalWidths>(
                GetProcAddress(hUsp, "ScriptStringGetLogicalWidths"));
        }
    }

    // Resolve dynamic DPI APIs for always-on physical-DPI rendering on UNAWARE_GDISCALED window DCs
    ResolveGdiDpiApisOnce();

    // Hook Windows UI system font metric queries (NONCLIENTMETRICSW / ICONMETRICS / UxTheme TMT_*FONT)
    if (HMODULE hUser = GetModuleHandleW(L"user32.dll")) {
        if (!g_targetSystemParametersInfoW) {
            CreateAndEnableHook(GetProcAddress(hUser, "SystemParametersInfoW"), &Hook_SystemParametersInfoW,
                                reinterpret_cast<void**>(&g_origSystemParametersInfoW), g_targetSystemParametersInfoW);
        }
        if (!g_targetSystemParametersInfoA) {
            CreateAndEnableHook(GetProcAddress(hUser, "SystemParametersInfoA"), &Hook_SystemParametersInfoA,
                                reinterpret_cast<void**>(&g_origSystemParametersInfoA), g_targetSystemParametersInfoA);
        }
        if (!g_targetSystemParametersInfoForDpi) {
            CreateAndEnableHook(GetProcAddress(hUser, "SystemParametersInfoForDpi"), &Hook_SystemParametersInfoForDpi,
                                reinterpret_cast<void**>(&g_origSystemParametersInfoForDpi), g_targetSystemParametersInfoForDpi);
        }
        const std::wstring curProc = GetCurrentProcessNameLower();
        if (IsOfficeClickToRunAppProcessName(curProc) && !g_targetGetSystemMetrics) {
            CreateAndEnableHook(GetProcAddress(hUser, "GetSystemMetrics"), &Hook_GetSystemMetrics,
                                reinterpret_cast<void**>(&g_origGetSystemMetrics), g_targetGetSystemMetrics);
        }
        const bool isShellLegacyHost = IsCurrentProcessShellLegacyDialogHost();
        const bool isSelfTest = (curProc == L"saeot_tests.exe");
        const bool isDisallowedGdiScaleProc = !isSelfTest && !isShellLegacyHost && IsCurrentProcessDisallowedForGdiScaling();
        const bool wantPerWindowGdiScalingHooks =
            isShellLegacyHost ||
            (!isDisallowedGdiScaleProc &&
             !IsConsoleHostProcessName(curProc) &&
             !IsMandatoryExcludedProcess(curProc) &&
             !(curProc.size() >= 6 && curProc.compare(0, 6, L"saeot_") == 0));
        const bool wantDialogGdiScalingHooks = isSelfTest || wantPerWindowGdiScalingHooks;
        if (wantPerWindowGdiScalingHooks) {
            if (!g_targetCreateWindowExW) {
                CreateAndEnableHook(GetProcAddress(hUser, "CreateWindowExW"), &Hook_CreateWindowExW,
                                    reinterpret_cast<void**>(&g_origCreateWindowExW), g_targetCreateWindowExW);
            }
            if (!g_targetCreateWindowExA) {
                CreateAndEnableHook(GetProcAddress(hUser, "CreateWindowExA"), &Hook_CreateWindowExA,
                                    reinterpret_cast<void**>(&g_origCreateWindowExA), g_targetCreateWindowExA);
            }
        }
        if (wantDialogGdiScalingHooks) {
            CreateAndEnableHook(GetProcAddress(hUser, "CreateDialogParamW"), &Hook_CreateDialogParamW,
                                reinterpret_cast<void**>(&g_origCreateDialogParamW), g_targetCreateDialogParamW);
            CreateAndEnableHook(GetProcAddress(hUser, "CreateDialogParamA"), &Hook_CreateDialogParamA,
                                reinterpret_cast<void**>(&g_origCreateDialogParamA), g_targetCreateDialogParamA);
            CreateAndEnableHook(GetProcAddress(hUser, "CreateDialogIndirectParamW"), &Hook_CreateDialogIndirectParamW,
                                reinterpret_cast<void**>(&g_origCreateDialogIndirectParamW), g_targetCreateDialogIndirectParamW);
            CreateAndEnableHook(GetProcAddress(hUser, "CreateDialogIndirectParamA"), &Hook_CreateDialogIndirectParamA,
                                reinterpret_cast<void**>(&g_origCreateDialogIndirectParamA), g_targetCreateDialogIndirectParamA);
            CreateAndEnableHook(GetProcAddress(hUser, "DialogBoxParamW"), &Hook_DialogBoxParamW,
                                reinterpret_cast<void**>(&g_origDialogBoxParamW), g_targetDialogBoxParamW);
            CreateAndEnableHook(GetProcAddress(hUser, "DialogBoxParamA"), &Hook_DialogBoxParamA,
                                reinterpret_cast<void**>(&g_origDialogBoxParamA), g_targetDialogBoxParamA);
            CreateAndEnableHook(GetProcAddress(hUser, "DialogBoxIndirectParamW"), &Hook_DialogBoxIndirectParamW,
                                reinterpret_cast<void**>(&g_origDialogBoxIndirectParamW), g_targetDialogBoxIndirectParamW);
            CreateAndEnableHook(GetProcAddress(hUser, "DialogBoxIndirectParamA"), &Hook_DialogBoxIndirectParamA,
                                reinterpret_cast<void**>(&g_origDialogBoxIndirectParamA), g_targetDialogBoxIndirectParamA);
            CreateAndEnableHook(GetProcAddress(hUser, "MessageBoxW"), &Hook_MessageBoxW,
                                reinterpret_cast<void**>(&g_origMessageBoxW), g_targetMessageBoxW);
            CreateAndEnableHook(GetProcAddress(hUser, "MessageBoxA"), &Hook_MessageBoxA,
                                reinterpret_cast<void**>(&g_origMessageBoxA), g_targetMessageBoxA);
            CreateAndEnableHook(GetProcAddress(hUser, "MessageBoxExW"), &Hook_MessageBoxExW,
                                reinterpret_cast<void**>(&g_origMessageBoxExW), g_targetMessageBoxExW);
            CreateAndEnableHook(GetProcAddress(hUser, "MessageBoxExA"), &Hook_MessageBoxExA,
                                reinterpret_cast<void**>(&g_origMessageBoxExA), g_targetMessageBoxExA);
            CreateAndEnableHook(GetProcAddress(hUser, "MessageBoxIndirectW"), &Hook_MessageBoxIndirectW,
                                reinterpret_cast<void**>(&g_origMessageBoxIndirectW), g_targetMessageBoxIndirectW);
            CreateAndEnableHook(GetProcAddress(hUser, "MessageBoxIndirectA"), &Hook_MessageBoxIndirectA,
                                reinterpret_cast<void**>(&g_origMessageBoxIndirectA), g_targetMessageBoxIndirectA);
        }
    }
    if (HMODULE hUx = GetModuleHandleW(L"uxtheme.dll")) {
        if (!g_pGetThemeColor) {
            g_pGetThemeColor = reinterpret_cast<FnGetThemeColor>(GetProcAddress(hUx, "GetThemeColor"));
        }
        if (!g_targetGetThemeSysFont) {
            CreateAndEnableHook(GetProcAddress(hUx, "GetThemeSysFont"), &Hook_GetThemeSysFont,
                                reinterpret_cast<void**>(&g_origGetThemeSysFont), g_targetGetThemeSysFont);
        }
        if (!g_targetGetThemeFont) {
            CreateAndEnableHook(GetProcAddress(hUx, "GetThemeFont"), &Hook_GetThemeFont,
                                reinterpret_cast<void**>(&g_origGetThemeFont), g_targetGetThemeFont);
        }
        if (!g_targetDrawThemeTextEx) {
            CreateAndEnableHook(GetProcAddress(hUx, "DrawThemeTextEx"), &Hook_DrawThemeTextEx,
                                reinterpret_cast<void**>(&g_origDrawThemeTextEx), g_targetDrawThemeTextEx);
        }
        if (!g_targetDrawThemeText) {
            CreateAndEnableHook(GetProcAddress(hUx, "DrawThemeText"), &Hook_DrawThemeText,
                                reinterpret_cast<void**>(&g_origDrawThemeText), g_targetDrawThemeText);
        }
    }

    // Conhost & Microsoft Office GetTextFaceW / GetTextMetricsW metadata parity hooks
    const bool isConhostProc = IsConhostHookProcess();
    const bool isOfficeProc  = IsCurrentProcessOfficeClickToRun();
    if (isConhostProc || isOfficeProc) {
        if (hFull) {
            if (!g_targetGetTextFaceW_Full) {
                CreateAndEnableHook(GetProcAddress(hFull, "GetTextFaceW"), &Hook_GetTextFaceW_Full,
                                    reinterpret_cast<void**>(&g_origGetTextFaceW_Full), g_targetGetTextFaceW_Full);
            }
            if (isOfficeProc && !g_targetGetTextMetricsW_Full) {
                CreateAndEnableHook(GetProcAddress(hFull, "GetTextMetricsW"), &Hook_GetTextMetricsW_Full,
                                    reinterpret_cast<void**>(&g_origGetTextMetricsW_Full), g_targetGetTextMetricsW_Full);
            }
        }
        if (hGdi) {
            auto hookParityIfDistinct = [&](const char* name, void* fullTarget, void* detour, void** orig, void*& slot) {
                if (slot) return;
                void* p = reinterpret_cast<void*>(GetProcAddress(hGdi, name));
                if (p && p != fullTarget) {
                    CreateAndEnableHook(p, detour, orig, slot);
                }
            };
            hookParityIfDistinct("GetTextFaceW", g_targetGetTextFaceW_Full, &Hook_GetTextFaceW_Gdi,
                                 reinterpret_cast<void**>(&g_origGetTextFaceW_Gdi), g_targetGetTextFaceW_Gdi);
            if (isOfficeProc) {
                hookParityIfDistinct("GetTextMetricsW", g_targetGetTextMetricsW_Full, &Hook_GetTextMetricsW_Gdi,
                                     reinterpret_cast<void**>(&g_origGetTextMetricsW_Gdi), g_targetGetTextMetricsW_Gdi);
            }
        }
    }

    // Conhost-only caret / selection / dirty-rect BitBlt / IME caret synchronization
    // (never installed in any process other than conhost.exe / OpenConsole.exe!)
    if (isConhostProc) {
        if (hFull) {
            CreateAndEnableHook(GetProcAddress(hFull, "PatBlt"), &Hook_PatBlt_Full,
                                reinterpret_cast<void**>(&g_origPatBlt_Full), g_targetPatBlt_Full);
            CreateAndEnableHook(GetProcAddress(hFull, "BitBlt"), &Hook_BitBlt_Full,
                                reinterpret_cast<void**>(&g_origBitBlt_Full), g_targetBitBlt_Full);
        }
        if (hGdi) {
            auto hookGdiIfDistinct = [&](const char* name, void* fullTarget, void* detour, void** orig, void*& slot) {
                void* p = reinterpret_cast<void*>(GetProcAddress(hGdi, name));
                if (p && p != fullTarget) {
                    CreateAndEnableHook(p, detour, orig, slot);
                }
            };
            hookGdiIfDistinct("PatBlt", g_targetPatBlt_Full, &Hook_PatBlt_Gdi,
                              reinterpret_cast<void**>(&g_origPatBlt_Gdi), g_targetPatBlt_Gdi);
            hookGdiIfDistinct("BitBlt", g_targetBitBlt_Full, &Hook_BitBlt_Gdi,
                              reinterpret_cast<void**>(&g_origBitBlt_Gdi), g_targetBitBlt_Gdi);
            CreateAndEnableHook(GetProcAddress(hGdi, "DeleteDC"), &Hook_DeleteDC_Gdi,
                                reinterpret_cast<void**>(&g_origDeleteDC_Gdi), g_targetDeleteDC_Gdi);
        }
        if (HMODULE hUser = GetModuleHandleW(L"user32.dll")) {
            CreateAndEnableHook(GetProcAddress(hUser, "FillRect"), &Hook_ConhostFillRect,
                                reinterpret_cast<void**>(&g_origFillRect), g_targetFillRect);
            CreateAndEnableHook(GetProcAddress(hUser, "InvertRect"), &Hook_ConhostInvertRect,
                                reinterpret_cast<void**>(&g_origInvertRect), g_targetInvertRect);
            CreateAndEnableHook(GetProcAddress(hUser, "SetCaretPos"), &Hook_ConhostSetCaretPos,
                                reinterpret_cast<void**>(&g_origSetCaretPos), g_targetSetCaretPos);
            CreateAndEnableHook(GetProcAddress(hUser, "DispatchMessageW"), &Hook_ConhostDispatchMessageW,
                                reinterpret_cast<void**>(&g_origDispatchMessageW), g_targetDispatchMessageW);
            CreateAndEnableHook(GetProcAddress(hUser, "GetKeyState"), &Hook_ConhostGetKeyState,
                                reinterpret_cast<void**>(&g_origGetKeyState), g_targetGetKeyState);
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
    rem(g_targetMessageBoxIndirectA);
    rem(g_targetMessageBoxIndirectW);
    rem(g_targetMessageBoxExA);
    rem(g_targetMessageBoxExW);
    rem(g_targetMessageBoxA);
    rem(g_targetMessageBoxW);
    rem(g_targetDialogBoxIndirectParamA);
    rem(g_targetDialogBoxIndirectParamW);
    rem(g_targetDialogBoxParamA);
    rem(g_targetDialogBoxParamW);
    rem(g_targetCreateDialogIndirectParamA);
    rem(g_targetCreateDialogIndirectParamW);
    rem(g_targetCreateDialogParamA);
    rem(g_targetCreateDialogParamW);
    rem(g_targetCreateWindowExA);
    rem(g_targetCreateWindowExW);
    rem(g_targetGetKeyState);
    rem(g_targetDispatchMessageW);
    rem(g_targetSetCaretPos);
    rem(g_targetInvertRect);
    rem(g_targetFillRect);
    rem(g_targetDeleteDC_Gdi);
    rem(g_targetBitBlt_Gdi);
    rem(g_targetBitBlt_Full);
    rem(g_targetPatBlt_Gdi);
    rem(g_targetPatBlt_Full);
    rem(g_targetGetTextMetricsW_Gdi);
    rem(g_targetGetTextMetricsW_Full);
    rem(g_targetGetTextFaceW_Gdi);
    rem(g_targetGetTextFaceW_Full);
    for (size_t i = 0; i < 7u; ++i) {
        g_conhostSyntheticPending[i].store(0, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> lock(g_conhostLayoutMutex);
        g_conhostLayout.ClearAll();
        SyncConhostAtomicFlagsLocked();
    }
    rem(g_targetDrawThemeText);
    rem(g_targetDrawThemeTextEx);
    rem(g_targetGetThemeFont);
    rem(g_targetGetThemeSysFont);
    g_pGetThemeColor = nullptr;
    rem(g_targetGetSystemMetrics);
    rem(g_targetSystemParametersInfoForDpi);
    rem(g_targetSystemParametersInfoA);
    rem(g_targetSystemParametersInfoW);
    rem(g_targetDeleteObject_Gdi);
    rem(g_targetGetTextFaceAliasW_Gdi);
    rem(g_targetGetTextFaceAliasW_Full);
    rem(g_targetGetStockObject_Gdi);
    rem(g_targetGetStockObject_Full);
    rem(g_targetScriptStringFree);
    rem(g_targetScriptStringOut);
    rem(g_targetScriptStringAnalyse);
    g_pScriptStringCPtoX = nullptr;
    g_pScriptStringGetLogicalWidths = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_ssaKeycapMutex);
        g_ssaKeycapMap.clear();
        g_ssaKeycapCount.store(0u, std::memory_order_relaxed);
    }
    rem(g_targetScriptFreeCache);
    rem(g_targetScriptPlaceOpenType);
    rem(g_targetScriptPlace);
    rem(g_targetScriptShapeOpenType);
    rem(g_targetScriptShape);
    rem(g_targetScriptTextOut);
    rem(g_targetCreateFontA_Gdi);
    rem(g_targetCreateFontA_Full);
    rem(g_targetCreateFontW_Gdi);
    rem(g_targetCreateFontW_Full);
    rem(g_targetCreateFontIndirectExA_Gdi);
    rem(g_targetCreateFontIndirectExA_Full);
    rem(g_targetCreateFontIndirectExW_Gdi);
    rem(g_targetCreateFontIndirectExW_Full);
    rem(g_targetCreateFontIndirectA_Gdi);
    rem(g_targetCreateFontIndirectA_Full);
    rem(g_targetCreateFontIndirectW_Gdi);
    rem(g_targetCreateFontIndirectW_Full);
    rem(g_targetGetGlyphIndicesW_Gdi);
    rem(g_targetGetGlyphIndicesW_Full);
    rem(g_targetGetTextExtentExPointW_Gdi);
    rem(g_targetGetTextExtentExPointW_Full);
    rem(g_targetGetTextExtentPoint32W_Gdi);
    rem(g_targetGetTextExtentPoint32W_Full);
    rem(g_targetGetCharABCWidthsW_Gdi);
    rem(g_targetGetCharABCWidthsW_Full);
    rem(g_targetGetCharWidth32W_Gdi);
    rem(g_targetGetCharWidth32W_Full);
    rem(g_targetGetCharABCWidthsI_Gdi);
    rem(g_targetGetCharABCWidthsI_Full);
    rem(g_targetGetCharWidthI_Gdi);
    rem(g_targetGetCharWidthI_Full);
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

    {
        g_hasProtectedStockHfonts.store(false, std::memory_order_release);
        g_hasRetiredStockHfonts.store(false, std::memory_order_release);
        for (size_t k = 0; k < kProtectedStockHfontSlots; ++k) {
            g_protectedStockHfonts[k].store(nullptr, std::memory_order_release);
        }
        std::lock_guard<std::mutex> lock(g_stockFontCacheMutex);
        for (auto& e : g_stockFontCache) {
            if (e.hFont) DeleteObject(e.hFont);
        }
        g_stockFontCache.clear();
        for (HFONT hf : g_retiredStockFonts) {
            if (hf) DeleteObject(hf);
        }
        g_retiredStockFonts.clear();
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiAugSfntMutex);
        g_gdiAugSfntByHfont.clear();
        g_gdiAugSfntByMeta.clear();
        g_gdiAugSfntTotalBytes = 0;
        g_gdiAugSfntUseSerial  = 0;
        g_anyAugmentedGdiSfntCreated.store(false, std::memory_order_release);
    }

    {
        std::lock_guard<std::mutex> lock(g_subHfontPolicyMutex);
        g_subHfontPolicies.clear();
    }
    {
        std::lock_guard<std::mutex> lock(g_subCharsetCacheMutex);
        g_subCharsetCache.clear();
        g_subCharsetCacheGen = -999999;
    }
    ClearPreSubNativeTrackingState();
    {
        std::lock_guard<std::mutex> lock(g_dynFbSentinelMutex);
        for (size_t i = 0; i < kDynFbSentinelCap; ++i) g_dynFbSentinels[i] = {};
        g_dynFbSentinelNext = 0;
    }

    {
        std::lock_guard<std::mutex> lock(g_gdiDligGuardMutex);
        g_gdiDligGuardCache.clear();
    }

    std::lock_guard<std::mutex> lock(g_gdiFontCacheMutex);
    g_gdiFontCache.clear();
    g_gdiFaceKeyByMeta.clear();
    g_scriptCacheFontMeta.clear();
}

} // namespace saeot::hook
