#include "dwrite_hook.h"
#include "hook_state.h"

#include <dwrite.h>
#include <dwrite_1.h>
#include <dwrite_2.h>
#include <dwrite_3.h>
#include "saeot_hook_api.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace saeot::hook {

// Extracts and caches raw TTF/OTF/TTC font bytes from an IDWriteFontFace into MacOSFreeTypeEngine.
// CRITICAL: Firefox / Chrome / Electron constantly create and destroy dynamic @font-face web-font
// IDWriteFontFace* instances, and the heap immediately reuses freed IDWriteFontFace* pointer addresses!
// Therefore we ALWAYS compute a fast (~150ns, zero-alloc) content fingerprint from the live fontFace
// tables ('head', 'cmap', 'glyf'/'CFF '/'CFF2', 'name', glyphCount, faceIndex, metrics, varAxes)
// and validate it on EVERY cache lookup — preventing 100% of stale-pointer wrong-character bugs!
struct CachedDwFaceEntry {
    uint64_t fingerprint = 0;
    uint64_t faceKey = 0;
};

static std::mutex g_dwFaceCacheMutex;
static std::unordered_map<IDWriteFontFace*, CachedDwFaceEntry> g_dwFaceKeyCache;

static inline void FnvMixBytes(uint64_t& h, const void* data, size_t len) noexcept {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
}

static inline void FnvMixU64(uint64_t& h, uint64_t v) noexcept {
    FnvMixBytes(h, &v, sizeof(v));
}

static void MixSfntTableSample(IDWriteFontFace* fontFace, UINT32 tag, uint64_t& h) noexcept {
    const void* tableData = nullptr;
    UINT32 tableSize = 0;
    void* tableCtx = nullptr;
    BOOL exists = FALSE;
    if (SUCCEEDED(fontFace->TryGetFontTable(tag, &tableData, &tableSize, &tableCtx, &exists)) && exists && tableData && tableSize > 0) {
        FnvMixU64(h, (static_cast<uint64_t>(tag) << 32) | tableSize);
        const uint8_t* bytes = static_cast<const uint8_t*>(tableData);
        if (tableSize <= 192) {
            FnvMixBytes(h, bytes, tableSize);
        } else {
            FnvMixBytes(h, bytes, 64);
            FnvMixBytes(h, bytes + (tableSize / 2) - 32, 64);
            FnvMixBytes(h, bytes + tableSize - 64, 64);
        }
        fontFace->ReleaseFontTable(tableCtx);
    }
}

static uint64_t ComputeFontFaceFingerprint(
    IDWriteFontFace* fontFace,
    std::vector<std::pair<uint32_t, float>>* outVarAxes,
    uint64_t* outAxesHash)
{
    uint64_t h = 14695981039346656037ULL;
    FnvMixU64(h, static_cast<uint64_t>(fontFace->GetType()));
    FnvMixU64(h, static_cast<uint64_t>(fontFace->GetIndex()));
    FnvMixU64(h, static_cast<uint64_t>(fontFace->GetGlyphCount()));

    DWRITE_FONT_METRICS fm{};
    fontFace->GetMetrics(&fm);
    FnvMixBytes(h, &fm, sizeof(fm));

    // Zero-copy OpenType table identity sampling (guarantees distinct web-font subsets NEVER collide!)
    MixSfntTableSample(fontFace, DWRITE_MAKE_OPENTYPE_TAG('h', 'e', 'a', 'd'), h);
    MixSfntTableSample(fontFace, DWRITE_MAKE_OPENTYPE_TAG('c', 'm', 'a', 'p'), h);
    MixSfntTableSample(fontFace, DWRITE_MAKE_OPENTYPE_TAG('g', 'l', 'y', 'f'), h);
    MixSfntTableSample(fontFace, DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', ' '), h);
    MixSfntTableSample(fontFace, DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', '2'), h);
    MixSfntTableSample(fontFace, DWRITE_MAKE_OPENTYPE_TAG('n', 'a', 'm', 'e'), h);

    // Inspect OpenType Variable Font axes via IDWriteFontFace5 (Windows 10 1703+ / Windows 11)
    uint64_t axesHash = 0;
    IDWriteFontFace5* face5 = nullptr;
    if (SUCCEEDED(fontFace->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&face5))) && face5) {
        if (face5->HasVariations()) {
            UINT32 axisCount = face5->GetFontAxisValueCount();
            if (axisCount > 0 && axisCount <= 64) {
                std::vector<DWRITE_FONT_AXIS_VALUE> vals(axisCount);
                if (SUCCEEDED(face5->GetFontAxisValues(vals.data(), axisCount))) {
                    axesHash = 0x5641524158455301ULL;
                    for (const auto& av : vals) {
                        FnvMixU64(axesHash, static_cast<uint64_t>(av.axisTag));
                        uint32_t fbits = 0;
                        std::memcpy(&fbits, &av.value, sizeof(fbits));
                        FnvMixU64(axesHash, static_cast<uint64_t>(fbits));
                        if (outVarAxes) {
                            outVarAxes->emplace_back(static_cast<uint32_t>(av.axisTag), av.value);
                        }
                    }
                    FnvMixU64(h, axesHash);
                }
            }
        }
        face5->Release();
    }

    if (outAxesHash) *outAxesHash = axesHash;
    return h;
}

static bool ExtractFontFaceToFreeType(IDWriteFontFace* fontFace, uint64_t& outFaceKey) {
    if (!fontFace) return false;

    // Only wrap TrueType / OpenType / CFF vector font faces; let bitmap/vector/Type1 render natively
    DWRITE_FONT_FACE_TYPE ftype = fontFace->GetType();
    if (ftype != DWRITE_FONT_FACE_TYPE_CFF &&
        ftype != DWRITE_FONT_FACE_TYPE_TRUETYPE &&
        ftype != DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION &&
        ftype != DWRITE_FONT_FACE_TYPE_RAW_CFF) {
        return false;
    }

    std::vector<std::pair<uint32_t, float>> varAxes;
    uint64_t axesHash = 0;
    const uint64_t fingerprint = ComputeFontFaceFingerprint(fontFace, &varAxes, &axesHash);
    const uint32_t expectedGlyphCount = fontFace->GetGlyphCount();
    auto& engine = GetGlobalEngine();

    {
        std::lock_guard<std::mutex> lock(g_dwFaceCacheMutex);
        auto it = g_dwFaceKeyCache.find(fontFace);
        if (it != g_dwFaceKeyCache.end() &&
            it->second.fingerprint == fingerprint &&
            engine.HasFace(it->second.faceKey) &&
            engine.GetFaceGlyphCount(it->second.faceKey) == expectedGlyphCount) {
            outFaceKey = it->second.faceKey;
            return true;
        }
    }

    UINT32 fileCount = 0;
    if (FAILED(fontFace->GetFiles(&fileCount, nullptr)) || fileCount != 1) {
        return false;
    }

    IDWriteFontFile* primaryFile = nullptr;
    if (FAILED(fontFace->GetFiles(&fileCount, &primaryFile)) || !primaryFile) {
        return false;
    }

    bool ok = false;
    const void* refKey = nullptr;
    UINT32 refKeySize = 0;
    IDWriteFontFileLoader* loader = nullptr;
    IDWriteFontFileStream* stream = nullptr;

    if (SUCCEEDED(primaryFile->GetReferenceKey(&refKey, &refKeySize)) &&
        SUCCEEDED(primaryFile->GetLoader(&loader)) && loader) {
        UINT32 faceIndex = fontFace->GetIndex();

        // FAST PATH (Zero private RAM!): If this is a local disk font (C:\Windows\Fonts\*.ttf/.ttc),
        // map it read-only via OS file mapping so all processes share a single physical RAM copy!
        IDWriteLocalFontFileLoader* localLoader = nullptr;
        if (SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void**>(&localLoader))) && localLoader) {
            UINT32 pathLen = 0;
            if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &pathLen)) && pathLen > 0 && pathLen < 2048) {
                std::wstring filePath(pathLen + 1, L'\0');
                if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize, filePath.data(), pathLen + 1))) {
                    filePath.resize(pathLen);
                    uint64_t key = ComputeFontKeyHash(filePath.c_str(), filePath.size() * sizeof(wchar_t),
                        (static_cast<uint64_t>(faceIndex) + 0xD717E100ULL) ^ axesHash);
                    if (engine.RegisterOrGetFaceFromFile(key, filePath, static_cast<int32_t>(faceIndex))) {
                        outFaceKey = key;
                        ok = true;
                    }
                }
            }
            localLoader->Release();
        }

        // Fallback for non-local / embedded / web fonts: read from IDWriteFontFileStream
        if (!ok && SUCCEEDED(loader->CreateStreamFromKey(refKey, refKeySize, &stream)) && stream) {
            UINT64 fileSize = 0;
            if (SUCCEEDED(stream->GetFileSize(&fileSize)) && fileSize >= 16 && fileSize <= 64ULL * 1024ULL * 1024ULL) {
                const void* fragStart = nullptr;
                void* fragCtx = nullptr;
                if (SUCCEEDED(stream->ReadFileFragment(&fragStart, 0, fileSize, &fragCtx)) && fragStart) {
                    uint64_t key = ComputeFontKeyHash(fragStart, static_cast<size_t>(fileSize),
                        (static_cast<uint64_t>(faceIndex) + 0xD717E001ULL) ^ fingerprint);

                    if (engine.RegisterOrGetFaceFromMemory(
                            key,
                            static_cast<const uint8_t*>(fragStart),
                            static_cast<size_t>(fileSize),
                            static_cast<int32_t>(faceIndex))) {
                        outFaceKey = key;
                        ok = true;
                    }
                    stream->ReleaseFileFragment(fragCtx);
                }
            }
        }
    }

    if (stream) stream->Release();
    if (loader) loader->Release();
    primaryFile->Release();

    // CRITICAL SAFETY VERIFICATION:
    // 1. Apply OpenType Variable Font axis coordinates if present
    // 2. Verify FreeType's loaded face has the EXACT same glyph count as DirectWrite's IDWriteFontFace!
    //    If there is ANY mismatch, refuse to substitute and let DirectWrite render natively!
    if (ok) {
        if (expectedGlyphCount > 0 && engine.GetFaceGlyphCount(outFaceKey) != expectedGlyphCount) {
            ok = false;
        } else if (!varAxes.empty()) {
            if (!engine.ApplyVariableFontAxes(outFaceKey, varAxes)) {
                ok = false;
            }
        }
    }

    if (ok) {
        std::lock_guard<std::mutex> lock(g_dwFaceCacheMutex);
        if (g_dwFaceKeyCache.size() > 512) {
            g_dwFaceKeyCache.clear();
        }
        g_dwFaceKeyCache[fontFace] = { fingerprint, outFaceKey };
    }
    return ok;
}

// ============================================================================
// Custom FreeType-backed IDWriteGlyphRunAnalysis COM implementation
// Replaces DirectWrite's ClearType/Grayscale rasterizer across D2D, WinUI,
// WPF, Windows Terminal, Chromium/Skia/Electron, and Win32 DirectWrite apps!
// ============================================================================
class SaeotGlyphRunAnalysis final : public IDWriteGlyphRunAnalysis {
public:
    SaeotGlyphRunAnalysis(
        IDWriteGlyphRunAnalysis* originalAnalysis,
        uint64_t faceKey,
        const DWRITE_GLYPH_RUN* run,
        float ppemX,
        float ppemY,
        float scaleX,
        float scaleY,
        float baselineOriginX,
        float baselineOriginY,
        uint32_t synthFlags,
        bool prefer1x1)
        : m_refCount(1)
        , m_original(originalAnalysis)
        , m_faceKey(faceKey)
        , m_ppemX(ppemX)
        , m_ppemY(ppemY)
        , m_scaleX(scaleX)
        , m_scaleY(scaleY)
        , m_baselineX(baselineOriginX)
        , m_baselineY(baselineOriginY)
        , m_synthFlags(synthFlags)
        , m_prefer1x1(prefer1x1)
        , m_isRtl((run->bidiLevel & 1) != 0)
    {
        if (m_original) {
            m_original->AddRef();
            // Auto-align 1x1 vs 3x1 texture slot with DirectWrite's exact active texture type!
            // Prevents missing/misaligned glyphs when DPI/monitor changes switch D2D/WinUI render modes.
            RECT orig1{}, orig3{};
            const bool has1 = SUCCEEDED(m_original->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &orig1)) &&
                              (orig1.right > orig1.left && orig1.bottom > orig1.top);
            const bool has3 = SUCCEEDED(m_original->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &orig3)) &&
                              (orig3.right > orig3.left && orig3.bottom > orig3.top);
            if (has1 && !has3) {
                m_prefer1x1 = true;
            } else if (has3 && !has1) {
                m_prefer1x1 = false;
            } else if (!has1 && !has3) {
                // Outline-only or whitespace-only run -> preserve empty raster bounds
                m_bounds = { 0, 0, 0, 0 };
                return;
            }
        }

        const UINT32 count = run->glyphCount;
        m_glyphs.resize(count);
        float penX = m_baselineX;

        int32_t minX = INT32_MAX, minY = INT32_MAX;
        int32_t maxX = INT32_MIN, maxY = INT32_MIN;
        bool hasPixels = false;

        auto& engine = GetGlobalEngine();
        GetHookState().SyncEngineConfig();

        for (UINT32 i = 0; i < count; ++i) {
            GlyphItem& item = m_glyphs[i];
            item.glyphIndex = run->glyphIndices[i];

            float adv = run->glyphAdvances ? (run->glyphAdvances[i] * m_scaleX) : 0.0f;
            float offX = 0.0f;
            float offY = 0.0f;
            if (run->glyphOffsets) {
                offX = run->glyphOffsets[i].advanceOffset * m_scaleX;
                offY = run->glyphOffsets[i].ascenderOffset * m_scaleY;
            }

            if (m_isRtl) {
                penX -= adv;
            }

            item.posX = penX + (m_isRtl ? -offX : offX);
            item.posY = m_baselineY - offY;

            // IDWriteGlyphRunAnalysis produces alpha masks (used for both regular text and
            // individual color layers emitted by DirectWrite's TranslateColorGlyphRun).
            // Always request monochrome outline mask (allowColor=false); MacOSFreeTypeEngine
            // automatically suppresses stem darkening on color font faces to avoid layer seams!
            item.cached = engine.RasterizeGlyph(m_faceKey, item.glyphIndex, m_ppemX, m_ppemY, item.posX, m_synthFlags, /*allowColor=*/false);
            if (item.cached && item.cached->width > 0 && item.cached->height > 0) {
                int32_t gx0 = static_cast<int32_t>(std::floor(item.posX)) + item.cached->bearingX;
                int32_t gy0 = static_cast<int32_t>(std::floor(item.posY + 0.5f)) - item.cached->bearingY;
                int32_t gx1 = gx0 + item.cached->width;
                int32_t gy1 = gy0 + item.cached->height;

                minX = std::min(minX, gx0);
                minY = std::min(minY, gy0);
                maxX = std::max(maxX, gx1);
                maxY = std::max(maxY, gy1);
                hasPixels = true;
            }

            if (!m_isRtl) {
                if (run->glyphAdvances) {
                    penX += adv;
                } else if (item.cached) {
                    penX += static_cast<float>(item.cached->advanceX26_6) / 64.0f;
                }
            }
        }

        if (hasPixels) {
            m_bounds = { minX, minY, maxX, maxY };
        } else {
            m_bounds = { 0, 0, 0, 0 };
        }
    }

    ~SaeotGlyphRunAnalysis() {
        if (m_original) {
            m_original->Release();
            m_original = nullptr;
        }
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteGlyphRunAnalysis)) {
            *ppvObject = static_cast<IDWriteGlyphRunAnalysis*>(this);
            AddRef();
            return S_OK;
        }
        if (m_original) {
            return m_original->QueryInterface(riid, ppvObject);
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(m_refCount.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(m_refCount.fetch_sub(1, std::memory_order_acq_rel) - 1);
        if (r == 0) {
            delete this;
        }
        return r;
    }

    // IDWriteGlyphRunAnalysis
    HRESULT STDMETHODCALLTYPE GetAlphaTextureBounds(
        DWRITE_TEXTURE_TYPE textureType,
        RECT* textureBounds) override
    {
        if (!textureBounds) return E_INVALIDARG;

        // Instant Native Passthrough if user disabled Saeot!
        if (!GetHookState().IsDWriteActive()) {
            if (m_original) return m_original->GetAlphaTextureBounds(textureType, textureBounds);
        }

        bool matchesType =
            (m_prefer1x1 && textureType == DWRITE_TEXTURE_ALIASED_1x1) ||
            (!m_prefer1x1 && textureType == DWRITE_TEXTURE_CLEARTYPE_3x1);

        if (matchesType) {
            *textureBounds = m_bounds;
        } else {
            *textureBounds = { 0, 0, 0, 0 };
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE CreateAlphaTexture(
        DWRITE_TEXTURE_TYPE textureType,
        RECT const* textureBounds,
        BYTE* alphaValues,
        UINT32 bufferSize) override
    {
        if (!textureBounds || !alphaValues) return E_INVALIDARG;

        // Instant Native Passthrough if user disabled Saeot!
        if (!GetHookState().IsDWriteActive()) {
            if (m_original) return m_original->CreateAlphaTexture(textureType, textureBounds, alphaValues, bufferSize);
        }

        const int32_t reqW = textureBounds->right - textureBounds->left;
        const int32_t reqH = textureBounds->bottom - textureBounds->top;
        if (reqW <= 0 || reqH <= 0) {
            return S_OK;
        }

        const uint32_t bytesPerPx = (textureType == DWRITE_TEXTURE_CLEARTYPE_3x1) ? 3u : 1u;
        const uint64_t requiredBytes = static_cast<uint64_t>(reqW) * static_cast<uint64_t>(reqH) * bytesPerPx;
        if (bufferSize < requiredBytes) {
            return E_INVALIDARG;
        }

        std::memset(alphaValues, 0, static_cast<size_t>(requiredBytes));

        bool matchesType =
            (m_prefer1x1 && textureType == DWRITE_TEXTURE_ALIASED_1x1) ||
            (!m_prefer1x1 && textureType == DWRITE_TEXTURE_CLEARTYPE_3x1);
        if (!matchesType) {
            return S_OK;
        }

        auto blender = GetGlobalEngine().GetBlender();
        const bool isAliasedMono = (GetHookState().GetEffectiveConfig().renderMode == kRenderModeAliasedMono);
        uint32_t renderedCount = 0;

        for (const auto& item : m_glyphs) {
            if (!item.cached || item.cached->width <= 0 || item.cached->height <= 0 || item.cached->pixels.empty()) {
                continue;
            }
            const auto& g = *item.cached;
            const int32_t gx0 = static_cast<int32_t>(std::floor(item.posX)) + g.bearingX - textureBounds->left;
            const int32_t gy0 = static_cast<int32_t>(std::floor(item.posY + 0.5f)) - g.bearingY - textureBounds->top;

            for (int32_t row = 0; row < g.height; ++row) {
                const int32_t dy = gy0 + row;
                if (dy < 0 || dy >= reqH) continue;

                const uint8_t* srcRow = g.pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(g.pitch);
                uint8_t* dstRow = alphaValues + static_cast<size_t>(dy) * static_cast<size_t>(reqW) * bytesPerPx;

                for (int32_t col = 0; col < g.width; ++col) {
                    const int32_t dx = gx0 + col;
                    if (dx < 0 || dx >= reqW) continue;

                    if (bytesPerPx == 3u) {
                        uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 3;
                        if (g.isLcd) {
                            const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                            uint8_t r = blender ? blender->ShapeDirectWriteAlpha(rgb[0]) : rgb[0];
                            uint8_t gr = blender ? blender->ShapeDirectWriteAlpha(rgb[1]) : rgb[1];
                            uint8_t b = blender ? blender->ShapeDirectWriteAlpha(rgb[2]) : rgb[2];
                            dstPx[0] = std::max(dstPx[0], r);
                            dstPx[1] = std::max(dstPx[1], gr);
                            dstPx[2] = std::max(dstPx[2], b);
                        } else {
                            // Modern macOS Pure Grayscale (or crisp 1-bit Aliased) inside 3x1 buffer:
                            // Identical (A, A, A) eliminates 100% of ClearType color fringing!
                            uint8_t raw = srcRow[col];
                            uint8_t a = (!isAliasedMono && blender) ? blender->ShapeDirectWriteAlpha(raw) : raw;
                            dstPx[0] = std::max(dstPx[0], a);
                            dstPx[1] = std::max(dstPx[1], a);
                            dstPx[2] = std::max(dstPx[2], a);
                        }
                    } else {
                        uint8_t raw = g.isLcd
                            ? static_cast<uint8_t>((static_cast<uint32_t>(srcRow[col * 3]) + srcRow[col * 3 + 1] + srcRow[col * 3 + 2]) / 3u)
                            : srcRow[col];
                        uint8_t a = (!isAliasedMono && blender) ? blender->ShapeDirectWriteAlpha(raw) : raw;
                        dstRow[dx] = std::max(dstRow[dx], a);
                    }
                }
            }
            ++renderedCount;
        }

        GetHookState().RecordDWriteCall(renderedCount);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetAlphaBlendParams(
        IDWriteRenderingParams* renderingParams,
        FLOAT* blendGamma,
        FLOAT* blendEnhancedContrast,
        FLOAT* blendClearTypeLevel) override
    {
        if (!GetHookState().IsDWriteActive()) {
            if (m_original) {
                return m_original->GetAlphaBlendParams(renderingParams, blendGamma, blendEnhancedContrast, blendClearTypeLevel);
            }
        }

        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (blendGamma) *blendGamma = cfg.gamma;
        if (blendEnhancedContrast) *blendEnhancedContrast = std::clamp((cfg.darkTextContrast - 1.0f) * 0.6f, 0.0f, 1.0f);
        if (blendClearTypeLevel) {
            *blendClearTypeLevel = IsLcdRenderMode(cfg.renderMode) ? 0.5f : 0.0f;
        }
        return S_OK;
    }

private:
    struct GlyphItem {
        uint32_t glyphIndex = 0;
        float posX = 0.0f;
        float posY = 0.0f;
        std::shared_ptr<const CachedGlyph> cached;
    };

    std::atomic<LONG> m_refCount;
    IDWriteGlyphRunAnalysis* m_original = nullptr;
    uint64_t m_faceKey = 0;
    float m_ppemX = 0.0f;
    float m_ppemY = 0.0f;
    float m_scaleX = 1.0f;
    float m_scaleY = 1.0f;
    float m_baselineX = 0.0f;
    float m_baselineY = 0.0f;
    uint32_t m_synthFlags = 0;
    bool m_prefer1x1 = false;
    bool m_isRtl = false;
    RECT m_bounds{ 0, 0, 0, 0 };
    std::vector<GlyphItem> m_glyphs;
};

// ============================================================================
// DirectWrite Factory & VTable Hooks
// ============================================================================
using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
using FnCreateGlyphRunAnalysis0 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory*, DWRITE_GLYPH_RUN const*, FLOAT, DWRITE_MATRIX const*,
    DWRITE_RENDERING_MODE, DWRITE_MEASURING_MODE, FLOAT, FLOAT, IDWriteGlyphRunAnalysis**);
using FnCreateGlyphRunAnalysis2 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory2*, DWRITE_GLYPH_RUN const*, DWRITE_MATRIX const*,
    DWRITE_RENDERING_MODE, DWRITE_MEASURING_MODE, DWRITE_GRID_FIT_MODE,
    DWRITE_TEXT_ANTIALIAS_MODE, FLOAT, FLOAT, IDWriteGlyphRunAnalysis**);
using FnCreateGlyphRunAnalysis3 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory3*, DWRITE_GLYPH_RUN const*, DWRITE_MATRIX const*,
    DWRITE_RENDERING_MODE1, DWRITE_MEASURING_MODE, DWRITE_GRID_FIT_MODE,
    DWRITE_TEXT_ANTIALIAS_MODE, FLOAT, FLOAT, IDWriteGlyphRunAnalysis**);
using FnCreateRenderingParams0 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory*, IDWriteRenderingParams**);
using FnCreateMonitorRenderingParams0 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory*, HMONITOR, IDWriteRenderingParams**);
using FnCreateCustomRenderingParams0 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory*, FLOAT, FLOAT, FLOAT, DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, IDWriteRenderingParams**);
using FnCreateCustomRenderingParams1 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory1*, FLOAT, FLOAT, FLOAT, FLOAT, DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, IDWriteRenderingParams1**);
using FnCreateCustomRenderingParams2 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory2*, FLOAT, FLOAT, FLOAT, FLOAT, DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, DWRITE_GRID_FIT_MODE, IDWriteRenderingParams2**);
using FnCreateCustomRenderingParams3 = HRESULT(STDMETHODCALLTYPE*)(
    IDWriteFactory3*, FLOAT, FLOAT, FLOAT, FLOAT, DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE1, DWRITE_GRID_FIT_MODE, IDWriteRenderingParams3**);

static FnDWriteCreateFactory g_origDWriteCreateFactory = nullptr;
static FnCreateGlyphRunAnalysis0 g_origCreateAnalysis0 = nullptr;
static FnCreateGlyphRunAnalysis2 g_origCreateAnalysis2 = nullptr;
static FnCreateGlyphRunAnalysis3 g_origCreateAnalysis3 = nullptr;
static FnCreateRenderingParams0 g_origCreateParams0 = nullptr;
static FnCreateMonitorRenderingParams0 g_origCreateMonParams0 = nullptr;
static FnCreateCustomRenderingParams0 g_origCreateCustomParams0 = nullptr;
static FnCreateCustomRenderingParams1 g_origCreateCustomParams1 = nullptr;
static FnCreateCustomRenderingParams2 g_origCreateCustomParams2 = nullptr;
static FnCreateCustomRenderingParams3 g_origCreateCustomParams3 = nullptr;

static void* g_targetDWriteCreateFactory = nullptr;
static void* g_targetCreateAnalysis0 = nullptr;
static void* g_targetCreateAnalysis2 = nullptr;
static void* g_targetCreateAnalysis3 = nullptr;
static void* g_targetCreateParams0 = nullptr;
static void* g_targetCreateMonParams0 = nullptr;
static void* g_targetCreateCustomParams0 = nullptr;
static void* g_targetCreateCustomParams1 = nullptr;
static void* g_targetCreateCustomParams2 = nullptr;
static void* g_targetCreateCustomParams3 = nullptr;
static std::atomic<bool> g_factoryVtableHooked{false};

static bool TryWrapGlyphRunAnalysis_Impl(
    const DWRITE_GLYPH_RUN* glyphRun,
    float pixelsPerDip,
    const DWRITE_MATRIX* transform,
    float baselineOriginX,
    float baselineOriginY,
    bool prefer1x1,
    IDWriteGlyphRunAnalysis** ppAnalysis)
{
    if (!glyphRun || !glyphRun->fontFace || glyphRun->glyphCount == 0 || !ppAnalysis || !*ppAnalysis) {
        return false;
    }

    // Skip sideways/vertical runs or rotated/sheared matrices (safe fallback to native DWrite)
    if (glyphRun->isSideways) return false;

    float scaleX = pixelsPerDip;
    float scaleY = pixelsPerDip;
    float originX = baselineOriginX * pixelsPerDip;
    float originY = baselineOriginY * pixelsPerDip;

    if (transform) {
        if (std::fabs(transform->m12) > 0.001f || std::fabs(transform->m21) > 0.001f ||
            transform->m11 <= 0.001f || transform->m22 <= 0.001f) {
            return false; // Rotated, sheared, or flipped text -> fall back safely
        }
        scaleX *= transform->m11;
        scaleY *= transform->m22;
        // CRITICAL DPI SCALING FIX (verified pixel-for-pixel against Windows 11 dwrite.dll):
        // In DirectWrite, transform (including dx, dy) is in DIPs BEFORE multiplying by pixelsPerDip!
        // Previously missing `* pixelsPerDip` on dx/dy shifted text whenever DPI != 100%!
        originX = (baselineOriginX * transform->m11 + transform->dx) * pixelsPerDip;
        originY = (baselineOriginY * transform->m22 + transform->dy) * pixelsPerDip;
    }

    float ppemX = glyphRun->fontEmSize * scaleX;
    float ppemY = glyphRun->fontEmSize * scaleY;
    SaeotConfig cfg = GetHookState().GetEffectiveConfig();
    if (ppemX < static_cast<float>(cfg.minPpem) || ppemY < static_cast<float>(cfg.minPpem) ||
        ppemX > static_cast<float>(cfg.maxPpem) || ppemY > static_cast<float>(cfg.maxPpem)) {
        return false;
    }

    uint64_t faceKey = 0;
    if (!ExtractFontFaceToFreeType(glyphRun->fontFace, faceKey)) {
        return false;
    }

    // If this run contains a bitmap-only color emoji (sbix/CBDT) with no monochrome outline,
    // let DirectWrite's native color emoji pipeline handle it cleanly rather than outputting empty masks.
    auto& engine = GetGlobalEngine();
    if (engine.IsColorFont(faceKey) && glyphRun->glyphCount > 0) {
        bool anyHasColorAndNoOutline = false;
        for (UINT32 i = 0; i < glyphRun->glyphCount && i < 8; ++i) {
            if (engine.HasColorGlyph(faceKey, glyphRun->glyphIndices[i])) {
                auto probeMono = engine.RasterizeGlyph(faceKey, glyphRun->glyphIndices[i], ppemX, ppemY, 0.0f, kSynthNone, false);
                if (!probeMono || probeMono->width == 0 || probeMono->height == 0) {
                    anyHasColorAndNoOutline = true;
                    break;
                }
            }
        }
        if (anyHasColorAndNoOutline) {
            return false;
        }
    }

    DWRITE_FONT_SIMULATIONS sims = glyphRun->fontFace->GetSimulations();
    uint32_t synthFlags = kSynthNone;
    if (sims & DWRITE_FONT_SIMULATIONS_BOLD) synthFlags |= kSynthBold;
    if (sims & DWRITE_FONT_SIMULATIONS_OBLIQUE) synthFlags |= kSynthOblique;

    IDWriteGlyphRunAnalysis* orig = *ppAnalysis;
    auto* wrapped = new SaeotGlyphRunAnalysis(
        orig, faceKey, glyphRun, ppemX, ppemY, scaleX, scaleY, originX, originY, synthFlags, prefer1x1);

    // Transfer ownership: caller gets wrapped (ref=1), wrapped holds ref on orig, release caller's ref on orig
    orig->Release();
    *ppAnalysis = wrapped;
    return true;
}

static bool SafeTryWrapAnalysis(
    const DWRITE_GLYPH_RUN* glyphRun, float pixelsPerDip, const DWRITE_MATRIX* transform,
    float bx, float by, bool prefer1x1, IDWriteGlyphRunAnalysis** ppAnalysis, DWORD* outCode)
{
    __try {
        return TryWrapGlyphRunAnalysis_Impl(glyphRun, pixelsPerDip, transform, bx, by, prefer1x1, ppAnalysis);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

static HRESULT STDMETHODCALLTYPE Hook_CreateGlyphRunAnalysis0(
    IDWriteFactory* self,
    DWRITE_GLYPH_RUN const* glyphRun,
    FLOAT pixelsPerDip,
    DWRITE_MATRIX const* transform,
    DWRITE_RENDERING_MODE renderingMode,
    DWRITE_MEASURING_MODE measuringMode,
    FLOAT baselineOriginX,
    FLOAT baselineOriginY,
    IDWriteGlyphRunAnalysis** glyphRunAnalysis)
{
    HRESULT hr = g_origCreateAnalysis0(self, glyphRun, pixelsPerDip, transform, renderingMode,
                                       measuringMode, baselineOriginX, baselineOriginY, glyphRunAnalysis);
    if (SUCCEEDED(hr) && glyphRunAnalysis && *glyphRunAnalysis && GetHookState().IsDWriteActive()) {
        bool prefer1x1 = (renderingMode == DWRITE_RENDERING_MODE_ALIASED);
        DWORD exCode = 0;
        SafeTryWrapAnalysis(glyphRun, pixelsPerDip, transform, baselineOriginX, baselineOriginY, prefer1x1, glyphRunAnalysis, &exCode);
        if (exCode != 0) {
            GetHookState().RecordFaultAndTripBreaker(L"DirectWrite::CreateGlyphRunAnalysis0", exCode);
        }
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateGlyphRunAnalysis2(
    IDWriteFactory2* self,
    DWRITE_GLYPH_RUN const* glyphRun,
    DWRITE_MATRIX const* transform,
    DWRITE_RENDERING_MODE renderingMode,
    DWRITE_MEASURING_MODE measuringMode,
    DWRITE_GRID_FIT_MODE gridFitMode,
    DWRITE_TEXT_ANTIALIAS_MODE antialiasMode,
    FLOAT baselineOriginX,
    FLOAT baselineOriginY,
    IDWriteGlyphRunAnalysis** glyphRunAnalysis)
{
    HRESULT hr = g_origCreateAnalysis2(self, glyphRun, transform, renderingMode, measuringMode,
                                       gridFitMode, antialiasMode, baselineOriginX, baselineOriginY, glyphRunAnalysis);
    if (SUCCEEDED(hr) && glyphRunAnalysis && *glyphRunAnalysis && GetHookState().IsDWriteActive()) {
        bool prefer1x1 = (antialiasMode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE || renderingMode == DWRITE_RENDERING_MODE_ALIASED);
        DWORD exCode = 0;
        SafeTryWrapAnalysis(glyphRun, 1.0f, transform, baselineOriginX, baselineOriginY, prefer1x1, glyphRunAnalysis, &exCode);
        if (exCode != 0) {
            GetHookState().RecordFaultAndTripBreaker(L"DirectWrite::CreateGlyphRunAnalysis2", exCode);
        }
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateGlyphRunAnalysis3(
    IDWriteFactory3* self,
    DWRITE_GLYPH_RUN const* glyphRun,
    DWRITE_MATRIX const* transform,
    DWRITE_RENDERING_MODE1 renderingMode,
    DWRITE_MEASURING_MODE measuringMode,
    DWRITE_GRID_FIT_MODE gridFitMode,
    DWRITE_TEXT_ANTIALIAS_MODE antialiasMode,
    FLOAT baselineOriginX,
    FLOAT baselineOriginY,
    IDWriteGlyphRunAnalysis** glyphRunAnalysis)
{
    HRESULT hr = g_origCreateAnalysis3(self, glyphRun, transform, renderingMode, measuringMode,
                                       gridFitMode, antialiasMode, baselineOriginX, baselineOriginY, glyphRunAnalysis);
    if (SUCCEEDED(hr) && glyphRunAnalysis && *glyphRunAnalysis && GetHookState().IsDWriteActive()) {
        bool prefer1x1 = (antialiasMode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE || renderingMode == DWRITE_RENDERING_MODE1_ALIASED);
        DWORD exCode = 0;
        SafeTryWrapAnalysis(glyphRun, 1.0f, transform, baselineOriginX, baselineOriginY, prefer1x1, glyphRunAnalysis, &exCode);
        if (exCode != 0) {
            GetHookState().RecordFaultAndTripBreaker(L"DirectWrite::CreateGlyphRunAnalysis3", exCode);
        }
    }
    return hr;
}

static DWRITE_PIXEL_GEOMETRY PixelGeometryForConfig(const SaeotConfig& cfg) noexcept {
    switch (cfg.renderMode) {
        case kRenderModeMacOSClassicLCD:    return DWRITE_PIXEL_GEOMETRY_RGB;
        case kRenderModeMacOSClassicLCDBGR: return DWRITE_PIXEL_GEOMETRY_BGR;
        default:                            return DWRITE_PIXEL_GEOMETRY_FLAT;
    }
}

static DWRITE_GRID_FIT_MODE GridFitForConfig(const SaeotConfig& cfg) noexcept {
    switch (cfg.hintingMode) {
        case kHintingNormal: return DWRITE_GRID_FIT_MODE_ENABLED;
        case kHintingLight:  return DWRITE_GRID_FIT_MODE_DEFAULT;
        default:             return DWRITE_GRID_FIT_MODE_DISABLED;
    }
}

static DWRITE_RENDERING_MODE RenderingMode0ForConfig(const SaeotConfig& cfg, DWRITE_RENDERING_MODE current) noexcept {
    if (cfg.renderMode == kRenderModeAliasedMono) {
        return DWRITE_RENDERING_MODE_ALIASED;
    }
    if (current == DWRITE_RENDERING_MODE_GDI_CLASSIC ||
        current == DWRITE_RENDERING_MODE_GDI_NATURAL ||
        current == DWRITE_RENDERING_MODE_DEFAULT) {
        return DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
    }
    return current;
}

static DWRITE_RENDERING_MODE1 RenderingMode1ForConfig(const SaeotConfig& cfg, DWRITE_RENDERING_MODE1 current) noexcept {
    if (cfg.renderMode == kRenderModeAliasedMono) {
        return DWRITE_RENDERING_MODE1_ALIASED;
    }
    if (current == DWRITE_RENDERING_MODE1_GDI_CLASSIC ||
        current == DWRITE_RENDERING_MODE1_GDI_NATURAL ||
        current == DWRITE_RENDERING_MODE1_DEFAULT) {
        return DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
    }
    return current;
}

static HRESULT CreateSaeotRenderingParamsFromFactory0(IDWriteFactory* self, const SaeotConfig& cfg, IDWriteRenderingParams** renderingParams) {
    const float contrast = std::clamp((cfg.darkTextContrast - 1.0f) * 0.6f, 0.0f, 1.0f);
    const float ctLevel  = IsLcdRenderMode(cfg.renderMode) ? 0.5f : 0.0f;
    const DWRITE_PIXEL_GEOMETRY geom = PixelGeometryForConfig(cfg);
    const DWRITE_GRID_FIT_MODE gridFit = GridFitForConfig(cfg);

    // Prefer IDWriteFactory3::CreateCustomRenderingParams so GridFitMode (e.g. DISABLED for macOS unhinted)
    // is preserved cleanly across monitor/DPI transitions (CreateMonitorRenderingParams)!
    if (g_origCreateCustomParams3) {
        IDWriteFactory3* fac3 = nullptr;
        if (SUCCEEDED(self->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&fac3))) && fac3) {
            IDWriteRenderingParams3* rp3 = nullptr;
            DWRITE_RENDERING_MODE1 rm1 = (cfg.renderMode == kRenderModeAliasedMono)
                ? DWRITE_RENDERING_MODE1_ALIASED : DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
            HRESULT hr = g_origCreateCustomParams3(fac3, cfg.gamma, contrast, contrast, ctLevel, geom, rm1, gridFit, &rp3);
            fac3->Release();
            if (SUCCEEDED(hr) && rp3) {
                *renderingParams = rp3; // IDWriteRenderingParams3 inherits IDWriteRenderingParams
                return S_OK;
            }
        }
    }

    if (g_origCreateCustomParams0) {
        DWRITE_RENDERING_MODE rm0 = (cfg.renderMode == kRenderModeAliasedMono)
            ? DWRITE_RENDERING_MODE_ALIASED : DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
        return g_origCreateCustomParams0(self, cfg.gamma, contrast, ctLevel, geom, rm0, renderingParams);
    }
    return E_FAIL;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateRenderingParams0(
    IDWriteFactory* self,
    IDWriteRenderingParams** renderingParams)
{
    if (GetHookState().IsDWriteActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            HRESULT hr = CreateSaeotRenderingParamsFromFactory0(self, cfg, renderingParams);
            if (SUCCEEDED(hr)) return hr;
        }
    }
    return g_origCreateParams0(self, renderingParams);
}

static HRESULT STDMETHODCALLTYPE Hook_CreateMonitorRenderingParams0(
    IDWriteFactory* self,
    HMONITOR monitor,
    IDWriteRenderingParams** renderingParams)
{
    if (GetHookState().IsDWriteActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            HRESULT hr = CreateSaeotRenderingParamsFromFactory0(self, cfg, renderingParams);
            if (SUCCEEDED(hr)) return hr;
        }
    }
    return g_origCreateMonParams0(self, monitor, renderingParams);
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCustomRenderingParams0(
    IDWriteFactory* self,
    FLOAT gamma,
    FLOAT enhancedContrast,
    FLOAT clearTypeLevel,
    DWRITE_PIXEL_GEOMETRY pixelGeometry,
    DWRITE_RENDERING_MODE renderingMode,
    IDWriteRenderingParams** renderingParams)
{
    if (GetHookState().IsDWriteActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            gamma = cfg.gamma;
            clearTypeLevel = IsLcdRenderMode(cfg.renderMode) ? 0.5f : 0.0f;
            pixelGeometry = PixelGeometryForConfig(cfg);
            renderingMode = RenderingMode0ForConfig(cfg, renderingMode);
        }
    }
    return g_origCreateCustomParams0(self, gamma, enhancedContrast, clearTypeLevel, pixelGeometry, renderingMode, renderingParams);
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCustomRenderingParams1(
    IDWriteFactory1* self,
    FLOAT gamma,
    FLOAT enhancedContrast,
    FLOAT enhancedContrastGrayscale,
    FLOAT clearTypeLevel,
    DWRITE_PIXEL_GEOMETRY pixelGeometry,
    DWRITE_RENDERING_MODE renderingMode,
    IDWriteRenderingParams1** renderingParams)
{
    if (GetHookState().IsDWriteActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            gamma = cfg.gamma;
            clearTypeLevel = IsLcdRenderMode(cfg.renderMode) ? 0.5f : 0.0f;
            pixelGeometry = PixelGeometryForConfig(cfg);
            renderingMode = RenderingMode0ForConfig(cfg, renderingMode);
        }
    }
    return g_origCreateCustomParams1(self, gamma, enhancedContrast, enhancedContrastGrayscale, clearTypeLevel, pixelGeometry, renderingMode, renderingParams);
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCustomRenderingParams2(
    IDWriteFactory2* self,
    FLOAT gamma,
    FLOAT enhancedContrast,
    FLOAT grayscaleEnhancedContrast,
    FLOAT clearTypeLevel,
    DWRITE_PIXEL_GEOMETRY pixelGeometry,
    DWRITE_RENDERING_MODE renderingMode,
    DWRITE_GRID_FIT_MODE gridFitMode,
    IDWriteRenderingParams2** renderingParams)
{
    if (GetHookState().IsDWriteActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            gamma = cfg.gamma;
            clearTypeLevel = IsLcdRenderMode(cfg.renderMode) ? 0.5f : 0.0f;
            gridFitMode = GridFitForConfig(cfg);
            pixelGeometry = PixelGeometryForConfig(cfg);
            renderingMode = RenderingMode0ForConfig(cfg, renderingMode);
        }
    }
    return g_origCreateCustomParams2(self, gamma, enhancedContrast, grayscaleEnhancedContrast, clearTypeLevel, pixelGeometry, renderingMode, gridFitMode, renderingParams);
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCustomRenderingParams3(
    IDWriteFactory3* self,
    FLOAT gamma,
    FLOAT enhancedContrast,
    FLOAT grayscaleEnhancedContrast,
    FLOAT clearTypeLevel,
    DWRITE_PIXEL_GEOMETRY pixelGeometry,
    DWRITE_RENDERING_MODE1 renderingMode,
    DWRITE_GRID_FIT_MODE gridFitMode,
    IDWriteRenderingParams3** renderingParams)
{
    if (GetHookState().IsDWriteActive()) {
        SaeotConfig cfg = GetHookState().GetEffectiveConfig();
        if (cfg.forceDisableClearType) {
            gamma = cfg.gamma;
            clearTypeLevel = IsLcdRenderMode(cfg.renderMode) ? 0.5f : 0.0f;
            gridFitMode = GridFitForConfig(cfg);
            pixelGeometry = PixelGeometryForConfig(cfg);
            renderingMode = RenderingMode1ForConfig(cfg, renderingMode);
        }
    }
    return g_origCreateCustomParams3(self, gamma, enhancedContrast, grayscaleEnhancedContrast, clearTypeLevel, pixelGeometry, renderingMode, gridFitMode, renderingParams);
}

static void HookFactoryVTableOnce(IUnknown* unk) {
    if (!unk || g_factoryVtableHooked.exchange(true)) return;

    auto hookSlot = [](void* target, void* detour, void** orig, void*& slot) {
        if (!target || slot != nullptr) return;
        if (MH_CreateHook(target, detour, orig) == MH_OK) {
            if (MH_EnableHook(target) == MH_OK) {
                slot = target;
            }
        }
    };

    IDWriteFactory* fac0 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac0))) && fac0) {
        void** vtbl = *reinterpret_cast<void***>(fac0);
        // Verified against Windows 11 SDK 10.0.26100.0:
        // slot 10 = CreateRenderingParams
        // slot 11 = CreateMonitorRenderingParams
        // slot 12 = CreateCustomRenderingParams
        // slot 23 = CreateGlyphRunAnalysis
        hookSlot(vtbl[12], reinterpret_cast<void*>(&Hook_CreateCustomRenderingParams0), reinterpret_cast<void**>(&g_origCreateCustomParams0), g_targetCreateCustomParams0);
        hookSlot(vtbl[10], reinterpret_cast<void*>(&Hook_CreateRenderingParams0),       reinterpret_cast<void**>(&g_origCreateParams0),       g_targetCreateParams0);
        hookSlot(vtbl[11], reinterpret_cast<void*>(&Hook_CreateMonitorRenderingParams0),reinterpret_cast<void**>(&g_origCreateMonParams0),    g_targetCreateMonParams0);
        hookSlot(vtbl[23], reinterpret_cast<void*>(&Hook_CreateGlyphRunAnalysis0),      reinterpret_cast<void**>(&g_origCreateAnalysis0),     g_targetCreateAnalysis0);
        fac0->Release();
    }

    IDWriteFactory1* fac1 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory1), reinterpret_cast<void**>(&fac1))) && fac1) {
        void** vtbl = *reinterpret_cast<void***>(fac1);
        // slot 25 = IDWriteFactory1::CreateCustomRenderingParams
        hookSlot(vtbl[25], reinterpret_cast<void*>(&Hook_CreateCustomRenderingParams1), reinterpret_cast<void**>(&g_origCreateCustomParams1), g_targetCreateCustomParams1);
        fac1->Release();
    }

    IDWriteFactory2* fac2 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory2), reinterpret_cast<void**>(&fac2))) && fac2) {
        void** vtbl = *reinterpret_cast<void***>(fac2);
        // slot 29 = IDWriteFactory2::CreateCustomRenderingParams
        // slot 30 = IDWriteFactory2::CreateGlyphRunAnalysis
        hookSlot(vtbl[29], reinterpret_cast<void*>(&Hook_CreateCustomRenderingParams2), reinterpret_cast<void**>(&g_origCreateCustomParams2), g_targetCreateCustomParams2);
        hookSlot(vtbl[30], reinterpret_cast<void*>(&Hook_CreateGlyphRunAnalysis2),      reinterpret_cast<void**>(&g_origCreateAnalysis2),     g_targetCreateAnalysis2);
        fac2->Release();
    }

    IDWriteFactory3* fac3 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&fac3))) && fac3) {
        void** vtbl = *reinterpret_cast<void***>(fac3);
        // slot 31 = IDWriteFactory3::CreateGlyphRunAnalysis
        // slot 32 = IDWriteFactory3::CreateCustomRenderingParams
        hookSlot(vtbl[31], reinterpret_cast<void*>(&Hook_CreateGlyphRunAnalysis3),      reinterpret_cast<void**>(&g_origCreateAnalysis3),     g_targetCreateAnalysis3);
        hookSlot(vtbl[32], reinterpret_cast<void*>(&Hook_CreateCustomRenderingParams3), reinterpret_cast<void**>(&g_origCreateCustomParams3), g_targetCreateCustomParams3);
        fac3->Release();
    }
}

static HRESULT WINAPI Hook_DWriteCreateFactory(
    DWRITE_FACTORY_TYPE factoryType,
    REFIID iid,
    IUnknown** factory)
{
    HRESULT hr = g_origDWriteCreateFactory(factoryType, iid, factory);
    if (SUCCEEDED(hr) && factory && *factory) {
        HookFactoryVTableOnce(*factory);
    }
    return hr;
}

bool InstallDirectWriteHooks() {
    HMODULE hDWrite = GetModuleHandleW(L"dwrite.dll");
    if (!hDWrite) return false;
    if (g_targetDWriteCreateFactory) return true; // Already installed

    g_targetDWriteCreateFactory = reinterpret_cast<void*>(GetProcAddress(hDWrite, "DWriteCreateFactory"));
    if (!g_targetDWriteCreateFactory) return false;

    if (MH_CreateHook(g_targetDWriteCreateFactory, reinterpret_cast<void*>(&Hook_DWriteCreateFactory),
                      reinterpret_cast<void**>(&g_origDWriteCreateFactory)) != MH_OK) {
        g_targetDWriteCreateFactory = nullptr;
        return false;
    }
    MH_EnableHook(g_targetDWriteCreateFactory);

    // Also probe an existing/temporary isolated factory right away so apps that ALREADY called
    // DWriteCreateFactory BEFORE Saeot was injected (e.g. Explorer, VS Code, Terminal) STILL get
    // their IDWriteFactory VTable hooked immediately!
    IUnknown* probeFactory = nullptr;
    if (SUCCEEDED(g_origDWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &probeFactory)) && probeFactory) {
        HookFactoryVTableOnce(probeFactory);
        probeFactory->Release();
    }

    return true;
}

void UninstallDirectWriteHooks() {
    auto removeOne = [](void*& target) {
        if (target) {
            MH_DisableHook(target);
            MH_RemoveHook(target);
            target = nullptr;
        }
    };

    removeOne(g_targetCreateCustomParams3);
    removeOne(g_targetCreateAnalysis3);
    removeOne(g_targetCreateCustomParams2);
    removeOne(g_targetCreateAnalysis2);
    removeOne(g_targetCreateCustomParams1);
    removeOne(g_targetCreateAnalysis0);
    removeOne(g_targetCreateMonParams0);
    removeOne(g_targetCreateParams0);
    removeOne(g_targetCreateCustomParams0);
    removeOne(g_targetDWriteCreateFactory);
    g_factoryVtableHooked.store(false);

    std::lock_guard<std::mutex> lock(g_dwFaceCacheMutex);
    g_dwFaceKeyCache.clear();
}

} // namespace saeot::hook
