#pragma once

#include "../common/saeot_shared.h"
#include "macos_blending.h"

#include <atomic>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct FT_LibraryRec_;
struct FT_FaceRec_;
struct FT_Outline_;

namespace saeot {

struct RuntimeFontSubPolicy;
struct ShapedEmojiGlyph;

enum SyntheticStyleFlags : uint32_t {
    kSynthNone    = 0,
    kSynthBold    = 1 << 0,
    kSynthOblique = 1 << 1,
};

struct CachedGlyph {
    int32_t width       = 0;   // In pixels (for LCD mode, pixels = byteWidth / 3; for Color BGRA, pixels = byteWidth / 4)
    int32_t height      = 0;
    int32_t pitch       = 0;   // Bytes per row
    int32_t bearingX    = 0;   // Left bearing in pixels
    int32_t bearingY    = 0;   // Top bearing in pixels (positive = above baseline)
    int32_t advanceX26_6 = 0;  // Unhinted fractional advance in 26.6 fixed point
    bool    isLcd            = false;
    bool    isColorBgra      = false; // True when pixels hold premultiplied 32-bit BGRA color emoji
    bool    isEmbeddedBitmap = false; // True when rasterized directly from an EBDT/bdat embedded bitmap strike
    std::vector<uint8_t> pixels; // Grayscale: W*H; LCD: W*3*H; ColorBGRA: W*4*H
};

struct FontFaceEntry {
    uint64_t faceKey = 0;
    int32_t  faceIndex = 0;
    uint32_t numGlyphs = 0;
    uint64_t lastUseSerial = 0;
    bool     isColorFont = false;
    bool     hasEmbeddedBitmaps = false; // True when non-color font has EBDT/bdat bitmap strikes
    bool     isVariableFont = false;     // True when face has OpenType fvar variation axes
    bool     emojiReverseMapBuilt = false;
    std::unordered_map<uint32_t, uint32_t> glyphToEmojiCp; // glyphIndex -> Unicode emoji codepoint
    bool     saeotKbdReverseMapBuilt = false;
    std::unordered_map<uint32_t, uint32_t> glyphToSaeotKbdCp; // glyphIndex -> standard Apple Keyboard symbol codepoint
    bool     saeotSymReverseMapBuilt = false;
    std::unordered_map<uint32_t, uint32_t> glyphToSaeotSymCp; // glyphIndex -> any Saeot Symbol codepoint (for Segoe UI Symbol)

    // Zero-copy shared OS file mapping (0 private RAM across all processes!)
    HANDLE         hFile      = INVALID_HANDLE_VALUE;
    HANDLE         hMapping   = nullptr;
    const uint8_t* mappedView = nullptr;
    size_t         mappedSize = 0;

    // Heap fallback only for transient in-memory/web fonts
    std::vector<uint8_t> fontBytes;
    FT_FaceRec_* ftFace = nullptr;

    FontFaceEntry() = default;
    ~FontFaceEntry();
    FontFaceEntry(const FontFaceEntry&) = delete;
    FontFaceEntry& operator=(const FontFaceEntry&) = delete;
};

struct GlyphCacheKey {
    uint64_t faceKey;
    uint32_t glyphIndex;
    uint32_t ppemX26_6;
    uint32_t ppemY26_6;
    uint8_t  subpixelPhase;
    uint8_t  subpixelPhaseY;
    uint8_t  synthFlags;
    uint8_t  renderMode;
    uint8_t  allowColor;
    uint8_t  hintingMode;
    uint8_t  lcdFilterMode;
    uint8_t  ignoreEbdt;
    int8_t   skewQuant; // Quantized horizontal shear in units of 1/64 (for Chromium/Skia oblique matrices)

    bool operator==(const GlyphCacheKey& o) const noexcept {
        return faceKey == o.faceKey &&
               glyphIndex == o.glyphIndex &&
               ppemX26_6 == o.ppemX26_6 &&
               ppemY26_6 == o.ppemY26_6 &&
               subpixelPhase == o.subpixelPhase &&
               subpixelPhaseY == o.subpixelPhaseY &&
               synthFlags == o.synthFlags &&
               renderMode == o.renderMode &&
               allowColor == o.allowColor &&
               hintingMode == o.hintingMode &&
               lcdFilterMode == o.lcdFilterMode &&
               ignoreEbdt == o.ignoreEbdt &&
               skewQuant == o.skewQuant;
    }
};

struct GlyphCacheKeyHash {
    size_t operator()(const GlyphCacheKey& k) const noexcept {
        uint64_t h = k.faceKey ^ (static_cast<uint64_t>(k.glyphIndex) * 0x9E3779B97F4A7C15ULL);
        h ^= (static_cast<uint64_t>(k.ppemX26_6) << 17) | (static_cast<uint64_t>(k.ppemY26_6) >> 3);
        h ^= (static_cast<uint64_t>(k.subpixelPhase) << 48) | (static_cast<uint64_t>(k.subpixelPhaseY) << 52) |
             (static_cast<uint64_t>(k.synthFlags) << 40) | (static_cast<uint64_t>(k.renderMode) << 32) |
             (static_cast<uint64_t>(k.allowColor) << 56) | (static_cast<uint64_t>(k.hintingMode) << 24) |
             (static_cast<uint64_t>(k.lcdFilterMode) << 28) |
             (static_cast<uint64_t>(k.ignoreEbdt) << 58) |
             (static_cast<uint64_t>(static_cast<uint8_t>(k.skewQuant)) << 16);
        h ^= (h >> 33);
        h *= 0xff51afd7ed558ccdULL;
        h ^= (h >> 33);
        return static_cast<size_t>(h);
    }
};

// Computes a fast deterministic 64-bit FNV-1a hash for font keys.
uint64_t ComputeFontKeyHash(const void* data, size_t size, uint64_t salt = 0);

// Computes a multi-monitor-aware glyph cache capacity (1 -> 8192, 2 -> 12288,
// 3 -> 16384, 4 -> 20480, ..., clamped to [8192, 32768]) so dual/triple/quad/N-monitor
// mixed-DPI setups never thrash glyphs across displays.
size_t ComputeRecommendedGlyphCacheCapacity(int monitorCount) noexcept;

// Normalizes mixed per-contour winding in-place before FT_Outline_EmboldenXY so fonts with
// reversed sub-component contours (e.g. stock Windows Gulim/Dotum/Batang/Gungsuh/SimSun/Noto)
// expand every stroke outward consistently instead of eroding reversed strokes inward.
// Returns the number of contours whose winding was reversed.
int NormalizeOutlineWindingForEmbolden(FT_Outline_* outline);

// Core FreeType engine implementing macOS CoreGraphics/CoreText font rendering.
class MacOSFreeTypeEngine {
public:
    MacOSFreeTypeEngine();
    ~MacOSFreeTypeEngine();

    MacOSFreeTypeEngine(const MacOSFreeTypeEngine&) = delete;
    MacOSFreeTypeEngine& operator=(const MacOSFreeTypeEngine&) = delete;

    bool Initialize();
    void Shutdown();

    // Updates rendering parameters and invalidates glyph cache if rendering parameters changed.
    void UpdateConfig(const SaeotConfig& config, uint32_t generation);
    SaeotConfig GetConfig() const;

    // Loads or retrieves a cached FreeType face from raw TTF/OTF/TTC font bytes.
    // If faceIndex < 0 and hintFamilyName/expectedHeadTable54 is provided, searches TTC sub-faces for the exact match.
    bool RegisterOrGetFaceFromMemory(
        uint64_t faceKey,
        const uint8_t* data,
        size_t size,
        int32_t faceIndex,
        const wchar_t* hintFamilyName = nullptr,
        bool hintBold = false,
        bool hintItalic = false,
        const uint8_t* expectedHeadTable54 = nullptr);

    // Zero-copy OS file-mapped font loader (shares single physical copy across all processes!).
    bool RegisterOrGetFaceFromFile(
        uint64_t faceKey,
        const std::wstring& filePath,
        int32_t faceIndex = 0,
        const wchar_t* hintFamilyName = nullptr,
        bool hintBold = false,
        bool hintItalic = false,
        const uint8_t* expectedHeadTable54 = nullptr);

    // Applies OpenType Variable Font design axis coordinates (e.g., wght/wdth/opsz from IDWriteFontFace5).
    bool ApplyVariableFontAxes(uint64_t faceKey, const std::vector<std::pair<uint32_t, float>>& tagValuePairs);

    // Resolves and applies OpenType Variable Font axes for GDI / Titlebar faces:
    // matches fvar named instances (e.g. "Bahnschrift Condensed", "Bahnschrift SemiCondensed",
    // "Segoe UI Variable Small/Display", "Noto Sans KR Medium"), applies width keyword fallbacks
    // for 'wdth', honors GDI effWeight on 'wght', and optionally applies ENUMLOGFONTEXDVW axes.
    bool ApplyVariableFontAxesForGdi(
        uint64_t faceKey,
        const wchar_t* faceNameHint,
        int32_t effWeight,
        float ppemY = 0.0f,
        const std::vector<float>* explicitDesignCoords = nullptr);

    bool HasFace(uint64_t faceKey) const;
    uint32_t GetFaceGlyphCount(uint64_t faceKey) const;
    bool IsColorFont(uint64_t faceKey) const;
    bool IsVariableFont(uint64_t faceKey) const;
    bool HasEmbeddedBitmaps(uint64_t faceKey) const;
    bool HasColorGlyph(uint64_t faceKey, uint32_t glyphIndex) const;

    // Reverse-maps a glyph index from a monochrome font (e.g. Segoe UI Symbol / Malgun Gothic
    // selected by Uniscribe/GDI FontLink) back to an Emoji Unicode codepoint (or 0 if not an emoji).
    uint32_t LookupEmojiCodepointForGlyph(uint64_t faceKey, uint32_t glyphIndex);

    // Reverse-maps a glyph index from a fallback monochrome font (e.g. Segoe UI Symbol selected by
    // Uniscribe/DrawTextW) back to one of the 28 standard Unicode Apple Keyboard symbol codepoints
    // (never touches PUA icons), or returns 0 if not an Apple Keyboard symbol glyph.
    uint32_t LookupSaeotKeyboardCodepointForGlyph(uint64_t faceKey, uint32_t glyphIndex);

    // Reverse-maps a glyph index from Segoe UI Symbol (which Windows GDI FontLink maps onto 60
    // Nintendo PUA + 28 Apple Keyboard codepoints) back to the matching Saeot Symbol codepoint.
    uint32_t LookupSaeotSymbolCodepointForGlyph(uint64_t faceKey, uint32_t glyphIndex);

    // Auto-loads the built-in "Saeot Symbols" TrueType face (zero-copy file mapped or embedded memory).
    uint64_t EnsureSaeotSymbolsFallbackFace();

    // Auto-loads the best installed system color emoji font (Apple Color Emoji -> Segoe UI Emoji -> Noto Color Emoji).
    // Returns 0 if no color emoji font is available on the system.
    uint64_t EnsureSystemEmojiFace();

    // Auto-loads Windows 11 Segoe UI Emoji (C:\Windows\Fonts\seguiemj.ttf) explicitly for Uniscribe-matched shaping.
    uint64_t EnsureSegoeUiEmojiFace();

    // Shapes a multi-codepoint emoji cluster (ZWJ / skin-tone / keycap / family / couple / handshake)
    // and returns the exact matching FreeType faceKey + positioned glyph sequence.
    bool ShapeEmojiCluster(
        const wchar_t* utf16,
        size_t len,
        float ppemX,
        float ppemY,
        uint64_t& outFaceKey,
        std::vector<ShapedEmojiGlyph>& outGlyphs);

    // Auto-loads a memory-mapped CJK/Korean fallback font (Malgun Gothic -> Yu Gothic -> Microsoft YaHei).
    uint64_t EnsureSystemCjkFallbackFace();

    // Resolves a missing non-ASCII Unicode codepoint across Windows 11 zero-copy mapped system fallback fonts
    // (Malgun Gothic, Microsoft YaHei, Microsoft JhengHei, Yu Gothic, SimSun, Segoe UI, Nirmala, Leelawadee),
    // prioritized by the GDI charset hint (e.g. GB2312_CHARSET -> Microsoft YaHei / SimSun first).
    bool ResolveSystemFallbackGlyph(
        uint32_t codepoint,
        uint8_t charsetHint,
        uint64_t excludeFaceKey,
        uint64_t& outFaceKey,
        uint32_t& outGlyphIndex);

    // Zero-copy loads (and caches) a named installed system font family for per-region companion fallback.
    uint64_t EnsureNamedInstalledFace(const std::wstring& fontFamilyName);

    // Resolves a missing codepoint in a specific named installed fallback font family.
    bool ResolveNamedFallbackGlyph(
        const std::wstring& fontFamilyName,
        uint32_t codepoint,
        uint64_t excludeFaceKey,
        uint64_t& outFaceKey,
        uint32_t& outGlyphIndex);

    // Resolves an explicitly configured per-region override font EVEN WHEN the primary target font
    // already contains a glyph for `codepoint` (e.g. NanumMyeongjo -> NanumMyeongjo with LatinBasic -> SF Pro,
    // or global major-region overrides). Protects Saeot Symbols and Color Emojis.
    bool ResolvePolicyExplicitRegionOverrideGlyph(
        const RuntimeFontSubPolicy& policy,
        uint32_t codepoint,
        const wchar_t* localeName,
        uint64_t primaryFaceKey,
        uint64_t& outFaceKey,
        uint32_t& outGlyphIndex);

    // Resolves a missing codepoint honoring a Font Substitution Rule's per-region companion fallbacks
    // and `fallbackToSystemDefault` setting (sets outSuppressedByPolicy=true when fallback is disallowed).
    bool ResolvePolicyFallbackGlyph(
        const RuntimeFontSubPolicy& policy,
        uint32_t codepoint,
        const wchar_t* localeName,
        uint8_t charsetHint,
        uint64_t excludeFaceKey,
        uint64_t& outFaceKey,
        uint32_t& outGlyphIndex,
        bool& outSuppressedByPolicy);

    // Loads a font file from disk into the cache via zero-copy file mapping.
    bool LoadFaceFromFile(uint64_t faceKey, const std::wstring& filePath, int32_t faceIndex = 0);

    // Maps a Unicode codepoint to a glyph index for a loaded face.
    uint32_t GetGlyphIndex(uint64_t faceKey, uint32_t codepoint);

    // Gets unhinted kerning adjustment in 26.6 fixed point.
    int32_t GetKerning26_6(uint64_t faceKey, uint32_t leftGlyph, uint32_t rightGlyph, float ppemX, float ppemY);

    // Gets font ascent/descent in pixels at the requested ppem.
    bool GetFaceMetricsPixels(uint64_t faceKey, float ppemY, float& outAscent, float& outDescent, float& outLineHeight);

    // Gets natural unscaled average character width in pixels (from OS/2 xAvgCharWidth) at ppemY.
    float GetFaceNaturalAvgWidthPixels(uint64_t faceKey, float ppemY);

    // Measures FreeType's isotropic (ppemX == ppemY) unhinted horizontal advances in pixels for
    // a batch of Unicode codepoints (honoring active Variable Font axes). Writes 0.0f for codepoints
    // absent from the face's cmap so callers never mix GDI FontLink fallback metrics with base metrics.
    bool MeasureFaceNaturalAdvances(
        uint64_t faceKey,
        float ppemY,
        const uint32_t* codepoints,
        size_t count,
        float* outAdvancesPx);

    // Rasterizes (or fetches from LRU cache) a single glyph using macOS rendering pipeline.
    // When allowColor=true and face is a color emoji font, produces premultiplied 32-bit BGRA color emoji!
    std::shared_ptr<const CachedGlyph> RasterizeGlyph(
        uint64_t faceKey,
        uint32_t glyphIndex,
        float ppemX,
        float ppemY,
        float fractionalX,
        uint32_t synthFlags,
        bool allowColor = true,
        uint8_t fgR = 0, uint8_t fgG = 0, uint8_t fgB = 0,
        float fractionalY = 0.0f,
        float skewX = 0.0f);

    // Renders a UTF-16 string directly into a 32-bit BGRA top-down opaque pixel buffer.
    bool RenderStringToBGRA(
        uint64_t faceKey,
        const wchar_t* text,
        size_t length,
        float ppem,
        uint32_t synthFlags,
        float baselineX,
        float baselineY,
        uint8_t fgR, uint8_t fgG, uint8_t fgB,
        uint8_t* dstBGRA,
        int32_t dstWidth,
        int32_t dstHeight,
        int32_t dstStrideBytes);

    // Renders a UTF-16 string with macOS FreeType + full-color emoji + CJK fallback into a
    // transparent premultiplied 32-bit ARGB buffer (for UpdateLayeredWindow titlebar overlays).
    // If maxWidthPx > 0 and text overflows, cleanly truncates with ellipsis ("…").
    bool RenderStringToPremulBGRA(
        uint64_t faceKey,
        const wchar_t* text,
        size_t length,
        float ppem,
        uint32_t synthFlags,
        float baselineX,
        float baselineY,
        float maxWidthPx,
        uint8_t fgR, uint8_t fgG, uint8_t fgB,
        uint8_t* dstBGRA,
        int32_t dstWidth,
        int32_t dstHeight,
        int32_t dstStrideBytes,
        const RuntimeFontSubPolicy* subPolicy = nullptr);

    std::shared_ptr<const MacOSGammaBlender> GetBlender() const;
    size_t GetCachedGlyphCount() const;
    size_t GetMaxCachedGlyphCount() const;
    size_t GetCachedFaceCount() const;
    void RefreshDisplayTopologyCapacity();
    void ClearGlyphCache();

private:
    static constexpr size_t kMinCachedGlyphs = 8192;
    static constexpr size_t kMaxCachedGlyphsCap = 32768;
    static constexpr size_t kMaxCachedFaces  = 256;

    struct GlyphCacheSlot {
        std::shared_ptr<const CachedGlyph> glyph;
        mutable std::atomic<uint64_t> lastAccessStamp{0};

        GlyphCacheSlot() = default;
        GlyphCacheSlot(std::shared_ptr<const CachedGlyph> g, uint64_t stamp) noexcept
            : glyph(std::move(g)), lastAccessStamp(stamp) {}
        GlyphCacheSlot(const GlyphCacheSlot& o) noexcept
            : glyph(o.glyph), lastAccessStamp(o.lastAccessStamp.load(std::memory_order_relaxed)) {}
        GlyphCacheSlot& operator=(const GlyphCacheSlot& o) noexcept {
            glyph = o.glyph;
            lastAccessStamp.store(o.lastAccessStamp.load(std::memory_order_relaxed), std::memory_order_relaxed);
            return *this;
        }
        GlyphCacheSlot(GlyphCacheSlot&& o) noexcept
            : glyph(std::move(o.glyph)), lastAccessStamp(o.lastAccessStamp.load(std::memory_order_relaxed)) {}
        GlyphCacheSlot& operator=(GlyphCacheSlot&& o) noexcept {
            glyph = std::move(o.glyph);
            lastAccessStamp.store(o.lastAccessStamp.load(std::memory_order_relaxed), std::memory_order_relaxed);
            return *this;
        }
    };

    struct FaceCacheMeta {
        bool isColorFont = false;
        bool hasEmbeddedBitmaps = false;
        mutable std::atomic<uint64_t> lastUseTick{0};

        FaceCacheMeta() = default;
        FaceCacheMeta(bool color, bool ebdt, uint64_t tick) noexcept
            : isColorFont(color), hasEmbeddedBitmaps(ebdt), lastUseTick(tick) {}
        FaceCacheMeta(const FaceCacheMeta& o) noexcept
            : isColorFont(o.isColorFont), hasEmbeddedBitmaps(o.hasEmbeddedBitmaps),
              lastUseTick(o.lastUseTick.load(std::memory_order_relaxed)) {}
        FaceCacheMeta& operator=(const FaceCacheMeta& o) noexcept {
            isColorFont = o.isColorFont;
            hasEmbeddedBitmaps = o.hasEmbeddedBitmaps;
            lastUseTick.store(o.lastUseTick.load(std::memory_order_relaxed), std::memory_order_relaxed);
            return *this;
        }
        FaceCacheMeta(FaceCacheMeta&& o) noexcept
            : isColorFont(o.isColorFont), hasEmbeddedBitmaps(o.hasEmbeddedBitmaps),
              lastUseTick(o.lastUseTick.load(std::memory_order_relaxed)) {}
        FaceCacheMeta& operator=(FaceCacheMeta&& o) noexcept {
            isColorFont = o.isColorFont;
            hasEmbeddedBitmaps = o.hasEmbeddedBitmaps;
            lastUseTick.store(o.lastUseTick.load(std::memory_order_relaxed), std::memory_order_relaxed);
            return *this;
        }
    };

    enum FallbackSlot : int {
        kFbSaeotSymbols = 0,
        kFbMalgun,
        kFbYaHei,
        kFbJhengHei,
        kFbYuGothic,
        kFbSimSun,
        kFbSegoeUI,
        kFbSegoeUISymbol,
        kFbNirmala,
        kFbLeelawadee,
        kFbCount
    };

    uint64_t EnsureFallbackSlotFace(FallbackSlot slot);
    bool IsProtectedSystemFaceLocked(uint64_t faceKey) const noexcept;

    int32_t ResolveTtcFaceIndexLocked(
        const uint8_t* data, size_t size, const wchar_t* hintFamily,
        bool hintBold, bool hintItalic, const uint8_t* expectedHeadTable54);
    void EvictFaceIfFullLocked();
    void InsertGlyphCacheEntry(const GlyphCacheKey& key, const std::shared_ptr<const CachedGlyph>& glyph, uint64_t expectedEpoch);

    // Strict lock ordering: ALWAYS acquire m_mutex BEFORE exclusive/shared m_glyphCacheLock.
    // NEVER acquire m_mutex while holding m_glyphCacheLock.
    mutable std::mutex m_mutex;
    FT_LibraryRec_* m_ftLib = nullptr;
    SaeotConfig m_config{};
    std::atomic<uint32_t> m_configGenerationAtomic{0};
    uint32_t m_configGeneration = 0;
    uint64_t m_faceUseCounter = 0;
    std::shared_ptr<MacOSGammaBlender> m_blender;

    std::unordered_map<uint64_t, std::unique_ptr<FontFaceEntry>> m_faces;
    uint64_t m_systemEmojiFaceKey = 0;
    bool     m_systemEmojiProbed  = false;
    std::wstring m_systemEmojiFamilyName;
    uint64_t m_segoeUiEmojiFaceKey = 0;
    bool     m_segoeUiEmojiProbed  = false;
    uint64_t m_systemCjkFaceKey   = 0;
    bool     m_systemCjkProbed    = false;
    uint64_t m_fallbackFaceKeys[kFbCount]{};
    bool     m_fallbackProbed[kFbCount]{};
    std::unordered_map<std::wstring, uint64_t> m_namedFallbackFaces;

    // Concurrent shared-read glyph cache & hot read-only snapshots (protected by m_glyphCacheLock).
    // Allows 100% concurrent lock-free-of-FreeType glyph hits across all P/E cores!
    mutable SRWLOCK m_glyphCacheLock = SRWLOCK_INIT;
    SaeotConfig m_cacheConfig{};
    std::shared_ptr<const MacOSGammaBlender> m_cacheBlender;
    size_t m_maxCachedGlyphs = kMinCachedGlyphs;
    uint64_t m_insertSeq = 0;
    std::atomic<uint64_t> m_cacheEpoch{1};
    std::atomic<int64_t>  m_trackedGlyphCacheBytes{0};
    std::atomic<int64_t>  m_trackedFaceHeapBytes{0};
    std::unordered_map<uint64_t, FaceCacheMeta> m_faceCacheMeta;
    std::unordered_map<GlyphCacheKey, GlyphCacheSlot, GlyphCacheKeyHash> m_glyphMap;
};

// Process-wide singleton engine instance used by hook layers.
MacOSFreeTypeEngine& GetGlobalEngine();

} // namespace saeot
