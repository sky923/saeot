#include "saeot_system_icons.h"
#include "saeot_config.h"
#include "saeot_safety.h"

#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <vector>

namespace saeot {

namespace {

constexpr const wchar_t* kShellIconsRegPath =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Icons";
constexpr const wchar_t* kShortcutRegValName = L"29";
constexpr const wchar_t* kShieldRegValName   = L"77";

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

std::wstring TrimW(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring GetBackupIniPath() {
    std::wstring dir = GetSaeotDataDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\native_registry_backup.ini";
}

bool ReadRegSz(HKEY root, const wchar_t* subKey, const wchar_t* name, std::wstring& outVal) {
    outVal.clear();
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    DWORD type = 0, bytes = 0;
    bool ok = false;
    if (RegQueryValueExW(hKey, name, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && bytes >= sizeof(wchar_t) && bytes <= 4096u) {
        std::wstring buf(bytes / sizeof(wchar_t) + 1u, L'\0');
        DWORD sz = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
        if (RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &sz) == ERROR_SUCCESS) {
            outVal = TrimW(std::wstring(buf.c_str()));
            ok = true;
        }
    }
    RegCloseKey(hKey);
    return ok;
}

struct ShellIconsBackupData {
    bool         backedUp = false;
    bool         has29    = false;
    std::wstring val29;
    bool         has77    = false;
    std::wstring val77;
};

ShellIconsBackupData LoadShellIconsBackup(const std::wstring& backupPath) {
    ShellIconsBackupData out{};
    if (GetPrivateProfileIntW(L"ShellIcons", L"BackedUp", 0, backupPath.c_str()) == 0) {
        return out;
    }
    out.backedUp = true;
    out.has29 = (GetPrivateProfileIntW(L"ShellIcons", L"Has_29", 0, backupPath.c_str()) != 0);
    out.has77 = (GetPrivateProfileIntW(L"ShellIcons", L"Has_77", 0, backupPath.c_str()) != 0);
    wchar_t buf[1024]{};
    if (out.has29) {
        GetPrivateProfileStringW(L"ShellIcons", L"Val_29", L"", buf, _countof(buf), backupPath.c_str());
        out.val29 = TrimW(buf);
    }
    if (out.has77) {
        GetPrivateProfileStringW(L"ShellIcons", L"Val_77", L"", buf, _countof(buf), backupPath.c_str());
        out.val77 = TrimW(buf);
    }
    return out;
}

void EnsureShellIconsBackedUpLocked(
    const std::wstring& backupPath,
    HKEY rootKey,
    const wchar_t* subKey)
{
    if (GetPrivateProfileIntW(L"ShellIcons", L"BackedUp", 0, backupPath.c_str()) != 0) {
        return; // Never overwrite original pre-saeot backup!
    }
    std::wstring v29, v77;
    const bool has29 = ReadRegSz(rootKey, subKey, kShortcutRegValName, v29);
    const bool has77 = ReadRegSz(rootKey, subKey, kShieldRegValName, v77);

    // Guard against backing up our own generated icon paths if a previous backup was lost
    const bool own29 = has29 && ToLowerW(v29).find(L"saeot_shortcut.ico") != std::wstring::npos;
    const bool own77 = has77 && ToLowerW(v77).find(L"saeot_shield.ico") != std::wstring::npos;

    WritePrivateProfileStringW(L"ShellIcons", L"BackedUp", L"1", backupPath.c_str());
    WritePrivateProfileStringW(L"ShellIcons", L"Has_29", (has29 && !own29) ? L"1" : L"0", backupPath.c_str());
    WritePrivateProfileStringW(L"ShellIcons", L"Val_29", (has29 && !own29) ? v29.c_str() : L"", backupPath.c_str());
    WritePrivateProfileStringW(L"ShellIcons", L"Has_77", (has77 && !own77) ? L"1" : L"0", backupPath.c_str());
    WritePrivateProfileStringW(L"ShellIcons", L"Val_77", (has77 && !own77) ? v77.c_str() : L"", backupPath.c_str());
}

// ============================================================================
// Pure Math / SDF 4x4 Supersampled Anti-Aliased Vector Drawing Helpers
// ============================================================================
inline float ClampF(float v, float lo, float hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float SmoothStep(float e0, float e1, float x) noexcept {
    const float t = ClampF((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float SdCircle(float px, float py, float cx, float cy, float r) noexcept {
    const float dx = px - cx;
    const float dy = py - cy;
    return std::sqrt(dx * dx + dy * dy) - r;
}

inline float SdSegment(float px, float py, float ax, float ay, float bx, float by) noexcept {
    const float pax = px - ax, pay = py - ay;
    const float bax = bx - ax, bay = by - ay;
    const float denom = bax * bax + bay * bay;
    const float h = (denom > 1e-8f) ? ClampF((pax * bax + pay * bay) / denom, 0.0f, 1.0f) : 0.0f;
    const float dx = pax - bax * h;
    const float dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy);
}

inline float SdRoundedBox(float px, float py, float cx, float cy, float hx, float hy, float r) noexcept {
    const float qx = std::fabs(px - cx) - hx + r;
    const float qy = std::fabs(py - cy) - hy + r;
    const float ox = std::max(qx, 0.0f);
    const float oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// Smooth modern Fluent/macOS heraldic shield signed-distance approximation.
// Centered at (cx, cy), half-width hw, half-height hh (y grows downward).
inline float SdShield(float px, float py, float cx, float cy, float hw, float hh) noexcept {
    const float x = std::fabs(px - cx) / hw; // symmetric [0..1]
    const float y = (py - cy) / hh;          // top = -1, bottom tip = +1

    // Slight gentle peak at top center (-1.0 at x=0 sloping to -0.78 at x=1)
    const float topY = -0.96f + 0.16f * x * x;
    // Width profile: full width on upper half (y <= -0.08), graceful taper to sharp-rounded tip at y = +1.0
    float maxX = 1.0f;
    if (y > -0.08f) {
        const float t = ClampF((y + 0.08f) / 1.08f, 0.0f, 1.0f);
        // Smooth ogive curve
        maxX = std::pow(std::max(0.0f, 1.0f - t * t), 0.62f);
    }

    const float dTop = topY - y;
    const float dBot = y - 1.0f;
    const float dSide = x - maxX;

    // Approximate Euclidean distance scaled back to normalized units
    const float scale = std::min(hw, hh);
    if (dTop <= 0.0f && dBot <= 0.0f && dSide <= 0.0f) {
        return std::max({ dTop, dBot, dSide }) * scale;
    }
    const float ox = std::max(0.0f, dSide);
    const float oy = std::max({ 0.0f, dTop, dBot });
    return std::sqrt(ox * ox + oy * oy) * scale;
}

struct RgbaF {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f; // Straight (non-premultiplied) [0..1]
};

inline void BlendOver(RgbaF& dst, const RgbaF& src) noexcept {
    if (src.a <= 0.0f) return;
    const float outA = src.a + dst.a * (1.0f - src.a);
    if (outA <= 1e-6f) {
        dst = {};
        return;
    }
    dst.r = (src.r * src.a + dst.r * dst.a * (1.0f - src.a)) / outA;
    dst.g = (src.g * src.a + dst.g * dst.a * (1.0f - src.a)) / outA;
    dst.b = (src.b * src.a + dst.b * dst.a * (1.0f - src.a)) / outA;
    dst.a = outA;
}

inline uint8_t FloatToByte(float v) noexcept {
    return static_cast<uint8_t>(std::lround(ClampF(v, 0.0f, 1.0f) * 255.0f));
}

// Converts an HICON (from SHGetStockIconInfo / LoadImageW) into top-down 32-bit RGBA `sizePx x sizePx`.
bool ExtractHiconToRgba(HICON hIcon, int sizePx, std::vector<uint8_t>& outRgba) {
    if (!hIcon || sizePx <= 0 || sizePx > 512) return false;

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    if (!memDC) {
        if (screenDC) ReleaseDC(nullptr, screenDC);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = sizePx;
    bmi.bmiHeader.biHeight      = -sizePx; // top-down
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hDib = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hDib || !bits) {
        if (hDib) DeleteObject(hDib);
        DeleteDC(memDC);
        if (screenDC) ReleaseDC(nullptr, screenDC);
        return false;
    }

    std::memset(bits, 0, static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx) * 4u);
    HGDIOBJ oldBmp = SelectObject(memDC, hDib);
    DrawIconEx(memDC, 0, 0, hIcon, sizePx, sizePx, 0, nullptr, DI_NORMAL);

    const uint8_t* src = static_cast<const uint8_t*>(bits);
    const size_t nPx = static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx);
    bool hasAnyAlpha = false;
    for (size_t i = 0; i < nPx; ++i) {
        if (src[i * 4 + 3] != 0) {
            hasAnyAlpha = true;
            break;
        }
    }

    outRgba.assign(nPx * 4u, 0u);
    if (hasAnyAlpha) {
        // DrawIconEx writes premultiplied BGRA for 32-bit alpha icons; un-premultiply cleanly
        for (size_t i = 0; i < nPx; ++i) {
            const uint8_t b = src[i * 4 + 0];
            const uint8_t g = src[i * 4 + 1];
            const uint8_t r = src[i * 4 + 2];
            const uint8_t a = src[i * 4 + 3];
            if (a == 0) {
                outRgba[i * 4 + 0] = outRgba[i * 4 + 1] = outRgba[i * 4 + 2] = outRgba[i * 4 + 3] = 0;
            } else if (a == 255) {
                outRgba[i * 4 + 0] = r;
                outRgba[i * 4 + 1] = g;
                outRgba[i * 4 + 2] = b;
                outRgba[i * 4 + 3] = 255;
            } else {
                outRgba[i * 4 + 0] = static_cast<uint8_t>(std::min<int>(255, (static_cast<int>(r) * 255 + a / 2) / a));
                outRgba[i * 4 + 1] = static_cast<uint8_t>(std::min<int>(255, (static_cast<int>(g) * 255 + a / 2) / a));
                outRgba[i * 4 + 2] = static_cast<uint8_t>(std::min<int>(255, (static_cast<int>(b) * 255 + a / 2) / a));
                outRgba[i * 4 + 3] = a;
            }
        }
    } else {
        // Legacy mask-based icon (no alpha channel): render mask separately to recover exact transparency
        std::vector<uint8_t> colorCopy(src, src + nPx * 4u);
        std::memset(bits, 0xFF, nPx * 4u);
        DrawIconEx(memDC, 0, 0, hIcon, sizePx, sizePx, 0, nullptr, DI_MASK);
        const uint8_t* maskBits = static_cast<const uint8_t*>(bits);
        for (size_t i = 0; i < nPx; ++i) {
            const bool opaque = (maskBits[i * 4 + 0] == 0);
            outRgba[i * 4 + 0] = opaque ? colorCopy[i * 4 + 2] : 0;
            outRgba[i * 4 + 1] = opaque ? colorCopy[i * 4 + 1] : 0;
            outRgba[i * 4 + 2] = opaque ? colorCopy[i * 4 + 0] : 0;
            outRgba[i * 4 + 3] = opaque ? 255 : 0;
        }
    }

    SelectObject(memDC, oldBmp);
    DeleteObject(hDib);
    DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
    return true;
}

// Windows Explorer's imageres.dll,-78 (SIID_SHIELD) is a full-canvas centered shield icon (~87% fill),
// NOT a pre-positioned corner overlay like imageres.dll,-163 (SIID_LINK, ~40-50% bottom-left).
// At runtime Windows stamps SIID_SHIELD into the bottom-right corner at the authentic proportions below.
int ComputeWindowsStockShieldStampPx(int iconSizePx) noexcept {
    if (iconSizePx <= 16)  return 10;
    if (iconSizePx <= 20)  return 11;
    if (iconSizePx <= 24)  return 13;
    if (iconSizePx <= 32)  return 16;
    if (iconSizePx <= 40)  return 19;
    if (iconSizePx <= 48)  return 22;
    if (iconSizePx <= 64)  return 29;
    if (iconSizePx <= 96)  return 44;
    if (iconSizePx <= 128) return 56;
    return std::clamp((iconSizePx * 44 + 50) / 100, 16, iconSizePx);
}

void BlitCornerStampIntoCanvasRGBA(
    const std::vector<uint8_t>& stampRgba,
    int stampPx,
    int canvasPx,
    std::vector<uint8_t>& outRgba)
{
    outRgba.assign(static_cast<size_t>(canvasPx) * static_cast<size_t>(canvasPx) * 4u, 0u);
    if (stampPx <= 0 || stampPx > canvasPx ||
        stampRgba.size() < static_cast<size_t>(stampPx) * static_cast<size_t>(stampPx) * 4u) {
        return;
    }
    const int ox = canvasPx - stampPx;
    const int oy = canvasPx - stampPx;
    for (int y = 0; y < stampPx; ++y) {
        const uint8_t* srcRow = stampRgba.data() + static_cast<size_t>(y) * static_cast<size_t>(stampPx) * 4u;
        uint8_t* dstRow = outRgba.data() + (static_cast<size_t>(oy + y) * static_cast<size_t>(canvasPx) + static_cast<size_t>(ox)) * 4u;
        std::memcpy(dstRow, srcRow, static_cast<size_t>(stampPx) * 4u);
    }
}

bool ExtractNativeStockOverlayRGBA(ShellOverlayKind kind, int sizePx, std::vector<uint8_t>& outRgba) {
    // Query authentic Windows stock icon location (imageres.dll,-163 for Shortcut / -78 for Shield).
    // Note: imageres.dll,-163 is already a pre-positioned bottom-left overlay on the full `sizePx`
    // canvas, whereas imageres.dll,-78 is a standalone full-canvas shield that Windows stamps into
    // the bottom-right corner at `ComputeWindowsStockShieldStampPx(sizePx)`.
    SHSTOCKICONINFO sii{};
    sii.cbSize = sizeof(sii);
    const SHSTOCKICONID siid = (kind == ShellOverlayKind::ShortcutArrow) ? SIID_LINK : SIID_SHIELD;
    const bool stampBottomRight = (kind == ShellOverlayKind::UacShield);
    const int extractPx = stampBottomRight ? ComputeWindowsStockShieldStampPx(sizePx) : sizePx;
    HICON hIcon = nullptr;

    // Prefer extracting directly from imageres.dll at exact requested pixel size
    // so we ignore any current Shell Icons registry override when rendering previews or mixed .icos!
    wchar_t sysDir[MAX_PATH]{};
    const UINT nSys = GetSystemDirectoryW(sysDir, _countof(sysDir));
    if (nSys > 0 && nSys < MAX_PATH) {
        const std::wstring imageres = std::wstring(sysDir, nSys) + L"\\imageres.dll";
        const int resId = (kind == ShellOverlayKind::ShortcutArrow) ? -163 : -78;
        UINT extractedId = 0;
        if (PrivateExtractIconsW(imageres.c_str(), resId, extractPx, extractPx, &hIcon, &extractedId, 1, LR_DEFAULTCOLOR) == 1 && hIcon) {
            std::vector<uint8_t> rawRgba;
            const bool ok = ExtractHiconToRgba(hIcon, extractPx, rawRgba);
            DestroyIcon(hIcon);
            if (ok) {
                if (stampBottomRight) {
                    BlitCornerStampIntoCanvasRGBA(rawRgba, extractPx, sizePx, outRgba);
                } else {
                    outRgba = std::move(rawRgba);
                }
                return true;
            }
        }
    }

    if (SUCCEEDED(SHGetStockIconInfo(siid, SHGSI_ICON | (extractPx <= 20 ? SHGSI_SMALLICON : SHGSI_LARGEICON), &sii)) && sii.hIcon) {
        std::vector<uint8_t> rawRgba;
        const bool ok = ExtractHiconToRgba(sii.hIcon, extractPx, rawRgba);
        DestroyIcon(sii.hIcon);
        if (ok) {
            if (stampBottomRight) {
                BlitCornerStampIntoCanvasRGBA(rawRgba, extractPx, sizePx, outRgba);
            } else {
                outRgba = std::move(rawRgba);
            }
            return true;
        }
    }
    return false;
}

bool ExtractCustomIcoRGBA(const std::wstring& icoPath, int sizePx, std::vector<uint8_t>& outRgba) {
    if (icoPath.empty()) return false;
    DWORD attr = GetFileAttributesW(icoPath.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;

    HICON hIcon = static_cast<HICON>(LoadImageW(
        nullptr, icoPath.c_str(), IMAGE_ICON, sizePx, sizePx, LR_LOADFROMFILE));
    if (!hIcon) return false;
    const bool ok = ExtractHiconToRgba(hIcon, sizePx, outRgba);
    DestroyIcon(hIcon);
    return ok;
}

// Evaluates a single supersampled point (u, v) in [0..1]x[0..1] (origin top-left) for our custom overlays.
RgbaF SampleOverlayPixel(ShellOverlayKind kind, ShellOverlayStyle style, float u, float v, int sizePx) noexcept {
    // Slightly adapt footprint at tiny 16-24px sizes so strokes stay crisp & legible without blooming
    const float smallBoost = (sizePx <= 24) ? 1.18f : ((sizePx <= 40) ? 1.06f : 1.0f);
    const float aa = 1.0f / static_cast<float>(std::max(sizePx, 16));

    if (kind == ShellOverlayKind::ShortcutArrow) {
        if (style == ShellOverlayStyle::Minimal) {
            // Sleek compact bottom-left upward-right curved/straight arrow (~22% corner footprint)
            const float s = 0.24f * smallBoost;
            const float ox = 0.055f;
            const float oy = 1.0f - 0.055f; // bottom-left anchor
            // Local coords inside [0..1]x[0..1] corner tile (lx right, ly up)
            const float lx = (u - ox) / s;
            const float ly = (oy - v) / s;
            if (lx < -0.40f || lx > 1.40f || ly < -0.40f || ly > 1.40f) return {};

            // Clean diagonal shaft + crisp open chevron arrowhead pointing top-right (↗)
            const float dShaft = SdSegment(lx, ly, 0.14f, 0.14f, 0.84f, 0.84f);
            const float dHead1 = SdSegment(lx, ly, 0.36f, 0.86f, 0.86f, 0.86f);
            const float dHead2 = SdSegment(lx, ly, 0.86f, 0.36f, 0.86f, 0.86f);
            const float dArrow = std::min({ dShaft, dHead1, dHead2 });

            const float strokeR  = (sizePx <= 20) ? 0.125f : 0.105f;
            const float outlineR = strokeR + ((sizePx <= 20) ? 0.115f : 0.105f);
            const float aaLocal  = aa / s;

            RgbaF out{};
            // Rich dark contrast outline (crisp readability on both light & dark icons)
            const float haloCov = 1.0f - SmoothStep(outlineR - aaLocal, outlineR + aaLocal * 1.1f, dArrow);
            if (haloCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.02f, 0.03f, 0.06f, haloCov * 0.95f });
            }
            // Crisp luminous white arrow stroke
            const float fillCov = 1.0f - SmoothStep(strokeR - aaLocal, strokeR + aaLocal, dArrow);
            if (fillCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.99f, 0.995f, 1.0f, fillCov * 0.99f });
            }
            return out;
        }
        if (style == ShellOverlayStyle::Badge) {
            // Compact frosted circular glass badge in bottom-left corner containing crisp white ↗
            const float r  = 0.135f * smallBoost;
            const float cx = 0.04f + r;
            const float cy = 0.96f - r;
            const float dCirc = SdCircle(u, v, cx, cy, r);
            if (dCirc > 3.5f * aa) return {};

            RgbaF out{};
            // Subtle soft drop shadow
            const float dShad = SdCircle(u, v - 0.008f, cx, cy, r + 0.006f);
            const float shadCov = 1.0f - SmoothStep(-aa, 2.5f * aa, dShad);
            if (shadCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.0f, 0.0f, 0.0f, shadCov * 0.32f });
            }
            // Frosted slate circle body
            const float bodyCov = 1.0f - SmoothStep(-aa, aa, dCirc);
            if (bodyCov > 0.0f) {
                // Subtle top-to-bottom glass sheen
                const float sheen = ClampF(0.5f - (v - cy) / (2.0f * r), 0.0f, 1.0f);
                BlendOver(out, RgbaF{
                    0.11f + 0.07f * sheen,
                    0.13f + 0.08f * sheen,
                    0.18f + 0.09f * sheen,
                    bodyCov * 0.88f
                });
                // Fine luminous rim
                const float rim = 1.0f - SmoothStep(0.0f, std::max(aa * 1.4f, r * 0.11f), std::fabs(dCirc + r * 0.055f));
                if (rim > 0.0f) {
                    BlendOver(out, RgbaF{ 1.0f, 1.0f, 1.0f, rim * bodyCov * 0.42f });
                }
            }
            // Crisp inner ↗ arrow
            const float lx = (u - cx) / r;
            const float ly = (cy - v) / r;
            const float dShaft = SdSegment(lx, ly, -0.34f, -0.34f, 0.34f, 0.34f);
            const float dHead1 = SdSegment(lx, ly, -0.10f,  0.36f, 0.36f, 0.36f);
            const float dHead2 = SdSegment(lx, ly,  0.36f, -0.10f, 0.36f, 0.36f);
            const float dArr = std::min({ dShaft, dHead1, dHead2 });
            const float arrR = (sizePx <= 20) ? 0.145f : 0.12f;
            const float arrCov = 1.0f - SmoothStep(arrR - aa / r, arrR + aa / r, dArr);
            if (arrCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.97f, 0.98f, 1.0f, arrCov * 0.96f });
            }
            return out;
        }
        if (style == ShellOverlayStyle::SubtleDot) {
            // Ultra-minimal indigo/sky status dot in bottom-left corner (~16% footprint)
            const float r  = 0.082f * smallBoost;
            const float cx = 0.045f + r;
            const float cy = 0.955f - r;
            const float dOuter = SdCircle(u, v, cx, cy, r);
            if (dOuter > 3.0f * aa) return {};

            RgbaF out{};
            const float ringCov = 1.0f - SmoothStep(-aa, aa, dOuter);
            if (ringCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.07f, 0.09f, 0.15f, ringCov * 0.85f });
            }
            const float dInner = SdCircle(u, v, cx, cy, r * 0.72f);
            const float coreCov = 1.0f - SmoothStep(-aa, aa, dInner);
            if (coreCov > 0.0f) {
                const float hi = ClampF(0.6f - ((u - cx) + (v - cy)) / (2.0f * r), 0.0f, 1.0f);
                BlendOver(out, RgbaF{
                    0.32f + 0.25f * hi,
                    0.62f + 0.20f * hi,
                    0.98f,
                    coreCov * 0.96f
                });
            }
            return out;
        }
    } else {
        // ShellOverlayKind::UacShield (bottom-right corner)
        if (style == ShellOverlayStyle::Minimal) {
            // Monochrome slate-silver shield (~47% width x 55% height, crisp double-contrast outline)
            const float hw = 0.236f * smallBoost;
            const float hh = 0.276f * smallBoost;
            const float cx = 0.955f - hw;
            const float cy = 0.955f - hh;
            const float dSh = SdShield(u, v, cx, cy, hw, hh);
            if (dSh > 3.5f * aa) return {};

            RgbaF out{};
            // Soft outer drop shadow
            const float dDrop = SdShield(u, v - 0.010f, cx, cy, hw + 0.006f, hh + 0.006f);
            const float dropCov = 1.0f - SmoothStep(-aa, 2.4f * aa, dDrop);
            if (dropCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.0f, 0.0f, 0.0f, dropCov * 0.44f });
            }
            // Layered monochrome shield: bold dark outer outline -> luminous silver-white keyline -> slate core
            const float darkRimW  = std::max(aa * 1.05f, hw * 0.115f);
            const float lightRimW = std::max(aa * 1.15f, hw * 0.135f);
            const float bodyCov = 1.0f - SmoothStep(-aa, aa, dSh);
            if (bodyCov > 0.0f) {
                // 1. Rich dark outer outline (high contrast on light/white app icons)
                BlendOver(out, RgbaF{ 0.02f, 0.03f, 0.06f, bodyCov * 0.97f });

                // 2. Crisp silver-white inner perimeter keyline (high contrast on dark app icons)
                const float lightCov = 1.0f - SmoothStep(-aa, aa, dSh + darkRimW);
                if (lightCov > 0.0f) {
                    BlendOver(out, RgbaF{ 0.96f, 0.98f, 1.0f, lightCov * bodyCov * 0.99f });
                }

                // 3. Sleek two-tone obsidian-slate monochrome interior
                const float coreCov = 1.0f - SmoothStep(-aa, aa, dSh + darkRimW + lightRimW);
                if (coreCov > 0.0f) {
                    const bool rightHalf = (u >= cx);
                    const float grad = ClampF(0.55f - (v - cy) / (2.2f * hh), 0.0f, 1.0f);
                    const float baseL = rightHalf ? 0.15f : 0.22f;
                    BlendOver(out, RgbaF{
                        baseL + 0.08f * grad,
                        baseL + 0.02f + 0.09f * grad,
                        baseL + 0.08f + 0.11f * grad,
                        coreCov * bodyCov * 0.96f
                    });
                }
            }
            return out;
        }
        if (style == ShellOverlayStyle::Badge) {
            // Modern Fluent glass-color shield (~47% x 55%, understated sapphire + soft gold)
            const float hw = 0.236f * smallBoost;
            const float hh = 0.276f * smallBoost;
            const float cx = 0.955f - hw;
            const float cy = 0.955f - hh;
            const float dSh = SdShield(u, v, cx, cy, hw, hh);
            if (dSh > 3.5f * aa) return {};

            RgbaF out{};
            const float dDrop = SdShield(u, v - 0.010f, cx, cy, hw + 0.006f, hh + 0.006f);
            const float dropCov = 1.0f - SmoothStep(-aa, 2.4f * aa, dDrop);
            if (dropCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.0f, 0.0f, 0.0f, dropCov * 0.38f });
            }
            const float bodyCov = 1.0f - SmoothStep(-aa, aa, dSh);
            if (bodyCov > 0.0f) {
                const bool rightHalf = (u >= cx);
                const bool lowerHalf = (v >= cy - hh * 0.05f);
                const bool isBlue = (rightHalf == lowerHalf); // Modern diagonal 2-tone (top-left/bottom-right sapphire, other warm gold)
                const float sheen = ClampF(0.60f - (v - cy) / (2.4f * hh), 0.0f, 1.0f);
                if (isBlue) {
                    BlendOver(out, RgbaF{
                        0.18f + 0.14f * sheen,
                        0.48f + 0.14f * sheen,
                        0.88f + 0.08f * sheen,
                        bodyCov * 0.95f
                    });
                } else {
                    BlendOver(out, RgbaF{
                        0.93f + 0.05f * sheen,
                        0.72f + 0.12f * sheen,
                        0.22f + 0.10f * sheen,
                        bodyCov * 0.95f
                    });
                }
                // Crisp outer glass bezel
                const float borderW = std::max(aa * 1.35f, hw * 0.12f);
                const float borderCov = 1.0f - SmoothStep(borderW - aa, borderW + aa, std::fabs(dSh + borderW * 0.45f));
                if (borderCov > 0.0f) {
                    BlendOver(out, RgbaF{ 0.97f, 0.98f, 1.0f, borderCov * bodyCov * 0.84f });
                }
            }
            return out;
        }
        if (style == ShellOverlayStyle::SubtleDot) {
            // Warm amber-gold privilege indicator dot in bottom-right corner (~33% footprint)
            const float r  = 0.164f * smallBoost;
            const float cx = 0.955f - r;
            const float cy = 0.955f - r;
            const float dOuter = SdCircle(u, v, cx, cy, r);
            if (dOuter > 3.0f * aa) return {};

            RgbaF out{};
            const float ringCov = 1.0f - SmoothStep(-aa, aa, dOuter);
            if (ringCov > 0.0f) {
                BlendOver(out, RgbaF{ 0.05f, 0.07f, 0.12f, ringCov * 0.90f });
            }
            const float dInner = SdCircle(u, v, cx, cy, r * 0.76f);
            const float coreCov = 1.0f - SmoothStep(-aa, aa, dInner);
            if (coreCov > 0.0f) {
                const float hi = ClampF(0.6f - ((u - cx) + (v - cy)) / (2.0f * r), 0.0f, 1.0f);
                BlendOver(out, RgbaF{
                    0.96f,
                    0.66f + 0.22f * hi,
                    0.16f + 0.22f * hi,
                    coreCov * 0.96f
                });
            }
            return out;
        }
    }
    return {};
}

// Encodes one top-down RGBA `sizePx x sizePx` buffer into a classic Windows 32-bit BGRA
// BITMAPINFOHEADER DIB + 1-bit AND mask suitable for embedding inside an .ico directory entry.
std::vector<uint8_t> EncodeIcoDib32(const std::vector<uint8_t>& topDownRgba, int sizePx, bool forceHiddenMask) {
    const int xorStride = sizePx * 4;
    const int andStride = ((sizePx + 31) / 32) * 4; // DWORD-aligned 1-bit mask rows
    const size_t xorBytes = static_cast<size_t>(xorStride) * static_cast<size_t>(sizePx);
    const size_t andBytes = static_cast<size_t>(andStride) * static_cast<size_t>(sizePx);

    std::vector<uint8_t> blob(sizeof(BITMAPINFOHEADER) + xorBytes + andBytes, 0u);
    auto* hdr = reinterpret_cast<BITMAPINFOHEADER*>(blob.data());
    hdr->biSize          = sizeof(BITMAPINFOHEADER);
    hdr->biWidth         = sizePx;
    hdr->biHeight        = sizePx * 2; // XOR + AND height per Microsoft .ICO spec
    hdr->biPlanes        = 1;
    hdr->biBitCount      = 32;
    hdr->biCompression   = BI_RGB;
    hdr->biSizeImage     = 0; // Matches Microsoft imageres.dll BI_RGB 32bpp icon headers

    uint8_t* xorDst = blob.data() + sizeof(BITMAPINFOHEADER);
    uint8_t* andDst = xorDst + xorBytes;
    if (forceHiddenMask) {
        std::memset(andDst, 0xFF, andBytes);
    }

    bool anyNonZeroAlpha = false;
    for (int y = 0; y < sizePx; ++y) {
        // DIB rows are stored bottom-up (row 0 = bottom line)
        const int srcY = (sizePx - 1) - y;
        uint8_t* xorRow = xorDst + static_cast<size_t>(y) * static_cast<size_t>(xorStride);
        uint8_t* andRow = andDst + static_cast<size_t>(y) * static_cast<size_t>(andStride);
        for (int x = 0; x < sizePx; ++x) {
            const size_t sIdx = (static_cast<size_t>(srcY) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)) * 4u;
            const uint8_t r = (sIdx + 3 < topDownRgba.size()) ? topDownRgba[sIdx + 0] : 0u;
            const uint8_t g = (sIdx + 3 < topDownRgba.size()) ? topDownRgba[sIdx + 1] : 0u;
            const uint8_t b = (sIdx + 3 < topDownRgba.size()) ? topDownRgba[sIdx + 2] : 0u;
            const uint8_t a = (sIdx + 3 < topDownRgba.size()) ? topDownRgba[sIdx + 3] : 0u;

            xorRow[x * 4 + 0] = b;
            xorRow[x * 4 + 1] = g;
            xorRow[x * 4 + 2] = r;
            xorRow[x * 4 + 3] = a;
            if (a != 0) anyNonZeroAlpha = true;

            if (!forceHiddenMask && a < 8u) {
                andRow[x / 8] |= static_cast<uint8_t>(0x80u >> (x & 7));
            }
        }
    }

    // CRITICAL WINDOWS 10/11 BLACK-BOX & PROPERTIES-BLACK-ICON GUARD:
    // Windows 10/11 Explorer and Shell Properties (CLinkPropSheet -> IImageList2::GetIcon) routinely
    // extract a higher-resolution layer (64/96/128/256 px) and box/bilinear-downscale it into a
    // smaller shell ImageList bucket (16/20/32/48 px). If only 1 single pixel has alpha == 1,
    // downscaling averages 1 / (k*k) down to 0, causing comctl32!CImageList::ReplaceIcon to treat
    // the scaled 32bpp bitmap as non-alpha and flood the entire overlay with opaque black (A=255,
    // RGB=0) — producing a black square on Desktop icons and an all-black icon in Properties!
    //
    // Fix: populate a proportional bottom-left patch of size `max(2, sizePx / 6)` (e.g., 2x2 at 16px,
    // 5x5 at 32px, 10x10 at 64px, 42x42 at 256px) with BGRA=(0, 0, 0, 1) (0.39% opacity, invisible
    // on both pure-black and pure-white icons; max channel delta <= 1/255) while keeping the 1-bit
    // AND mask 100% 0xFF (identity `(dst & 1) ^ 0 == dst` in legacy non-alpha GDI). Even under extreme
    // 256->12 (21.3x) high-quality downscaling, interior pixels remain strictly at alpha == 1 so
    // comctl32 preserves ILIF_ALPHA and NEVER renders a black box or blanked Properties icon.
    if (forceHiddenMask || !anyNonZeroAlpha) {
        std::memset(xorDst, 0, xorBytes);
        const int patchPx = std::min(sizePx, std::max(2, sizePx / 6));
        for (int y = 0; y < patchPx; ++y) {
            uint8_t* xorRow = xorDst + static_cast<size_t>(y) * static_cast<size_t>(xorStride);
            for (int x = 0; x < patchPx; ++x) {
                xorRow[x * 4 + 3] = 1u;
            }
        }
        std::memset(andDst, 0xFF, andBytes);
    }

    return blob;
}

bool WriteSingleShellIconRegValue(
    HKEY rootKey,
    const wchar_t* subKey,
    const wchar_t* valueName,
    bool shouldExist,
    const std::wstring& desiredVal,
    bool& outChanged,
    bool& outNeedsAdmin)
{
    outChanged = false;
    std::wstring curVal;
    const bool curExists = ReadRegSz(rootKey, subKey, valueName, curVal);
    const bool differs = (curExists != shouldExist) ||
                         (curExists && shouldExist && _wcsicmp(curVal.c_str(), desiredVal.c_str()) != 0);
    if (!differs) return true;

    HKEY hKey = nullptr;
    LONG rc = RegCreateKeyExW(rootKey, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr);
    if (rc != ERROR_SUCCESS || !hKey) {
        if (rc == ERROR_ACCESS_DENIED) outNeedsAdmin = true;
        return false;
    }

    LONG wrRc = ERROR_SUCCESS;
    if (shouldExist) {
        wrRc = RegSetValueExW(
            hKey, valueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(desiredVal.c_str()),
            static_cast<DWORD>((desiredVal.size() + 1u) * sizeof(wchar_t)));
    } else {
        wrRc = RegDeleteValueW(hKey, valueName);
        if (wrRc == ERROR_FILE_NOT_FOUND) wrRc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);

    if (wrRc == ERROR_ACCESS_DENIED) {
        outNeedsAdmin = true;
        return false;
    }
    if (wrRc == ERROR_SUCCESS) {
        outChanged = true;
        return true;
    }
    return false;
}

void RunHiddenToolQuiet(const std::wstring& cmdLine, DWORD waitMs) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmdLine;
    if (CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, waitMs);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

void PurgeLocalIconCacheFiles(bool* outPurgedAny) {
    bool purged = false;
    wchar_t localAppData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData)) && localAppData[0]) {
        const std::wstring base(localAppData);
        // Windows 7/10 legacy root IconCache.db
        if (DeleteFileW((base + L"\\IconCache.db").c_str())) {
            purged = true;
        }
        // Windows 10/11 %LOCALAPPDATA%\Microsoft\Windows\Explorer\iconcache_*.db
        const std::wstring expDir = base + L"\\Microsoft\\Windows\\Explorer";
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((expDir + L"\\iconcache*.db").c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    const std::wstring full = expDir + L"\\" + fd.cFileName;
                    SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                    if (DeleteFileW(full.c_str())) {
                        purged = true;
                    }
                }
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
    }
    if (outPurgedAny) *outPurgedAny = purged;
}

// Captures a primary non-elevated token from the current session's explorer.exe so that when an
// elevated saeot_tray/saeot_cli relaunches explorer.exe, Explorer runs at normal Medium-IL user privilege!
HANDLE CaptureMediumIlTokenFromExplorer() {
    HWND hShell = GetShellWindow();
    DWORD shellPid = 0;
    if (hShell) {
        GetWindowThreadProcessId(hShell, &shellPid);
    }
    if (shellPid == 0) return nullptr;

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, shellPid);
    if (!hProc) return nullptr;
    HANDLE hTok = nullptr;
    HANDLE hPrimary = nullptr;
    if (OpenProcessToken(hProc, TOKEN_DUPLICATE | TOKEN_QUERY, &hTok) && hTok) {
        DuplicateTokenEx(hTok, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary, &hPrimary);
        CloseHandle(hTok);
    }
    CloseHandle(hProc);
    return hPrimary;
}

std::vector<DWORD> FindCurrentSessionExplorerPids() {
    std::vector<DWORD> pids;
    DWORD selfSess = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &selfSess);

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"explorer.exe") == 0) {
                DWORD sess = 0;
                if (ProcessIdToSessionId(pe.th32ProcessID, &sess) && sess == selfSess) {
                    pids.push_back(pe.th32ProcessID);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pids;
}

} // namespace

ShellIconSizeTier MapPixelSizeToIconTier(int pixelSize) noexcept {
    if (pixelSize <= 24) return ShellIconSizeTier::Small16;
    if (pixelSize <= 40) return ShellIconSizeTier::Medium32;
    if (pixelSize <= 64) return ShellIconSizeTier::Large48;
    return ShellIconSizeTier::ExtraLarge96;
}

const wchar_t* ShellOverlayStyleToToken(ShellOverlayStyle style) noexcept {
    switch (style) {
        case ShellOverlayStyle::Default:   return L"default";
        case ShellOverlayStyle::Hidden:    return L"hidden";
        case ShellOverlayStyle::Minimal:   return L"minimal";
        case ShellOverlayStyle::Badge:     return L"badge";
        case ShellOverlayStyle::SubtleDot: return L"dot";
        case ShellOverlayStyle::CustomIco: return L"custom";
        default:                           return L"default";
    }
}

bool ParseShellOverlayStyleToken(const std::wstring& token, ShellOverlayStyle& outStyle) noexcept {
    const std::wstring low = ToLowerW(TrimW(token));
    if (low == L"default" || low == L"os" || low == L"windows" || low == L"0") {
        outStyle = ShellOverlayStyle::Default;
        return true;
    }
    if (low == L"hidden" || low == L"hide" || low == L"none" || low == L"off" || low == L"1") {
        outStyle = ShellOverlayStyle::Hidden;
        return true;
    }
    if (low == L"minimal" || low == L"mini" || low == L"arrow" || low == L"mono" || low == L"2") {
        outStyle = ShellOverlayStyle::Minimal;
        return true;
    }
    if (low == L"badge" || low == L"glass" || low == L"color" || low == L"fluent" || low == L"3") {
        outStyle = ShellOverlayStyle::Badge;
        return true;
    }
    if (low == L"dot" || low == L"subtle" || low == L"subtledot" || low == L"4") {
        outStyle = ShellOverlayStyle::SubtleDot;
        return true;
    }
    if (low == L"custom" || low == L"ico" || low == L"customico" || low == L"5") {
        outStyle = ShellOverlayStyle::CustomIco;
        return true;
    }
    return false;
}

const wchar_t* ShellIconSizeTierToToken(ShellIconSizeTier tier) noexcept {
    switch (tier) {
        case ShellIconSizeTier::Small16:      return L"16";
        case ShellIconSizeTier::Medium32:     return L"32";
        case ShellIconSizeTier::Large48:      return L"48";
        case ShellIconSizeTier::ExtraLarge96: return L"96";
        default:                              return L"32";
    }
}

bool ParseShellIconSizeTierToken(const std::wstring& token, ShellIconSizeTier& outTier) noexcept {
    const std::wstring low = ToLowerW(TrimW(token));
    if (low == L"16" || low == L"small" || low == L"sm") {
        outTier = ShellIconSizeTier::Small16;
        return true;
    }
    if (low == L"32" || low == L"medium" || low == L"md") {
        outTier = ShellIconSizeTier::Medium32;
        return true;
    }
    if (low == L"48" || low == L"large" || low == L"lg") {
        outTier = ShellIconSizeTier::Large48;
        return true;
    }
    if (low == L"96" || low == L"128" || low == L"256" || low == L"xl" || low == L"extralarge" || low == L"jumbo") {
        outTier = ShellIconSizeTier::ExtraLarge96;
        return true;
    }
    return false;
}

std::wstring GetDefaultSystemSettingsPath() {
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\system_settings.ini";
    const std::wstring sysPath  = GetSaeotDataDir() + L"\\system_settings.ini";
    WIN32_FILE_ATTRIBUTE_DATA uAttr{}, sAttr{};
    const bool hasUser = (GetFileAttributesExW(userPath.c_str(), GetFileExInfoStandard, &uAttr) != FALSE);
    const bool hasSys  = (GetFileAttributesExW(sysPath.c_str(), GetFileExInfoStandard, &sAttr) != FALSE);
    if (hasUser && hasSys) {
        return (CompareFileTime(&sAttr.ftLastWriteTime, &uAttr.ftLastWriteTime) > 0) ? sysPath : userPath;
    }
    if (hasUser) return userPath;
    if (hasSys)  return sysPath;
    return userPath;
}

bool HasSavedSystemIconSettings(const std::wstring* overridePath) {
    if (overridePath && !overridePath->empty()) {
        return GetFileAttributesW(overridePath->c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\system_settings.ini";
    const std::wstring sysPath  = GetSaeotDataDir() + L"\\system_settings.ini";
    return GetFileAttributesW(userPath.c_str()) != INVALID_FILE_ATTRIBUTES ||
           GetFileAttributesW(sysPath.c_str())  != INVALID_FILE_ATTRIBUTES;
}

bool InitializeFirstInstallSystemIconsIfNeeded(bool applyToRegistry, const std::wstring* overridePath) {
    if (HasSavedSystemIconSettings(overridePath)) {
        return false; // Preserve existing user configuration
    }
    const SystemIconSettings firstDefaults = MakeFirstInstallSystemIconSettings();
    if (!SaveSystemIconSettings(firstDefaults, overridePath)) {
        return false;
    }
    if (applyToRegistry && (!overridePath || overridePath->empty())) {
        ApplySystemIconSettings(firstDefaults);
    }
    return true;
}

std::wstring GetSystemIconsDirectory() {
    std::wstring dir = GetSaeotDataDir() + L"\\icons";
    CreateDirectoryW(GetSaeotDataDir().c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool LoadSystemIconSettings(SystemIconSettings& outSettings, const std::wstring* overridePath) {
    outSettings = SystemIconSettings{};
    const std::wstring path = (overridePath && !overridePath->empty())
        ? *overridePath
        : GetDefaultSystemSettingsPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return true; // Defaults
    }

    auto readGroup = [&](const wchar_t* section, ShellOverlayConfig& dst) {
        static constexpr const wchar_t* kKeys[kShellIconSizeTierCount] = {
            L"Size16", L"Size32", L"Size48", L"Size96"
        };
        wchar_t buf[1024]{};
        for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
            GetPrivateProfileStringW(section, kKeys[i], L"default", buf, _countof(buf), path.c_str());
            ShellOverlayStyle st = ShellOverlayStyle::Default;
            if (ParseShellOverlayStyleToken(buf, st)) {
                dst.styles[i] = st;
            }
        }
        GetPrivateProfileStringW(section, L"CustomIco", L"", buf, _countof(buf), path.c_str());
        dst.customIcoPath = TrimW(buf);
    };

    readGroup(L"ShortcutOverlay", outSettings.shortcut);
    readGroup(L"ShieldOverlay",   outSettings.shield);
    return true;
}

bool SaveSystemIconSettings(const SystemIconSettings& settings, const std::wstring* overridePath) {
    ScopedNamedMutex lock(kMutexConfigIniName, 5000);

    auto writeOne = [&](const std::wstring& targetPath) -> bool {
        size_t sl = targetPath.find_last_of(L"\\/");
        if (sl != std::wstring::npos) {
            CreateDirectoryW(targetPath.substr(0, sl).c_str(), nullptr);
        }
        auto writeGroup = [&](const wchar_t* section, const ShellOverlayConfig& src) -> bool {
            static constexpr const wchar_t* kKeys[kShellIconSizeTierCount] = {
                L"Size16", L"Size32", L"Size48", L"Size96"
            };
            bool ok = true;
            for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
                ok &= (WritePrivateProfileStringW(section, kKeys[i], ShellOverlayStyleToToken(src.styles[i]), targetPath.c_str()) != FALSE);
            }
            ok &= (WritePrivateProfileStringW(section, L"CustomIco", src.customIcoPath.c_str(), targetPath.c_str()) != FALSE);
            return ok;
        };
        return writeGroup(L"ShortcutOverlay", settings.shortcut) &&
               writeGroup(L"ShieldOverlay",   settings.shield);
    };

    if (overridePath && !overridePath->empty()) {
        return writeOne(*overridePath);
    }
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\system_settings.ini";
    const std::wstring sysPath  = GetSaeotDataDir() + L"\\system_settings.ini";
    const bool okUser = writeOne(userPath);
    const bool okSys  = writeOne(sysPath);
    return okUser || okSys;
}

void RenderShellOverlayLayerRGBA(
    ShellOverlayKind kind,
    ShellOverlayStyle style,
    int sizePx,
    std::vector<uint8_t>& outRgba,
    const std::wstring& customIcoPath)
{
    if (sizePx < 16) sizePx = 16;
    if (sizePx > 256) sizePx = 256;
    const size_t nPx = static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx);

    if (style == ShellOverlayStyle::Hidden) {
        outRgba.assign(nPx * 4u, 0u);
        return;
    }
    if (style == ShellOverlayStyle::Default) {
        if (ExtractNativeStockOverlayRGBA(kind, sizePx, outRgba)) {
            return;
        }
        // Fallback to minimal if stock extraction unavailable
        style = ShellOverlayStyle::Minimal;
    }
    if (style == ShellOverlayStyle::CustomIco) {
        if (ExtractCustomIcoRGBA(customIcoPath, sizePx, outRgba)) {
            return;
        }
        // If custom path missing/invalid, fall back cleanly to Default stock icon
        if (ExtractNativeStockOverlayRGBA(kind, sizePx, outRgba)) {
            return;
        }
        outRgba.assign(nPx * 4u, 0u);
        return;
    }

    outRgba.assign(nPx * 4u, 0u);
    constexpr int kSub = 4; // 4x4 = 16x supersampling for razor-sharp anti-aliasing
    const float invSize = 1.0f / static_cast<float>(sizePx);
    constexpr float kSubOffsets[kSub] = { 0.125f, 0.375f, 0.625f, 0.875f };

    for (int y = 0; y < sizePx; ++y) {
        for (int x = 0; x < sizePx; ++x) {
            float accR = 0.0f, accG = 0.0f, accB = 0.0f, accA = 0.0f;
            for (int sy = 0; sy < kSub; ++sy) {
                const float v = (static_cast<float>(y) + kSubOffsets[sy]) * invSize;
                for (int sx = 0; sx < kSub; ++sx) {
                    const float u = (static_cast<float>(x) + kSubOffsets[sx]) * invSize;
                    const RgbaF s = SampleOverlayPixel(kind, style, u, v, sizePx);
                    accR += s.r * s.a;
                    accG += s.g * s.a;
                    accB += s.b * s.a;
                    accA += s.a;
                }
            }
            const float avgA = accA / static_cast<float>(kSub * kSub);
            if (avgA > 1e-4f) {
                const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)) * 4u;
                outRgba[idx + 0] = FloatToByte(accR / accA);
                outRgba[idx + 1] = FloatToByte(accG / accA);
                outRgba[idx + 2] = FloatToByte(accB / accA);
                outRgba[idx + 3] = FloatToByte(avgA);
            }
        }
    }
}

void RenderShellOverlayPreviewBGRA(
    ShellOverlayKind kind,
    ShellOverlayStyle style,
    int iconSizePx,
    int canvasPx,
    bool darkMode,
    std::vector<uint8_t>& outBgra,
    const std::wstring& customIcoPath)
{
    iconSizePx = std::clamp(iconSizePx, 16, 256);
    canvasPx   = std::clamp(canvasPx,   16, 256);

    // 1. Render exact overlay layer at the true icon size (`iconSizePx`) for authentic 1:1 WYSIWYG parity
    std::vector<uint8_t> overlayRgba;
    RenderShellOverlayLayerRGBA(kind, style, iconSizePx, overlayRgba, customIcoPath);

    // 2. Render a crisp stylized modern app icon backdrop + composite the exact overlay
    outBgra.assign(static_cast<size_t>(canvasPx) * static_cast<size_t>(canvasPx) * 4u, 0u);
    const float invC = 1.0f / static_cast<float>(canvasPx);
    const float aa = 1.15f * invC;

    for (int y = 0; y < canvasPx; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) * invC;
        for (int x = 0; x < canvasPx; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) * invC;

            // Stylized modern macOS/Fluent rounded-square app icon (indigo-violet gradient with subtle motif)
            RgbaF px{};
            const float dTile = SdRoundedBox(u, v, 0.5f, 0.5f, 0.43f, 0.43f, 0.19f);
            const float tileCov = 1.0f - SmoothStep(-aa, aa, dTile);
            if (tileCov > 0.0f) {
                const float g = ClampF(0.25f * u + 0.75f * v, 0.0f, 1.0f);
                if (kind == ShellOverlayKind::ShortcutArrow) {
                    // Sleek oceanic blue-indigo app tile
                    px.r = 0.14f + 0.16f * g;
                    px.g = 0.34f + 0.24f * (1.0f - g);
                    px.b = 0.76f + 0.16f * (1.0f - g);
                } else {
                    // Sleek deep violet-slate admin app tile
                    px.r = 0.24f + 0.16f * (1.0f - g);
                    px.g = 0.20f + 0.12f * (1.0f - g);
                    px.b = 0.48f + 0.22f * (1.0f - g);
                }
                px.a = tileCov;

                // Crisp minimalist inner glyph (rounded inner card + stylized "A" / app window bar)
                const float dBar = SdRoundedBox(u, v, 0.5f, 0.34f, 0.23f, 0.055f, 0.03f);
                const float barCov = 1.0f - SmoothStep(-aa, aa, dBar);
                if (barCov > 0.0f) {
                    BlendOver(px, RgbaF{ 1.0f, 1.0f, 1.0f, barCov * 0.88f });
                }
                const float dLine1 = SdRoundedBox(u, v, 0.44f, 0.52f, 0.17f, 0.038f, 0.02f);
                const float l1Cov = 1.0f - SmoothStep(-aa, aa, dLine1);
                if (l1Cov > 0.0f) {
                    BlendOver(px, RgbaF{ 0.90f, 0.95f, 1.0f, l1Cov * 0.62f });
                }
                const float dLine2 = SdRoundedBox(u, v, 0.50f, 0.65f, 0.23f, 0.038f, 0.02f);
                const float l2Cov = 1.0f - SmoothStep(-aa, aa, dLine2);
                if (l2Cov > 0.0f) {
                    BlendOver(px, RgbaF{ 0.90f, 0.95f, 1.0f, l2Cov * 0.42f });
                }

                // Subtle glass highlight rim
                const float rim = 1.0f - SmoothStep(0.0f, aa * 1.8f, std::fabs(dTile + 0.018f));
                if (rim > 0.0f) {
                    BlendOver(px, RgbaF{ 1.0f, 1.0f, 1.0f, rim * (darkMode ? 0.30f : 0.42f) });
                }
            }

            // Bilinearly sample our exact overlay layer at `(u, v)`
            const float fx = ClampF(u * static_cast<float>(iconSizePx) - 0.5f, 0.0f, static_cast<float>(iconSizePx - 1));
            const float fy = ClampF(v * static_cast<float>(iconSizePx) - 0.5f, 0.0f, static_cast<float>(iconSizePx - 1));
            const int x0 = static_cast<int>(fx);
            const int y0 = static_cast<int>(fy);
            const int x1 = std::min(x0 + 1, iconSizePx - 1);
            const int y1 = std::min(y0 + 1, iconSizePx - 1);
            const float tx = fx - static_cast<float>(x0);
            const float ty = fy - static_cast<float>(y0);

            auto fetchOv = [&](int ix, int iy) -> RgbaF {
                const size_t idx = (static_cast<size_t>(iy) * static_cast<size_t>(iconSizePx) + static_cast<size_t>(ix)) * 4u;
                return RgbaF{
                    static_cast<float>(overlayRgba[idx + 0]) / 255.0f,
                    static_cast<float>(overlayRgba[idx + 1]) / 255.0f,
                    static_cast<float>(overlayRgba[idx + 2]) / 255.0f,
                    static_cast<float>(overlayRgba[idx + 3]) / 255.0f
                };
            };
            const RgbaF c00 = fetchOv(x0, y0), c10 = fetchOv(x1, y0);
            const RgbaF c01 = fetchOv(x0, y1), c11 = fetchOv(x1, y1);
            const float w00 = (1.0f - tx) * (1.0f - ty);
            const float w10 = tx * (1.0f - ty);
            const float w01 = (1.0f - tx) * ty;
            const float w11 = tx * ty;
            const float oa = c00.a * w00 + c10.a * w10 + c01.a * w01 + c11.a * w11;
            if (oa > 1e-4f) {
                RgbaF ov{};
                ov.r = (c00.r * c00.a * w00 + c10.r * c10.a * w10 + c01.r * c01.a * w01 + c11.r * c11.a * w11) / oa;
                ov.g = (c00.g * c00.a * w00 + c10.g * c10.a * w10 + c01.g * c01.a * w01 + c11.g * c11.a * w11) / oa;
                ov.b = (c00.b * c00.a * w00 + c10.b * c10.a * w10 + c01.b * c01.a * w01 + c11.b * c11.a * w11) / oa;
                ov.a = oa;
                BlendOver(px, ov);
            }

            // WinUI WriteableBitmap expects premultiplied BGRA
            const size_t dstIdx = (static_cast<size_t>(y) * static_cast<size_t>(canvasPx) + static_cast<size_t>(x)) * 4u;
            outBgra[dstIdx + 0] = FloatToByte(px.b * px.a);
            outBgra[dstIdx + 1] = FloatToByte(px.g * px.a);
            outBgra[dstIdx + 2] = FloatToByte(px.r * px.a);
            outBgra[dstIdx + 3] = FloatToByte(px.a);
        }
    }
}

bool GenerateShellOverlayIcoFile(
    ShellOverlayKind kind,
    const ShellOverlayConfig& cfg,
    const std::wstring& outputIcoPath)
{
    if (outputIcoPath.empty()) return false;
    size_t sl = outputIcoPath.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        CreateDirectoryW(outputIcoPath.substr(0, sl).c_str(), nullptr);
    }

    constexpr uint16_t kCount = static_cast<uint16_t>(sizeof(kShellOverlayIcoSizes) / sizeof(kShellOverlayIcoSizes[0]));
    std::vector<std::vector<uint8_t>> payloads(kCount);
    for (uint16_t i = 0; i < kCount; ++i) {
        const int sz = kShellOverlayIcoSizes[i];
        const ShellIconSizeTier tier = MapPixelSizeToIconTier(sz);
        const ShellOverlayStyle st = cfg.At(tier);
        std::vector<uint8_t> rgba;
        RenderShellOverlayLayerRGBA(kind, st, sz, rgba, cfg.customIcoPath);
        payloads[i] = EncodeIcoDib32(rgba, sz, st == ShellOverlayStyle::Hidden);
    }

#pragma pack(push, 1)
    struct IcoDirHeader {
        uint16_t reserved;
        uint16_t type;
        uint16_t count;
    };
    struct IcoDirEntry {
        uint8_t  width;
        uint8_t  height;
        uint8_t  colorCount;
        uint8_t  reserved;
        uint16_t planes;
        uint16_t bitCount;
        uint32_t bytesInRes;
        uint32_t imageOffset;
    };
#pragma pack(pop)

    IcoDirHeader hdr{ 0u, 1u, kCount };
    std::vector<IcoDirEntry> entries(kCount);
    uint32_t offset = static_cast<uint32_t>(sizeof(IcoDirHeader) + sizeof(IcoDirEntry) * kCount);
    for (uint16_t i = 0; i < kCount; ++i) {
        const int sz = kShellOverlayIcoSizes[i];
        entries[i].width       = (sz >= 256) ? 0u : static_cast<uint8_t>(sz);
        entries[i].height      = (sz >= 256) ? 0u : static_cast<uint8_t>(sz);
        entries[i].colorCount  = 0u;
        entries[i].reserved    = 0u;
        entries[i].planes      = 1u;
        entries[i].bitCount    = 32u;
        entries[i].bytesInRes  = static_cast<uint32_t>(payloads[i].size());
        entries[i].imageOffset = offset;
        offset += entries[i].bytesInRes;
    }

    // Write atomically via temp file + MoveFileExW(MOVEFILE_REPLACE_EXISTING)
    const std::wstring tmpPath = outputIcoPath + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
        ofs.write(reinterpret_cast<const char*>(entries.data()), static_cast<std::streamsize>(sizeof(IcoDirEntry) * kCount));
        for (uint16_t i = 0; i < kCount; ++i) {
            ofs.write(reinterpret_cast<const char*>(payloads[i].data()), static_cast<std::streamsize>(payloads[i].size()));
        }
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            DeleteFileW(tmpPath.c_str());
            return false;
        }
    }

    if (!MoveFileExW(tmpPath.c_str(), outputIcoPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // Fallback: if Explorer holds a lock on the existing .ico, copy directly or write cleanly
        if (!CopyFileW(tmpPath.c_str(), outputIcoPath.c_str(), FALSE)) {
            DeleteFileW(tmpPath.c_str());
            return false;
        }
        DeleteFileW(tmpPath.c_str());
    }
    return true;
}

LiveShellIconsRegistryState QueryLiveShellIconsRegistryState() {
    LiveShellIconsRegistryState st{};
    st.hasShortcutOverride = ReadRegSz(HKEY_LOCAL_MACHINE, kShellIconsRegPath, kShortcutRegValName, st.shortcutValue);
    st.hasShieldOverride   = ReadRegSz(HKEY_LOCAL_MACHINE, kShellIconsRegPath, kShieldRegValName, st.shieldValue);
    return st;
}

static ShellIconApplyResult ApplySystemIconSettingsCore(
    const SystemIconSettings& settings,
    HKEY rootKey,
    const wchar_t* subKey,
    const std::wstring& backupPath,
    const std::wstring& iconsDir,
    bool isLiveOs)
{
    ShellIconApplyResult res{};
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);

    EnsureShellIconsBackedUpLocked(backupPath, rootKey, subKey);
    const ShellIconsBackupData bak = LoadShellIconsBackup(backupPath);

    CreateDirectoryW(iconsDir.c_str(), nullptr);
    if (isLiveOs) {
        GrantAppContainerReadExecuteAcl(iconsDir);
    }

    const std::wstring shortcutIco = iconsDir + L"\\saeot_shortcut.ico";
    const std::wstring shieldIco   = iconsDir + L"\\saeot_shield.ico";
    res.shortcutIcoPath = shortcutIco;
    res.shieldIcoPath   = shieldIco;

    // 1. Shortcut Arrow ("29")
    if (settings.shortcut.IsAllDefault()) {
        WriteSingleShellIconRegValue(rootKey, subKey, kShortcutRegValName,
            bak.has29, bak.val29, res.shortcutChanged, res.needsAdmin);
        DeleteFileW(shortcutIco.c_str());
    } else {
        if (!GenerateShellOverlayIcoFile(ShellOverlayKind::ShortcutArrow, settings.shortcut, shortcutIco)) {
            res.icoWriteFailed = true;
            res.errorDetail = L"Failed to generate saeot_shortcut.ico";
        } else {
            if (isLiveOs) GrantAppContainerReadExecuteAcl(shortcutIco);
            const std::wstring regVal = shortcutIco + L",0";
            WriteSingleShellIconRegValue(rootKey, subKey, kShortcutRegValName,
                true, regVal, res.shortcutChanged, res.needsAdmin);
        }
    }

    // 2. UAC Admin Shield ("77")
    if (settings.shield.IsAllDefault()) {
        WriteSingleShellIconRegValue(rootKey, subKey, kShieldRegValName,
            bak.has77, bak.val77, res.shieldChanged, res.needsAdmin);
        DeleteFileW(shieldIco.c_str());
    } else {
        if (!GenerateShellOverlayIcoFile(ShellOverlayKind::UacShield, settings.shield, shieldIco)) {
            res.icoWriteFailed = true;
            if (!res.errorDetail.empty()) res.errorDetail += L"; ";
            res.errorDetail += L"Failed to generate saeot_shield.ico";
        } else {
            if (isLiveOs) GrantAppContainerReadExecuteAcl(shieldIco);
            const std::wstring regVal = shieldIco + L",0";
            WriteSingleShellIconRegValue(rootKey, subKey, kShieldRegValName,
                true, regVal, res.shieldChanged, res.needsAdmin);
        }
    }

    if (isLiveOs && !res.needsAdmin) {
        RefreshShellIconCache(/*restartExplorer=*/false, nullptr);
    }
    return res;
}

ShellIconApplyResult ApplySystemIconSettings(const SystemIconSettings& settings) {
    return ApplySystemIconSettingsCore(
        settings,
        HKEY_LOCAL_MACHINE,
        kShellIconsRegPath,
        GetBackupIniPath(),
        GetSystemIconsDirectory(),
        /*isLiveOs=*/true);
}

ShellIconApplyResult RestoreNativeShellIcons() {
    SystemIconSettings defaults{};
    return ApplySystemIconSettingsCore(
        defaults,
        HKEY_LOCAL_MACHINE,
        kShellIconsRegPath,
        GetBackupIniPath(),
        GetSystemIconsDirectory(),
        /*isLiveOs=*/true);
}

ShellIconApplyResult ApplySystemIconSettingsForTest(
    const SystemIconSettings& settings,
    HKEY testRootKey,
    const wchar_t* testShellIconsSubKey,
    const std::wstring& testBackupIniPath,
    const std::wstring& testIconsDir)
{
    return ApplySystemIconSettingsCore(
        settings,
        testRootKey,
        testShellIconsSubKey,
        testBackupIniPath,
        testIconsDir,
        /*isLiveOs=*/false);
}

ShellIconApplyResult RestoreNativeShellIconsForTest(
    HKEY testRootKey,
    const wchar_t* testShellIconsSubKey,
    const std::wstring& testBackupIniPath,
    const std::wstring& testIconsDir)
{
    SystemIconSettings defaults{};
    return ApplySystemIconSettingsCore(
        defaults,
        testRootKey,
        testShellIconsSubKey,
        testBackupIniPath,
        testIconsDir,
        /*isLiveOs=*/false);
}

bool RefreshShellIconCache(bool restartExplorer, bool* outPurgedCacheDb) {
    if (outPurgedCacheDb) *outPurgedCacheDb = false;

    if (!restartExplorer) {
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
        RunHiddenToolQuiet(L"ie4uinit.exe -show", 3000);
        return true;
    }

    // Capture a non-elevated Medium-IL token from the live explorer.exe BEFORE stopping it so
    // the relaunched Explorer preserves exact standard-user privilege level (never elevated!).
    HANDLE hMediumTok = CaptureMediumIlTokenFromExplorer();

    // 1. Request graceful Explorer shutdown via official Shell_TrayWnd shutdown message (0x05B4)
    //    so winlogon.exe does NOT immediately auto-restart Explorer before we purge iconcache_*.db!
    if (HWND hTray = FindWindowW(L"Shell_TrayWnd", nullptr)) {
        PostMessageW(hTray, 0x05B4 /*WM_USER + 436*/, 0, 0);
    }

    const DWORD deadline = GetTickCount() + 2500u;
    while (GetTickCount() < deadline) {
        if (FindCurrentSessionExplorerPids().empty()) break;
        Sleep(80);
    }

    // Fallback: terminate any remaining explorer.exe in the current user session
    const auto remaining = FindCurrentSessionExplorerPids();
    for (DWORD pid : remaining) {
        if (HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid)) {
            TerminateProcess(hp, 0);
            WaitForSingleObject(hp, 1500);
            CloseHandle(hp);
        }
    }
    Sleep(150);

    // 2. Purge %LOCALAPPDATA%\Microsoft\Windows\Explorer\iconcache_*.db while Explorer is stopped
    PurgeLocalIconCacheFiles(outPurgedCacheDb);

    // 3. Relaunch explorer.exe cleanly (at captured Medium-IL token if elevated!)
    wchar_t winDir[MAX_PATH]{};
    const UINT nWin = GetWindowsDirectoryW(winDir, _countof(winDir));
    const std::wstring expPath = (nWin > 0 && nWin < MAX_PATH)
        ? (std::wstring(winDir, nWin) + L"\\explorer.exe")
        : L"C:\\Windows\\explorer.exe";

    bool launched = false;
    if (FindCurrentSessionExplorerPids().empty()) {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (hMediumTok && IsCurrentProcessElevated()) {
            if (CreateProcessWithTokenW(hMediumTok, LOGON_WITH_PROFILE, expPath.c_str(), nullptr,
                                        0, nullptr, nullptr, &si, &pi)) {
                launched = true;
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
        }
        if (!launched) {
            if (CreateProcessW(expPath.c_str(), nullptr, nullptr, nullptr, FALSE,
                               0, nullptr, nullptr, &si, &pi)) {
                launched = true;
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
        }
    } else {
        launched = true;
    }

    if (hMediumTok) CloseHandle(hMediumTok);

    // Wait briefly for Explorer taskbar to come back, then flush association/icon notifications
    for (int i = 0; i < 20; ++i) {
        if (FindWindowW(L"Shell_TrayWnd", nullptr) != nullptr) break;
        Sleep(100);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
    RunHiddenToolQuiet(L"ie4uinit.exe -show", 3000);
    return launched;
}

} // namespace saeot
