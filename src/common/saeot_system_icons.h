#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// Major Windows Shell icon size tiers mapped to the 10 standard multi-resolution .ico layers:
//   Small16      -> 16, 20, 24 px  (List / Details / Compact views & 125-150% small icons)
//   Medium32     -> 32, 40 px      (Standard Desktop / Medium Explorer icons)
//   Large48      -> 48, 64 px      (Large Desktop / Large Explorer icons & High-DPI desktop)
//   ExtraLarge96 -> 96, 128, 256 px (Extra Large / Jumbo Explorer icons)
enum class ShellIconSizeTier : uint32_t {
    Small16      = 0,
    Medium32     = 1,
    Large48      = 2,
    ExtraLarge96 = 3,
    Count        = 4
};

inline constexpr size_t kShellIconSizeTierCount = static_cast<size_t>(ShellIconSizeTier::Count);

enum class ShellOverlayKind : uint32_t {
    ShortcutArrow = 0, // HKLM\...\Explorer\Shell Icons "29" (SIID_LINK)
    UacShield     = 1  // HKLM\...\Explorer\Shell Icons "77" (SIID_SHIELD)
};

enum class ShellOverlayStyle : uint32_t {
    Default   = 0, // Authentic Windows default overlay
    Hidden    = 1, // Completely hidden (transparent 32-bit ARGB + all-1 AND mask; zero black-box bug)
    Minimal   = 2, // Shortcut: sleek corner arrow (~22%) | Shield: compact monochrome slate shield (~24%)
    Badge     = 3, // Shortcut: frosted glass corner badge (~24%) | Shield: compact modern color shield (~24%)
    SubtleDot = 4, // Ultra-minimal corner status dot (~15%) preserving icon artwork
    CustomIco = 5  // User-selected external .ico file
};

inline ShellOverlayStyle ClampShellOverlayStyle(uint32_t raw) noexcept {
    if (raw > static_cast<uint32_t>(ShellOverlayStyle::CustomIco)) {
        return ShellOverlayStyle::Default;
    }
    return static_cast<ShellOverlayStyle>(raw);
}

struct ShellOverlayConfig {
    ShellOverlayStyle styles[kShellIconSizeTierCount] = {
        ShellOverlayStyle::Default,
        ShellOverlayStyle::Default,
        ShellOverlayStyle::Default,
        ShellOverlayStyle::Default
    };
    std::wstring customIcoPath;

    ShellOverlayStyle& At(ShellIconSizeTier tier) noexcept {
        return styles[static_cast<size_t>(tier)];
    }
    ShellOverlayStyle At(ShellIconSizeTier tier) const noexcept {
        return styles[static_cast<size_t>(tier)];
    }

    bool IsAllDefault() const noexcept {
        for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
            if (styles[i] != ShellOverlayStyle::Default) return false;
        }
        return true;
    }

    bool HasAnyCustomIco() const noexcept {
        for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
            if (styles[i] == ShellOverlayStyle::CustomIco) return true;
        }
        return false;
    }

    void SetAll(ShellOverlayStyle st) noexcept {
        for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
            styles[i] = st;
        }
    }

    bool operator==(const ShellOverlayConfig& o) const noexcept {
        for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
            if (styles[i] != o.styles[i]) return false;
        }
        return customIcoPath == o.customIcoPath;
    }
    bool operator!=(const ShellOverlayConfig& o) const noexcept { return !(*this == o); }
};

struct SystemIconSettings {
    ShellOverlayConfig shortcut;
    ShellOverlayConfig shield;

    bool IsAllDefault() const noexcept {
        return shortcut.IsAllDefault() && shield.IsAllDefault();
    }

    bool operator==(const SystemIconSettings& o) const noexcept {
        return shortcut == o.shortcut && shield == o.shield;
    }
    bool operator!=(const SystemIconSettings& o) const noexcept { return !(*this == o); }
};

// Default overlay preset applied on first-time saeot installation:
//   - Shortcut Arrow Overlay: Minimal Corner Arrow across all 4 icon size tiers
//   - UAC Admin Shield Overlay: Mini Monochrome Shield across all 4 icon size tiers
inline SystemIconSettings MakeFirstInstallSystemIconSettings() noexcept {
    SystemIconSettings s{};
    s.shortcut.SetAll(ShellOverlayStyle::Minimal);
    s.shield.SetAll(ShellOverlayStyle::Minimal);
    return s;
}

struct ShellIconApplyResult {
    bool shortcutChanged    = false;
    bool shieldChanged      = false;
    bool needsAdmin         = false;
    bool icoWriteFailed     = false;
    bool explorerRestarted  = false;
    bool iconCachePurged    = false;
    std::wstring shortcutIcoPath;
    std::wstring shieldIcoPath;
    std::wstring errorDetail;
};

struct LiveShellIconsRegistryState {
    bool         hasShortcutOverride = false;
    std::wstring shortcutValue;
    bool         hasShieldOverride   = false;
    std::wstring shieldValue;
};

// Standard 10 Windows Shell icon sizes embedded into each multi-resolution overlay .ico.
inline constexpr int kShellOverlayIcoSizes[10] = { 16, 20, 24, 32, 40, 48, 64, 96, 128, 256 };

// Maps any pixel size (16..256) to its corresponding major size tier.
ShellIconSizeTier MapPixelSizeToIconTier(int pixelSize) noexcept;

// Canonical CLI / INI token names ("default", "hidden", "minimal", "badge", "dot", "custom").
const wchar_t* ShellOverlayStyleToToken(ShellOverlayStyle style) noexcept;
bool ParseShellOverlayStyleToken(const std::wstring& token, ShellOverlayStyle& outStyle) noexcept;
const wchar_t* ShellIconSizeTierToToken(ShellIconSizeTier tier) noexcept;
bool ParseShellIconSizeTierToken(const std::wstring& token, ShellIconSizeTier& outTier) noexcept;

// Persistence (%ProgramData%\saeot\system_settings.ini + user mirror).
std::wstring GetDefaultSystemSettingsPath();
std::wstring GetSystemIconsDirectory();
bool HasSavedSystemIconSettings(const std::wstring* overridePath = nullptr);
bool LoadSystemIconSettings(SystemIconSettings& outSettings, const std::wstring* overridePath = nullptr);
bool SaveSystemIconSettings(const SystemIconSettings& settings, const std::wstring* overridePath = nullptr);

// Initializes first-time installation defaults (Minimal Corner Arrow + Mini Monochrome Shield on all tiers)
// strictly when no saved system_settings.ini exists yet. Never overwrites existing user settings on upgrade.
bool InitializeFirstInstallSystemIconsIfNeeded(bool applyToRegistry, const std::wstring* overridePath = nullptr);

// Procedural 4x4 anti-aliased RGBA overlay layer renderer (top-down RGBA, sizePx * sizePx * 4 bytes).
// Used by BOTH the .ico generator and the live WinUI 3 preview for exact 1:1 WYSIWYG parity.
void RenderShellOverlayLayerRGBA(
    ShellOverlayKind kind,
    ShellOverlayStyle style,
    int sizePx,
    std::vector<uint8_t>& outRgba,
    const std::wstring& customIcoPath = {});

// Renders a live WYSIWYG preview tile (sample modern app icon + active overlay composited at `sizePx`,
// optionally scaled up cleanly into `canvasPx x canvasPx` premultiplied BGRA for WinUI WriteableBitmap).
void RenderShellOverlayPreviewBGRA(
    ShellOverlayKind kind,
    ShellOverlayStyle style,
    int iconSizePx,
    int canvasPx,
    bool darkMode,
    std::vector<uint8_t>& outBgra,
    const std::wstring& customIcoPath = {});

// Generates a multi-resolution 10-layer 32-bit ARGB + 1-bit AND-mask .ico file (zero black-box bug).
bool GenerateShellOverlayIcoFile(
    ShellOverlayKind kind,
    const ShellOverlayConfig& cfg,
    const std::wstring& outputIcoPath);

// Queries the live HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\Shell Icons values ("29", "77").
LiveShellIconsRegistryState QueryLiveShellIconsRegistryState();

// Backs up original Shell Icons ("29", "77") once into native_registry_backup.ini, generates
// multi-resolution .ico files with AppContainer RX ACL, writes or restores HKLM Shell Icons,
// and flushes Windows Shell icon notification.
ShellIconApplyResult ApplySystemIconSettings(const SystemIconSettings& settings);

// Restores pre-saeot HKLM Shell Icons ("29", "77") from native_registry_backup.ini (or deletes
// values created by saeot), removes generated .ico files, and notifies Shell.
ShellIconApplyResult RestoreNativeShellIcons();

// Refreshes Shell icon cache immediately; when `restartExplorer` is true, cleanly restarts
// explorer.exe at the user's original non-elevated Medium-IL token while purging iconcache_*.db
// so Shortcut Arrow and UAC Shield changes appear in ~2 seconds with ZERO reboot.
bool RefreshShellIconCache(bool restartExplorer, bool* outPurgedCacheDb = nullptr);

// Isolated test entrypoint (strictly operates on caller-provided HKEY/subKey + temp dirs; never touches host OS).
ShellIconApplyResult ApplySystemIconSettingsForTest(
    const SystemIconSettings& settings,
    HKEY testRootKey,
    const wchar_t* testShellIconsSubKey,
    const std::wstring& testBackupIniPath,
    const std::wstring& testIconsDir);

ShellIconApplyResult RestoreNativeShellIconsForTest(
    HKEY testRootKey,
    const wchar_t* testShellIconsSubKey,
    const std::wstring& testBackupIniPath,
    const std::wstring& testIconsDir);

} // namespace saeot
