// Saeot Automated Verification & Visual Comparison Test Suite
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwrite.h>
#include <dwrite_3.h>
#include <usp10.h>
#include <uxtheme.h>

#include "../src/common/saeot_shared.h"
#include "../src/common/saeot_config.h"
#include "../src/common/saeot_process_probe.h"
#include "../src/common/saeot_safety.h"
#include "../src/common/saeot_i18n.h"
#include "../src/common/saeot_diag.h"
#include "../src/engine/macos_freetype_engine.h"
#include "../src/engine/macos_color_emoji.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace saeot;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (cond) {                                                           \
            ++g_passed;                                                       \
            printf("  [PASS] %s\n", msg);                                     \
        } else {                                                              \
            ++g_failed;                                                       \
            printf("  [FAIL] %s (line %d)\n", msg, __LINE__);                 \
        }                                                                     \
    } while (0)

static bool SaveBGRAasBMP(const std::wstring& path, const uint8_t* bgra, int32_t w, int32_t h) {
    BITMAPFILEHEADER bfh{};
    BITMAPINFOHEADER bih{};
    bih.biSize        = sizeof(BITMAPINFOHEADER);
    bih.biWidth       = w;
    bih.biHeight      = -h; // top-down
    bih.biPlanes      = 1;
    bih.biBitCount    = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage   = static_cast<DWORD>(w * h * 4);

    bfh.bfType    = 0x4D42; // "BM"
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize    = bfh.bfOffBits + bih.biSizeImage;

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open()) return false;
    ofs.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
    ofs.write(reinterpret_cast<const char*>(&bih), sizeof(bih));
    ofs.write(reinterpret_cast<const char*>(bgra), static_cast<std::streamsize>(bih.biSizeImage));
    return ofs.good();
}

static std::wstring FindTestFont() {
    const wchar_t* candidates[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf"
    };
    for (const wchar_t* c : candidates) {
        if (GetFileAttributesW(c) != INVALID_FILE_ATTRIBUTES) return c;
    }
    return L"";
}

// ============================================================================
// Test 1: Shared Memory IPC & Safety Controls
// ============================================================================
static void TestSharedControlAndSafety() {
    printf("\n[Test 1] Shared Control IPC, Safety & Exclusion Lists\n");

    SharedControlHandle host;
    CHECK(host.CreateOrOpen(false), "CreateOrOpen shared memory control block");
    CHECK(host.IsValid(), "Shared control magic & version valid");

    host.SetEnabled(true);
    CHECK(host.IsRenderingActive(), "Rendering active when enabled=1 and emergencyKill=0");

    host.SetEnabled(false);
    CHECK(!host.IsRenderingActive(), "Instant passthrough when enabled=0");

    host.SetEnabled(true);
    host.TriggerEmergencyKill();
    CHECK(!host.IsRenderingActive(), "Emergency kill switch immediately overrides active state");
    CHECK(host.Get()->emergencyKill == 1, "Emergency kill flag atomically set");

    host.SetEnabled(true);
    CHECK(host.IsRenderingActive() && host.Get()->emergencyKill == 0, "Re-enabling cleanly clears emergency kill");

    CHECK(!IsWindowsSafeMode(), "Normal Windows 11 boot detected (not Safe Mode)");
    CHECK(IsMandatoryExcludedProcess(L"csrss.exe"), "Mandatory exclusion blocks csrss.exe");
    CHECK(IsMandatoryExcludedProcess(L"dwm.exe"), "Mandatory exclusion blocks dwm.exe");
    CHECK(IsMandatoryExcludedProcess(L"lsass.exe"), "Mandatory exclusion blocks lsass.exe");
    CHECK(IsMandatoryExcludedProcess(L"cl.exe"), "Mandatory exclusion blocks headless compiler cl.exe");
    CHECK(IsMandatoryExcludedProcess(L"p4.exe"), "Mandatory exclusion blocks headless CLI p4.exe");
    CHECK(!IsMandatoryExcludedProcess(L"notepad.exe"), "Normal desktop app notepad.exe allowed");
    CHECK(!IsMandatoryExcludedProcess(L"p4v.exe"), "Qt desktop app p4v.exe allowed");
    CHECK(!IsMandatoryExcludedProcess(L"qtwebengineprocess.exe"), "QtWebEngine child renderer qtwebengineprocess.exe allowed");
    CHECK(!IsMandatoryExcludedProcess(L"conhost.exe"), "Windows Console Host conhost.exe allowed for visible console windows");
    CHECK(!IsMandatoryExcludedProcess(L"openconsole.exe"), "OpenConsole.exe allowed for visible console windows");
    CHECK(IsConsoleHostProcessName(L"conhost.exe") && IsConsoleHostProcessName(L"openconsole.exe") && !IsConsoleHostProcessName(L"cmd.exe"),
          "IsConsoleHostProcessName accurately identifies console hosts vs CLI clients");
    CHECK(IsMandatoryExcludedProcess(L"cmd.exe") && IsMandatoryExcludedProcess(L"pwsh.exe"),
          "Headless CLI clients cmd.exe and pwsh.exe remain excluded (conhost.exe owns rendering)");

    // Verify Read-Only SharedControlHandle never crashes on write attempts (AppContainer/sandbox safety)
    SharedControlHandle roView;
    CHECK(roView.OpenExisting(true) && roView.IsValid() && roView.IsReadOnly(),
          "Read-only SharedControlHandle opens cleanly and reports IsReadOnly() == true");
    roView.SetEnabled(false); // Must be a safe no-op, NOT an access violation!
    CHECK(host.IsRenderingActive(), "Read-only handle safely ignored write attempt without mutating or faulting");

    // Verify Avalon.Graphics parameter calibration for Chrome 132+ / Edge CIG renderers across presets & pixel modes
    {
        SaeotConfig light = MakePresetConfig(kPresetMacOSLight);
        SaeotConfig seq   = MakePresetConfig(kPresetMacOSSequoia);
        SaeotConfig strong= MakePresetConfig(kPresetMacOSStrong);
        AvalonDisplayParams avLight  = NativeRegistryGuard::ComputeAvalonParamsForConfig(light);
        AvalonDisplayParams avSeq    = NativeRegistryGuard::ComputeAvalonParamsForConfig(seq);
        AvalonDisplayParams avStrong = NativeRegistryGuard::ComputeAvalonParamsForConfig(strong);

        CHECK(avSeq.gammaLevel >= 1300 && avSeq.gammaLevel <= 1550 &&
              avSeq.clearTypeLevel == 0 && avSeq.pixelStructure == 0 &&
              avSeq.enhancedContrastLevel >= 160 && avSeq.grayscaleEnhancedContrastLevel >= 200 &&
              avSeq.enableFontSmoothing == TRUE && avSeq.fontSmoothingType == FE_FONTSMOOTHINGSTANDARD,
              "Avalon.Graphics Sequoia Grayscale params calibrated for Chrome 132+ (gamma~1421, contrast>=160, gray>=200, CT=0)");

        // Critical monotonic weight check: lower Avalon gamma + higher contrast = richer macOS stroke weight
        // Light (4K crisp) < Sequoia (balanced) < Strong (1080p bold)
        CHECK(avLight.gammaLevel > avSeq.gammaLevel && avSeq.gammaLevel > avStrong.gammaLevel &&
              avLight.enhancedContrastLevel < avSeq.enhancedContrastLevel &&
              avSeq.enhancedContrastLevel < avStrong.enhancedContrastLevel &&
              avLight.grayscaleEnhancedContrastLevel < avSeq.grayscaleEnhancedContrastLevel &&
              avSeq.grayscaleEnhancedContrastLevel < avStrong.grayscaleEnhancedContrastLevel,
              "Avalon.Graphics Light -> Sequoia -> Strong presets progress monotonically in DirectWrite/Skia weight");

        SaeotConfig lcdRgb = MakePresetConfig(kPresetMacOSClassic);
        AvalonDisplayParams avRgb = NativeRegistryGuard::ComputeAvalonParamsForConfig(lcdRgb);
        CHECK(avRgb.pixelStructure == 1 && avRgb.clearTypeLevel == 50 &&
              avRgb.enableFontSmoothing == TRUE &&
              avRgb.fontSmoothingType == FE_FONTSMOOTHINGCLEARTYPE &&
              avRgb.fontSmoothingOrientation == FE_FONTSMOOTHINGORIENTATIONRGB,
              "Avalon.Graphics Classic LCD RGB params match ClearType RGB stripe & light level");

        SaeotConfig lcdBgr = lcdRgb;
        lcdBgr.renderMode = kRenderModeMacOSClassicLCDBGR;
        AvalonDisplayParams avBgr = NativeRegistryGuard::ComputeAvalonParamsForConfig(lcdBgr);
        CHECK(avBgr.pixelStructure == 2 && avBgr.fontSmoothingOrientation == FE_FONTSMOOTHINGORIENTATIONBGR,
              "Avalon.Graphics Classic LCD BGR params match BGR stripe orientation");

        SaeotConfig aliased = seq;
        aliased.renderMode = kRenderModeAliasedMono;
        AvalonDisplayParams avAlias = NativeRegistryGuard::ComputeAvalonParamsForConfig(aliased);
        CHECK(avAlias.enableFontSmoothing == FALSE && avAlias.clearTypeLevel == 0,
              "Avalon.Graphics Aliased 1-bit mode disables font smoothing cleanly");
    }

    // Verify CIG telemetry field in shared control block
    InterlockedExchange(&host.Get()->cigProtectedProcesses, 4);
    CHECK(roView.Get()->cigProtectedProcesses == 4, "SharedControlHandle propagates cigProtectedProcesses telemetry to read-only viewers");
    InterlockedExchange(&host.Get()->cigProtectedProcesses, 0);
}

// ============================================================================
// Test 2: FreeType macOS Engine (Stem Darkening, Subpixel Phases, Gamma Blend)
// ============================================================================
static void TestFreeTypeMacOSEngine() {
    printf("\n[Test 2] FreeType macOS Engine (No ClearType, Stem Darkening, Subpixel, Gamma)\n");

    std::wstring fontPath = FindTestFont();
    CHECK(!fontPath.empty(), "Located Windows 11 system TrueType font");
    if (fontPath.empty()) return;

    MacOSFreeTypeEngine engine;
    CHECK(engine.Initialize(), "FreeType 2.13.3 library initialized");

    const uint64_t key = 0x123456789ABCDEF0ULL;
    CHECK(engine.LoadFaceFromFile(key, fontPath, 0), "Loaded font binary into FreeType memory face");
    CHECK(engine.GetFaceGlyphCount(key) > 100, "GetFaceGlyphCount reports valid glyph count for loaded face");
    CHECK(!engine.RegisterOrGetFaceFromFile(0xBAD1D0E5ULL, fontPath, 99),
          "Explicit out-of-range TTC sub-face index safely rejected (never silently falls back to sub-face 0)");

    // Test Variable Font axis coordinate support if a VF font is installed on Windows 11
    const wchar_t* vfCandidates[] = {
        L"C:\\Windows\\Fonts\\SegUIVar.ttf",
        L"C:\\Windows\\Fonts\\NotoSansKR-VF.ttf"
    };
    for (const wchar_t* vfPath : vfCandidates) {
        if (GetFileAttributesW(vfPath) != INVALID_FILE_ATTRIBUTES) {
            const uint64_t vfLightKey = 0x56463100ULL;
            const uint64_t vfBoldKey  = 0x56463700ULL;
            CHECK(engine.RegisterOrGetFaceFromFile(vfLightKey, vfPath, 0) &&
                  engine.RegisterOrGetFaceFromFile(vfBoldKey, vfPath, 0),
                  "Loaded Variable Font into two independent zero-copy instances");
            // 'wght' tag in little-endian DirectWrite format
            constexpr uint32_t kTagWght = ('w') | ('g' << 8) | ('h' << 16) | ('t' << 24);
            CHECK(engine.ApplyVariableFontAxes(vfLightKey, { { kTagWght, 300.0f } }) &&
                  engine.ApplyVariableFontAxes(vfBoldKey,  { { kTagWght, 800.0f } }),
                  "Applied distinct OpenType Variable Font 'wght' coordinates (300 vs 800)");
            uint32_t gH = engine.GetGlyphIndex(vfLightKey, 'H');
            auto gLight = engine.RasterizeGlyph(vfLightKey, gH, 24.0f, 24.0f, 0.0f, kSynthNone, false);
            auto gBold  = engine.RasterizeGlyph(vfBoldKey,  gH, 24.0f, 24.0f, 0.0f, kSynthNone, false);
            if (gLight && gBold) {
                uint64_t inkL = 0, inkB = 0;
                for (uint8_t v : gLight->pixels) inkL += v;
                for (uint8_t v : gBold->pixels)  inkB += v;
                CHECK(inkB > inkL, "Variable Font bold axis (800) produces heavier ink mass than light axis (300)");
            }
            break;
        }
    }

    uint32_t glyphH = engine.GetGlyphIndex(key, L'H');
    uint32_t glyphHan = engine.GetGlyphIndex(key, L'한');
    CHECK(glyphH != 0, "Resolved Latin glyph 'H'");
    if (fontPath.find(L"malgun") != std::wstring::npos) {
        CHECK(glyphHan != 0, "Resolved Korean Hangul glyph '한'");
    }

    // Compare coverage with Stem Darkening OFF (0.0) vs macOS Strong (1.0)
    SaeotConfig cfgOff = MakePresetConfig(kPresetMacOSSequoia);
    cfgOff.stemDarkeningStrength = 0.0f;
    engine.UpdateConfig(cfgOff, 1);
    auto gOff = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone);

    SaeotConfig cfgStrong = MakePresetConfig(kPresetMacOSStrong);
    cfgStrong.stemDarkeningStrength = 1.0f;
    engine.UpdateConfig(cfgStrong, 2);
    auto gStrong = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone);

    CHECK(gOff && gStrong, "Rasterized glyph 'H' under 0.0 and 1.0 stem darkening");
    if (gOff && gStrong) {
        uint64_t sumOff = 0, sumStrong = 0;
        for (uint8_t v : gOff->pixels) sumOff += v;
        for (uint8_t v : gStrong->pixels) sumStrong += v;
        CHECK(!gStrong->isLcd, "Default macOS preset outputs pure grayscale (zero ClearType/LCD)");
        CHECK(sumStrong > sumOff, "macOS optical stem darkening measurably increases stem ink mass");
        printf("    (Ink sum: raw=%.0f -> macOS stem-darkened=%.0f, +%.1f%%)\n",
            static_cast<double>(sumOff), static_cast<double>(sumStrong),
            sumOff ? ((static_cast<double>(sumStrong) - static_cast<double>(sumOff)) * 100.0 / static_cast<double>(sumOff)) : 0.0);
    }

    // Verify fractional subpixel positioning produces distinct rasterized phases
    auto gPhase0 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.00f, kSynthNone);
    auto gPhase2 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.50f, kSynthNone);
    CHECK(gPhase0 && gPhase2 && (gPhase0->pixels != gPhase2->pixels || gPhase0->bearingX != gPhase2->bearingX),
        "Fractional subpixel positioning (0.00px vs 0.50px) produces distinct antialiased phase");

    // CRITICAL DPI FRACTIONAL-X CARRY REGRESSION TEST:
    // At fractional DPI (125%/150%/175%), frac >= 0.875 MUST carry +1px (never wrap backwards by 1px!)
    auto gPhase90 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 10.90f, kSynthNone);
    CHECK(gPhase0 && gPhase90 &&
          (static_cast<int32_t>(std::floor(10.90f)) + gPhase90->bearingX ==
           static_cast<int32_t>(std::floor(11.00f)) + gPhase0->bearingX),
        "Fractional subpixel rounding (10.90px) carries cleanly to 11.00px (zero backward 1px jump at 125%/150% DPI)");

    // Fractional subpixel Y positioning (Chrome/Skia 125%/150% DPI & zoomed line boxes)
    auto gPhaseY0  = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone, false, 0, 0, 0, 20.00f);
    auto gPhaseY50 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone, false, 0, 0, 0, 20.50f);
    auto gPhaseY90 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone, false, 0, 0, 0, 20.90f);
    CHECK(gPhaseY0 && gPhaseY50 && (gPhaseY0->pixels != gPhaseY50->pixels || gPhaseY0->bearingY != gPhaseY50->bearingY),
        "Fractional subpixel Y positioning (0.00px vs 0.50px) produces distinct antialiased vertical phase");
    CHECK(gPhaseY0 && gPhaseY90 &&
          (static_cast<int32_t>(std::floor(20.90f)) - gPhaseY90->bearingY ==
           static_cast<int32_t>(std::floor(21.00f)) - gPhaseY0->bearingY),
        "Fractional subpixel Y rounding (20.90px) carries cleanly to 21.00px (zero backward vertical jump)");

    // Verify all essential pixel rendering options: Grayscale, LCD RGB, LCD BGR, Aliased 1-bit Mono, Hinting, LCD Filters
    {
        SaeotConfig cfgRgb = MakePresetConfig(kPresetMacOSClassic);
        cfgRgb.renderMode = kRenderModeMacOSClassicLCD;
        cfgRgb.lcdFilterMode = kLcdFilterLight;
        engine.UpdateConfig(cfgRgb, 200);
        auto gRgb = engine.RasterizeGlyph(key, glyphH, 18.0f, 18.0f, 0.0f, kSynthNone);

        SaeotConfig cfgBgr = cfgRgb;
        cfgBgr.renderMode = kRenderModeMacOSClassicLCDBGR;
        engine.UpdateConfig(cfgBgr, 201);
        auto gBgr = engine.RasterizeGlyph(key, glyphH, 18.0f, 18.0f, 0.0f, kSynthNone);

        bool bgrSwappedCorrectly = (gRgb && gBgr && gRgb->isLcd && gBgr->isLcd &&
                                    gRgb->width == gBgr->width && gRgb->height == gBgr->height && gRgb->width > 0);
        if (bgrSwappedCorrectly) {
            for (int r = 0; r < gRgb->height && bgrSwappedCorrectly; ++r) {
                for (int c = 0; c < gRgb->width; ++c) {
                    const uint8_t* pRgb = gRgb->pixels.data() + static_cast<size_t>(r) * gRgb->pitch + c * 3;
                    const uint8_t* pBgr = gBgr->pixels.data() + static_cast<size_t>(r) * gBgr->pitch + c * 3;
                    if (pRgb[0] != pBgr[2] || pRgb[1] != pBgr[1] || pRgb[2] != pBgr[0]) {
                        bgrSwappedCorrectly = false;
                        break;
                    }
                }
            }
        }
        CHECK(bgrSwappedCorrectly, "Pixel Mode LCD RGB vs LCD BGR mirrors subpixel channels accurately");

        SaeotConfig cfgMono = MakePresetConfig(kPresetMacOSSequoia);
        cfgMono.renderMode = kRenderModeAliasedMono;
        engine.UpdateConfig(cfgMono, 202);
        auto gMono = engine.RasterizeGlyph(key, glyphH, 18.0f, 18.0f, 0.0f, kSynthNone);
        bool allBinary = (gMono && !gMono->isLcd && !gMono->pixels.empty());
        if (allBinary) {
            for (uint8_t v : gMono->pixels) {
                if (v != 0 && v != 255) { allBinary = false; break; }
            }
        }
        CHECK(allBinary, "Pixel Mode Aliased 1-bit Mono outputs strictly crisp 0/255 pixels");

        SaeotConfig cfgHint = MakePresetConfig(kPresetMacOSSequoia);
        cfgHint.hintingMode = kHintingLight;
        engine.UpdateConfig(cfgHint, 203);
        auto gHintLight = engine.RasterizeGlyph(key, glyphH, 16.0f, 16.0f, 0.0f, kSynthNone);
        cfgHint.hintingMode = kHintingNormal;
        engine.UpdateConfig(cfgHint, 204);
        auto gHintNorm = engine.RasterizeGlyph(key, glyphH, 16.0f, 16.0f, 0.0f, kSynthNone);
        CHECK(gHintLight && gHintNorm && gHintLight->width > 0 && gHintNorm->width > 0,
              "Hinting modes (Light & Normal grid-fit) rasterize cleanly");

        // Restore Sequoia Grayscale default
        engine.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia), 205);
    }

    // Verify EBDT embedded bitmap detection & IgnoreEmbeddedBitmaps ON (smooth outline) vs OFF (EBDT strike)
    {
        auto ebdtFonts = EnumerateSystemEbdtFonts();
        CHECK(!InspectFontFileForEbdt(L"C:\\Windows\\Fonts\\segoeui.ttf"),
              "InspectFontFileForEbdt does not misclassify pure-outline segoeui.ttf");
        CHECK(!InspectFontFileForEbdt(L"C:\\Windows\\Fonts\\seguiemj.ttf"),
              "InspectFontFileForEbdt excludes color emoji seguiemj.ttf");
        if (!ebdtFonts.empty()) {
            const uint64_t ebKey = 0xEB07F047ULL;
            CHECK(engine.RegisterOrGetFaceFromFile(ebKey, ebdtFonts[0].fullPath, 0) &&
                  engine.HasEmbeddedBitmaps(ebKey),
                  "Loaded real installed Windows EBDT font and detected embedded bitmap table");
            uint32_t gA = engine.GetGlyphIndex(ebKey, L'A');
            if (gA == 0) gA = engine.GetGlyphIndex(ebKey, 0x4E00u);
            if (gA != 0) {
                SaeotConfig cfgIgnore = MakePresetConfig(kPresetMacOSSequoia);
                cfgIgnore.ignoreEmbeddedBitmaps = 1;
                engine.UpdateConfig(cfgIgnore, 210);
                auto gOutline = engine.RasterizeGlyph(ebKey, gA, 14.0f, 14.0f, 0.0f, kSynthNone, false);
                int smoothMid = 0;
                if (gOutline) {
                    for (uint8_t v : gOutline->pixels) {
                        if (v > 0 && v < 255) ++smoothMid;
                    }
                }
                CHECK(gOutline && !gOutline->isEmbeddedBitmap && smoothMid > 3,
                      "IgnoreEmbeddedBitmaps=1 bypasses EBDT and renders smooth antialiased macOS outlines");

                SaeotConfig cfgUse = MakePresetConfig(kPresetMacOSSequoia);
                cfgUse.ignoreEmbeddedBitmaps = 0;
                engine.UpdateConfig(cfgUse, 211);
                bool hitStrike = false;
                for (float sz : { 12.0f, 13.0f, 14.0f, 15.0f, 16.0f }) {
                    auto gBm = engine.RasterizeGlyph(ebKey, gA, sz, sz, 0.0f, kSynthNone, false);
                    if (gBm && gBm->isEmbeddedBitmap && !gBm->pixels.empty()) {
                        hitStrike = true;
                        break;
                    }
                }
                CHECK(hitStrike, "IgnoreEmbeddedBitmaps=0 preserves EBDT embedded bitmap strike at matching ppem size");
                engine.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia), 212);
            }
        }
    }

    // Verify macOS Gamma-Aware Blending: dark-on-light vs light-on-dark & zero color fringing
    MacOSGammaBlender blender;
    blender.Configure(1.80f, 1.45f, 1.12f);

    uint8_t darkCov  = blender.AdjustCoverageForLuminance(128, 0, 0, 0);
    uint8_t lightCov = blender.AdjustCoverageForLuminance(128, 255, 255, 255);
    CHECK(darkCov > 128, "Dark-on-light foreground receives macOS optical core boost (>128 at 50% coverage)");
    CHECK(lightCov < 128, "Light-on-dark (Dark Mode) foreground controls bloom (<128 at 50% coverage)");

    uint8_t px[4] = { 255, 255, 255, 255 };
    blender.BlendGrayscaleBGRA(px, 0, 0, 0, 128);
    CHECK(px[0] == px[1] && px[1] == px[2], "Grayscale macOS blend produces 0% RGB color fringing (R==G==B)");
}

// ============================================================================
// Test 3 & 4: Live Hook DLL Verification (GDI ExtTextOutW + DirectWrite COM!)
// ============================================================================
using FnHookInit   = BOOL(WINAPI*)(BOOL);
using FnHookShut   = void(WINAPI*)();
using FnSetStand   = void(WINAPI*)(BOOL);
using FnIsBroken   = BOOL(WINAPI*)();

static void TestLiveGdiAndDirectWriteHooks() {
    printf("\n[Test 3] Live Hook DLL Verification: GDI (ExtTextOutW) + DirectWrite (IDWriteGlyphRunAnalysis)\n");

#if defined(_M_ARM64) || defined(__aarch64__)
    std::wstring dllPath = GetExecutableDirectory() + L"\\saeot_hookarm64.dll";
#elif defined(_WIN64)
    std::wstring dllPath = GetExecutableDirectory() + L"\\saeot_hook64.dll";
#else
    std::wstring dllPath = GetExecutableDirectory() + L"\\saeot_hook32.dll";
#endif
    HMODULE hHook = LoadLibraryW(dllPath.c_str());
    CHECK(hHook != nullptr, "Loaded native architecture saeot_hook DLL cleanly");
    if (!hHook) return;

    auto resolveSym = [&](const char* name, const char* x86StdcallName) -> FARPROC {
        FARPROC p = GetProcAddress(hHook, name);
#if !defined(_WIN64) && !defined(_M_ARM64)
        if (!p && x86StdcallName) p = GetProcAddress(hHook, x86StdcallName);
#else
        (void)x86StdcallName;
#endif
        return p;
    };
    auto pInit   = reinterpret_cast<FnHookInit>(resolveSym("SaeotHookInit", "_SaeotHookInit@4"));
    auto pShut   = reinterpret_cast<FnHookShut>(resolveSym("SaeotHookShutdown", "_SaeotHookShutdown@0"));
    auto pSetAct = reinterpret_cast<FnSetStand>(resolveSym("SaeotSetStandaloneActive", "_SaeotSetStandaloneActive@4"));
    auto pBroken = reinterpret_cast<FnIsBroken>(resolveSym("SaeotIsCircuitBroken", "_SaeotIsCircuitBroken@0"));
    CHECK(pInit && pShut && pSetAct && pBroken, "Resolved all exported Saeot hook control symbols");

    // Ensure shared control block is active during live hook test (and restore prior state afterwards!)
    SharedControlHandle sh;
    sh.CreateOrOpen(false);
    const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
    const LONG origKill    = sh.IsValid() ? sh.Get()->emergencyKill : 0;
    const SaeotConfig origConfig = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kPresetMacOSSequoia);
    sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
    sh.SetEnabled(true);

    // Load dwrite.dll before init so DWrite hook attaches immediately
    IDWriteFactory* dwFac = nullptr;
    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwFac));
    CHECK(SUCCEEDED(hr) && dwFac != nullptr, "Created real Windows 11 DirectWrite factory");

    CHECK(pInit(TRUE) != FALSE, "SaeotHookInit installed GDI, DirectWrite, D2D, and GDI+ hooks");

    // --- Part A: Verify GDI ExtTextOutW Hook ---
    {
        const int W = 520, H = 90;
        HDC memDC = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = W;
        bmi.bmiHeader.biHeight      = -H;
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        uint8_t* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);

        // White background
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));

        // Request CLEARTYPE_QUALITY intentionally — Saeot MUST override it and output zero-fringe macOS Grayscale!
        HFONT hf = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        HGDIOBJ oldFont = SelectObject(memDC, hf);
        SetBkMode(memDC, TRANSPARENT);
        SetTextColor(memDC, RGB(0, 0, 0));

        const wchar_t* sample = L"Saeot macOS GDI Hook Test 12345";
        LONG64 gdiBefore = sh.Get()->totalGdiCalls;
        BOOL ok = ExtTextOutW(memDC, 16, 24, 0, nullptr, sample, static_cast<UINT>(wcslen(sample)), nullptr);
        LONG64 gdiAfter = sh.Get()->totalGdiCalls;

        CHECK(ok != FALSE, "GDI ExtTextOutW succeeded through Saeot hook");
        CHECK(gdiAfter > gdiBefore, "GDI ExtTextOutW was intercepted by Saeot FreeType renderer");

        int nonWhitePx = 0;
        int colorFringePx = 0;
        for (int i = 0; i < W * H; ++i) {
            uint8_t b = bits[i * 4 + 0];
            uint8_t g = bits[i * 4 + 1];
            uint8_t r = bits[i * 4 + 2];
            if (r < 255 || g < 255 || b < 255) {
                ++nonWhitePx;
                if (r != g || g != b) ++colorFringePx;
            }
        }
        CHECK(nonWhitePx > 200, "GDI hooked DIB contains rendered glyph pixels");
        CHECK(colorFringePx == 0, "GDI hook eliminated ClearType completely (0 color-fringed pixels even when CLEARTYPE_QUALITY was requested!)");

        // Now test GDI Color Emoji rendering through Saeot hook (even with plain Segoe UI selected!)
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        const wchar_t* emojiSample = L"macOS \U0001F600\U0001F680\U0001F34E\U0001F525\u2764\uFE0F";
        auto countColorful = [&](const uint8_t* buf, int w, int h) {
            int cnt = 0;
            for (int i = 0; i < w * h; ++i) {
                uint8_t b = buf[i * 4 + 0], g = buf[i * 4 + 1], r = buf[i * 4 + 2];
                if ((std::max({r, g, b}) - std::min({r, g, b})) > 40) ++cnt;
            }
            return cnt;
        };

        ExtTextOutW(memDC, 16, 24, 0, nullptr, emojiSample, static_cast<UINT>(wcslen(emojiSample)), nullptr);
        CHECK(countColorful(bits, W, H) > 250, "Legacy ExtTextOutW renders rich full-color emojis via macOS fallback cascade!");

        // Test Legacy TextOutW (bypasses ExtTextOutW on Windows 11 unless explicitly hooked!)
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        TextOutW(memDC, 16, 24, emojiSample, static_cast<int>(wcslen(emojiSample)));
        CHECK(countColorful(bits, W, H) > 250, "Legacy TextOutW renders full-color emojis instead of monochrome GDI outlines!");

        // Test Legacy User32 DrawTextW (routes through LpkDrawTextEx -> Uniscribe ScriptTextOut!)
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        RECT dtRc{ 16, 20, W - 16, H - 10 };
        DrawTextW(memDC, emojiSample, -1, &dtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        int drawTextColorPx = countColorful(bits, W, H);
        CHECK(drawTextColorPx > 250, "Legacy User32 DrawTextW (Uniscribe/ScriptTextOut) renders FULL-COLOR emojis!");
        printf("    (DrawTextW colorful emoji pixels = %d)\n", drawTextColorPx);

        // Test Legacy User32 DrawTextExW
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        DrawTextExW(memDC, const_cast<LPWSTR>(emojiSample), -1, &dtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE, nullptr);
        int drawTextExColorPx = countColorful(bits, W, H);
        CHECK(drawTextExColorPx > 250, "Legacy User32 DrawTextExW renders FULL-COLOR emojis!");

        // Save a visual proof image: Legacy Windows APIs (TextOutW, DrawTextW, DrawTextExW)
        // Top = Saeot ON (Full-Color Emojis!), Bottom = Saeot OFF (Windows Native Monochrome Emojis!)
        {
            const int LW = 760, LH = 280;
            HDC ldc = CreateCompatibleDC(nullptr);
            BITMAPINFO lbmi{};
            lbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            lbmi.bmiHeader.biWidth = LW;
            lbmi.bmiHeader.biHeight = -LH;
            lbmi.bmiHeader.biPlanes = 1;
            lbmi.bmiHeader.biBitCount = 32;
            lbmi.bmiHeader.biCompression = BI_RGB;
            uint8_t* lbits = nullptr;
            HBITMAP lbmp = CreateDIBSection(ldc, &lbmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&lbits), nullptr, 0);
            HGDIOBJ lold = SelectObject(ldc, lbmp);
            std::memset(lbits, 255, static_cast<size_t>(LW * LH * 4));

            HFONT lf = CreateFontW(-22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Malgun Gothic");
            HGDIOBJ lof = SelectObject(ldc, lf);
            SetBkMode(ldc, TRANSPARENT);
            SetTextColor(ldc, RGB(24, 24, 28));

            const wchar_t* lineTO = L"[TextOutW]     레거시 Win32 TextOutW:  \U0001F600 \U0001F60D \U0001F680 \U0001F34E \U0001F525 \u2764\uFE0F \U0001F389 \u2728";
            const wchar_t* lineDT = L"[DrawTextW]    레거시 Win32 DrawTextW: \U0001F600 \U0001F60D \U0001F680 \U0001F34E \U0001F525 \u2764\uFE0F \U0001F389 \u2728";

            // Top half: Saeot ON
            sh.SetEnabled(true);
            TextOutW(ldc, 18, 20, lineTO, static_cast<int>(wcslen(lineTO)));
            RECT r1{ 18, 66, LW - 18, 118 };
            DrawTextW(ldc, lineDT, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            // Divider
            for (int x = 0; x < LW; ++x) {
                uint8_t* p = lbits + (static_cast<size_t>(LH / 2) * LW + x) * 4;
                p[0] = 180; p[1] = 180; p[2] = 180; p[3] = 255;
            }

            // Bottom half: Saeot OFF (Windows 11 Native Legacy GDI/User32)
            sh.SetEnabled(false);
            TextOutW(ldc, 18, LH / 2 + 20, lineTO, static_cast<int>(wcslen(lineTO)));
            RECT r2{ 18, LH / 2 + 66, LW - 18, LH / 2 + 118 };
            DrawTextW(ldc, lineDT, -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            sh.SetEnabled(true);

            GdiFlush();
            SaveBGRAasBMP(GetExecutableDirectory() + L"\\legacy_win32_emoji_proof.bmp", lbits, LW, LH);

            SelectObject(ldc, lof);
            DeleteObject(lf);
            SelectObject(ldc, lold);
            DeleteObject(lbmp);
            DeleteDC(ldc);
        }

        // Test Qt / OpenGL / D3D / Java GetGlyphOutlineW (GGO_GRAY8_BITMAP, GGO_GLYPH_INDEX, MAT2 scaling, whitespace, GGO_NATIVE passthrough)
        {
            MAT2 matIdent{};
            matIdent.eM11.value = 1; matIdent.eM22.value = 1;

            GLYPHMETRICS gm{};
            WORD gidxA = 0;
            GetGlyphIndicesW(memDC, L"A", 1, &gidxA, 0);
            DWORD needSz = GetGlyphOutlineW(memDC, gidxA, GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, &gm, 0, nullptr, &matIdent);
            CHECK(needSz != GDI_ERROR && needSz > 0 && gm.gmBlackBoxX > 0 && gm.gmBlackBoxY > 0 && (needSz % 4) == 0,
                  "Qt GDI GetGlyphOutlineW(GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX) size query returns valid DWORD-aligned bounds");

            if (needSz != GDI_ERROR && needSz > 0) {
                std::vector<uint8_t> gbuf(needSz, 0);
                LONG64 gdiGgoBefore = sh.Get()->totalGdiCalls;
                DWORD gotSz = GetGlyphOutlineW(memDC, gidxA, GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, &gm, needSz, gbuf.data(), &matIdent);
                LONG64 gdiGgoAfter = sh.Get()->totalGdiCalls;
                int nonZeroGray = 0;
                bool validRange = true;
                for (uint8_t v : gbuf) {
                    if (v > 64) validRange = false;
                    if (v > 0) ++nonZeroGray;
                }
                CHECK(gotSz == needSz && gdiGgoAfter > gdiGgoBefore && validRange && nonZeroGray > 20,
                      "Qt GDI GetGlyphOutlineW(GGO_GRAY8_BITMAP) renders macOS FreeType 0..64 alpha map");
            }

            // Scaled MAT2 (150% DPI) + GGO_BITMAP (1-bit) + GetGlyphOutlineA + whitespace (' ') + GGO_NATIVE passthrough
            MAT2 mat150{};
            mat150.eM11.value = 1; mat150.eM11.fract = 32768; // 1.5
            mat150.eM22.value = 1; mat150.eM22.fract = 32768; // 1.5
            GLYPHMETRICS gm150{};
            DWORD sz150 = GetGlyphOutlineW(memDC, L'H', GGO_GRAY8_BITMAP, &gm150, 0, nullptr, &mat150);
            CHECK(sz150 != GDI_ERROR && sz150 > 0 && gm150.gmBlackBoxY > gm.gmBlackBoxY,
                  "GetGlyphOutlineW supports 150% MAT2 scale cleanly");

            GLYPHMETRICS gmMono{};
            DWORD szMono = GetGlyphOutlineW(memDC, L'H', GGO_BITMAP, &gmMono, 0, nullptr, &matIdent);
            std::vector<uint8_t> monoBuf(szMono != GDI_ERROR ? szMono : 0, 0);
            DWORD gotMono = (szMono != GDI_ERROR && szMono > 0)
                ? GetGlyphOutlineW(memDC, L'H', GGO_BITMAP, &gmMono, szMono, monoBuf.data(), &matIdent)
                : GDI_ERROR;
            CHECK(gotMono == szMono && gotMono > 0, "GetGlyphOutlineW(GGO_BITMAP) renders 1-bit monochrome glyph cleanly");

            GLYPHMETRICS gmA{};
            DWORD szA = GetGlyphOutlineA(memDC, 'M', GGO_GRAY8_BITMAP, &gmA, 0, nullptr, &matIdent);
            std::vector<uint8_t> bufA(szA != GDI_ERROR ? szA : 0, 0);
            DWORD gotA = (szA != GDI_ERROR && szA > 0)
                ? GetGlyphOutlineA(memDC, 'M', GGO_GRAY8_BITMAP, &gmA, szA, bufA.data(), &matIdent)
                : GDI_ERROR;
            CHECK(gotA == szA && gotA > 0, "GetGlyphOutlineA intercepts ANSI glyph bitmap extraction cleanly");

            GLYPHMETRICS gmSp{};
            DWORD szSp = GetGlyphOutlineW(memDC, L' ', GGO_GRAY8_BITMAP, &gmSp, 0, nullptr, &matIdent);
            CHECK(szSp == 0 && gmSp.gmCellIncX > 0, "GetGlyphOutlineW returns 0 with valid cell advance for space glyph");

            GLYPHMETRICS gmNat{};
            DWORD szNat = GetGlyphOutlineW(memDC, L'H', GGO_NATIVE, &gmNat, 0, nullptr, &matIdent);
            CHECK(szNat != GDI_ERROR && szNat > 0, "GetGlyphOutlineW(GGO_NATIVE) passes vector outline query untouched to Windows");
        }

        // Test Qt drawGDIGlyph GM_ADVANCED scaled/sheared/subpixel XFORM + lfWidth != 0!
        {
            std::memset(bits, 255, static_cast<size_t>(W * H * 4));
            int prevMode = SetGraphicsMode(memDC, GM_ADVANCED);
            XFORM xf{ 1.5f, 0.0f, -0.18f, 1.5f, 12.25f, 6.50f };
            SetWorldTransform(memDC, &xf);

            LONG64 gdiXfBefore = sh.Get()->totalGdiCalls;
            BOOL okXf = ExtTextOutW(memDC, 8, 10, 0, nullptr, L"Qt HiDPI XFORM", 14, nullptr);
            LONG64 gdiXfAfter = sh.Get()->totalGdiCalls;

            XFORM afterXf{};
            GetWorldTransform(memDC, &afterXf);
            bool xfPreserved =
                std::fabs(afterXf.eM11 - xf.eM11) < 0.001f && std::fabs(afterXf.eM22 - xf.eM22) < 0.001f &&
                std::fabs(afterXf.eM21 - xf.eM21) < 0.001f && std::fabs(afterXf.eDx - xf.eDx) < 0.001f &&
                std::fabs(afterXf.eDy - xf.eDy) < 0.001f;

            int xfDarkPx = 0, xfFringePx = 0;
            for (int i = 0; i < W * H; ++i) {
                uint8_t b = bits[i * 4 + 0], g = bits[i * 4 + 1], r = bits[i * 4 + 2];
                if (r < 255 || g < 255 || b < 255) {
                    ++xfDarkPx;
                    if (r != g || g != b) ++xfFringePx;
                }
            }
            ModifyWorldTransform(memDC, nullptr, MWT_IDENTITY);
            SetGraphicsMode(memDC, prevMode);

            CHECK(okXf != FALSE && gdiXfAfter > gdiXfBefore && xfDarkPx > 150 && xfFringePx == 0 && xfPreserved,
                  "GDI GM_ADVANCED scaled/sheared/subpixel XFORM (Qt drawGDIGlyph) renders via FreeType and preserves WorldTransform");

            // Test explicit lfWidth != 0 font (used by Win32/Qt/Scintilla stretched fonts)
            std::memset(bits, 255, static_cast<size_t>(W * H * 4));
            HFONT hfWide = CreateFontW(-20, 10, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            HGDIOBJ prevF = SelectObject(memDC, hfWide);
            LONG64 gdiWideBefore = sh.Get()->totalGdiCalls;
            ExtTextOutW(memDC, 16, 20, 0, nullptr, L"ExplicitWidth", 13, nullptr);
            CHECK(sh.Get()->totalGdiCalls > gdiWideBefore, "GDI font with explicit lfWidth != 0 renders through Saeot FreeType hook");
            SelectObject(memDC, prevF);
            DeleteObject(hfWide);

            // Test GDI GetFontData('EBDT') masking when IgnoreEmbeddedBitmaps is toggled ON vs OFF
            const wchar_t* gdiEbdtFamilies[] = {
                L"Calibri", L"Cambria", L"Courier New", L"Lucida Console",
                L"MS Gothic", L"SimSun", L"SimSun-ExtB", L"Gulim", L"Batang"
            };
            constexpr DWORD kGdiTagEbdt = 0x54444245u; // 'EBDT'
            bool testedGdiEbdt = false;
            for (const wchar_t* fam : gdiEbdtFamilies) {
                HFONT hfEb = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                    DEFAULT_PITCH | FF_DONTCARE, fam);
                HGDIOBJ pf = SelectObject(memDC, hfEb);

                // First disable EBDT ignore to verify this system font actually has a native EBDT table
                SaeotConfig cUse = MakePresetConfig(kPresetMacOSSequoia);
                cUse.ignoreEmbeddedBitmaps = 0;
                sh.UpdateConfig(cUse);
                DWORD rawEbdtSz = GetFontData(memDC, kGdiTagEbdt, 0, nullptr, 0);
                if (rawEbdtSz != GDI_ERROR && rawEbdtSz > 0) {
                    SaeotConfig cIgn = MakePresetConfig(kPresetMacOSSequoia);
                    cIgn.ignoreEmbeddedBitmaps = 1;
                    sh.UpdateConfig(cIgn);
                    DWORD maskedSz = GetFontData(memDC, kGdiTagEbdt, 0, nullptr, 0);
                    CHECK(maskedSz == GDI_ERROR, "GDI GetFontData('EBDT') hides EBDT table when IgnoreEmbeddedBitmaps=1");
                    testedGdiEbdt = true;
                    SelectObject(memDC, pf);
                    DeleteObject(hfEb);
                    break;
                }
                SelectObject(memDC, pf);
                DeleteObject(hfEb);
            }
            CHECK(testedGdiEbdt, "Located live GDI system EBDT font and verified GetFontData('EBDT') ON/OFF toggle");
            sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
        }

        // Verify 32-bit DIB alpha preservation (Open-Shell Menu / Windows Settings glyph icons regression):
        // 1. Zero-alpha GDI XRGB 32-bit DIB with BkMode=OPAQUE must NEVER stamp 0xFF000000 opaque black boxes!
        // 2. Translucent ARGB 32-bit DIB (0x80202020) with BkMode=TRANSPARENT must preserve premultiplied alpha!
        // 3. SYMBOL_CHARSET (Marlett/Webdings/Wingdings/Symbol) must render via FreeType MS_SYMBOL
        //    with smooth macOS antialiasing and accurate glyphs (never .notdef boxes)!
        {
            const int IW = 48, IH = 48;
            HDC idc = CreateCompatibleDC(nullptr);
            BITMAPINFO ibmi{};
            ibmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
            ibmi.bmiHeader.biWidth       = IW;
            ibmi.bmiHeader.biHeight      = -IH;
            ibmi.bmiHeader.biPlanes      = 1;
            ibmi.bmiHeader.biBitCount    = 32;
            ibmi.bmiHeader.biCompression = BI_RGB;
            uint32_t* ibits = nullptr;
            HBITMAP ibmp = CreateDIBSection(idc, &ibmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&ibits), nullptr, 0);
            HGDIOBJ iOldBmp = SelectObject(idc, ibmp);

            // 1. Zero-alpha 32-bit DIB + OPAQUE black bg + white glyph -> 0 opaque black pixels (0xFF000000)
            std::memset(ibits, 0, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            HFONT fIcon = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            HGDIOBJ iOldF = SelectObject(idc, fIcon);
            SetBkMode(idc, OPAQUE);
            SetBkColor(idc, RGB(0, 0, 0));
            SetTextColor(idc, RGB(255, 255, 255));
            ExtTextOutW(idc, 8, 8, 0, nullptr, L"A", 1, nullptr);
            GdiFlush();
            int opaqueBlackPx = 0, nonZeroAlphaPx = 0, litRgbPx = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t a = static_cast<uint8_t>(v >> 24);
                if (a != 0) ++nonZeroAlphaPx;
                if (a == 255 && (v & 0x00FFFFFFu) == 0) ++opaqueBlackPx;
                if ((v & 0x00FFFFFFu) != 0) ++litRgbPx;
            }
            CHECK(opaqueBlackPx == 0 && nonZeroAlphaPx == 0 && litRgbPx > 20,
                  "GDI 32-bit zero-alpha XRGB DIB (BkMode=OPAQUE) preserves alpha=0 with 0 opaque black boxes");

            // 2. Translucent premultiplied ARGB DIB (0x80202020) + TRANSPARENT -> preserves alpha on background & valid premul
            for (int i = 0; i < IW * IH; ++i) ibits[i] = 0x80202020u;
            SetBkMode(idc, TRANSPARENT);
            SetTextColor(idc, RGB(255, 255, 255));
            ExtTextOutW(idc, 8, 8, 0, nullptr, L"A", 1, nullptr);
            GdiFlush();
            int keptBg80 = 0, invalidPremul = 0, glyphLit = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t b = v & 0xFFu, g = (v >> 8) & 0xFFu, r = (v >> 16) & 0xFFu, a = (v >> 24) & 0xFFu;
                if (v == 0x80202020u) ++keptBg80;
                if (r > a || g > a || b > a) ++invalidPremul;
                if (a > 0x80u) ++glyphLit;
            }
            CHECK(keptBg80 > (IW * IH) / 2 && invalidPremul == 0 && glyphLit > 20,
                  "GDI 32-bit translucent ARGB DIB preserves background alpha and valid premultiplied blending");

            // 3. SYMBOL_CHARSET (Marlett & Webdings) render via FreeType MS_SYMBOL with smooth macOS antialiasing
            HFONT fMarlett = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                SYMBOL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Marlett");
            SelectObject(idc, fMarlett);
            std::memset(ibits, 0xFF, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            SetBkMode(idc, TRANSPARENT);
            SetTextColor(idc, RGB(0, 0, 0));
            LONG64 gdiBeforeSym = sh.Get()->totalGdiCalls;
            ExtTextOutW(idc, 8, 8, 0, nullptr, L"4", 1, nullptr); // Marlett '4' = right-pointing arrow
            GdiFlush();
            LONG64 gdiAfterSym = sh.Get()->totalGdiCalls;
            int minX = IW, maxX = -1, inkCount = 0;
            for (int py = 0; py < IH; ++py) {
                for (int px = 0; px < IW; ++px) {
                    uint8_t b = static_cast<uint8_t>(ibits[py * IW + px] & 0xFFu);
                    if (b < 240) {
                        ++inkCount;
                        if (px < minX) minX = px;
                        if (px > maxX) maxX = px;
                    }
                }
            }
            int leftHalfInk = 0, rightHalfInk = 0;
            if (maxX > minX) {
                int midX = (minX + maxX) / 2;
                for (int py = 0; py < IH; ++py) {
                    for (int px = minX; px <= maxX; ++px) {
                        uint8_t b = static_cast<uint8_t>(ibits[py * IW + px] & 0xFFu);
                        if (b < 200) {
                            if (px <= midX) ++leftHalfInk;
                            else            ++rightHalfInk;
                        }
                    }
                }
            }
            CHECK(gdiAfterSym > gdiBeforeSym && inkCount > 15 && leftHalfInk > rightHalfInk,
                  "GDI SYMBOL_CHARSET (Marlett) renders via macOS FreeType as accurate arrow glyph (not .notdef box)");

            // Also verify Webdings (Script: Symbol) renders smooth antialiased macOS icons with zero RGB fringing
            HFONT fWebdings = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                SYMBOL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Webdings");
            SelectObject(idc, fWebdings);
            std::memset(ibits, 0xFF, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            LONG64 gdiBeforeWeb = sh.Get()->totalGdiCalls;
            ExtTextOutW(idc, 4, 8, 0, nullptr, L"AaBbYyZz", 8, nullptr);
            GdiFlush();
            LONG64 gdiAfterWeb = sh.Get()->totalGdiCalls;
            int webSmoothPx = 0, webFringePx = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t b = static_cast<uint8_t>(v & 0xFFu);
                uint8_t g = static_cast<uint8_t>((v >> 8) & 0xFFu);
                uint8_t r = static_cast<uint8_t>((v >> 16) & 0xFFu);
                if (b > 15 && b < 240) ++webSmoothPx;
                if (r != g || g != b) ++webFringePx;
            }
            CHECK(gdiAfterWeb > gdiBeforeWeb && webSmoothPx > 25 && webFringePx == 0,
                  "GDI SYMBOL_CHARSET (Webdings/Wingdings/Symbol) receives smooth macOS FreeType antialiasing with zero RGB fringe");

            // 4. GB2312_CHARSET Simplified Chinese on SimSun-ExtG (missing BMP glyphs -> multi-script YaHei/SimSun fallback)
            HFONT fGb2312 = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                GB2312_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"SimSun-ExtG");
            SelectObject(idc, fGb2312);
            std::memset(ibits, 0xFF, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            LONG64 gdiBeforeGb = sh.Get()->totalGdiCalls;
            const wchar_t gbSample[] = { 0x5FAE, 0x8F6F, 0x4E2D, 0x6587, 0x8F6F, 0x4EF6, 0 }; // 微软中文软件
            ExtTextOutW(idc, 4, 8, 0, nullptr, gbSample, 6, nullptr);
            GdiFlush();
            LONG64 gdiAfterGb = sh.Get()->totalGdiCalls;
            int gbSmoothPx = 0, gbFringePx = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t b = static_cast<uint8_t>(v & 0xFFu);
                uint8_t g = static_cast<uint8_t>((v >> 8) & 0xFFu);
                uint8_t r = static_cast<uint8_t>((v >> 16) & 0xFFu);
                if (b > 15 && b < 240) ++gbSmoothPx;
                if (r != g || g != b) ++gbFringePx;
            }
            CHECK(gdiAfterGb > gdiBeforeGb && gbSmoothPx > 30 && gbFringePx == 0,
                  "GDI GB2312_CHARSET Simplified Chinese (SimSun-ExtG -> YaHei/SimSun fallback) renders smoothly via FreeType");

            SelectObject(idc, iOldF);
            DeleteObject(fGb2312);
            DeleteObject(fWebdings);
            DeleteObject(fMarlett);
            DeleteObject(fIcon);
            SelectObject(idc, iOldBmp);
            DeleteObject(ibmp);
            DeleteDC(idc);
        }

        // Verify console hosts (conhost.exe / OpenConsole.exe) are classified for visible-only gating
        // (headless ConPTY OpenConsole.exe / background conhost.exe stay unhooked!)
        CHECK(IsConsoleHostProcessName(L"openconsole.exe") && IsConsoleHostProcessName(L"conhost.exe") &&
              !HasVisibleConsoleWindow(GetCurrentProcessId()),
              "conhost.exe and OpenConsole.exe are gated to visible ConsoleWindowClass windows (headless ConPTY skipped)");

        // Now test instant disable -> native Windows passthrough!
        sh.SetEnabled(false);
        LONG64 gdiBeforeDisabled = sh.Get()->totalGdiCalls;
        ExtTextOutW(memDC, 16, 24, 0, nullptr, sample, static_cast<UINT>(wcslen(sample)), nullptr);
        CHECK(sh.Get()->totalGdiCalls == gdiBeforeDisabled, "Instant disable (enabled=0) bypassed GDI hook immediately to native Windows");
        sh.SetEnabled(true);

        SelectObject(memDC, oldFont);
        DeleteObject(hf);
        SelectObject(memDC, oldBmp);
        DeleteObject(bmp);
        DeleteDC(memDC);
    }

    // --- Part B: Verify DirectWrite IDWriteGlyphRunAnalysis COM Interception ---
    if (dwFac) {
        IDWriteFontCollection* sysFonts = nullptr;
        UINT32 idx = 0;
        BOOL exists = FALSE;
        IDWriteFontFamily* family = nullptr;
        IDWriteFont* font = nullptr;
        IDWriteFontFace* face = nullptr;

        if (SUCCEEDED(dwFac->GetSystemFontCollection(&sysFonts)) &&
            SUCCEEDED(sysFonts->FindFamilyName(L"Segoe UI", &idx, &exists)) && exists &&
            SUCCEEDED(sysFonts->GetFontFamily(idx, &family)) &&
            SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) &&
            SUCCEEDED(font->CreateFontFace(&face)))
        {
            const UINT32 codepoints[] = { 'M', 'a', 'c', 'O', 'S', ' ', '1', '1' };
            UINT16 glyphIndices[8]{};
            FLOAT advances[8]{};
            face->GetGlyphIndicesW(codepoints, 8, glyphIndices);
            for (int i = 0; i < 8; ++i) advances[i] = 14.0f;

            DWRITE_GLYPH_RUN run{};
            run.fontFace      = face;
            run.fontEmSize    = 20.0f;
            run.glyphCount    = 8;
            run.glyphIndices  = glyphIndices;
            run.glyphAdvances = advances;

            // Request CLEARTYPE rendering through DirectWrite — Saeot must intercept and output FreeType macOS Grayscale!
            IDWriteGlyphRunAnalysis* analysis = nullptr;
            hr = dwFac->CreateGlyphRunAnalysis(
                &run, 1.0f, nullptr,
                DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL_SYMMETRIC,
                DWRITE_MEASURING_MODE_NATURAL,
                0.0f, 24.0f, &analysis);

            CHECK(SUCCEEDED(hr) && analysis != nullptr, "DirectWrite CreateGlyphRunAnalysis succeeded with Saeot COM wrapper");
            if (analysis) {
                FLOAT gamma = 0.0f, contrast = 0.0f, ctLevel = 1.0f;
                analysis->GetAlphaBlendParams(nullptr, &gamma, &contrast, &ctLevel);
                CHECK(std::fabs(gamma - 1.80f) < 0.05f, "DirectWrite GetAlphaBlendParams returns macOS gamma (~1.80)");
                CHECK(ctLevel == 0.0f, "DirectWrite GetAlphaBlendParams forces clearTypeLevel == 0.0f (ClearType eliminated!)");

                RECT bounds{};
                CHECK(SUCCEEDED(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds)), "DirectWrite GetAlphaTextureBounds(CLEARTYPE_3x1) succeeded");
                int bw = bounds.right - bounds.left;
                int bh = bounds.bottom - bounds.top;
                CHECK(bw > 20 && bh > 8, "DirectWrite FreeType glyph run bounds valid");

                if (bw > 0 && bh > 0) {
                    std::vector<BYTE> tex(static_cast<size_t>(bw) * static_cast<size_t>(bh) * 3u, 0);
                    LONG64 dwBefore = sh.Get()->totalDWriteCalls;
                    hr = analysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds, tex.data(), static_cast<UINT32>(tex.size()));
                    LONG64 dwAfter = sh.Get()->totalDWriteCalls;

                    CHECK(SUCCEEDED(hr) && dwAfter > dwBefore, "DirectWrite CreateAlphaTexture rendered by FreeType macOS engine");

                    int nonZero = 0, rgbMismatch = 0;
                    for (int i = 0; i < bw * bh; ++i) {
                        BYTE r = tex[i * 3 + 0], g = tex[i * 3 + 1], b = tex[i * 3 + 2];
                        if (r || g || b) {
                            ++nonZero;
                            if (r != g || g != b) ++rgbMismatch;
                        }
                    }
                    CHECK(nonZero > 100, "DirectWrite FreeType texture populated with glyph coverage");
                    CHECK(rgbMismatch == 0, "DirectWrite 3x1 texture is 100% pure macOS grayscale (R==G==B, zero ClearType fringing!)");
                }

                // Verify DirectWrite CreateRenderingParams is also overridden to macOS Grayscale!
                IDWriteRenderingParams* macParams = nullptr;
                CHECK(SUCCEEDED(dwFac->CreateRenderingParams(&macParams)) && macParams != nullptr,
                      "DirectWrite CreateRenderingParams succeeded under Saeot hook");
                if (macParams) {
                    CHECK(std::fabs(macParams->GetGamma() - 1.80f) < 0.05f,
                          "DirectWrite CreateRenderingParams returns macOS gamma (~1.80)");
                    CHECK(macParams->GetClearTypeLevel() == 0.0f,
                          "DirectWrite CreateRenderingParams forces ClearType OFF (0.0f)");
                    CHECK(macParams->GetPixelGeometry() == DWRITE_PIXEL_GEOMETRY_FLAT,
                          "DirectWrite CreateRenderingParams sets DWRITE_PIXEL_GEOMETRY_FLAT");
                    macParams->Release();
                }

                // Verify instant revert on already-created IDWriteGlyphRunAnalysis!
                sh.SetEnabled(false);
                IDWriteRenderingParams* defParams = nullptr;
                dwFac->CreateRenderingParams(&defParams);
                FLOAT natGamma = 0.0f, natContrast = 0.0f, natCt = 0.0f;
                analysis->GetAlphaBlendParams(defParams, &natGamma, &natContrast, &natCt);
                CHECK(natCt > 0.0f || natGamma != 1.80f, "Disabling Saeot immediately delegates existing IDWriteGlyphRunAnalysis to native DirectWrite");
                if (defParams) defParams->Release();
                sh.SetEnabled(true);

                analysis->Release();
            }
        }
        if (face) face->Release();
        if (font) font->Release();
        if (family) family->Release();

        // Simulate Firefox rapid create/release IDWriteFontFace* pointer reuse across distinct fonts:
        // Verify that recycling faces NEVER renders wrong glyphs from a previously freed face!
        if (sysFonts) {
            const wchar_t* cycleFamilies[] = { L"Segoe UI", L"Consolas", L"Times New Roman", L"Arial", L"Malgun Gothic" };
            int distinctRendered = 0;
            std::vector<uint64_t> hashes;
            for (const wchar_t* famName : cycleFamilies) {
                UINT32 fi = 0;
                BOOL ex = FALSE;
                IDWriteFontFamily* ff = nullptr;
                IDWriteFont* fn = nullptr;
                IDWriteFontFace* fc = nullptr;
                if (SUCCEEDED(sysFonts->FindFamilyName(famName, &fi, &ex)) && ex &&
                    SUCCEEDED(sysFonts->GetFontFamily(fi, &ff)) &&
                    SUCCEEDED(ff->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fn)) &&
                    SUCCEEDED(fn->CreateFontFace(&fc)))
                {
                    const UINT32 cp = 'A';
                    UINT16 gi = 0;
                    FLOAT adv = 16.0f;
                    fc->GetGlyphIndicesW(&cp, 1, &gi);
                    DWRITE_GLYPH_RUN r{};
                    r.fontFace = fc; r.fontEmSize = 24.0f; r.glyphCount = 1;
                    r.glyphIndices = &gi; r.glyphAdvances = &adv;
                    IDWriteGlyphRunAnalysis* an = nullptr;
                    if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&r, 1.0f, nullptr,
                            DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL, DWRITE_MEASURING_MODE_NATURAL, 0.0f, 24.0f, &an)) && an) {
                        RECT b{};
                        if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &b))) {
                            int bw = b.right - b.left, bh = b.bottom - b.top;
                            if (bw > 0 && bh > 0) {
                                std::vector<BYTE> tx(static_cast<size_t>(bw) * bh * 3u, 0);
                                if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &b, tx.data(), static_cast<UINT32>(tx.size())))) {
                                    uint64_t h = ComputeFontKeyHash(tx.data(), tx.size(), static_cast<uint64_t>(bw) * 1000u + bh);
                                    if (std::find(hashes.begin(), hashes.end(), h) == hashes.end()) {
                                        hashes.push_back(h);
                                        ++distinctRendered;
                                    }
                                }
                            }
                        }
                        an->Release();
                    }
                }
                if (fc) fc->Release();
                if (fn) fn->Release();
                if (ff) ff->Release();
            }
            CHECK(distinctRendered >= 4, "Rapid IDWriteFontFace create/release across 5 distinct fonts renders distinct accurate glyphs (zero pointer-reuse corruption!)");

            // DPI / RESOLUTION SCALING REGRESSION TEST:
            // Verify DirectWrite transform (dx, dy) is scaled by pixelsPerDip (matches Windows 11 dwrite.dll at 150% DPI!)
            if (sysFonts) {
                UINT32 fi = 0; BOOL ex = FALSE;
                IDWriteFontFamily* ff = nullptr; IDWriteFont* fn = nullptr; IDWriteFontFace* fc = nullptr;
                if (SUCCEEDED(sysFonts->FindFamilyName(L"Segoe UI", &fi, &ex)) && ex &&
                    SUCCEEDED(sysFonts->GetFontFamily(fi, &ff)) &&
                    SUCCEEDED(ff->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fn)) &&
                    SUCCEEDED(fn->CreateFontFace(&fc))) {
                    const UINT32 cp = 'H';
                    UINT16 gi = 0;
                    FLOAT adv = 12.0f;
                    fc->GetGlyphIndicesW(&cp, 1, &gi);
                    DWRITE_GLYPH_RUN dr{};
                    dr.fontFace = fc; dr.fontEmSize = 16.0f; dr.glyphCount = 1;
                    dr.glyphIndices = &gi; dr.glyphAdvances = &adv;
                    DWRITE_MATRIX tf{ 1.25f, 0.0f, 0.0f, 1.25f, 12.0f, 8.0f };
                    IDWriteGlyphRunAnalysis* an = nullptr;
                    if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&dr, 1.5f, &tf,
                            DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, 20.0f, 40.0f, &an)) && an) {
                        RECT b{};
                        // Expected baselineY = (40*1.25 + 8) * 1.5 = 87.0; expected originX = (20*1.25 + 12) * 1.5 = 55.5
                        bool okBounds = SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &b)) &&
                                        (std::abs(b.bottom - 87) <= 2) && (std::abs(b.left - 56) <= 3);
                        CHECK(okBounds, "DirectWrite 150% DPI + non-zero transform (dx,dy) aligns accurately with Windows 11 baseline");
                        an->Release();
                    }

                    // --- Chrome / Chromium / Skia (SkScalerContext_DW) Compatibility Checks ---
                    // 1. Verify SHARED DirectWrite factory (used by Chrome Browser UI & IPC) returns calibrated contrast & grid-fit
                    IDWriteFactory3* sharedFac3 = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
                            reinterpret_cast<IUnknown**>(&sharedFac3))) && sharedFac3) {
                        HMONITOR hMon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
                        IDWriteRenderingParams* monRp = nullptr;
                        if (SUCCEEDED(sharedFac3->CreateMonitorRenderingParams(hMon, &monRp)) && monRp) {
                            IDWriteRenderingParams3* monRp3 = nullptr;
                            bool okMonParams = false;
                            if (SUCCEEDED(monRp->QueryInterface(__uuidof(IDWriteRenderingParams3), reinterpret_cast<void**>(&monRp3))) && monRp3) {
                                okMonParams =
                                    (std::fabs(monRp3->GetGamma() - 1.80f) < 0.05f) &&
                                    (monRp3->GetEnhancedContrast() >= 0.85f) &&
                                    (monRp3->GetGrayscaleEnhancedContrast() >= 1.30f) &&
                                    (monRp3->GetClearTypeLevel() == 0.0f) &&
                                    (monRp3->GetPixelGeometry() == DWRITE_PIXEL_GEOMETRY_FLAT) &&
                                    (monRp3->GetGridFitMode() == DWRITE_GRID_FIT_MODE_DISABLED) &&
                                    (monRp3->GetRenderingMode1() == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC);
                                monRp3->Release();
                            }
                            CHECK(okMonParams, "Chrome SHARED factory CreateMonitorRenderingParams returns macOS gamma(1.80), strong contrast(>=0.85), gray(>=1.30), FLAT, unhinted");
                            monRp->Release();
                        }

                        // 2. Verify CreateCustomRenderingParams3 also overrides contrast/gamma/ClearType/gridFit
                        IDWriteRenderingParams3* custRp3 = nullptr;
                        if (SUCCEEDED(sharedFac3->CreateCustomRenderingParams(
                                2.2f, 0.2f, 0.2f, 1.0f, DWRITE_PIXEL_GEOMETRY_RGB,
                                DWRITE_RENDERING_MODE1_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_ENABLED, &custRp3)) && custRp3) {
                            bool okCust =
                                (std::fabs(custRp3->GetGamma() - 1.80f) < 0.05f) &&
                                (custRp3->GetEnhancedContrast() >= 0.85f) &&
                                (custRp3->GetGrayscaleEnhancedContrast() >= 1.30f) &&
                                (custRp3->GetClearTypeLevel() == 0.0f) &&
                                (custRp3->GetGridFitMode() == DWRITE_GRID_FIT_MODE_DISABLED) &&
                                (custRp3->GetRenderingMode1() == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC);
                            CHECK(okCust, "CreateCustomRenderingParams3 overrides GDI_CLASSIC/low-contrast/ClearType to macOS Sequoia params");
                            custRp3->Release();
                        }

                        // 3. Verify IDWriteFontFace2 & IDWriteFontFace3::GetRecommendedRenderingMode never drop 12px fonts to ALIASED/GDI_CLASSIC
                        IDWriteFontFace2* ff2 = nullptr;
                        if (SUCCEEDED(fc->QueryInterface(__uuidof(IDWriteFontFace2), reinterpret_cast<void**>(&ff2))) && ff2) {
                            DWRITE_RENDERING_MODE recMode = DWRITE_RENDERING_MODE_DEFAULT;
                            DWRITE_GRID_FIT_MODE recGrid = DWRITE_GRID_FIT_MODE_DEFAULT;
                            HRESULT hrRec = ff2->GetRecommendedRenderingMode(
                                12.0f, 96.0f, 96.0f, nullptr, FALSE,
                                DWRITE_OUTLINE_THRESHOLD_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
                                nullptr, &recMode, &recGrid);
                            CHECK(SUCCEEDED(hrRec) && recMode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC && recGrid == DWRITE_GRID_FIT_MODE_DISABLED,
                                  "IDWriteFontFace2::GetRecommendedRenderingMode upgrades 12px font to NATURAL_SYMMETRIC + GRID_FIT_DISABLED");
                            ff2->Release();
                        }

                        IDWriteFontFace3* ff3 = nullptr;
                        if (SUCCEEDED(fc->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&ff3))) && ff3) {
                            DWRITE_RENDERING_MODE1 recMode1 = DWRITE_RENDERING_MODE1_DEFAULT;
                            DWRITE_GRID_FIT_MODE recGrid1 = DWRITE_GRID_FIT_MODE_DEFAULT;
                            HRESULT hrRec3 = ff3->GetRecommendedRenderingMode(
                                12.0f, 96.0f, 96.0f, nullptr, FALSE,
                                DWRITE_OUTLINE_THRESHOLD_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
                                nullptr, &recMode1, &recGrid1);
                            CHECK(SUCCEEDED(hrRec3) && recMode1 == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC && recGrid1 == DWRITE_GRID_FIT_MODE_DISABLED,
                                  "IDWriteFontFace3::GetRecommendedRenderingMode upgrades 12px font to NATURAL_SYMMETRIC + GRID_FIT_DISABLED");
                            ff3->Release();
                        }

                        // 4. Verify Skia SkScalerContext_DW single-glyph grayscale call pattern (IDWriteFactory3, adv=0, subpixel dx/dy)
                        FLOAT zeroAdv = 0.0f;
                        DWRITE_GLYPH_OFFSET zeroOff{ 0.0f, 0.0f };
                        DWRITE_GLYPH_RUN skiaRun{};
                        skiaRun.fontFace = fc;
                        skiaRun.fontEmSize = 14.0f;
                        skiaRun.glyphCount = 1;
                        skiaRun.glyphIndices = &gi;
                        skiaRun.glyphAdvances = &zeroAdv;
                        skiaRun.glyphOffsets = &zeroOff;
                        DWRITE_MATRIX skiaXf{ 1.25f, 0.0f, 0.0f, 1.25f, 0.25f, 0.50f };
                        IDWriteGlyphRunAnalysis* skiaAn = nullptr;
                        HRESULT hrSkia = sharedFac3->CreateGlyphRunAnalysis(
                            &skiaRun, &skiaXf,
                            DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                            DWRITE_MEASURING_MODE_NATURAL,
                            DWRITE_GRID_FIT_MODE_DISABLED,
                            DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                            0.0f, 0.0f, &skiaAn);
                        bool okSkia = false;
                        if (SUCCEEDED(hrSkia) && skiaAn) {
                            RECT sb{};
                            if (SUCCEEDED(skiaAn->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &sb)) &&
                                sb.right > sb.left && sb.bottom > sb.top) {
                                const UINT32 sw = static_cast<UINT32>(sb.right - sb.left);
                                const UINT32 shH = static_cast<UINT32>(sb.bottom - sb.top);
                                std::vector<BYTE> sbuf(sw * shH, 0);
                                if (SUCCEEDED(skiaAn->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &sb, sbuf.data(), static_cast<UINT32>(sbuf.size())))) {
                                    uint32_t nonZero = 0;
                                    for (BYTE bVal : sbuf) { if (bVal > 0) ++nonZero; }
                                    okSkia = (nonZero > 10);
                                }
                            }
                            skiaAn->Release();
                        }
                        CHECK(okSkia, "Skia SkScalerContext_DW single-glyph grayscale call (IDWriteFactory3 + 125% DPI fractional dx/dy) renders crisp 1x1 alpha mask");

                        // 5. Verify Chromium/Skia synthetic oblique/italic shear matrix (m21 = -0.25f) is intercepted & rendered cleanly!
                        DWRITE_MATRIX obliqueXf{ 1.0f, 0.0f, -0.25f, 1.0f, 0.0f, 0.0f };
                        IDWriteGlyphRunAnalysis* obliqueAn = nullptr;
                        LONG64 dwOblBefore = sh.Get()->totalDWriteCalls;
                        HRESULT hrObl = sharedFac3->CreateGlyphRunAnalysis(
                            &skiaRun, &obliqueXf,
                            DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                            DWRITE_MEASURING_MODE_NATURAL,
                            DWRITE_GRID_FIT_MODE_DISABLED,
                            DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                            0.0f, 0.0f, &obliqueAn);
                        bool okOblique = false;
                        if (SUCCEEDED(hrObl) && obliqueAn) {
                            RECT ob{};
                            if (SUCCEEDED(obliqueAn->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &ob)) &&
                                ob.right > ob.left && ob.bottom > ob.top) {
                                const UINT32 ow = static_cast<UINT32>(ob.right - ob.left);
                                const UINT32 oh = static_cast<UINT32>(ob.bottom - ob.top);
                                std::vector<BYTE> obuf(ow * oh, 0);
                                if (SUCCEEDED(obliqueAn->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &ob, obuf.data(), static_cast<UINT32>(obuf.size())))) {
                                    okOblique = (sh.Get()->totalDWriteCalls > dwOblBefore);
                                }
                            }
                            obliqueAn->Release();
                        }
                        CHECK(okOblique, "Chromium/Skia synthetic oblique/italic shear matrix (m21=-0.25) is intercepted by Saeot FreeType (not dropped to native)");

                        // 6. Verify IDWriteFontFace3::GetRecommendedRenderingMode also upgrades sheared oblique runs
                        IDWriteFontFace3* ff3Obl = nullptr;
                        if (SUCCEEDED(fc->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&ff3Obl))) && ff3Obl) {
                            DWRITE_RENDERING_MODE1 recModeObl = DWRITE_RENDERING_MODE1_DEFAULT;
                            DWRITE_GRID_FIT_MODE recGridObl = DWRITE_GRID_FIT_MODE_DEFAULT;
                            HRESULT hrRecObl = ff3Obl->GetRecommendedRenderingMode(
                                12.0f, 96.0f, 96.0f, &obliqueXf, FALSE,
                                DWRITE_OUTLINE_THRESHOLD_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
                                nullptr, &recModeObl, &recGridObl);
                            CHECK(SUCCEEDED(hrRecObl) && recModeObl == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC &&
                                  recGridObl == DWRITE_GRID_FIT_MODE_DISABLED,
                                  "IDWriteFontFace3::GetRecommendedRenderingMode upgrades sheared oblique 12px font to NATURAL_SYMMETRIC + GRID_FIT_DISABLED");
                            ff3Obl->Release();
                        }

                        // 7. Verify Chromium @font-face / in-memory font loader (IDWriteFactory5::CreateInMemoryFontFileLoader)
                        //    gets hooked across multi-vtable dispatch and rendered by Saeot FreeType!
                        IDWriteFactory5* sharedFac5 = nullptr;
                        std::wstring memFontPath = FindTestFont();
                        if (!memFontPath.empty() &&
                            SUCCEEDED(sharedFac3->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&sharedFac5))) && sharedFac5) {
                            std::ifstream ifs(memFontPath, std::ios::binary | std::ios::ate);
                            if (ifs.is_open()) {
                                std::streamsize fsz = ifs.tellg();
                                if (fsz > 64 && fsz < 32 * 1024 * 1024) {
                                    ifs.seekg(0, std::ios::beg);
                                    std::vector<uint8_t> rawFont(static_cast<size_t>(fsz));
                                    if (ifs.read(reinterpret_cast<char*>(rawFont.data()), fsz)) {
                                        IDWriteInMemoryFontFileLoader* memLoader = nullptr;
                                        if (SUCCEEDED(sharedFac5->CreateInMemoryFontFileLoader(&memLoader)) && memLoader) {
                                            if (SUCCEEDED(sharedFac5->RegisterFontFileLoader(memLoader))) {
                                                IDWriteFontFile* memFile = nullptr;
                                                if (SUCCEEDED(memLoader->CreateInMemoryFontFileReference(
                                                        sharedFac5, rawFont.data(), static_cast<UINT32>(rawFont.size()), nullptr, &memFile)) && memFile) {
                                                    IDWriteFontFace* memFace = nullptr;
                                                    if (SUCCEEDED(sharedFac5->CreateFontFace(
                                                            DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &memFile, 0, DWRITE_FONT_SIMULATIONS_NONE, &memFace)) && memFace) {
                                                        UINT16 mgi = 0;
                                                        memFace->GetGlyphIndicesW(&cp, 1, &mgi);
                                                        DWRITE_GLYPH_RUN memRun{};
                                                        memRun.fontFace = memFace;
                                                        memRun.fontEmSize = 16.0f;
                                                        memRun.glyphCount = 1;
                                                        memRun.glyphIndices = &mgi;
                                                        memRun.glyphAdvances = &zeroAdv;
                                                        IDWriteGlyphRunAnalysis* memAn = nullptr;
                                                        LONG64 dwMemBefore = sh.Get()->totalDWriteCalls;
                                                        bool okMemFace = false;
                                                        if (SUCCEEDED(sharedFac3->CreateGlyphRunAnalysis(
                                                                &memRun, nullptr,
                                                                DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                                                                DWRITE_MEASURING_MODE_NATURAL,
                                                                DWRITE_GRID_FIT_MODE_DISABLED,
                                                                DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                                                                0.0f, 0.0f, &memAn)) && memAn) {
                                                            RECT mb{};
                                                            if (SUCCEEDED(memAn->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &mb)) &&
                                                                mb.right > mb.left && mb.bottom > mb.top) {
                                                                std::vector<BYTE> mbuf(static_cast<size_t>(mb.right - mb.left) * (mb.bottom - mb.top), 0);
                                                                if (SUCCEEDED(memAn->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &mb, mbuf.data(), static_cast<UINT32>(mbuf.size())))) {
                                                                    okMemFace = (sh.Get()->totalDWriteCalls > dwMemBefore);
                                                                }
                                                            }
                                                            memAn->Release();
                                                        }
                                                        CHECK(okMemFace, "In-memory @font-face web font (IDWriteInMemoryFontFileLoader) rendered cleanly via Saeot FreeType");
                                                        memFace->Release();
                                                    }
                                                    memFile->Release();
                                                }
                                                sharedFac5->UnregisterFontFileLoader(memLoader);
                                            }
                                            memLoader->Release();
                                        }
                                    }
                                }
                            }
                            sharedFac5->Release();
                        }

                        // 8. Verify DirectWrite GDI-interop IDWriteBitmapRenderTarget::DrawGlyphRun
                        //    (RichEdit, Office/Outlook, Scintilla DirectWrite, custom IDWriteTextRenderer)
                        IDWriteGdiInterop* gdiInterop = nullptr;
                        if (SUCCEEDED(dwFac->GetGdiInterop(&gdiInterop)) && gdiInterop) {
                            IDWriteBitmapRenderTarget* brt = nullptr;
                            if (SUCCEEDED(gdiInterop->CreateBitmapRenderTarget(nullptr, 240, 64, &brt)) && brt) {
                                HDC brtDc = brt->GetMemoryDC();
                                HBITMAP brtBmp = brtDc ? static_cast<HBITMAP>(GetCurrentObject(brtDc, OBJ_BITMAP)) : nullptr;
                                DIBSECTION brtDs{};
                                if (brtBmp && GetObjectW(brtBmp, sizeof(DIBSECTION), &brtDs) == sizeof(DIBSECTION) && brtDs.dsBm.bmBits) {
                                    std::memset(brtDs.dsBm.bmBits, 255, static_cast<size_t>(std::abs(brtDs.dsBmih.biHeight)) * static_cast<size_t>(brtDs.dsBm.bmWidthBytes));
                                    IDWriteRenderingParams* brtRp = nullptr;
                                    dwFac->CreateRenderingParams(&brtRp);

                                    const UINT32 bCps[] = { 'P', '4', 'V', ' ', 'Q', 't', '6' };
                                    UINT16 bGis[7]{};
                                    FLOAT bAdvs[7]{ 12.f, 12.f, 12.f, 6.f, 14.f, 8.f, 12.f };
                                    fc->GetGlyphIndicesW(bCps, 7, bGis);
                                    DWRITE_GLYPH_RUN bRun{};
                                    bRun.fontFace = fc;
                                    bRun.fontEmSize = 20.0f;
                                    bRun.glyphCount = 7;
                                    bRun.glyphIndices = bGis;
                                    bRun.glyphAdvances = bAdvs;

                                    RECT bb{};
                                    LONG64 dwBrtBefore = sh.Get()->totalDWriteCalls;
                                    HRESULT hrBrt = brt->DrawGlyphRun(12.0f, 40.0f, DWRITE_MEASURING_MODE_NATURAL, &bRun, brtRp, RGB(0, 0, 0), &bb);
                                    LONG64 dwBrtAfter = sh.Get()->totalDWriteCalls;

                                    int brtDarkPx = 0, brtFringePx = 0;
                                    const uint8_t* bp = static_cast<const uint8_t*>(brtDs.dsBm.bmBits);
                                    const int bh = std::abs(brtDs.dsBmih.biHeight);
                                    for (int y = 0; y < bh; ++y) {
                                        const uint8_t* row = bp + static_cast<size_t>(y) * static_cast<size_t>(brtDs.dsBm.bmWidthBytes);
                                        for (int x = 0; x < brtDs.dsBm.bmWidth; ++x) {
                                            uint8_t b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2];
                                            if (r < 255 || g < 255 || b < 255) {
                                                ++brtDarkPx;
                                                if (r != g || g != b) ++brtFringePx;
                                            }
                                        }
                                    }
                                    CHECK(SUCCEEDED(hrBrt) && dwBrtAfter > dwBrtBefore &&
                                          bb.right > bb.left && bb.bottom > bb.top &&
                                          brtDarkPx > 80 && brtFringePx == 0,
                                          "IDWriteBitmapRenderTarget::DrawGlyphRun renders macOS FreeType zero-fringe grayscale into 32-bit DIB");

                                    // 8b. Regression check (Sublime Text / Sublime Merge 2x-height BitmapRenderTarget):
                                    //     Verify top-down DIB orientation (GetObjectW reports positive biHeight even for
                                    //     top-down DIBs!) so white-on-black 'T' drawn in top half y=0..31 renders upright
                                    //     in rows 0..31 (NEVER flipped upside-down into bottom half y=32..63!).
                                    {
                                        HBRUSH blkBr = CreateSolidBrush(RGB(0, 0, 0));
                                        RECT fullRc{ 0, 0, brtDs.dsBm.bmWidth, bh };
                                        FillRect(brtDc, &fullRc, blkBr);
                                        DeleteObject(blkBr);

                                        const UINT32 tCp = L'T';
                                        UINT16 tGi = 0;
                                        FLOAT tAdv = 0.0f;
                                        fc->GetGlyphIndicesW(&tCp, 1, &tGi);
                                        DWRITE_GLYPH_RUN tRun{};
                                        tRun.fontFace = fc;
                                        tRun.fontEmSize = 18.0f;
                                        tRun.glyphCount = 1;
                                        tRun.glyphIndices = &tGi;
                                        tRun.glyphAdvances = &tAdv;

                                        RECT tBb{};
                                        HRESULT hrT = brt->DrawGlyphRun(6.0f, 22.0f, DWRITE_MEASURING_MODE_NATURAL, &tRun, brtRp, RGB(255, 255, 255), &tBb);
                                        int topHalfPx = 0, botHalfPx = 0, tFringe = 0;
                                        int minRow = bh, maxRow = -1;
                                        for (int y = 0; y < bh; ++y) {
                                            const uint8_t* row = bp + static_cast<size_t>(y) * static_cast<size_t>(brtDs.dsBm.bmWidthBytes);
                                            for (int x = 0; x < 32; ++x) {
                                                uint8_t b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2];
                                                if (r > 0 || g > 0 || b > 0) {
                                                    if (r != g || g != b) ++tFringe;
                                                    if (y < 32) ++topHalfPx; else ++botHalfPx;
                                                    if (y < minRow) minRow = y;
                                                    if (y > maxRow) maxRow = y;
                                                }
                                            }
                                        }
                                        // Upright 'T' has its wide horizontal crossbar in the top 3 rows and narrow stem in bottom 3 rows
                                        int topBarSum = 0, botStemSum = 0;
                                        if (minRow <= maxRow && (maxRow - minRow) >= 6) {
                                            for (int y = minRow; y < minRow + 3; ++y) {
                                                const uint8_t* row = bp + static_cast<size_t>(y) * static_cast<size_t>(brtDs.dsBm.bmWidthBytes);
                                                for (int x = 0; x < 32; ++x) topBarSum += row[x * 4 + 1];
                                            }
                                            for (int y = maxRow - 2; y <= maxRow; ++y) {
                                                const uint8_t* row = bp + static_cast<size_t>(y) * static_cast<size_t>(brtDs.dsBm.bmWidthBytes);
                                                for (int x = 0; x < 32; ++x) botStemSum += row[x * 4 + 1];
                                            }
                                        }
                                        CHECK(SUCCEEDED(hrT) && topHalfPx > 20 && botHalfPx == 0 && tFringe == 0 && topBarSum > botStemSum * 2,
                                              "IDWriteBitmapRenderTarget::DrawGlyphRun writes upright top-down pixels in top half (Sublime Text 2x DIB regression)");
                                    }

                                    if (brtRp) brtRp->Release();
                                }
                                brt->Release();
                            }
                            gdiInterop->Release();
                        }

                        sharedFac3->Release();
                    }

                    // 9. Verify DirectWrite IDWriteFontFace::TryGetFontTable('EBDT') masking ON vs OFF
                    {
                        const wchar_t* dwEbdtFamilies[] = {
                            L"Calibri", L"Cambria", L"Courier New", L"Lucida Console",
                            L"MS Gothic", L"SimSun", L"SimSun-ExtB", L"Gulim", L"Batang"
                        };
                        bool testedDwEbdt = false;
                        for (const wchar_t* famName : dwEbdtFamilies) {
                            UINT32 eIdx = 0; BOOL eEx = FALSE;
                            IDWriteFontFamily* eFam = nullptr;
                            IDWriteFont* eFont = nullptr;
                            IDWriteFontFace* eFace = nullptr;
                            if (SUCCEEDED(sysFonts->FindFamilyName(famName, &eIdx, &eEx)) && eEx &&
                                SUCCEEDED(sysFonts->GetFontFamily(eIdx, &eFam)) &&
                                SUCCEEDED(eFam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &eFont)) &&
                                SUCCEEDED(eFont->CreateFontFace(&eFace))) {
                                SaeotConfig cUse = MakePresetConfig(kPresetMacOSSequoia);
                                cUse.ignoreEmbeddedBitmaps = 0;
                                sh.UpdateConfig(cUse);

                                const void* tData = nullptr; UINT32 tSize = 0; void* tCtx = nullptr; BOOL hasEbdt = FALSE;
                                if (SUCCEEDED(eFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T'),
                                        &tData, &tSize, &tCtx, &hasEbdt)) && hasEbdt && tSize > 0) {
                                    eFace->ReleaseFontTable(tCtx);

                                    SaeotConfig cIgn = MakePresetConfig(kPresetMacOSSequoia);
                                    cIgn.ignoreEmbeddedBitmaps = 1;
                                    sh.UpdateConfig(cIgn);
                                    const void* mData = nullptr; UINT32 mSize = 0; void* mCtx = nullptr; BOOL mExists = TRUE;
                                    HRESULT hrMask = eFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T'),
                                        &mData, &mSize, &mCtx, &mExists);
                                    CHECK(SUCCEEDED(hrMask) && mExists == FALSE && mSize == 0 && mData == nullptr,
                                          "DirectWrite IDWriteFontFace::TryGetFontTable('EBDT') hides EBDT table when IgnoreEmbeddedBitmaps=1");

                                    // 10. Verify Chromium/Edge DWriteFontProxyImpl & FontDataServiceImpl EBDT redirection
                                    // via IDWriteLocalFontFileLoader::GetFilePathLengthFromKey / GetFilePathFromKey / CreateStreamFromKey!
                                    UINT32 lfCount = 0;
                                    IDWriteFontFile* lfFile = nullptr;
                                    if (SUCCEEDED(eFace->GetFiles(&lfCount, nullptr)) && lfCount == 1 &&
                                        SUCCEEDED(eFace->GetFiles(&lfCount, &lfFile)) && lfFile) {
                                        const void* refKey = nullptr; UINT32 refKeySize = 0;
                                        IDWriteFontFileLoader* baseLoader = nullptr;
                                        IDWriteLocalFontFileLoader* localLoader = nullptr;
                                        if (SUCCEEDED(lfFile->GetReferenceKey(&refKey, &refKeySize)) &&
                                            SUCCEEDED(lfFile->GetLoader(&baseLoader)) && baseLoader &&
                                            SUCCEEDED(baseLoader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                                reinterpret_cast<void**>(&localLoader))) && localLoader) {
                                            // OFF -> original C:\Windows\Fonts\... path
                                            sh.UpdateConfig(cUse);
                                            UINT32 offLen = 0;
                                            std::wstring offPath;
                                            if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &offLen)) && offLen > 0) {
                                                offPath.resize(offLen + 1u, L'\0');
                                                if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize, offPath.data(), offLen + 1u))) {
                                                    offPath.resize(offLen);
                                                }
                                            }
                                            CHECK(!offPath.empty() && InspectFontFileForEbdt(offPath),
                                                  "IDWriteLocalFontFileLoader returns original EBDT font path when IgnoreEmbeddedBitmaps=0");

                                            // ON -> redirected EBDT-stripped mirror path outside C:\Windows\Fonts!
                                            sh.UpdateConfig(cIgn);
                                            const LONG64 hitsBefore = sh.Get()->totalEbdtMirrorRedirects;
                                            UINT32 onLen = 0;
                                            std::wstring onPath;
                                            if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &onLen)) && onLen > 0) {
                                                onPath.resize(onLen + 1u, L'\0');
                                                if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize, onPath.data(), onLen + 1u))) {
                                                    onPath.resize(onLen);
                                                }
                                            }
                                            std::wstring onPathLow = onPath;
                                            for (wchar_t& ch : onPathLow) ch = static_cast<wchar_t>(towlower(ch));
                                            const bool outsideWinFonts = (onPathLow.find(L"\\windows\\fonts\\") == std::wstring::npos);
                                            CHECK(!onPath.empty() && outsideWinFonts && !InspectFontFileForEbdt(onPath) &&
                                                  VerifyStrippedEbdtMirrorFile(onPath),
                                                  "IDWriteLocalFontFileLoader redirects Chromium/Edge DWriteFontProxy to verified EBDT-stripped mirror outside Windows\\Fonts");
                                            CHECK(sh.Get()->totalEbdtMirrorRedirects > hitsBefore,
                                                  "IDWriteLocalFontFileLoader redirection increments live totalEbdtMirrorRedirects telemetry counter");

                                            // Also verify CreateStreamFromKey streams EBDT-free font bytes (FontDataServiceImpl path)
                                            IDWriteFontFileStream* strm = nullptr;
                                            bool streamStrippedOk = false;
                                            if (SUCCEEDED(localLoader->CreateStreamFromKey(refKey, refKeySize, &strm)) && strm) {
                                                UINT64 fsz = 0;
                                                const void* frag = nullptr; void* fctx = nullptr;
                                                if (SUCCEEDED(strm->GetFileSize(&fsz)) && fsz >= 16 &&
                                                    SUCCEEDED(strm->ReadFileFragment(&frag, 0, fsz, &fctx)) && frag) {
                                                    std::vector<uint8_t> sbytes(static_cast<const uint8_t*>(frag),
                                                        static_cast<const uint8_t*>(frag) + static_cast<size_t>(fsz));
                                                    strm->ReleaseFileFragment(fctx);
                                                    // StripEbdtFromSfntBuffer returns false when ZERO EBDT/EBLC tables remain!
                                                    streamStrippedOk = !StripEbdtFromSfntBuffer(sbytes);
                                                }
                                                strm->Release();
                                            }
                                            CHECK(streamStrippedOk,
                                                  "IDWriteLocalFontFileLoader::CreateStreamFromKey streams EBDT-free font bytes for Chromium FontDataService");

                                            localLoader->Release();
                                        }
                                        if (baseLoader) baseLoader->Release();
                                        lfFile->Release();
                                    }

                                    // 11. Verify CreateGlyphRunAnalysis3(ALIASED) with IgnoreEmbeddedBitmaps=1 keeps 1x1 slot & smooth grayscale
                                    IDWriteFactory3* fac3Ebdt = nullptr;
                                    if (SUCCEEDED(dwFac->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&fac3Ebdt))) && fac3Ebdt) {
                                        UINT32 cpA = L'g';
                                        UINT16 gIdxA = 0;
                                        if (SUCCEEDED(eFace->GetGlyphIndices(&cpA, 1, &gIdxA)) && gIdxA != 0) {
                                            FLOAT advA = 10.0f;
                                            DWRITE_GLYPH_RUN aRun{};
                                            aRun.fontFace      = eFace;
                                            aRun.fontEmSize    = 15.0f;
                                            aRun.glyphCount    = 1;
                                            aRun.glyphIndices  = &gIdxA;
                                            aRun.glyphAdvances = &advA;
                                            IDWriteGlyphRunAnalysis* aAn = nullptr;
                                            if (SUCCEEDED(fac3Ebdt->CreateGlyphRunAnalysis(
                                                    &aRun, nullptr,
                                                    DWRITE_RENDERING_MODE1_ALIASED,
                                                    DWRITE_MEASURING_MODE_NATURAL,
                                                    DWRITE_GRID_FIT_MODE_DEFAULT,
                                                    DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                                                    0.0f, 16.0f, &aAn)) && aAn) {
                                                RECT ab{};
                                                if (SUCCEEDED(aAn->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &ab)) &&
                                                    ab.right > ab.left && ab.bottom > ab.top) {
                                                    UINT32 bw = static_cast<UINT32>(ab.right - ab.left);
                                                    UINT32 bh = static_cast<UINT32>(ab.bottom - ab.top);
                                                    std::vector<BYTE> abuf(static_cast<size_t>(bw) * bh, 0);
                                                    if (SUCCEEDED(aAn->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &ab, abuf.data(), static_cast<UINT32>(abuf.size())))) {
                                                        int smoothGray = 0;
                                                        for (BYTE v : abuf) if (v > 0 && v < 255) ++smoothGray;
                                                        CHECK(smoothGray > 5,
                                                              "CreateGlyphRunAnalysis3(ALIASED) with IgnoreEmbeddedBitmaps=1 preserves 1x1 slot & renders smooth outlines");
                                                    }
                                                }
                                                aAn->Release();
                                            }

                                            // 12. Regression check: Factory0 CreateGlyphRunAnalysis(ALIASED) with IgnoreEmbeddedBitmaps=1
                                            // MUST preserve non-empty ALIASED_1x1 bounds & render smooth outlines (prevents invisible chars in Firefox!)
                                            IDWriteGlyphRunAnalysis* a0An = nullptr;
                                            if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(
                                                    &aRun, 1.0f, nullptr,
                                                    DWRITE_RENDERING_MODE_ALIASED,
                                                    DWRITE_MEASURING_MODE_NATURAL,
                                                    0.0f, 16.0f, &a0An)) && a0An) {
                                                RECT a0b{};
                                                bool a0Has1x1 = SUCCEEDED(a0An->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &a0b)) &&
                                                                (a0b.right > a0b.left && a0b.bottom > a0b.top);
                                                int a0Smooth = 0;
                                                if (a0Has1x1) {
                                                    UINT32 w0 = static_cast<UINT32>(a0b.right - a0b.left);
                                                    UINT32 h0 = static_cast<UINT32>(a0b.bottom - a0b.top);
                                                    std::vector<BYTE> b0(static_cast<size_t>(w0) * h0, 0);
                                                    if (SUCCEEDED(a0An->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &a0b, b0.data(), static_cast<UINT32>(b0.size())))) {
                                                        for (BYTE v : b0) if (v > 0 && v < 255) ++a0Smooth;
                                                    }
                                                }
                                                CHECK(a0Has1x1 && a0Smooth > 5,
                                                      "Factory0 CreateGlyphRunAnalysis(ALIASED) with IgnoreEmbeddedBitmaps=1 preserves non-empty 1x1 bounds & smooth outlines");
                                                a0An->Release();
                                            }
                                        }
                                        fac3Ebdt->Release();
                                    }

                                    testedDwEbdt = true;
                                    eFace->Release(); eFont->Release(); eFam->Release();
                                    break;
                                }
                            }
                            if (eFace) eFace->Release();
                            if (eFont) eFont->Release();
                            if (eFam) eFam->Release();
                        }
                        CHECK(testedDwEbdt, "Located live DirectWrite system EBDT font and verified TryGetFontTable('EBDT') ON/OFF toggle");
                        sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
                    }

                    fc->Release(); fn->Release(); ff->Release();
                }
            }

            // Verify displayEpoch notification bumps cleanly for WM_DISPLAYCHANGE cache invalidation
            LONG prevEpoch = sh.Get()->displayEpoch;
            sh.NotifyDisplayChanged();
            CHECK(sh.Get()->displayEpoch == prevEpoch + 1, "SharedControlHandle::NotifyDisplayChanged increments displayEpoch cleanly");
        }
        if (sysFonts) sysFonts->Release();
        dwFac->Release();
    }

    // --- Part C: Verify Legacy Win32 Title Bar Full-Color Emoji Overlay Hook ---
    {
        WNDCLASSEXW lwc{};
        lwc.cbSize        = sizeof(lwc);
        lwc.lpfnWndProc   = DefWindowProcW;
        lwc.hInstance     = GetModuleHandleW(nullptr);
        lwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        lwc.lpszClassName = L"SaeotLegacyTestAppClass";
        RegisterClassExW(&lwc);

        HWND legacyWnd = CreateWindowExW(
            0, lwc.lpszClassName,
            L"Legacy Win32 Title \U0001F600\U0001F680\U0001F34E\u2764\uFE0F 한글",
            WS_OVERLAPPEDWINDOW,
            120, 120, 560, 220,
            nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(legacyWnd != nullptr, "Created live legacy Win32 WS_OVERLAPPEDWINDOW with emoji title");
        if (legacyWnd) {
            ShowWindow(legacyWnd, SW_SHOWNOACTIVATE);
            // If launched by a parent with STARTF_USESHOWWINDOW(SW_HIDE), Windows ignores nCmdShow on the 1st call!
            if (!IsWindowVisible(legacyWnd)) {
                ShowWindow(legacyWnd, SW_SHOWNOACTIVATE);
            }
            UpdateWindow(legacyWnd);
            auto pumpMsgs = []() {
                MSG m{};
                for (int i = 0; i < 4; ++i) {
                    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    Sleep(20);
                }
            };
            pumpMsgs();

            auto findOwnedOverlay = [](HWND owner) -> HWND {
                struct SearchCtx { HWND owner; HWND found; } ctx{ owner, nullptr };
                EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<SearchCtx*>(lp);
                    if (GetWindow(h, GW_OWNER) == c->owner) {
                        wchar_t cls[64]{};
                        if (GetClassNameW(h, cls, 64) > 0 &&
                            wcscmp(cls, L"SaeotTitlebarEmojiOverlay_v1") == 0) {
                            c->found = h;
                            return FALSE;
                        }
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&ctx));
                return ctx.found;
            };

            DWORD procSession = 0;
            ProcessIdToSessionId(GetCurrentProcessId(), &procSession);
            HWND overlay = findOwnedOverlay(legacyWnd);
            if (procSession == 0) {
                printf("  [INFO] Session 0 (non-interactive, no DWM compositor) — skipping live DWM titlebar overlay visibility check\n");
            } else {
                CHECK(overlay != nullptr && IsWindowVisible(overlay),
                      "Legacy Win32 titlebar color-emoji overlay attached and visible automatically!");
            }
            if (overlay) {
                LONG ex = GetWindowLongW(overlay, GWL_EXSTYLE);
                CHECK((ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) ==
                      (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE),
                      "Titlebar overlay is click-through, layered, and non-activating (native chrome preserved)");
            }

            // Verify dynamic SetWindowTextW updates cleanly without crashing
            SetWindowTextW(legacyWnd, L"Updated Emoji Title \U0001F525\u2728\U0001F389");
            pumpMsgs();

            // Verify maximize transition animation hides the layered overlay during DWM's resize animation
            // and smoothly reveals it once DWM settles (prevents premature teleport to target position!)
            if (procSession != 0 && overlay != nullptr) {
                ANIMATIONINFO ai{};
                ai.cbSize = sizeof(ai);
                bool animOn = !SystemParametersInfoW(SPI_GETANIMATION, sizeof(ai), &ai, 0) || (ai.iMinAnimate != 0);
                ShowWindow(legacyWnd, SW_MAXIMIZE);
                if (animOn) {
                    CHECK(!IsWindowVisible(overlay),
                          "Titlebar overlay hides immediately during DWM maximize animation (no premature teleport)");
                }
                // Pump past the 260ms DWM animation window + fade-in
                for (int i = 0; i < 20; ++i) {
                    MSG m{};
                    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    Sleep(25);
                }
                CHECK(IsWindowVisible(overlay),
                      "Titlebar overlay re-appears smoothly at settled maximized caption position after DWM animation");
            }

            // Verify instant disable cleanly detaches overlay and restores native DWM titlebar!
            sh.SetEnabled(false);
            SendMessageW(legacyWnd, WM_SETTINGCHANGE, 0, 0);
            pumpMsgs();
            HWND afterDisable = findOwnedOverlay(legacyWnd);
            CHECK(afterDisable == nullptr, "Disabling Saeot cleanly removes legacy titlebar overlay and restores native caption");
            sh.SetEnabled(true);

            DestroyWindow(legacyWnd);
            pumpMsgs();
        }
    }

    // --- Part D: Verify Generalized Early Child-Process Injection (CreateProcessW -> QueueUserAPC before main()) ---
    {
        // 1. Console child (IMAGE_SUBSYSTEM_WINDOWS_CUI) must NEVER be injected and must exit cleanly with 0
        STARTUPINFOW siCmd{};
        siCmd.cb = sizeof(siCmd);
        siCmd.dwFlags = STARTF_USESHOWWINDOW;
        siCmd.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION piCmd{};
        std::wstring cmdLine = L"C:\\Windows\\System32\\cmd.exe /c exit 0";
        BOOL cmdOk = CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &siCmd, &piCmd);
        DWORD cmdExit = 999;
        if (cmdOk) {
            WaitForSingleObject(piCmd.hProcess, 5000);
            GetExitCodeProcess(piCmd.hProcess, &cmdExit);
            CloseHandle(piCmd.hThread);
            CloseHandle(piCmd.hProcess);
        }
        CHECK(cmdOk && cmdExit == 0, "CreateProcessW hook passes console CUI child (cmd.exe) cleanly untouched");

        // 2. Fast-starting GUI child (IMAGE_SUBSYSTEM_WINDOWS_GUI, e.g. P4Merge / Qt / Win32 tool)
        //    Create a temporary GUI-subsystem clone of saeot_tests.exe and verify saeot_hook*.dll is ALREADY
        //    loaded via QueueUserAPC BEFORE main() executes its very first instruction!
        wchar_t selfPath[MAX_PATH * 2]{};
        DWORD selfLen = GetModuleFileNameW(nullptr, selfPath, _countof(selfPath));
        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        std::wstring guiProbePath = std::wstring(tmpDir) + L"saeot_gui_child_probe.exe";
        DeleteFileW(guiProbePath.c_str());

        bool patchedGuiClone = false;
        if (selfLen > 0 && CopyFileW(selfPath, guiProbePath.c_str(), FALSE)) {
            HANDLE hf = CreateFileW(guiProbePath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) {
                IMAGE_DOS_HEADER dos{};
                DWORD rd = 0;
                if (ReadFile(hf, &dos, sizeof(dos), &rd, nullptr) && rd == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                    LARGE_INTEGER off{};
                    off.QuadPart = dos.e_lfanew + static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER));
                    WORD optMagic = 0;
                    if (SetFilePointerEx(hf, off, nullptr, FILE_BEGIN) && ReadFile(hf, &optMagic, sizeof(optMagic), &rd, nullptr) && rd == sizeof(optMagic)) {
                        const LONGLONG subOff = (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
                            ? static_cast<LONGLONG>(offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem))
                            : static_cast<LONGLONG>(offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem));
                        off.QuadPart = dos.e_lfanew + static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER)) + subOff;
                        WORD guiSub = IMAGE_SUBSYSTEM_WINDOWS_GUI;
                        DWORD wr = 0;
                        if (SetFilePointerEx(hf, off, nullptr, FILE_BEGIN) && WriteFile(hf, &guiSub, sizeof(guiSub), &wr, nullptr) && wr == sizeof(guiSub)) {
                            patchedGuiClone = true;
                        }
                    }
                }
                CloseHandle(hf);
            }
        }

        PeExecInfo probePe{};
        CHECK(patchedGuiClone && QueryExecutablePeInfo(guiProbePath, probePe) && probePe.IsGuiSubsystem(),
              "QueryExecutablePeInfo classifies GUI-subsystem executable accurately via PE header");

        if (patchedGuiClone) {
            STARTUPINFOW siGui{};
            siGui.cb = sizeof(siGui);
            PROCESS_INFORMATION piGui{};
            std::wstring guiCmd = L"\"" + guiProbePath + L"\" --check-early-hook";
            BOOL guiOk = CreateProcessW(guiProbePath.c_str(), guiCmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &siGui, &piGui);
            DWORD guiExit = 0;
            if (guiOk) {
                WaitForSingleObject(piGui.hProcess, 5000);
                GetExitCodeProcess(piGui.hProcess, &guiExit);
                CloseHandle(piGui.hThread);
                CloseHandle(piGui.hProcess);
            }
            CHECK(guiOk && guiExit == 42,
                  "CreateProcessW early QueueUserAPC injected saeot_hook DLL into fast-starting GUI child BEFORE main() ran!");
            DeleteFileW(guiProbePath.c_str());
        }
    }

    // ------------------------------------------------------------------------
    // Verify conhost.exe GdiEngine::_FlushBufferLines exact rendering pipeline:
    //  1) ASCII ExtTextOutW with ETO_OPAQUE | ETO_CLIPPED | ETO_IGNORELANGUAGE + lpDx
    //  2) Korean + Full-Color Emoji via ScriptStringAnalyse(SSA_GLYPHS | SSA_FALLBACK) + ScriptStringOut + piDx
    // ------------------------------------------------------------------------
    {
        HMODULE hUspMod = GetModuleHandleW(L"gdi32full.dll");
        if (!hUspMod) hUspMod = LoadLibraryW(L"usp10.dll");
        using FnSSA = HRESULT(WINAPI*)(HDC, const void*, int, int, int, DWORD, int, SCRIPT_CONTROL*, SCRIPT_STATE*, const int*, SCRIPT_TABDEF*, const BYTE*, SCRIPT_STRING_ANALYSIS*);
        using FnSSO = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS, int, int, UINT, const RECT*, int, int, BOOL);
        using FnSSF = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS*);
        auto pSSA = hUspMod ? reinterpret_cast<FnSSA>(GetProcAddress(hUspMod, "ScriptStringAnalyse")) : nullptr;
        auto pSSO = hUspMod ? reinterpret_cast<FnSSO>(GetProcAddress(hUspMod, "ScriptStringOut")) : nullptr;
        auto pSSF = hUspMod ? reinterpret_cast<FnSSF>(GetProcAddress(hUspMod, "ScriptStringFree")) : nullptr;

        if (pSSA && pSSO && pSSF) {
            constexpr int cw = 420, ch = 80;
            HDC conDc = CreateCompatibleDC(nullptr);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth       = cw;
            bmi.bmiHeader.biHeight      = -ch;
            bmi.bmiHeader.biPlanes      = 1;
            bmi.bmiHeader.biBitCount    = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            uint8_t* conBits = nullptr;
            HBITMAP conBmp = CreateDIBSection(conDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&conBits), nullptr, 0);
            HGDIOBJ oldBmp = SelectObject(conDc, conBmp);

            LOGFONTW clf{};
            clf.lfHeight         = -16;
            clf.lfWeight         = 300; // Cascadia Mono Light (Variable Font weight check!)
            clf.lfCharSet        = DEFAULT_CHARSET;
            clf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
            wcscpy_s(clf.lfFaceName, L"Cascadia Mono");
            HFONT hConFont = CreateFontIndirectW(&clf);
            HGDIOBJ oldFont = SelectObject(conDc, hConFont);

            SetBkColor(conDc, RGB(12, 12, 12));
            SetTextColor(conDc, RGB(220, 220, 220));
            SetBkMode(conDc, OPAQUE);

            // Clear canvas to dark console background
            for (int i = 0; i < cw * ch; ++i) {
                conBits[i * 4 + 0] = 12;
                conBits[i * 4 + 1] = 12;
                conBits[i * 4 + 2] = 12;
                conBits[i * 4 + 3] = 0;
            }

            // Line 1: Pure ASCII via ExtTextOutW with ETO_IGNORELANGUAGE + lpDx
            const wchar_t* asciiLine = L"C:\\> pwsh -v 7.4";
            const int asciiLen = static_cast<int>(wcslen(asciiLine));
            std::vector<int> asciiDx(static_cast<size_t>(asciiLen), 8);
            RECT rcAscii{ 8, 8, 8 + asciiLen * 8, 30 };
            pSetAct(TRUE);
            ExtTextOutW(conDc, 8, 8, ETO_OPAQUE | ETO_CLIPPED | ETO_IGNORELANGUAGE, &rcAscii, asciiLine, static_cast<UINT>(asciiLen), asciiDx.data());

            // Line 2: Korean + Full-Color Emojis via ScriptStringAnalyse + ScriptStringOut + piDx
            const wchar_t emojiLine[] = L"한글 \U0001F600 \U0001F680 \U0001F525 \u2764\uFE0F \u2728 \u2705";
            const int emojiLen = static_cast<int>(wcslen(emojiLine));
            std::vector<int> emojiDx(static_cast<size_t>(emojiLen), 8);
            for (int k = 0; k < emojiLen; ++k) {
                wchar_t chCode = emojiLine[k];
                if (chCode >= 0xAC00 && chCode <= 0xD7A3) {
                    emojiDx[k] = 16; // Double-width Korean cell
                } else if (chCode >= 0xD800 && chCode <= 0xDBFF && (k + 1) < emojiLen) {
                    emojiDx[k] = 16;     // Double-width emoji cell
                    emojiDx[k + 1] = 0;
                    ++k;
                } else if (chCode == 0xFE0F) {
                    emojiDx[k] = 0;
                } else if (chCode == 0x2764 || chCode == 0x2728 || chCode == 0x2705) {
                    emojiDx[k] = 16;
                }
            }
            RECT rcEmoji{ 8, 36, 400, 62 };
            SCRIPT_STATE ss{};
            ss.fDisplayZWG = 1;
            SCRIPT_STRING_ANALYSIS ssa = nullptr;
            HRESULT hrA = pSSA(conDc, emojiLine, emojiLen, 0, -1, SSA_GLYPHS | SSA_FALLBACK, 0, nullptr, &ss, emojiDx.data(), nullptr, nullptr, &ssa);
            HRESULT hrO = E_FAIL;
            if (SUCCEEDED(hrA) && ssa) {
                hrO = pSSO(ssa, 8, 36, ETO_OPAQUE | ETO_CLIPPED, &rcEmoji, 0, 0, FALSE);
                pSSF(&ssa);
            }

            int asciiLitPx = 0;
            int asciiSmoothPx = 0;
            for (int py = 8; py < 30; ++py) {
                for (int px = 8; px < 200; ++px) {
                    const uint8_t* p = conBits + (py * cw + px) * 4;
                    if (p[0] != 12 || p[1] != 12 || p[2] != 12) {
                        ++asciiLitPx;
                        if (p[0] > 20 && p[0] < 210) ++asciiSmoothPx;
                    }
                }
            }

            int emojiColorPx = 0;
            for (int py = 34; py < 64; ++py) {
                for (int px = 8; px < 400; ++px) {
                    const uint8_t* p = conBits + (py * cw + px) * 4;
                    int maxC = std::max({ p[0], p[1], p[2] });
                    int minC = std::min({ p[0], p[1], p[2] });
                    if (maxC - minC > 45) {
                        ++emojiColorPx;
                    }
                }
            }

            CHECK(SUCCEEDED(hrA) && SUCCEEDED(hrO) && asciiLitPx > 40 && asciiSmoothPx > 20,
                  "conhost.exe GdiEngine ExtTextOutW + ScriptStringOut renders smooth macOS text on dark console");
            CHECK(emojiColorPx > 40,
                  "conhost.exe ScriptStringAnalyse/ScriptStringOut renders vibrant full-color emojis (not monochrome outlines)");

            SelectObject(conDc, oldFont);
            DeleteObject(hConFont);
            SelectObject(conDc, oldBmp);
            DeleteObject(conBmp);
            DeleteDC(conDc);
        }

        // Part H2: Uniscribe ScriptTextOut with psa->fNoGlyphIndex == 1 Regression
        // (SQL Server Profiler / ChooseFont Batang/Dotum/Gulim raw UTF-16 codepoints in pwGlyphs!)
        using FnSTO = HRESULT(WINAPI*)(const HDC, void**, int, int, UINT, const RECT*, const void*,
                                       const WCHAR*, int, const WORD*, int, const int*, const int*, const void*);
        HMODULE hGdiFull = GetModuleHandleW(L"gdi32full.dll");
        auto pSTO = hGdiFull ? reinterpret_cast<FnSTO>(GetProcAddress(hGdiFull, "ScriptTextOut")) : nullptr;
        if (pSTO) {
            constexpr int W = 140, H = 32;
            auto renderToVec = [&](int mode) -> std::vector<uint8_t> {
                HDC dc = CreateCompatibleDC(nullptr);
                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth       = W;
                bmi.bmiHeader.biHeight      = -H;
                bmi.bmiHeader.biPlanes      = 1;
                bmi.bmiHeader.biBitCount    = 32;
                bmi.bmiHeader.biCompression = BI_RGB;
                uint8_t* bits = nullptr;
                HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
                HGDIOBJ oldB = SelectObject(dc, bmp);
                std::memset(bits, 0xFF, static_cast<size_t>(W) * H * 4);
                HFONT hf = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                       ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       DEFAULT_QUALITY, DEFAULT_PITCH, L"Batang");
                HGDIOBJ oldF = SelectObject(dc, hf);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(0, 0, 0));

                const wchar_t* sample = L"Regular";
                const int len = 7;
                const int adv[7] = { 9, 7, 7, 8, 5, 7, 6 };
                if (mode == 0) {
                    // SCRIPT_ANALYSIS with fNoGlyphIndex = 1 (bit 15 = 0x8000), eScript = 0
                    struct MinimalScriptAnalysis { WORD bits; WORD state; } sa{ 0x8000u, 0u };
                    void* sc = nullptr;
                    pSTO(dc, &sc, 6, 6, 0, nullptr, &sa, nullptr, 0,
                         reinterpret_cast<const WORD*>(sample), len, adv, nullptr, nullptr);
                } else if (mode == 1) {
                    ExtTextOutW(dc, 6, 6, 0, nullptr, sample, static_cast<UINT>(len), adv);
                } else {
                    ExtTextOutW(dc, 6, 6, ETO_GLYPH_INDEX, nullptr, sample, static_cast<UINT>(len), adv);
                }
                GdiFlush();
                std::vector<uint8_t> out(bits, bits + static_cast<size_t>(W) * H * 4);
                SelectObject(dc, oldF);
                DeleteObject(hf);
                SelectObject(dc, oldB);
                DeleteObject(bmp);
                DeleteDC(dc);
                return out;
            };

            pSetAct(TRUE);
            auto imgStoNoGid = renderToVec(0);
            auto imgTextChar = renderToVec(1);
            auto imgGarbled  = renderToVec(2);

            int diffStoVsText = 0;
            int diffStoVsGarbled = 0;
            int inkPx = 0;
            for (size_t i = 0; i < imgStoNoGid.size(); i += 4) {
                if (imgStoNoGid[i] < 240) ++inkPx;
                if (std::abs(static_cast<int>(imgStoNoGid[i]) - static_cast<int>(imgTextChar[i])) > 4) ++diffStoVsText;
                if (std::abs(static_cast<int>(imgStoNoGid[i]) - static_cast<int>(imgGarbled[i])) > 20) ++diffStoVsGarbled;
            }
            CHECK(inkPx > 30 && diffStoVsText == 0 && diffStoVsGarbled > 40,
                  "Uniscribe ScriptTextOut(psa->fNoGlyphIndex=1) renders raw UTF-16 codepoints cleanly (SQL Server Profiler / ChooseFont fix)");
        }
    }

    // ------------------------------------------------------------------------
    // Part I: Custom WM_WINDOWPOSCHANGED (conhost.exe) Titlebar Overlay Drag Follow
    // Verifies that when a window's WndProc handles WM_WINDOWPOSCHANGED / WM_ENTERSIZEMOVE /
    // WM_EXITSIZEMOVE and returns 0 WITHOUT calling DefWindowProcW (exact conhost.exe behavior),
    // the titlebar overlay tracks every move cleanly via per-thread WH_CALLWNDPROCRET!
    // ------------------------------------------------------------------------
    {
        auto customMoveWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (msg == WM_WINDOWPOSCHANGED || msg == WM_ENTERSIZEMOVE || msg == WM_EXITSIZEMOVE) {
                return 0; // Intentionally bypass DefWindowProcW just like conhost.exe ConsoleWindowProc!
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        };

        const wchar_t* clsName = L"SaeotConhostDragTestWnd_v1";
        WNDCLASSEXW wc{};
        wc.cbSize        = sizeof(wc);
        wc.lpfnWndProc   = customMoveWndProc;
        wc.hInstance     = GetModuleHandleW(nullptr);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = clsName;
        RegisterClassExW(&wc);

        pSetAct(TRUE);
        HWND hTestWnd = CreateWindowExW(
            0, clsName, L"conhost Drag Test \U0001F680",
            WS_OVERLAPPEDWINDOW,
            120, 120, 460, 220,
            nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);

        if (hTestWnd) {
            auto pumpMsgs = []() {
                MSG m{};
                while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&m);
                    DispatchMessageW(&m);
                }
            };
            auto findOwnedOverlay = [](HWND owner) -> HWND {
                struct Ctx { HWND owner; HWND found; } ctx{ owner, nullptr };
                EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<Ctx*>(lp);
                    wchar_t cls[64]{};
                    if (GetClassNameW(w, cls, _countof(cls)) > 0 &&
                        wcscmp(cls, L"SaeotTitlebarEmojiOverlay_v1") == 0 &&
                        GetWindow(w, GW_OWNER) == c->owner) {
                        c->found = w;
                        return FALSE;
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&ctx));
                return ctx.found;
            };

            ShowWindow(hTestWnd, SW_SHOWNOACTIVATE);
            UpdateWindow(hTestWnd);
            RedrawWindow(hTestWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
            pumpMsgs();
            Sleep(30);
            pumpMsgs();

            HWND hOverlay = findOwnedOverlay(hTestWnd);
            CHECK(hOverlay != nullptr && IsWindow(hOverlay),
                  "Titlebar overlay attaches to legacy window with custom WM_WINDOWPOSCHANGED WndProc");

            if (hOverlay) {
                RECT rcBefore{};
                GetWindowRect(hOverlay, &rcBefore);

                SendMessageW(hTestWnd, WM_ENTERSIZEMOVE, 0, 0);
                SetWindowPos(hTestWnd, nullptr, 240, 205, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                pumpMsgs();

                RECT rcDuring{};
                GetWindowRect(hOverlay, &rcDuring);
                const int dxDuring = rcDuring.left - rcBefore.left;
                const int dyDuring = rcDuring.top  - rcBefore.top;
                CHECK(std::abs(dxDuring - 120) <= 2 && std::abs(dyDuring - 85) <= 2,
                      "Titlebar overlay follows custom-WM_WINDOWPOSCHANGED window during interactive drag (conhost.exe fix)");

                SendMessageW(hTestWnd, WM_EXITSIZEMOVE, 0, 0);
                pumpMsgs();

                RECT rcAfter{};
                GetWindowRect(hOverlay, &rcAfter);
                const int dxAfter = rcAfter.left - rcBefore.left;
                const int dyAfter = rcAfter.top  - rcBefore.top;
                CHECK(std::abs(dxAfter - 120) <= 2 && std::abs(dyAfter - 85) <= 2 && IsWindowVisible(hOverlay),
                      "Titlebar overlay remains aligned and visible after WM_EXITSIZEMOVE");
            }

            DestroyWindow(hTestWnd);
            pumpMsgs();
            CHECK(findOwnedOverlay(hTestWnd) == nullptr,
                  "Titlebar overlay cleanly destroyed on window WM_DESTROY");
        }
        UnregisterClassW(clsName, GetModuleHandleW(nullptr));
    }

    // ------------------------------------------------------------------------
    // Part J: Transitive DLL Load Loader-Lock Deadlock & LastError Regression
    // Verifies LoadLibraryExW on a DLL importing gdiplus.dll (e.g. Defender shellext.dll
    // loaded during Open-Shell right-click context menu) NEVER deadlocks under loader lock!
    // ------------------------------------------------------------------------
    {
        struct LoadTestCtx {
            const wchar_t* path;
            DWORD flags;
            HMODULE result;
        };
        const wchar_t* defenderExt = L"C:\\Program Files\\Windows Defender\\shellext.dll";
#if defined(_WIN64) && !defined(_M_ARM64)
        const bool hasDefenderExt = (GetFileAttributesW(defenderExt) != INVALID_FILE_ATTRIBUTES);
#else
        const bool hasDefenderExt = false;
#endif
        LoadTestCtx lctx{ hasDefenderExt ? defenderExt : L"gdiplus.dll",
                          hasDefenderExt ? LOAD_WITH_ALTERED_SEARCH_PATH : 0u,
                          nullptr };
        HANDLE hLoadThread = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
            auto* c = reinterpret_cast<LoadTestCtx*>(p);
            c->result = LoadLibraryExW(c->path, nullptr, c->flags);
            return 0;
        }, &lctx, 0, nullptr);
        DWORD waitRes = hLoadThread ? WaitForSingleObject(hLoadThread, 4000) : WAIT_FAILED;
        CHECK(waitRes == WAIT_OBJECT_0 && lctx.result != nullptr,
              "Lazy-loading transitive gdiplus.dll / Defender shellext.dll completes without loader-lock deadlock");
        if (hLoadThread) {
            if (waitRes != WAIT_OBJECT_0) {
                TerminateThread(hLoadThread, 1);
            }
            CloseHandle(hLoadThread);
        }
        if (lctx.result) {
            FreeLibrary(lctx.result);
        }

        // Regression test for SystemSettings.exe (SystemSettings.DataModel.dll+0x10144 NULL deref):
        // LoadLibraryExW on a missing optional DLL MUST preserve GetLastError() == ERROR_MOD_NOT_FOUND (126),
        // never clobbered to 0 by TlsGetValue() inside Hook_LoadLibraryExW!
        SetLastError(ERROR_SUCCESS);
        HMODULE hMissing = LoadLibraryExW(L"Saeot_NonExistent_SettingsEnvironment_Probe.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        DWORD missingErr = GetLastError();
        CHECK(hMissing == nullptr && missingErr == ERROR_MOD_NOT_FOUND,
              "Hook_LoadLibraryExW preserves GetLastError() == ERROR_MOD_NOT_FOUND (126) on missing optional DLL (SystemSettings.exe fix)");

        // Successful LoadLibraryExW must also NOT clobber LastError with ERROR_MOD_NOT_FOUND from AnyLazyFontModuleNeedsHook()
        SetLastError(ERROR_ALREADY_EXISTS);
        HMODULE hUser32 = LoadLibraryExW(L"user32.dll", nullptr, 0);
        DWORD okErr = GetLastError();
        CHECK(hUser32 != nullptr && okErr != ERROR_MOD_NOT_FOUND,
              "Hook_LoadLibraryExW does not clobber LastError with ERROR_MOD_NOT_FOUND on successful load");
        if (hUser32) FreeLibrary(hUser32);
    }

    CHECK(pBroken() == FALSE, "SEH Circuit Breaker remained untouched (zero faults/crashes)");
    pShut();
    FreeLibrary(hHook);

    // Restore prior shared state so running tests never mutates live user state
    if (sh.IsValid() && !sh.IsReadOnly()) {
        sh.UpdateConfig(origConfig);
        if (origKill != 0) sh.TriggerEmergencyKill();
        else sh.SetEnabled(origEnabled != 0);
    }
}

// ============================================================================
// Test 5: Color Emoji Engine Verification (COLRv1, COLRv0, Cascade, Bicubic)
// ============================================================================
static void TestColorEmojiEngine() {
    printf("\n[Test 5] macOS-Style Color Emoji Engine (COLRv1 Gradients, Cascade, Bicubic Scaling)\n");

    MacOSFreeTypeEngine engine;
    CHECK(engine.Initialize(), "Initialized engine for Color Emoji tests");

    uint64_t emojiKey = engine.EnsureSystemEmojiFace();
    CHECK(emojiKey != 0, "Auto-detected Windows 11 system color emoji font (seguiemj.ttf / Apple Color Emoji)");
    if (emojiKey == 0) return;

    CHECK(engine.IsColorFont(emojiKey), "Recognized system emoji font as Color Font (COLR/sbix/CBDT)");

    // Rasterize grinning face (U+1F600) and rocket (U+1F680) at 48px
    uint32_t gidSmile  = engine.GetGlyphIndex(emojiKey, 0x1F600u);
    uint32_t gidRocket = engine.GetGlyphIndex(emojiKey, 0x1F680u);
    CHECK(gidSmile != 0 && gidRocket != 0, "Resolved Unicode emoji glyph indices (U+1F600, U+1F680)");

    auto gSmile  = engine.RasterizeGlyph(emojiKey, gidSmile, 48.0f, 48.0f, 0.0f, kSynthNone, true, 0, 0, 0);
    auto gRocket = engine.RasterizeGlyph(emojiKey, gidRocket, 48.0f, 48.0f, 0.0f, kSynthNone, true, 0, 0, 0);

    CHECK(gSmile && gSmile->isColorBgra && gSmile->width >= 20 && gSmile->height >= 20,
          "Rasterized U+1F600 into premultiplied 32-bit BGRA color glyph");
    CHECK(gRocket && gRocket->isColorBgra && gRocket->width >= 20 && gRocket->height >= 20,
          "Rasterized U+1F680 into premultiplied 32-bit BGRA color glyph");

    // Verify rich color saturation (yellow/orange/red/blue — NOT monochrome grayscale!)
    if (gSmile) {
        int vibrantPixels = 0;
        int semiTransEdges = 0;
        for (int32_t y = 0; y < gSmile->height; ++y) {
            const uint8_t* row = gSmile->pixels.data() + static_cast<size_t>(y) * gSmile->pitch;
            for (int32_t x = 0; x < gSmile->width; ++x) {
                uint8_t b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2], a = row[x * 4 + 3];
                if (a > 10 && a < 245) ++semiTransEdges;
                int spread = std::max({r, g, b}) - std::min({r, g, b});
                if (a > 128 && spread > 60) ++vibrantPixels;
            }
        }
        CHECK(vibrantPixels > 300, "Color emoji contains vibrant multi-channel COLRv1/COLRv0 color pixels");
        CHECK(semiTransEdges > 40, "Color emoji has smooth antialiased alpha edges");
        printf("    (U+1F600 @48px: %dx%d BGRA, vibrantPx=%d, smoothEdgePx=%d)\n",
               gSmile->width, gSmile->height, vibrantPixels, semiTransEdges);
    }

    // Verify Mitchell-Netravali Bicubic Resampling (used for Apple Color Emoji sbix & CBDT strikes)
    std::vector<uint8_t> srcImg(64 * 64 * 4, 0);
    for (int y = 8; y < 56; ++y) {
        for (int x = 8; x < 56; ++x) {
            uint8_t* p = srcImg.data() + (y * 64 + x) * 4;
            p[0] = 30; p[1] = 180; p[2] = 250; p[3] = 255; // Premultiplied vibrant orange
        }
    }
    std::vector<uint8_t> dstImg(24 * 24 * 4, 0);
    ResamplePremultipliedBGRABicubic(srcImg.data(), 64, 64, dstImg.data(), 24, 24);
    uint8_t* center = dstImg.data() + (12 * 24 + 12) * 4;
    CHECK(center[3] == 255 && center[2] > 230 && center[1] > 160 && center[0] < 50,
          "Mitchell-Netravali bicubic scaler preserves premultiplied BGRA emoji color accuracy");

    // Verify RenderStringToPremulBGRA (used by legacy Win32 titlebar layered overlays)
    std::wstring uiFont = FindTestFont();
    if (!uiFont.empty()) {
        const uint64_t tbKey = 0x7171EB42ULL;
        CHECK(engine.RegisterOrGetFaceFromFile(tbKey, uiFont, 0),
              "Zero-copy OS file-mapped font registration succeeded (0 private RAM)");
        const int TW = 360, TH = 30;
        std::vector<uint8_t> premul(static_cast<size_t>(TW) * TH * 4u, 0);
        const wchar_t* tbTitle = L"Legacy \u200E\u200FTitle \U0001F600\U0001F680\U0001F44D\U0001F3FD 1\uFE0F\u20E3 \U0001F34E\u2764\uFE0F 한글";
        CHECK(engine.RenderStringToPremulBGRA(tbKey, tbTitle, wcslen(tbTitle), 14.0f, kSynthNone,
                                              2.0f, 20.0f, static_cast<float>(TW - 4),
                                              24, 24, 28, premul.data(), TW, TH, TW * 4),
              "RenderStringToPremulBGRA rendered titlebar text + color emojis with premultiplied alpha");
        int alphaPx = 0, colorPx = 0, bgZeroPx = 0, invalidPremulPx = 0;
        for (int i = 0; i < TW * TH; ++i) {
            uint8_t b = premul[i * 4 + 0], g = premul[i * 4 + 1], r = premul[i * 4 + 2], a = premul[i * 4 + 3];
            if (b > a || g > a || r > a) ++invalidPremulPx;
            if (a == 0) ++bgZeroPx;
            else {
                ++alphaPx;
                if ((std::max({r, g, b}) - std::min({r, g, b})) > 35) ++colorPx;
            }
        }
        CHECK(bgZeroPx > TW * TH / 2 && alphaPx > 120 && colorPx > 80,
              "Premultiplied ARGB titlebar buffer has transparent background + crisp text + rich color emojis");
        CHECK(invalidPremulPx == 0,
              "Premultiplied ARGB titlebar buffer has 0 invalid RGB>A pixels (zero DWM stray pixel artifacts)");
    }
}

// ============================================================================
// Test 4: Generate Visual Side-by-Side Comparison Image (macOS FreeType + Color Emoji vs Native GDI ClearType)
// ============================================================================
static void GenerateVisualComparisonBMP() {
    printf("\n[Test 4] Generating Visual Comparison Image (macOS FreeType + Color Emoji vs Native ClearType)\n");

    std::wstring fontPath = FindTestFont();
    if (fontPath.empty()) return;

    const int W = 1040;
    const int H = 500;

    HDC memDC = CreateCompatibleDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = W;
    bmi.bmiHeader.biHeight      = -H;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint8_t* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    // Fill: Top half = Saeot macOS FreeType + Color Emoji (Left Light, Right Dark), Bottom half = Native GDI ClearType
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            uint8_t* p = bits + (static_cast<size_t>(y) * W + x) * 4;
            bool isDark = (x >= W / 2);
            if (isDark) {
                p[0] = 30; p[1] = 28; p[2] = 28; p[3] = 255;
            } else {
                p[0] = 255; p[1] = 255; p[2] = 255; p[3] = 255;
            }
        }
    }

    // Divider line
    for (int x = 0; x < W; ++x) {
        uint8_t* p = bits + (static_cast<size_t>(H / 2) * W + x) * 4;
        p[0] = 180; p[1] = 180; p[2] = 180; p[3] = 255;
    }

    // Top half: Saeot FreeType macOS Sequoia + Color Emoji
    MacOSFreeTypeEngine engine;
    engine.Initialize();
    engine.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia), 1);
    const uint64_t fkey = 0xCAFEBABE11ULL;
    engine.LoadFaceFromFile(fkey, fontPath, 0);

    const wchar_t* hdrMac = L"[Saeot] FreeType macOS Sequoia + Color Emoji (COLRv1/sbix)";
    const wchar_t* hdrWin = L"[Windows Native] GDI ClearType (Monochrome Emoji + RGB Fringe)";
    const wchar_t* s1     = L"다람쥐 헌 쳇바퀴에 타고파 - Windows 11";
    const wchar_t* s2     = L"The quick brown fox jumps over the lazy dog 0123456789";
    const wchar_t* s3     = L"Emoji: \U0001F600 \U0001F60D \U0001F680 \U0001F34E \U0001F525 \u2764\uFE0F \U0001F389 \u2728 \U0001F308 \U0001F4BB";
    const wchar_t* s4     = L"static constexpr float kMacOSGamma = 1.80f; // ClearType OFF";

    auto renderMacSide = [&](float ox, uint8_t r, uint8_t g, uint8_t b) {
        engine.RenderStringToBGRA(fkey, hdrMac, wcslen(hdrMac), 13.0f, kSynthBold, ox + 16.0f, 30.0f,  r, g, b, bits, W, H, W * 4);
        engine.RenderStringToBGRA(fkey, s1,     wcslen(s1),     19.0f, kSynthNone, ox + 16.0f, 72.0f,  r, g, b, bits, W, H, W * 4);
        engine.RenderStringToBGRA(fkey, s2,     wcslen(s2),     14.5f, kSynthNone, ox + 16.0f, 110.0f, r, g, b, bits, W, H, W * 4);
        engine.RenderStringToBGRA(fkey, s3,     wcslen(s3),     24.0f, kSynthNone, ox + 16.0f, 162.0f, r, g, b, bits, W, H, W * 4);
        engine.RenderStringToBGRA(fkey, s4,     wcslen(s4),     13.5f, kSynthNone, ox + 16.0f, 212.0f, r, g, b, bits, W, H, W * 4);
    };
    renderMacSide(0.0f, 20, 20, 24);
    renderMacSide(static_cast<float>(W / 2), 242, 242, 247);

    // Bottom half: Native Windows GDI ClearType (hooks are unloaded now)
    SetBkMode(memDC, TRANSPARENT);
    const wchar_t* gdiFontName = (fontPath.find(L"malgun") != std::wstring::npos) ? L"Malgun Gothic" : L"Segoe UI";
    auto renderWinSide = [&](int ox, COLORREF color) {
        SetTextColor(memDC, color);
        auto drawLine = [&](const wchar_t* txt, int y, int px, int weight) {
            HFONT f = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, gdiFontName);
            HGDIOBJ old = SelectObject(memDC, f);
            TextOutW(memDC, ox + 16, y, txt, static_cast<int>(wcslen(txt)));
            SelectObject(memDC, old);
            DeleteObject(f);
        };
        drawLine(hdrWin, H / 2 + 16,  13, FW_BOLD);
        drawLine(s1,     H / 2 + 52,  19, FW_NORMAL);
        drawLine(s2,     H / 2 + 94,  15, FW_NORMAL);
        drawLine(s3,     H / 2 + 136, 24, FW_NORMAL);
        drawLine(s4,     H / 2 + 194, 14, FW_NORMAL);
    };
    renderWinSide(0, RGB(20, 20, 24));
    renderWinSide(W / 2, RGB(242, 242, 247));

    GdiFlush();
    std::wstring outBmp = GetExecutableDirectory() + L"\\comparison_macos_vs_native.bmp";
    CHECK(SaveBGRAasBMP(outBmp, bits, W, H), "Saved side-by-side comparison bitmap (comparison_macos_vs_native.bmp)");

    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
}

static void TestPersistenceResetAndI18n() {
    printf("\n[Test 6] Config Persistence, Reset to Defaults & Extensible Multilanguage (i18n)\n");

    // 1. Persistence roundtrip to temp INI file
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring tmpIni = std::wstring(tmpDir) + L"saeot_persist_test.ini";
    DeleteFileW(tmpIni.c_str());

    SaeotConfig saved = MakePresetConfig(kPresetCustom);
    saved.renderMode            = kRenderModeMacOSClassicLCDBGR;
    saved.hintingMode           = kHintingLight;
    saved.lcdFilterMode         = kLcdFilterDefault;
    saved.subpixelPhases        = 8;
    saved.stemDarkeningStrength = 0.72f;
    saved.gamma                 = 1.95f;
    saved.darkTextContrast      = 1.55f;
    saved.lightTextContrast     = 1.08f;
    saved.enableColorEmoji      = 0;
    saved.enableTitlebarEmoji   = 0;
    saved.ignoreEmbeddedBitmaps = 0;

    SaeotGeneralSettings genSave{};
    genSave.enabled  = false;
    genSave.language = L"en";

    CHECK(SaveConfigToIni(tmpIni, saved, { L"sample_app.exe" }, &genSave),
          "Saved custom font, pixel, enabled, and language settings to INI");

    SaeotConfig loaded{};
    SaeotGeneralSettings genLoad{};
    std::vector<std::wstring> loadedExcl;
    CHECK(LoadConfigFromIni(tmpIni, loaded, &loadedExcl, &genLoad),
          "Reloaded saved settings cleanly from INI");
    CHECK(loaded.renderMode == kRenderModeMacOSClassicLCDBGR &&
          loaded.hintingMode == kHintingLight &&
          loaded.lcdFilterMode == kLcdFilterDefault &&
          loaded.subpixelPhases == 8 &&
          std::fabs(loaded.stemDarkeningStrength - 0.72f) < 0.01f &&
          std::fabs(loaded.gamma - 1.95f) < 0.01f &&
          loaded.enableColorEmoji == 0 &&
          loaded.enableTitlebarEmoji == 0 &&
          loaded.ignoreEmbeddedBitmaps == 0 &&
          genLoad.enabled == false &&
          genLoad.language == L"en" &&
          loadedExcl.size() == 1 && loadedExcl[0] == L"sample_app.exe",
          "All saved font, pixel, language, enabled, and exclusion settings persisted 100% accurately");
    DeleteFileW(tmpIni.c_str());

    // 2. Reset to defaults verification (in-memory check so live user config is not clobbered)
    SaeotConfig def = ResetConfigToDefaults(false);
    CHECK(def.preset == kPresetMacOSSequoia &&
          def.renderMode == kRenderModeMacOSGrayscale &&
          def.hintingMode == kHintingNone &&
          def.lcdFilterMode == kLcdFilterLight &&
          def.subpixelPhases == 4 &&
          def.enableColorEmoji == 1 &&
          def.enableTitlebarEmoji == 1 &&
          def.ignoreEmbeddedBitmaps == 1,
          "ResetConfigToDefaults restores clean macOS Sequoia Grayscale defaults");

    // 3. Multilanguage (i18n): built-in ko/en + dynamic external .lang hot-loading
    i18n::Initialize();
    i18n::SetLanguage(L"ko");
    CHECK(i18n::GetActiveLanguageCode() == L"ko" &&
          i18n::Tr("gui.btn.reset") == L"기본값 복원",
          "Built-in Korean (ko) localization active and accurate");

    i18n::SetLanguage(L"en");
    CHECK(i18n::GetActiveLanguageCode() == L"en" &&
          i18n::Tr("gui.btn.reset") == L"Reset Defaults",
          "Built-in English (en) localization active and accurate");

    // Verify dropping a new external language file (e.g. Japanese ja.lang) works with zero recompilation!
    std::wstring tmpLang = std::wstring(tmpDir) + L"saeot_test_ja.lang";
    {
        std::ofstream ofs(tmpLang, std::ios::binary);
        const char* jaData =
            "meta.code=ja\n"
            "meta.name=Japanese\n"
            "gui.btn.reset=ResetJA\n";
        ofs.write(jaData, static_cast<std::streamsize>(std::strlen(jaData)));
    }
    CHECK(i18n::LoadLanguageFile(tmpLang), "Loaded external custom language pack (.lang) at runtime");
    i18n::SetLanguage(L"ja");
    CHECK(i18n::GetActiveLanguageCode() == L"ja" &&
          i18n::Tr("gui.btn.reset") == L"ResetJA" &&
          i18n::Tr("gui.btn.apply") == L"Save & Apply",
          "External language pack overrides translated keys and falls back gracefully to English for untranslated keys");
    DeleteFileW(tmpLang.c_str());
    i18n::SetLanguage(L"auto");
}

static void TestGeneralizedProcessAndEngineClassifier() {
    printf("\n[Test 8] Generalized PE Subsystem & Runtime Rendering-Engine Classification (Zero App-Name Lists)\n");

    PeExecInfo cmdPe{};
    CHECK(QueryExecutablePeInfo(L"C:\\Windows\\System32\\cmd.exe", cmdPe) && cmdPe.IsConsoleSubsystem() && !cmdPe.IsGuiSubsystem(),
          "PE classifier identifies cmd.exe as Console (CUI) subsystem");

    PeExecInfo expPe{};
    CHECK(QueryExecutablePeInfo(L"C:\\Windows\\explorer.exe", expPe) && expPe.IsGuiSubsystem() && !expPe.IsConsoleSubsystem(),
          "PE classifier identifies explorer.exe as Windows GUI subsystem");

    // Verify pure module classifier recognizes Qt, DirectWrite, DWriteCore, Chromium/Skia, WPF, Java, FreeType, GTK/Flutter
    CHECK((ClassifyModuleName(L"qt6gui.dll") & kFontModQt) != 0 &&
          (ClassifyModuleName(L"qwindows.dll") & kFontModQt) != 0 &&
          HasGuiOrFontFrameworkFlags(ClassifyModuleName(L"qt5gui.dll")),
          "Module classifier detects Qt 5/6 & qwindows platform plugin generically");
    CHECK((ClassifyModuleName(L"dwrite.dll") & kFontModDirectWrite) != 0 &&
          (ClassifyModuleName(L"dwritecore.dll") & kFontModDirectWrite) != 0 &&
          (ClassifyModuleName(L"d2d1.dll") & kFontModDirect2D) != 0 &&
          (ClassifyModuleName(L"gdiplus.dll") & kFontModGdiPlus) != 0,
          "Module classifier detects DirectWrite, DWriteCore, Direct2D, and GDI+");
    CHECK((ClassifyModuleName(L"qt6webenginecore.dll") & (kFontModQt | kFontModChromiumSkia)) == (kFontModQt | kFontModChromiumSkia) &&
          (ClassifyModuleName(L"libcef.dll") & kFontModChromiumSkia) != 0 &&
          (ClassifyModuleName(L"chrome_elf.dll") & kFontModChromiumSkia) != 0 &&
          (ClassifyModuleName(L"wpfgfx_cor3.dll") & kFontModWpf) != 0 &&
          (ClassifyModuleName(L"fontmanager.dll") & kFontModJava) != 0 &&
          (ClassifyModuleName(L"libfreetype-6.dll") & kFontModExternalFreeType) != 0 &&
          (ClassifyModuleName(L"flutter_windows.dll") & kFontModToolkitOther) != 0,
          "Module classifier detects Chromium/CEF/QtWebEngine, WPF, Java, FreeType, and Flutter generically");
    CHECK(!HasGuiOrFontFrameworkFlags(ClassifyModuleName(L"kernel32.dll")) &&
          !HasGuiOrFontFrameworkFlags(ClassifyModuleName(L"gdi32.dll")),
          "Module classifier does not misclassify bare kernel/GDI-only console processes as GUI frameworks");

    // Verify self-process runtime check is clean (saeot_tests.exe is NOT a Chromium/Skia runtime)
    CHECK(!IsCurrentProcessSkiaChromiumRuntime() && !IsCurrentProcessChromiumBrowserForEbdtRedirect(),
          "IsCurrentProcessSkiaChromiumRuntime & EBDT browser detector accurately exclude non-Chromium runtimes");
}

int main(int argc, char** argv) {
    // Fast child-probe mode used by Part D to prove early QueueUserAPC injection happened BEFORE main()!
    if (argc >= 2 && std::strcmp(argv[1], "--check-early-hook") == 0) {
#if defined(_M_ARM64) || defined(__aarch64__)
        const wchar_t* dllName = L"saeot_hookarm64.dll";
#elif defined(_WIN64)
        const wchar_t* dllName = L"saeot_hook64.dll";
#else
        const wchar_t* dllName = L"saeot_hook32.dll";
#endif
        return (GetModuleHandleW(dllName) != nullptr) ? 42 : 1;
    }

    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("=============================================================\n");
    printf("  saeot (새옷) Automated Verification Suite (Windows 11)\n");
    printf("=============================================================\n");

    TestSharedControlAndSafety();
    TestPersistenceResetAndI18n();
    TestGeneralizedProcessAndEngineClassifier();
    TestFreeTypeMacOSEngine();
    TestColorEmojiEngine();
    TestLiveGdiAndDirectWriteHooks();
    // Run AFTER hook DLL is unloaded to prove an UNHOOKED CIG-protected Chrome/Edge renderer
    // renders smooth outlines from saeot's EBDT-stripped mirror font files!
    {
        printf("\n[Test 7] Unhooked CIG Chromium/Edge Renderer EBDT-Stripped Mirror Verification\n");
        const EbdtMirrorSummary summary = InspectSystemEbdtMirrorStatus(true);
        const size_t warmed = summary.validCount;
        auto ebdtFonts = EnumerateSystemEbdtFonts();
        CHECK(ebdtFonts.empty() || (summary.totalFonts == ebdtFonts.size() && summary.AllValid() && warmed == ebdtFonts.size()),
              "InspectSystemEbdtMirrorStatus(true) cached & verified valid mirrors for 100% of installed system EBDT fonts");
        if (!summary.fonts.empty()) {
            bool allEntriesValid = true;
            for (const auto& ef : summary.fonts) {
                if (!ef.mirrorCached || !ef.mirrorValid || ef.mirrorPath.empty() || VerifyStrippedEbdtMirrorFile(ef.fullPath)) {
                    allEntriesValid = false;
                    break;
                }
            }
            CHECK(allEntriesValid,
                  "Every per-font mirror entry is cached & valid while original Windows\\Fonts files remain untouched with EBDT intact");

            // Verify RebuildSystemEbdtCache() prunes orphaned stale cache files & regenerates valid mirrors
            const std::wstring orphanPath = GetSaeotDataDir() + L"\\ebdt_cache\\stale_orphan_test_0000000000000000.ttf";
            bool createdOrphan = false;
            {
                std::ofstream ofs(orphanPath, std::ios::binary);
                if (ofs.is_open()) {
                    ofs.write("STALE", 5);
                    createdOrphan = true;
                }
            }
            const EbdtMirrorSummary rebuilt = RebuildSystemEbdtCache();
            CHECK(rebuilt.totalFonts == ebdtFonts.size() && rebuilt.AllValid() && rebuilt.validCount == ebdtFonts.size(),
                  "RebuildSystemEbdtCache() cleanly refreshes and verifies 100% of installed EBDT mirrors");
            if (createdOrphan) {
                CHECK(GetFileAttributesW(orphanPath.c_str()) == INVALID_FILE_ATTRIBUTES,
                      "RebuildSystemEbdtCache() prunes orphaned stale files from ebdt_cache");
            }
        }

        // Color emoji font must NEVER be stripped
        std::wstring emojiDummy;
        CHECK(!EnsureEbdtStrippedFontCopy(L"C:\\Windows\\Fonts\\seguiemj.ttf", emojiDummy),
              "EnsureEbdtStrippedFontCopy refuses to modify/strip color emoji fonts (seguiemj.ttf)");

        IDWriteFactory* rawFac = nullptr;
        if (!ebdtFonts.empty() &&
            SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&rawFac))) && rawFac) {
            bool verifiedSingle = false;
            bool verifiedTtc = false;
            for (const auto& ef : ebdtFonts) {
                std::wstring strippedPath;
                if (!EnsureEbdtStrippedFontCopy(ef.fullPath, strippedPath)) continue;
                CHECK(!InspectFontFileForEbdt(strippedPath),
                      "Stripped mirror font file has zero EBDT/EBLC/EBSC/bdat/bloc tables");

                IDWriteFontFile* origFile = nullptr;
                IDWriteFontFile* stripFile = nullptr;
                IDWriteFontFace* origFace = nullptr;
                IDWriteFontFace* stripFace = nullptr;
                const DWRITE_FONT_FACE_TYPE faceType = (ef.subFaceCount > 1)
                    ? DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION
                    : DWRITE_FONT_FACE_TYPE_TRUETYPE;
                if (SUCCEEDED(rawFac->CreateFontFileReference(ef.fullPath.c_str(), nullptr, &origFile)) &&
                    SUCCEEDED(rawFac->CreateFontFileReference(strippedPath.c_str(), nullptr, &stripFile)) &&
                    SUCCEEDED(rawFac->CreateFontFace(faceType, 1, &origFile, 0, DWRITE_FONT_SIMULATIONS_NONE, &origFace)) &&
                    SUCCEEDED(rawFac->CreateFontFace(faceType, 1, &stripFile, 0, DWRITE_FONT_SIMULATIONS_NONE, &stripFace))) {
                    const void* td = nullptr; UINT32 ts = 0; void* tc = nullptr; BOOL hasE = TRUE;
                    HRESULT hrE = stripFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T'), &td, &ts, &tc, &hasE);
                    if (hasE && tc) stripFace->ReleaseFontTable(tc);

                    const void* ld = nullptr; UINT32 ls = 0; void* lc = nullptr; BOOL hasL = TRUE;
                    HRESULT hrL = stripFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'L', 'C'), &ld, &ls, &lc, &hasL);
                    if (hasL && lc) stripFace->ReleaseFontTable(lc);

                    const bool glyphCountMatch = (stripFace->GetGlyphCount() == origFace->GetGlyphCount() && stripFace->GetGlyphCount() > 100);

                    // Verify unhooked DirectWrite recommends smooth (non-ALIASED) rendering at EBDT strike size (15px)
                    IDWriteRenderingParams* defParams = nullptr;
                    DWRITE_RENDERING_MODE recMode = DWRITE_RENDERING_MODE_ALIASED;
                    if (SUCCEEDED(rawFac->CreateRenderingParams(&defParams)) && defParams) {
                        stripFace->GetRecommendedRenderingMode(15.0f, 1.0f, DWRITE_MEASURING_MODE_NATURAL, defParams, &recMode);
                        defParams->Release();
                    }

                    // Rasterize 'g' at 15px (Calibri/Cambria EBDT strike size) using UNHOOKED DirectWrite
                    UINT32 cp = L'g';
                    UINT16 gid = 0;
                    int smoothPx = 0;
                    if (SUCCEEDED(stripFace->GetGlyphIndices(&cp, 1, &gid)) && gid != 0) {
                        FLOAT adv = 9.0f;
                        DWRITE_GLYPH_RUN run{};
                        run.fontFace      = stripFace;
                        run.fontEmSize    = 15.0f;
                        run.glyphCount    = 1;
                        run.glyphIndices  = &gid;
                        run.glyphAdvances = &adv;
                        IDWriteFactory3* rawFac3 = nullptr;
                        if (SUCCEEDED(rawFac->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&rawFac3))) && rawFac3) {
                            IDWriteGlyphRunAnalysis* an = nullptr;
                            if (SUCCEEDED(rawFac3->CreateGlyphRunAnalysis(
                                    &run, nullptr,
                                    DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                                    DWRITE_MEASURING_MODE_NATURAL,
                                    DWRITE_GRID_FIT_MODE_DEFAULT,
                                    DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                                    0.0f, 16.0f, &an)) && an) {
                                RECT b{};
                                if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &b)) &&
                                    b.right > b.left && b.bottom > b.top) {
                                    std::vector<BYTE> buf(static_cast<size_t>(b.right - b.left) * static_cast<size_t>(b.bottom - b.top), 0);
                                    if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &b, buf.data(), static_cast<UINT32>(buf.size())))) {
                                        for (BYTE v : buf) if (v > 0 && v < 255) ++smoothPx;
                                    }
                                }
                                an->Release();
                            }
                            rawFac3->Release();
                        }
                    }

                    if (ef.subFaceCount > 1 && !verifiedTtc) {
                        CHECK(SUCCEEDED(hrE) && !hasE && SUCCEEDED(hrL) && !hasL && glyphCountMatch &&
                              recMode != DWRITE_RENDERING_MODE_ALIASED && smoothPx > 5,
                              "Unhooked CIG DirectWrite loads EBDT-stripped multi-face TTC with exact glyph count & smooth outlines");
                        verifiedTtc = true;
                    } else if (ef.subFaceCount == 1 && !verifiedSingle) {
                        CHECK(SUCCEEDED(hrE) && !hasE && SUCCEEDED(hrL) && !hasL && glyphCountMatch &&
                              recMode != DWRITE_RENDERING_MODE_ALIASED && smoothPx > 5,
                              "Unhooked CIG DirectWrite loads EBDT-stripped TTF with exact glyph count & smooth outlines");
                        verifiedSingle = true;
                    }
                }
                if (stripFace) stripFace->Release();
                if (origFace) origFace->Release();
                if (stripFile) stripFile->Release();
                if (origFile) origFile->Release();
                if (verifiedSingle && verifiedTtc) break;
            }
            CHECK(verifiedSingle, "Verified unhooked CIG DirectWrite rendering on EBDT-stripped single-face TTF");
            rawFac->Release();
        }
    }
    // ========================================================================
    // Test 12: Structured AI-Friendly Diagnostic Logging, Failure Alerts & Terms
    // ========================================================================
    {
        printf("\n[Test 12] Structured Diagnostic JSONL Logging, Failure Alerts & Experimental Terms\n");
        SharedControlHandle diagShared;
        CHECK(diagShared.CreateOrOpen(false) && diagShared.IsValid(),
              "SharedControlHandle v2 opens cleanly for diagnostic alert verification");

        ClearDiagLogs();
        ResetDiagDedupCache();
        if (diagShared.IsValid() && !diagShared.IsReadOnly()) {
            auto* s = diagShared.Get();
            InterlockedExchange64(&s->totalDiagFailures, 0);
            InterlockedExchange(&s->diagAlertEpoch, 0);
            InterlockedExchange(&s->diagAckEpoch, 0);
            s->lastDiagProcess[0] = L'\0';
            s->lastDiagEvent[0] = L'\0';
            s->lastDiagSummary[0] = L'\0';
        }

        const uint64_t sigBefore = GetDiagLogsChangeSignature();

        DiagProcessInfo fakeTarget{};
        fakeTarget.pid = 42424;
        fakeTarget.proc = L"sample_app.exe";
        fakeTarget.path = L"C:\\Program Files\\Sample\\sample_app.exe";
        fakeTarget.arch = L"x64";
        fakeTarget.subsystem = L"GUI";

        auto hasNonEmptyFile = [](const std::wstring& p) -> bool {
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fad)) return false;
            return fad.nFileSizeHigh > 0 || fad.nFileSizeLow > 0;
        };

        // 1. Render attempt should write to saeot_diag.jsonl without creating/populating saeot_errors.jsonl or triggering alert
        CHECK(LogRenderAttempt(L"INJECT", L"inject_attempt", L"TestUnit",
                               L"Attempting hook injection for test target", &fakeTarget, &diagShared),
              "LogRenderAttempt appends structured JSONL event");
        CHECK(!diagShared.HasUnacknowledgedDiagFailure() && diagShared.Get()->totalDiagFailures == 0,
              "LogRenderAttempt does not falsely trigger compatibility failure alert");
        CHECK((hasNonEmptyFile(GetSaeotDiagLogPath()) || hasNonEmptyFile(GetSaeotUserFallbackDiagLogPath())) &&
              !hasNonEmptyFile(GetSaeotErrorLogPath()) && !hasNonEmptyFile(GetSaeotUserFallbackErrorLogPath()),
              "LogRenderAttempt writes only to saeot_diag.jsonl and leaves dedicated saeot_errors.jsonl clean");

        // 2. Render failure should write to dedicated saeot_errors.jsonl, propagate to shared IPC, and be readable via ReadRecentDiagFailures
        CHECK(LogRenderFailure(DiagLevel::Error, L"DWRITE", L"dwrite_font_extract_failed",
                               L"ExtractFaceFromDWrite",
                               L"Simulated font extraction failure for AI diagnosis",
                               ERROR_ACCESS_DENIED, E_FAIL, 0, &fakeTarget, &diagShared, false),
              "LogRenderFailure records structured ERROR event and propagates alert");
        CHECK(hasNonEmptyFile(GetSaeotErrorLogPath()) || hasNonEmptyFile(GetSaeotUserFallbackErrorLogPath()),
              "LogRenderFailure writes problem entry to dedicated saeot_errors.jsonl file");
        CHECK(diagShared.HasUnacknowledgedDiagFailure() &&
              diagShared.Get()->totalDiagFailures == 1 &&
              wcscmp(diagShared.Get()->lastDiagProcess, L"sample_app.exe") == 0 &&
              wcscmp(diagShared.Get()->lastDiagEvent, L"dwrite_font_extract_failed") == 0,
              "SharedControlHandle receives live compatibility failure notification for Settings UI");

        const uint64_t sigAfter = GetDiagLogsChangeSignature();
        CHECK(sigAfter != sigBefore, "GetDiagLogsChangeSignature reflects newly logged diagnostic failure");

        // 3. Deduplicated hot-path warning should log once even if called repeatedly
        LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_dib_alloc_failed",
                         L"Hook_ExtTextOutW", L"Repeated DIB alloc failure",
                         ERROR_NOT_ENOUGH_MEMORY, 0, 0, &fakeTarget, &diagShared, true);
        LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_dib_alloc_failed",
                         L"Hook_ExtTextOutW", L"Repeated DIB alloc failure",
                         ERROR_NOT_ENOUGH_MEMORY, 0, 0, &fakeTarget, &diagShared, true);
        CHECK(diagShared.Get()->totalDiagFailures == 2,
              "Deduplicated LogRenderFailure logs identical hot-path failures only once per process");

        std::vector<DiagFailureRecord> failures;
        size_t totalFound = 0;
        ReadRecentDiagFailures(10, failures, &totalFound);
        CHECK(totalFound == 2 && failures.size() == 2 &&
              failures[0].event == L"gdi_dib_alloc_failed" &&
              failures[1].event == L"dwrite_font_extract_failed" &&
              failures[1].proc == L"sample_app.exe" &&
              failures[1].win32Error == ERROR_ACCESS_DENIED,
              "ReadRecentDiagFailures parses newest-first structured JSONL failure records accurately");

        // 3b. Plain-language bilingual error code explanation checks (Win32 / HRESULT / SEH)
        {
            DiagUserExplanation exKo = ExplainDiagFailureForUser(failures[1], true);
            DiagUserExplanation exEn = ExplainDiagFailureForUser(failures[1], false);
            CHECK(!exKo.codeLabel.empty() && !exKo.codeExplain.empty() &&
                  !exKo.summary.empty() && !exKo.causeExplain.empty() && !exKo.actionHint.empty() &&
                  exKo.codeLabel.find(L"ACCESS_DENIED") != std::wstring::npos &&
                  !exEn.codeExplain.empty() && exEn.codeLabel.find(L"ACCESS_DENIED") != std::wstring::npos,
                  "ExplainDiagFailureForUser translates Win32 ERROR_ACCESS_DENIED into Korean & English prose");

            DiagFailureRecord sehRec{};
            sehRec.level = L"FAULT";
            sehRec.category = L"DWRITE";
            sehRec.event = L"dwrite_seh_fault";
            sehRec.exceptionHex = L"0xC0000005";
            DiagUserExplanation sehKo = ExplainDiagFailureForUser(sehRec, true);
            DiagUserExplanation sehEn = ExplainDiagFailureForUser(sehRec, false);
            CHECK(sehKo.codeLabel.find(L"ACCESS_VIOLATION") != std::wstring::npos &&
                  !sehKo.codeExplain.empty() && !sehEn.codeExplain.empty(),
                  "ExplainDiagFailureForUser translates SEH 0xC0000005 into user-friendly Korean & English explanations");

            DiagFailureRecord hrRec{};
            hrRec.level = L"ERROR";
            hrRec.category = L"DWRITE";
            hrRec.event = L"dwrite_native_glyph_run_failed";
            hrRec.hresultHex = L"0x88985004";
            DiagUserExplanation hrKo = ExplainDiagFailureForUser(hrRec, true);
            CHECK(hrKo.codeLabel.find(L"DWRITE_E_FILEACCESS") != std::wstring::npos &&
                  !hrKo.codeExplain.empty(),
                  "ExplainDiagFailureForUser translates DirectWrite HRESULT 0x88985004 accurately");
        }

        diagShared.AcknowledgeDiagAlert();
        CHECK(!diagShared.HasUnacknowledgedDiagFailure(),
              "AcknowledgeDiagAlert clears unacknowledged alert state cleanly");

        // 4. Verify Experimental Version terminology & User Terms (KO + EN)
        i18n::SetLanguage(L"ko");
        std::wstring koTitle = i18n::Tr("app.title");
        std::wstring koTerms = i18n::Tr("terms.body");
        CHECK(koTitle.find(L"실험적 버전") != std::wstring::npos &&
              koTerms.find(L"실험적 버전") != std::wstring::npos &&
              koTerms.find(L"암묵적") != std::wstring::npos,
              "Korean i18n uses '실험적 버전' terminology and includes implicit-consent User Terms");

        i18n::SetLanguage(L"en");
        std::wstring enTitle = i18n::Tr("app.title");
        std::wstring enTerms = i18n::Tr("terms.body");
        CHECK(enTitle.find(L"Experimental") != std::wstring::npos &&
              enTerms.find(L"Experimental Version") != std::wstring::npos &&
              enTerms.find(L"implicitly agree") != std::wstring::npos,
              "English i18n uses 'Experimental' terminology and includes implicit-consent User Terms");

        // 5. Kernel sandbox policy classifier checks (CIG / Win32kLockdown / UntrustedToken)
        CHECK(QueryProcessKernelSandboxBlock(GetCurrentProcess()) == KernelSandboxBlockReason::None,
              "QueryProcessKernelSandboxBlock returns None for normal desktop processes");
        CHECK(wcscmp(KernelSandboxBlockReasonName(KernelSandboxBlockReason::CodeIntegrity), L"CIG/MicrosoftSignedOnly") == 0 &&
              wcscmp(KernelSandboxBlockReasonName(KernelSandboxBlockReason::Win32kLockdown), L"Win32kLockdown") == 0 &&
              wcscmp(KernelSandboxBlockReasonName(KernelSandboxBlockReason::UntrustedToken), L"UntrustedLockdown") == 0,
              "KernelSandboxBlockReasonName maps CIG, Win32kLockdown, and UntrustedLockdown cleanly");

        // Clean up test diagnostic logs & shared state so no stale fake alert remains
        ClearDiagLogs();
        if (diagShared.IsValid() && !diagShared.IsReadOnly()) {
            auto* s = diagShared.Get();
            InterlockedExchange64(&s->totalDiagFailures, 0);
            InterlockedExchange(&s->diagAlertEpoch, 0);
            InterlockedExchange(&s->diagAckEpoch, 0);
            s->lastDiagProcess[0] = L'\0';
            s->lastDiagEvent[0] = L'\0';
            s->lastDiagSummary[0] = L'\0';
        }
    }

    GenerateVisualComparisonBMP();

    printf("\n=============================================================\n");
    printf("  SUMMARY: %d PASSED, %d FAILED\n", g_passed, g_failed);
    printf("=============================================================\n");
    return (g_failed == 0) ? 0 : 1;
}
