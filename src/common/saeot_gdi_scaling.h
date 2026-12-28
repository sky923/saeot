#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <numeric>
#include <string_view>

namespace saeot {

// Exact win32k UNAWARE_GDISCALED logical->physical coordinate transform:
// empirically verified on Windows 11 at 125%/150%/175%/200% (floor(coord * monitorDpi / 96)).
inline int32_t ScaleLogicalToPhysicalFloor(int32_t logicalCoord, uint32_t monitorDpi) noexcept {
    if (monitorDpi <= 96u) return logicalCoord;
    const int64_t num = static_cast<int64_t>(logicalCoord) * static_cast<int64_t>(monitorDpi);
    if (num >= 0) {
        return static_cast<int32_t>(num / 96LL);
    }
    return static_cast<int32_t>((num - 95LL) / 96LL);
}

// Smallest positive logical integer step whose product with (monitorDpi / 96) is an exact integer:
//   100% (96)  -> 1,  125% (120) -> 4,  150% (144) -> 2,
//   175% (168) -> 4,  200% (192) -> 1,  225% (216) -> 4,  250% (240) -> 2,  300% (288) -> 1
inline int32_t GdiScalingSnapStep(uint32_t monitorDpi) noexcept {
    if (monitorDpi <= 96u) return 1;
    const uint32_t g = std::gcd(monitorDpi, 96u);
    return static_cast<int32_t>(96u / (g > 0u ? g : 1u));
}

inline int32_t FloorToMultiple(int32_t v, int32_t step) noexcept {
    if (step <= 1) return v;
    if (v >= 0) return (v / step) * step;
    return -(((-v) + step - 1) / step) * step;
}

inline int32_t CeilToMultiple(int32_t v, int32_t step) noexcept {
    if (step <= 1) return v;
    if (v >= 0) return ((v + step - 1) / step) * step;
    return -((-v) / step) * step;
}

struct GdiScalingBlitGeometry {
    RECT    logBlitRect{};  // Logical rectangle passed to StretchBlt on the UNAWARE_GDISCALED window DC
    RECT    physBlitRect{}; // Physical-DPI rectangle matching logBlitRect in win32k space
    RECT    physClipRect{}; // Exact physical clip bounds inside physBlitRect (CPU draws clamped strictly here)
    int32_t physW = 0;
    int32_t physH = 0;
    bool    valid = false;
};

// Computes exact 1:1 physical-DPI StretchBlt transfer geometry for an UNAWARE_GDISCALED window DC.
// Snapping logBlitRect outward to `GdiScalingSnapStep(monitorDpi)` (clamped inside logClipBox)
// guarantees exact integer physical pixel alignment at 125%/150%/175%/200%/225%/250%/300% DPI while
// keeping any snap margin pixels completely untouched via physClipRect.
inline GdiScalingBlitGeometry ComputeGdiScalingBlitGeometry(
    const RECT& physDrawRect,
    const RECT& logClipBox,
    uint32_t monitorDpi) noexcept
{
    GdiScalingBlitGeometry out{};
    if (monitorDpi <= 96u || monitorDpi > 576u) {
        return out;
    }
    if (logClipBox.right <= logClipBox.left || logClipBox.bottom <= logClipBox.top) {
        return out;
    }

    const RECT physClipBox{
        ScaleLogicalToPhysicalFloor(logClipBox.left,   monitorDpi),
        ScaleLogicalToPhysicalFloor(logClipBox.top,    monitorDpi),
        ScaleLogicalToPhysicalFloor(logClipBox.right,  monitorDpi),
        ScaleLogicalToPhysicalFloor(logClipBox.bottom, monitorDpi)
    };

    RECT physClip{};
    physClip.left   = std::max(physDrawRect.left,   physClipBox.left);
    physClip.top    = std::max(physDrawRect.top,    physClipBox.top);
    physClip.right  = std::min(physDrawRect.right,  physClipBox.right);
    physClip.bottom = std::min(physDrawRect.bottom, physClipBox.bottom);
    if (physClip.right <= physClip.left || physClip.bottom <= physClip.top) {
        return out;
    }

    // Map physical draw clip outward to logical coordinates, then snap to exact-integer DPI step
    const double invScale = 96.0 / static_cast<double>(monitorDpi);
    int32_t logL = static_cast<int32_t>(std::floor(static_cast<double>(physClip.left)   * invScale));
    int32_t logT = static_cast<int32_t>(std::floor(static_cast<double>(physClip.top)    * invScale));
    int32_t logR = static_cast<int32_t>(std::ceil (static_cast<double>(physClip.right)  * invScale));
    int32_t logB = static_cast<int32_t>(std::ceil (static_cast<double>(physClip.bottom) * invScale));

    const int32_t step = GdiScalingSnapStep(monitorDpi);
    if (step > 1 && step <= 8) {
        logL = FloorToMultiple(logL, step);
        logT = FloorToMultiple(logT, step);
        logR = CeilToMultiple (logR, step);
        logB = CeilToMultiple (logB, step);
    }

    // Clamp cleanly inside logClipBox so we never sample outside valid client bounds
    logL = std::clamp<int32_t>(logL, logClipBox.left, logClipBox.right);
    logT = std::clamp<int32_t>(logT, logClipBox.top,  logClipBox.bottom);
    logR = std::clamp<int32_t>(logR, logClipBox.left, logClipBox.right);
    logB = std::clamp<int32_t>(logB, logClipBox.top,  logClipBox.bottom);
    if (logR <= logL || logB <= logT) {
        return out;
    }

    const RECT physBlit{
        ScaleLogicalToPhysicalFloor(logL, monitorDpi),
        ScaleLogicalToPhysicalFloor(logT, monitorDpi),
        ScaleLogicalToPhysicalFloor(logR, monitorDpi),
        ScaleLogicalToPhysicalFloor(logB, monitorDpi)
    };
    const int32_t physW = physBlit.right - physBlit.left;
    const int32_t physH = physBlit.bottom - physBlit.top;
    if (physW <= 0 || physH <= 0) {
        return out;
    }

    physClip.left   = std::max(physClip.left,   physBlit.left);
    physClip.top    = std::max(physClip.top,    physBlit.top);
    physClip.right  = std::min(physClip.right,  physBlit.right);
    physClip.bottom = std::min(physClip.bottom, physBlit.bottom);
    if (physClip.right <= physClip.left || physClip.bottom <= physClip.top) {
        return out;
    }

    out.logBlitRect  = RECT{ logL, logT, logR, logB };
    out.physBlitRect = physBlit;
    out.physClipRect = physClip;
    out.physW        = physW;
    out.physH        = physH;
    out.valid        = true;
    return out;
}

// Modules whose presence indicates GPU/3D, browser/CEF/WebView, or cross-platform custom-surface
// GUI frameworks that must NOT be auto-promoted from DPI_AWARENESS_UNAWARE to UNAWARE_GDISCALED.
inline constexpr const wchar_t* kGdiScalingDisallowedModules[] = {
    L"d3d9.dll",
    L"d3d10.dll",
    L"d3d10_1.dll",
    L"d3d11.dll",
    L"d3d12.dll",
    L"dxgi.dll",
    L"dcomp.dll",
    L"ddraw.dll",
    L"opengl32.dll",
    L"vulkan-1.dll",
    L"libcef.dll",
    L"chrome.dll",
    L"chrome_elf.dll",
    L"msedge.dll",
    L"msedge_elf.dll",
    L"webview2loader.dll",
    L"node.dll",
    L"ffmpeg.dll",
    L"libglesv2.dll",
    L"vk_swiftshader.dll",
    L"xul.dll",
    L"mozglue.dll",
    L"qt5gui.dll",
    L"qt6gui.dll",
    L"qt5widgets.dll",
    L"qt6widgets.dll",
    L"wpfgfx_v0400.dll",
    L"wpfgfx_cor3.dll",
    L"flutter_windows.dll",
    L"jvm.dll",
    L"sdl2.dll",
    L"sdl3.dll",
    L"unityplayer.dll",
    L"appvisvsubsystems64.dll",
    L"appvisvsubsystems32.dll",
    L"c2r64.dll",
    L"c2r32.dll",
    L"mso20win32client.dll",
    L"mso30win32client.dll",
    L"mso.dll"
};

// Modern browser, Electron, CEF, Qt, IDE, and GPU-composited application process names that either
// set PerMonitorV2 dynamically in wWinMain() (omitting manifest <dpiAwareness>) or render via custom
// GPU/DirectComposition surfaces. They must NEVER be promoted to UNAWARE_GDISCALED.
inline constexpr const wchar_t* kGdiScalingDisallowedProcessNames[] = {
    L"chrome.exe",
    L"msedge.exe",
    L"msedgewebview2.exe",
    L"brave.exe",
    L"vivaldi.exe",
    L"opera.exe",
    L"whale.exe",
    L"chromium.exe",
    L"arc.exe",
    L"thorium.exe",
    L"firefox.exe",
    L"waterfox.exe",
    L"librewolf.exe",
    L"zen.exe",
    L"floorp.exe",
    L"thunderbird.exe",
    L"code.exe",
    L"cursor.exe",
    L"windsurf.exe",
    L"vscodium.exe",
    L"discord.exe",
    L"slack.exe",
    L"spotify.exe",
    L"obsidian.exe",
    L"notion.exe",
    L"figma.exe",
    L"teams.exe",
    L"ms-teams.exe",
    L"steam.exe",
    L"steamwebhelper.exe",
    L"obs64.exe",
    L"obs32.exe",
    L"telegram.exe",
    L"vlc.exe",
    L"p4v.exe",
    L"p4merge.exe",
    L"rider64.exe",
    L"idea64.exe",
    L"pycharm64.exe",
    L"webstorm64.exe",
    L"clion64.exe",
    L"studio64.exe",
    L"devenv.exe",
    L"excel.exe",
    L"winword.exe",
    L"powerpnt.exe",
    L"outlook.exe",
    L"olk.exe",
    L"onenote.exe",
    L"onenotem.exe",
    L"msaccess.exe",
    L"mspub.exe",
    L"visio.exe",
    L"winproj.exe",
    L"excelcnv.exe",
    L"wordconv.exe",
    L"lync.exe"
};

// Generalized side-by-side sibling files in an executable's directory that identify Chromium,
// Electron, CEF, Gecko, Qt, Flutter, Unity, or JVM apps even BEFORE their runtime DLLs load.
inline constexpr const wchar_t* kGdiScalingDisallowedSiblingFiles[] = {
    L"chrome_elf.dll",
    L"msedge_elf.dll",
    L"icudtl.dat",
    L"v8_context_snapshot.bin",
    L"chrome_100_percent.pak",
    L"xul.dll",
    L"mozglue.dll",
    L"libcef.dll",
    L"Qt5Gui.dll",
    L"Qt6Gui.dll",
    L"flutter_windows.dll",
    L"UnityPlayer.dll",
    L"jvm.dll",
    L"AppVIsvSubsystems64.dll",
    L"AppVIsvSubsystems32.dll"
};

inline bool IsGdiScalingDisallowedProcessName(std::wstring_view procNameLower) noexcept {
    if (procNameLower.empty()) return false;
    auto eqInsensitive = [](std::wstring_view a, std::wstring_view b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::towlower(a[i]) != std::towlower(b[i])) return false;
        }
        return true;
    };
    for (const wchar_t* p : kGdiScalingDisallowedProcessNames) {
        if (eqInsensitive(procNameLower, p)) return true;
    }
    return false;
}

inline bool IsGdiScalingDisallowedSiblingFile(std::wstring_view fileName) noexcept {
    if (fileName.empty()) return false;
    auto eqInsensitive = [](std::wstring_view a, std::wstring_view b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::towlower(a[i]) != std::towlower(b[i])) return false;
        }
        return true;
    };
    for (const wchar_t* f : kGdiScalingDisallowedSiblingFiles) {
        if (eqInsensitive(fileName, f)) return true;
    }
    return false;
}

inline bool IsEligibleTopLevelWindowStyleForGdiScaling(DWORD dwStyle, bool isDialogClass) noexcept {
    if ((dwStyle & WS_CHILD) != 0) return false;
    if (isDialogClass) return true;
    // Skip hidden 0x0 helper/message/COM/singleton windows created during startup;
    // promote genuine top-level UI frames (titlebar, dialog frame, resizable border, sysmenu, or visible).
    constexpr DWORD kUiTopLevelFlags = WS_CAPTION | WS_DLGFRAME | WS_THICKFRAME | WS_SYSMENU | WS_VISIBLE;
    return (dwStyle & kUiTopLevelFlags) != 0;
}

inline bool IsGdiScalingDisallowedRuntimeModule(std::wstring_view moduleName) noexcept {
    if (moduleName.empty()) return false;
    auto eqInsensitive = [](std::wstring_view a, std::wstring_view b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::towlower(a[i]) != std::towlower(b[i])) return false;
        }
        return true;
    };
    for (const wchar_t* mod : kGdiScalingDisallowedModules) {
        if (eqInsensitive(moduleName, mod)) return true;
    }
    return false;
}

// Windows Shell / system host processes (e.g. explorer.exe, dllhost.exe, rundll32.exe, mmc.exe)
// load DXGI/D3D11/D3D9 for XAML Islands or DWM composition, yet invoke legacy Win32 #32770 GDI
// dialogs (such as fontext.dll "Installing Fonts" / Property Sheets / Control Panel dialogs) on
// DPI_AWARENESS_CONTEXT_UNAWARE threads. Pure GDI dialogs in these hosts are always safe to
// promote from UNAWARE (-1) to UNAWARE_GDISCALED (-5)!
inline bool IsWindowsShellLegacyDialogHost(std::wstring_view procNameLower) noexcept {
    return procNameLower == L"explorer.exe" ||
           procNameLower == L"dllhost.exe" ||
           procNameLower == L"rundll32.exe" ||
           procNameLower == L"mmc.exe" ||
           procNameLower == L"control.exe" ||
           procNameLower == L"fontview.exe" ||
           procNameLower == L"sihost.exe" ||
           procNameLower == L"shellexperiencehost.exe";
}

// Modules whose presence blocks per-dialog (#32770 / MessageBox) UNAWARE -> UNAWARE_GDISCALED
// promotion in non-shell processes (excludes GPU games, browsers/CEF, Qt, WPF, Flutter, JVM;
// deliberately permits d3d11.dll/dxgi.dll/d3d10*/d3d12.dll because Windows 11 loads them
// transitively into ordinary Win32 apps whenever IFileOpenDialog / D2D / XAML is touched).
inline constexpr const wchar_t* kDialogGdiScalingDisallowedModules[] = {
    L"d3d9.dll",
    L"ddraw.dll",
    L"opengl32.dll",
    L"vulkan-1.dll",
    L"libcef.dll",
    L"chrome.dll",
    L"chrome_elf.dll",
    L"msedge.dll",
    L"msedge_elf.dll",
    L"webview2loader.dll",
    L"node.dll",
    L"ffmpeg.dll",
    L"libglesv2.dll",
    L"vk_swiftshader.dll",
    L"xul.dll",
    L"mozglue.dll",
    L"qt5gui.dll",
    L"qt6gui.dll",
    L"qt5widgets.dll",
    L"qt6widgets.dll",
    L"wpfgfx_v0400.dll",
    L"wpfgfx_cor3.dll",
    L"flutter_windows.dll",
    L"jvm.dll",
    L"sdl2.dll",
    L"sdl3.dll",
    L"unityplayer.dll",
    L"appvisvsubsystems64.dll",
    L"appvisvsubsystems32.dll",
    L"c2r64.dll",
    L"c2r32.dll",
    L"mso20win32client.dll",
    L"mso30win32client.dll",
    L"mso.dll"
};

inline bool IsDialogGdiScalingDisallowedRuntimeModule(std::wstring_view moduleName) noexcept {
    if (moduleName.empty()) return false;
    auto eqInsensitive = [](std::wstring_view a, std::wstring_view b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::towlower(a[i]) != std::towlower(b[i])) return false;
        }
        return true;
    };
    for (const wchar_t* mod : kDialogGdiScalingDisallowedModules) {
        if (eqInsensitive(moduleName, mod)) return true;
    }
    return false;
}

// Pure deterministic policy deciding whether a process may be auto-promoted from
// DPI_AWARENESS_UNAWARE to DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED at startup.
inline bool ShouldPromoteProcessToGdiScaling(
    bool optionEnabled,
    bool renderingActive,
    bool standaloneMode,
    bool safeFontOnly,
    bool isExcludedOrConsoleOrSelf,
    bool isStrictlyDpiUnaware,
    bool hasDisallowedRuntimeModule) noexcept
{
    return optionEnabled &&
           renderingActive &&
           !standaloneMode &&
           !safeFontOnly &&
           !isExcludedOrConsoleOrSelf &&
           isStrictlyDpiUnaware &&
           !hasDisallowedRuntimeModule;
}

} // namespace saeot
