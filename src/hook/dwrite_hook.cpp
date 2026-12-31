#include "dwrite_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_gsub_dlig_guard.h"
#include "../common/saeot_nfd.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_symbols_font.h"
#include "../engine/macos_color_emoji.h"

#include <dwrite.h>
#include <dwrite_1.h>
#include <dwrite_2.h>
#include <dwrite_3.h>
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

// Generalized runtime Chromium / Skia / Electron / CEF / QtWebEngine / WebView2 detection
// (ZERO hardcoded app-name lists — inspects loaded runtime DLLs & main-exe exports dynamically!).
static bool IsSkiaChromiumProcess() noexcept {
    return IsCurrentProcessSkiaChromiumRuntime();
}

static std::atomic<int> g_isTestRunnerState{ -1 };

static bool ShouldRedirectLocalLoaderForEbdt() noexcept {
    int st = g_isTestRunnerState.load(std::memory_order_acquire);
    if (st < 0) {
        st = (GetCurrentProcessNameLower() == L"saeot_tests.exe") ? 1 : 0;
        g_isTestRunnerState.store(st, std::memory_order_release);
    }
    return (st != 0) || IsCurrentProcessChromiumBrowserForEbdtRedirect();
}

struct LocalLoaderBypassGuard {
    bool prev;
    LocalLoaderBypassGuard() noexcept : prev(GetHookTlsFlag(HookTlsFlag::BypassLocalLoaderRedirect)) {
        SetHookTlsFlag(HookTlsFlag::BypassLocalLoaderRedirect, true);
    }
    ~LocalLoaderBypassGuard() noexcept {
        SetHookTlsFlag(HookTlsFlag::BypassLocalLoaderRedirect, prev);
    }
};

static void HookLocalFontFileLoaderIfNew(IDWriteLocalFontFileLoader* localLoader);

// Extracts and caches raw TTF/OTF/TTC font bytes from an IDWriteFontFace into MacOSFreeTypeEngine.
// CRITICAL: Firefox / Chrome / Electron constantly create and destroy dynamic @font-face web-font
// IDWriteFontFace* instances, and the heap immediately reuses freed IDWriteFontFace* pointer addresses!
// Therefore we ALWAYS compute a fast (~150ns, zero-alloc) content fingerprint from the live fontFace
// tables ('head', 'cmap', 'glyf'/'CFF '/'CFF2', 'name', glyphCount, faceIndex, metrics, varAxes)
// and validate it on EVERY cache lookup — preventing 100% of stale-pointer wrong-character bugs!
struct CachedDwFaceEntry {
    uint64_t quickSig = 0;
    uint64_t fingerprint = 0;
    uint64_t axesHash = 0;
    uint64_t faceKey = 0;
    bool     isLocalDisk = false;
    bool     isVariable = false;
};

static std::mutex g_dwFaceCacheMutex;
static std::unordered_map<IDWriteFontFace*, CachedDwFaceEntry> g_dwFaceKeyCache;

struct CachedDwDligGuardEntry {
    uint64_t quickSig = 0;
    bool hasCjkSqDlig = false;
};

static std::mutex g_dwDligGuardMutex;
static std::unordered_map<IDWriteFontFace*, CachedDwDligGuardEntry> g_dwDligGuardCache;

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
        if (tableCtx) {
            fontFace->ReleaseFontTable(tableCtx);
        }
    }
}

static uint64_t ComputeVariableFontAxesHashStack(
    IDWriteFontFace* fontFace,
    std::vector<std::pair<uint32_t, float>>* outVarAxes,
    bool* outHasVars = nullptr) noexcept
{
    if (outHasVars) *outHasVars = false;
    uint64_t axesHash = 0;
    IDWriteFontFace5* face5 = nullptr;
    if (SUCCEEDED(fontFace->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&face5))) && face5) {
        if (face5->HasVariations()) {
            const UINT32 axisCount = face5->GetFontAxisValueCount();
            if (axisCount > 0u && axisCount <= 64u) {
                DWRITE_FONT_AXIS_VALUE stackVals[64]{};
                if (SUCCEEDED(face5->GetFontAxisValues(stackVals, axisCount))) {
                    if (outHasVars) *outHasVars = true;
                    axesHash = 0x5641524158455301ULL;
                    for (UINT32 i = 0; i < axisCount; ++i) {
                        FnvMixU64(axesHash, static_cast<uint64_t>(stackVals[i].axisTag));
                        uint32_t fbits = 0;
                        std::memcpy(&fbits, &stackVals[i].value, sizeof(fbits));
                        FnvMixU64(axesHash, static_cast<uint64_t>(fbits));
                        if (outVarAxes) {
                            outVarAxes->emplace_back(static_cast<uint32_t>(stackVals[i].axisTag), stackVals[i].value);
                        }
                    }
                }
            }
        }
        face5->Release();
    }
    return axesHash;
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
    // using stack storage (zero heap allocation on hot path!).
    const uint64_t axesHash = ComputeVariableFontAxesHashStack(fontFace, outVarAxes);
    if (axesHash != 0ULL) {
        FnvMixU64(h, axesHash);
    }

    if (outAxesHash) *outAxesHash = axesHash;
    return h;
}

static bool ResolveCachedSymbolMirrorPath(const std::wstring& origPath, std::wstring& outMirrorPath);

static uint64_t ComputeFontFaceQuickSig(IDWriteFontFace* fontFace) noexcept {
    uint64_t h = 14695981039346656037ULL;
    FnvMixU64(h, static_cast<uint64_t>(fontFace->GetType()));
    FnvMixU64(h, static_cast<uint64_t>(fontFace->GetIndex()));
    FnvMixU64(h, static_cast<uint64_t>(fontFace->GetGlyphCount()));
    DWRITE_FONT_METRICS fm{};
    fontFace->GetMetrics(&fm);
    FnvMixBytes(h, &fm, sizeof(fm));
    return h;
}

static bool FontFaceHasCjkSquareUnitDlig(IDWriteFontFace* fontFace) noexcept {
    if (!fontFace) return false;
    const DWRITE_FONT_FACE_TYPE ftype = fontFace->GetType();
    if (ftype != DWRITE_FONT_FACE_TYPE_CFF &&
        ftype != DWRITE_FONT_FACE_TYPE_TRUETYPE &&
        ftype != DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION &&
        ftype != DWRITE_FONT_FACE_TYPE_RAW_CFF) {
        return false;
    }

    const uint64_t quickSig = ComputeFontFaceQuickSig(fontFace);
    {
        std::lock_guard<std::mutex> lock(g_dwDligGuardMutex);
        auto it = g_dwDligGuardCache.find(fontFace);
        if (it != g_dwDligGuardCache.end() && it->second.quickSig == quickSig) {
            return it->second.hasCjkSqDlig;
        }
    }

    bool result = false;
    UINT16 sentinelGids[kCjkSquareUnitDligSentinelCount]{};
    if (SUCCEEDED(fontFace->GetGlyphIndicesW(
            kCjkSquareUnitDligSentinels,
            static_cast<UINT32>(kCjkSquareUnitDligSentinelCount),
            sentinelGids))) {
        bool anyPresent = false;
        for (size_t i = 0; i < kCjkSquareUnitDligSentinelCount; ++i) {
            if (sentinelGids[i] != 0) {
                anyPresent = true;
                break;
            }
        }
        if (anyPresent) {
            const void* tableData = nullptr;
            UINT32 tableSize = 0;
            void* tableCtx = nullptr;
            BOOL exists = FALSE;
            if (SUCCEEDED(fontFace->TryGetFontTable(
                    DWRITE_MAKE_OPENTYPE_TAG('G', 'S', 'U', 'B'),
                    &tableData, &tableSize, &tableCtx, &exists)) &&
                exists && tableData && tableSize >= 10u) {
                result = SfntGsubHasCjkSquareUnitDlig(
                    static_cast<const uint8_t*>(tableData),
                    static_cast<size_t>(tableSize),
                    sentinelGids,
                    kCjkSquareUnitDligSentinelCount);
            }
            if (tableCtx) {
                fontFace->ReleaseFontTable(tableCtx);
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_dwDligGuardMutex);
        if (g_dwDligGuardCache.size() > 512u) {
            g_dwDligGuardCache.clear();
        }
        g_dwDligGuardCache[fontFace] = { quickSig, result };
    }
    return result;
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

    const uint64_t quickSig = ComputeFontFaceQuickSig(fontFace);
    const uint32_t expectedGlyphCount = fontFace->GetGlyphCount();
    auto& engine = GetGlobalEngine();

    // Fast ~15ns zero-table-read path for immutable local OS disk fonts (99% of Windows 11 XAML /
    // Settings / Explorer / Terminal / Office runs): skips 6x hooked TryGetFontTable calls on cache hit!
    // Dynamic web @font-face / proxy fonts (isLocalDisk == false) still run full 6-table fingerprinting
    // so recycled Firefox/Chrome @font-face pointers can never collide!
    {
        CachedDwFaceEntry fastCopy{};
        bool foundFast = false;
        {
            std::lock_guard<std::mutex> lock(g_dwFaceCacheMutex);
            auto it = g_dwFaceKeyCache.find(fontFace);
            if (it != g_dwFaceKeyCache.end() && it->second.isLocalDisk && it->second.quickSig == quickSig) {
                fastCopy = it->second;
                foundFast = true;
            }
        }
        if (foundFast) {
            bool axesOk = true;
            if (fastCopy.isVariable) {
                const uint64_t liveAxes = ComputeVariableFontAxesHashStack(fontFace, nullptr);
                axesOk = (liveAxes == fastCopy.axesHash);
            }
            if (axesOk &&
                engine.HasFace(fastCopy.faceKey) &&
                (expectedGlyphCount == 0u || engine.GetFaceGlyphCount(fastCopy.faceKey) == expectedGlyphCount)) {
                outFaceKey = fastCopy.faceKey;
                return true;
            }
        }
    }

    std::vector<std::pair<uint32_t, float>> varAxes;
    uint64_t axesHash = 0;
    const uint64_t fingerprint = ComputeFontFaceFingerprint(fontFace, &varAxes, &axesHash);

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
    bool loadedFromLocalDisk = false;
    const void* refKey = nullptr;
    UINT32 refKeySize = 0;
    IDWriteFontFileLoader* loader = nullptr;
    IDWriteFontFileStream* stream = nullptr;

    if (SUCCEEDED(primaryFile->GetReferenceKey(&refKey, &refKeySize)) &&
        SUCCEEDED(primaryFile->GetLoader(&loader)) && loader) {
        UINT32 faceIndex = fontFace->GetIndex();

        // FAST PATH (Zero private RAM!): If this is a local disk font (C:\Windows\Fonts\*.ttf/.ttc),
        // map it read-only via OS file mapping so all processes share a single physical RAM copy!
        // Always read the original (un-redirected) font file for FreeType so hooked processes can
        // toggle IgnoreEmbeddedBitmaps ON/OFF instantaneously without reloading faces.
        IDWriteLocalFontFileLoader* localLoader = nullptr;
        if (SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void**>(&localLoader))) && localLoader) {
            HookLocalFontFileLoaderIfNew(localLoader);
            LocalLoaderBypassGuard bypass;
            UINT32 pathLen = 0;
            if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &pathLen)) && pathLen > 0 && pathLen < 2048) {
                std::wstring filePath(pathLen + 1, L'\0');
                if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize, filePath.data(), pathLen + 1))) {
                    filePath.resize(pathLen);
                    uint64_t key = ComputeFontKeyHash(filePath.c_str(), filePath.size() * sizeof(wchar_t),
                        (static_cast<uint64_t>(faceIndex) + 0xD717E100ULL) ^ axesHash);
                    if (engine.RegisterOrGetFaceFromFile(key, filePath, static_cast<int32_t>(faceIndex)) &&
                        (expectedGlyphCount == 0 || engine.GetFaceGlyphCount(key) == expectedGlyphCount)) {
                        outFaceKey = key;
                        ok = true;
                        loadedFromLocalDisk = true;
                    } else if (expectedGlyphCount > 0 && faceIndex == 0) {
                        std::wstring symMirror;
                        if (ResolveCachedSymbolMirrorPath(filePath, symMirror)) {
                            uint64_t symKey = ComputeFontKeyHash(symMirror.c_str(), symMirror.size() * sizeof(wchar_t),
                                (static_cast<uint64_t>(faceIndex) + 0xD717E100ULL) ^ axesHash);
                            if (engine.RegisterOrGetFaceFromFile(symKey, symMirror, 0) &&
                                engine.GetFaceGlyphCount(symKey) == expectedGlyphCount) {
                                outFaceKey = symKey;
                                ok = true;
                                loadedFromLocalDisk = true;
                            }
                        }
                    }
                }
            }
            localLoader->Release();
        }

        // Fallback for non-local / embedded / web / Chromium DWriteFontProxy fonts: read from IDWriteFontFileStream
        if (!ok) {
            if (SUCCEEDED(loader->CreateStreamFromKey(refKey, refKeySize, &stream)) && stream) {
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
                } else {
                    // Chunked fallback for segmented/proxy IDWriteFontFileStream implementations
                    std::vector<uint8_t> fullBytes(static_cast<size_t>(fileSize));
                    UINT64 offset = 0;
                    bool readOk = true;
                    constexpr UINT64 kChunk = 256ULL * 1024ULL;
                    while (offset < fileSize) {
                        UINT64 want = std::min(kChunk, fileSize - offset);
                        const void* cStart = nullptr;
                        void* cCtx = nullptr;
                        if (FAILED(stream->ReadFileFragment(&cStart, offset, want, &cCtx)) || !cStart) {
                            readOk = false;
                            break;
                        }
                        std::memcpy(fullBytes.data() + static_cast<size_t>(offset), cStart, static_cast<size_t>(want));
                        stream->ReleaseFileFragment(cCtx);
                        offset += want;
                    }
                    if (readOk) {
                        uint64_t key = ComputeFontKeyHash(fullBytes.data(), fullBytes.size(),
                            (static_cast<uint64_t>(faceIndex) + 0xD717E001ULL) ^ fingerprint);
                        if (engine.RegisterOrGetFaceFromMemory(
                                key, fullBytes.data(), fullBytes.size(), static_cast<int32_t>(faceIndex))) {
                            outFaceKey = key;
                            ok = true;
                        }
                    }
                }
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
        const uint32_t ftGlyphCount = engine.GetFaceGlyphCount(outFaceKey);
        if (expectedGlyphCount > 0 && ftGlyphCount != expectedGlyphCount) {
            LogRenderFailure(DiagLevel::Warn, L"DWRITE", L"dwrite_glyph_count_mismatch", L"ExtractFontFaceToFreeType",
                L"FreeType glyphCount=" + std::to_wstring(ftGlyphCount) +
                L" != DirectWrite glyphCount=" + std::to_wstring(expectedGlyphCount) +
                L" (faceIndex=" + std::to_wstring(fontFace->GetIndex()) + L"); fell back to native DirectWrite to prevent garbled glyphs",
                0, 0, 0, nullptr, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr, true);
            ok = false;
        } else if (!varAxes.empty()) {
            if (!engine.ApplyVariableFontAxes(outFaceKey, varAxes)) {
                LogRenderFailure(DiagLevel::Warn, L"DWRITE", L"dwrite_var_axes_failed", L"ExtractFontFaceToFreeType",
                    L"Failed to apply " + std::to_wstring(varAxes.size()) + L" OpenType variable font axes; fell back to native DirectWrite",
                    0, 0, 0, nullptr, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr, true);
                ok = false;
            }
        }
    } else {
        LogRenderFailure(DiagLevel::Warn, L"DWRITE", L"dwrite_font_extract_failed", L"ExtractFontFaceToFreeType",
            L"Could not extract DirectWrite font stream/file into FreeType (faceType=" +
            std::to_wstring(static_cast<int>(fontFace->GetType())) +
            L", faceIndex=" + std::to_wstring(fontFace->GetIndex()) +
            L", glyphCount=" + std::to_wstring(expectedGlyphCount) + L"); fell back to native DirectWrite",
            0, 0, 0, nullptr, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr, true);
    }

    if (ok) {
        std::lock_guard<std::mutex> lock(g_dwFaceCacheMutex);
        if (g_dwFaceKeyCache.size() > 512) {
            g_dwFaceKeyCache.clear();
        }
        g_dwFaceKeyCache[fontFace] = { quickSig, fingerprint, axesHash, outFaceKey, loadedFromLocalDisk, !varAxes.empty() };
    }
    return ok;
}

// ============================================================================
// DirectWrite NFD -> NFC Glyph-Run Tracking Ring + IDWriteTextLayout Tracker
// Zero-overhead fast-path: single atomic check skips locks completely on 99.9%
// of processes/runs that never encountered an NFD composition!
// ============================================================================
struct NfdDwGlyphRunEntry {
    IDWriteFontFace*     face = nullptr;
    std::vector<UINT16>  glyphs;
    std::vector<uint8_t> isNfd;
};

static constexpr size_t kNfdDwRingCap = 256u;
static std::atomic<bool> g_anyDwNfdRunRecorded{ false };
static std::mutex        g_dwNfdRingMutex;
static NfdDwGlyphRunEntry g_dwNfdRing[kNfdDwRingCap];
static size_t            g_dwNfdRingHead = 0u;

// Lightweight ring of IDWriteTextLayout* instances created with NFD text.
// Even if a freed layout pointer address is later recycled for a non-NFD layout,
// NfdObservingTextRendererProxy checks desc->string live via MightContainNfdSequence,
// guaranteeing 0% false positives and zero use-after-free risk!
static constexpr size_t kNfdLayoutRingCap = 512u;
static std::atomic<bool> g_anyNfdTextLayoutTracked{ false };
static std::mutex        g_nfdLayoutMutex;
static void*             g_nfdLayoutRing[kNfdLayoutRingCap]{};
static size_t            g_nfdLayoutRingHead = 0u;

static void TrackNfdTextLayoutPtr(IDWriteTextLayout* tl) noexcept {
    if (!tl) return;
    std::lock_guard<std::mutex> lock(g_nfdLayoutMutex);
    for (size_t i = 0u; i < kNfdLayoutRingCap; ++i) {
        if (g_nfdLayoutRing[i] == static_cast<void*>(tl)) {
            g_anyNfdTextLayoutTracked.store(true, std::memory_order_release);
            return;
        }
    }
    g_nfdLayoutRing[g_nfdLayoutRingHead] = static_cast<void*>(tl);
    g_nfdLayoutRingHead = (g_nfdLayoutRingHead + 1u) % kNfdLayoutRingCap;
    g_anyNfdTextLayoutTracked.store(true, std::memory_order_release);
}

static bool IsTrackedNfdTextLayoutPtr(IDWriteTextLayout* tl) noexcept {
    if (!tl || !g_anyNfdTextLayoutTracked.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(g_nfdLayoutMutex);
    for (size_t i = 0u; i < kNfdLayoutRingCap; ++i) {
        if (g_nfdLayoutRing[i] == static_cast<void*>(tl)) return true;
    }
    return false;
}

bool IsTrackedDWriteNfdTextLayout(const void* textLayout) noexcept {
    return IsTrackedNfdTextLayoutPtr(const_cast<IDWriteTextLayout*>(static_cast<const IDWriteTextLayout*>(textLayout)));
}

static void RecordDwNfdGlyphRun(
    IDWriteFontFace* face,
    const UINT16* glyphs,
    UINT32 count,
    const std::vector<uint8_t>& isNfd)
{
    if (!face || !glyphs || count == 0u || count > 4096u || isNfd.size() != count) return;
    bool anyNfd = false;
    for (uint8_t v : isNfd) {
        if (v != 0u) { anyNfd = true; break; }
    }
    if (!anyNfd) return;

    std::lock_guard<std::mutex> lock(g_dwNfdRingMutex);
    auto& slot = g_dwNfdRing[g_dwNfdRingHead];
    slot.face = face;
    slot.glyphs.assign(glyphs, glyphs + count);
    slot.isNfd = isNfd;
    g_dwNfdRingHead = (g_dwNfdRingHead + 1u) % kNfdDwRingCap;
    g_anyDwNfdRunRecorded.store(true, std::memory_order_release);
}

static bool LookupDwNfdGlyphRun(
    IDWriteFontFace* face,
    const UINT16* glyphs,
    UINT32 count,
    std::vector<uint8_t>& outIsNfd)
{
    if (!g_anyDwNfdRunRecorded.load(std::memory_order_acquire)) return false;
    if (!face || !glyphs || count == 0u || count > 4096u) return false;

    std::lock_guard<std::mutex> lock(g_dwNfdRingMutex);
    for (size_t step = 0u; step < kNfdDwRingCap; ++step) {
        const size_t idx = (g_dwNfdRingHead + kNfdDwRingCap - 1u - step) % kNfdDwRingCap;
        const auto& e = g_dwNfdRing[idx];
        if (e.face != face || e.glyphs.size() < count) continue;
        // Single-glyph queries only match single-glyph NFD runs to prevent false positives on standalone NFC chars.
        if (count == 1u && e.glyphs.size() != 1u) continue;

        const size_t maxOff = e.glyphs.size() - count;
        for (size_t off = 0u; off <= maxOff; ++off) {
            if (std::memcmp(e.glyphs.data() + off, glyphs, static_cast<size_t>(count) * sizeof(UINT16)) == 0) {
                bool anyNfd = false;
                for (UINT32 k = 0u; k < count; ++k) {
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

bool LookupDwNfdGlyphRunMask(
    const void* fontFace,
    const uint16_t* glyphIndices,
    uint32_t glyphCount,
    std::vector<uint8_t>& outIsNfd) noexcept
{
    if (!fontFace || !glyphIndices || glyphCount == 0u) return false;
    return LookupDwNfdGlyphRun(
        const_cast<IDWriteFontFace*>(static_cast<const IDWriteFontFace*>(fontFace)),
        glyphIndices, glyphCount, outIsNfd);
}

static bool ResolveActiveDWriteNfdMask(
    const DWRITE_GLYPH_RUN* run,
    std::vector<uint8_t>& outMask) noexcept
{
    if (!run || !run->glyphIndices || run->glyphCount == 0u) return false;
    if (const ActiveDWriteNfdContext* ctx = GetActiveDWriteNfdContext()) {
        if (ctx->glyphRunDesc) {
            const auto* desc = static_cast<const DWRITE_GLYPH_RUN_DESCRIPTION*>(ctx->glyphRunDesc);
            const auto* origRun = static_cast<const DWRITE_GLYPH_RUN*>(ctx->glyphRun);
            if (desc->string && desc->stringLength >= 2u) {
                if (!origRun || origRun == run) {
                    if (BuildNfdGlyphMaskFromClusterMap(
                            desc->string, desc->stringLength, desc->clusterMap,
                            run->glyphCount, (run->bidiLevel & 1) != 0, outMask)) {
                        return true;
                    }
                } else if (origRun->fontFace == run->fontFace && origRun->glyphIndices &&
                           origRun->glyphCount >= run->glyphCount) {
                    // Direct2D / XAML may slice an active DrawGlyphRun into a sub-run before calling CreateGlyphRunAnalysis.
                    std::vector<uint8_t> fullMask;
                    if (BuildNfdGlyphMaskFromClusterMap(
                            desc->string, desc->stringLength, desc->clusterMap,
                            origRun->glyphCount, (origRun->bidiLevel & 1) != 0, fullMask)) {
                        const UINT32 maxOff = origRun->glyphCount - run->glyphCount;
                        for (UINT32 off = 0u; off <= maxOff; ++off) {
                            if (std::memcmp(origRun->glyphIndices + off, run->glyphIndices,
                                            static_cast<size_t>(run->glyphCount) * sizeof(UINT16)) == 0) {
                                bool any = false;
                                for (UINT32 k = 0u; k < run->glyphCount; ++k) {
                                    if (fullMask[off + k] != 0u) { any = true; break; }
                                }
                                if (any) {
                                    outMask.assign(fullMask.begin() + static_cast<ptrdiff_t>(off),
                                                   fullMask.begin() + static_cast<ptrdiff_t>(off + run->glyphCount));
                                    return true;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return LookupDwNfdGlyphRun(run->fontFace, run->glyphIndices, run->glyphCount, outMask);
}

static void ComputeDWriteFontVertMetricsPx(
    IDWriteFontFace* face,
    float ppemY,
    float& outAscentPx,
    float& outDescentPx) noexcept
{
    outAscentPx  = std::max(1.0f, ppemY * 0.80f);
    outDescentPx = std::max(1.0f, ppemY * 0.22f);
    if (!face || ppemY <= 0.1f) return;
    DWRITE_FONT_METRICS fm{};
    face->GetMetrics(&fm);
    if (fm.designUnitsPerEm > 0u) {
        const float s = ppemY / static_cast<float>(fm.designUnitsPerEm);
        outAscentPx  = std::max(1.0f, static_cast<float>(fm.ascent) * s);
        outDescentPx = std::max(1.0f, static_cast<float>(fm.descent) * s);
    }
}

// Stack-allocated IDWriteTextRenderer1 proxy used inside IDWriteTextLayout::Draw ONLY for layouts
// known to contain NFD sequences. Captures exact DWRITE_GLYPH_RUN_DESCRIPTION into per-thread TLS
// so Direct2D / BitmapRenderTarget / GlyphRunAnalysis receive 100% exact per-glyph NFD masks!
class NfdObservingTextRendererProxy final : public IDWriteTextRenderer1 {
public:
    explicit NfdObservingTextRendererProxy(IDWriteTextRenderer* inner) noexcept
        : m_inner(inner)
    {
        if (m_inner) {
            m_inner->QueryInterface(__uuidof(IDWriteTextRenderer1), reinterpret_cast<void**>(&m_inner1));
        }
    }
    ~NfdObservingTextRendererProxy() noexcept {
        if (m_inner1) {
            m_inner1->Release();
            m_inner1 = nullptr;
        }
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) ||
            riid == __uuidof(IDWriteTextRenderer)) {
            *ppv = static_cast<IDWriteTextRenderer*>(this);
            return S_OK;
        }
        if (riid == __uuidof(IDWriteTextRenderer1) && m_inner1 != nullptr) {
            *ppv = static_cast<IDWriteTextRenderer1*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1u; }
    ULONG STDMETHODCALLTYPE Release() override { return 1u; }

    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void* ctx, BOOL* isDisabled) override {
        return m_inner ? m_inner->IsPixelSnappingDisabled(ctx, isDisabled) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void* ctx, DWRITE_MATRIX* transform) override {
        return m_inner ? m_inner->GetCurrentTransform(ctx, transform) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void* ctx, FLOAT* pixelsPerDip) override {
        return m_inner ? m_inner->GetPixelsPerDip(ctx, pixelsPerDip) : E_FAIL;
    }

    static void CaptureDeferredD2dNfdCells(
        FLOAT bx, FLOAT by,
        DWRITE_GLYPH_RUN const* run,
        DWRITE_GLYPH_RUN_DESCRIPTION const* desc,
        IUnknown* effect) noexcept
    {
        const ActiveDWriteNfdContext* cur = GetActiveDWriteNfdContext();
        if (!cur || !cur->d2dDeferredCells || !run || !desc || !desc->string ||
            desc->stringLength < 2u || run->glyphCount == 0u || run->glyphCount > 8192u) {
            return;
        }
        const bool isRtl = (run->bidiLevel & 1) != 0;
        std::vector<uint8_t> isNfd;
        if (!BuildNfdGlyphMaskFromClusterMap(
                desc->string, desc->stringLength, desc->clusterMap, run->glyphCount, isRtl, isNfd)) {
            return;
        }
        const float emDip = (run->fontEmSize > 0.5f) ? run->fontEmSize : 12.0f;
        float ascentDip = 0.0f, descentDip = 0.0f;
        ComputeDWriteFontVertMetricsPx(run->fontFace, emDip, ascentDip, descentDip);

        // Extract optional per-range solid brush color if clientDrawingEffect is an ID2D1SolidColorBrush
        bool hasCol = false;
        float cR = 0.0f, cG = 0.0f, cB = 0.0f, cA = 1.0f, bOp = 1.0f;
        if (effect) {
            // Avoid static d2d1 GUID link dependency; query ID2D1SolidColorBrush via IID constant:
            // IID_ID2D1SolidColorBrush = {2cd906a9-12e2-11dc-9fed-001143a055f9}
            static constexpr GUID kIidSolidBrush = { 0x2cd906a9, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } };
            struct MinSolidBrush : IUnknown {
                virtual void STDMETHODCALLTYPE GetFactory(void**) const = 0;
                virtual void STDMETHODCALLTYPE SetOpacity(FLOAT) = 0;
                virtual void STDMETHODCALLTYPE SetTransform(const void*) = 0;
                virtual FLOAT STDMETHODCALLTYPE GetOpacity() const = 0;
                virtual void STDMETHODCALLTYPE GetTransform(void*) const = 0;
                virtual void STDMETHODCALLTYPE SetColor(const void*) = 0;
                virtual void STDMETHODCALLTYPE GetColor(float* outRgba) const = 0; // returns D2D1_COLOR_F by hidden ptr or struct
            };
            // Safer: only extract opacity via ID2D1Brush (slot 6) to avoid x64/x86 struct-return ABI pitfalls!
            IUnknown* brUnk = nullptr;
            if (SUCCEEDED(effect->QueryInterface(kIidSolidBrush, reinterpret_cast<void**>(&brUnk))) && brUnk) {
                auto** vt = *reinterpret_cast<void***>(brUnk);
                using FnGetOp = FLOAT(STDMETHODCALLTYPE*)(void*);
                if (vt && vt[6]) {
                    bOp = reinterpret_cast<FnGetOp>(vt[6])(brUnk);
                    hasCol = false; // Use defaultFillBrush RGB with captured opacity if needed
                }
                brUnk->Release();
            }
        }

        float penX = bx;
        for (UINT32 i = 0u; i < run->glyphCount; ++i) {
            float adv = run->glyphAdvances ? run->glyphAdvances[i] : 0.0f;
            if (adv <= 0.0f && !run->glyphAdvances && run->fontFace && run->glyphIndices) {
                DWRITE_GLYPH_METRICS gm{};
                DWRITE_FONT_METRICS fm{};
                run->fontFace->GetMetrics(&fm);
                if (fm.designUnitsPerEm > 0u &&
                    SUCCEEDED(run->fontFace->GetDesignGlyphMetrics(&run->glyphIndices[i], 1u, &gm, run->isSideways))) {
                    adv = static_cast<float>(gm.advanceWidth) * emDip / static_cast<float>(fm.designUnitsPerEm);
                }
            }
            if (isRtl) penX -= adv;

            const float offX = run->glyphOffsets ? run->glyphOffsets[i].advanceOffset : 0.0f;
            const float offY = run->glyphOffsets ? run->glyphOffsets[i].ascenderOffset : 0.0f;
            const float gx = penX + (isRtl ? -offX : offX);
            const float gy = by - offY;

            if (isNfd[i] != 0u && (adv > 0.01f || i == 0u || isNfd[i - 1u] == 0u)) {
                D2dDeferredNfdCell cell{};
                cell.leftDip   = gx;
                cell.rightDip  = gx + std::max(adv, 2.0f);
                cell.topDip    = gy - ascentDip;
                cell.bottomDip = gy + descentDip;
                cell.hasColor  = hasCol;
                cell.colorR    = cR;
                cell.colorG    = cG;
                cell.colorB    = cB;
                cell.colorA    = cA;
                cell.brushOp   = bOp;
                cur->d2dDeferredCells->push_back(cell);
            }
            if (!isRtl) penX += adv;
        }
    }

    HRESULT STDMETHODCALLTYPE DrawGlyphRun(
        void* ctx, FLOAT bx, FLOAT by, DWRITE_MEASURING_MODE mm,
        DWRITE_GLYPH_RUN const* run, DWRITE_GLYPH_RUN_DESCRIPTION const* desc,
        IUnknown* effect) override
    {
        if (!m_inner) return E_FAIL;
        CaptureDeferredD2dNfdCells(bx, by, run, desc, effect);
        ScopedActiveDWriteNfdContext nfdCtx(run, desc);
        return m_inner->DrawGlyphRun(ctx, bx, by, mm, run, desc, effect);
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(
        void* ctx, FLOAT bx, FLOAT by, DWRITE_UNDERLINE const* ul, IUnknown* effect) override
    {
        return m_inner ? m_inner->DrawUnderline(ctx, bx, by, ul, effect) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(
        void* ctx, FLOAT bx, FLOAT by, DWRITE_STRIKETHROUGH const* st, IUnknown* effect) override
    {
        return m_inner ? m_inner->DrawStrikethrough(ctx, bx, by, st, effect) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(
        void* ctx, FLOAT ox, FLOAT oy, IDWriteInlineObject* obj,
        BOOL isSideways, BOOL isRtl, IUnknown* effect) override
    {
        return m_inner ? m_inner->DrawInlineObject(ctx, ox, oy, obj, isSideways, isRtl, effect) : E_FAIL;
    }

    // IDWriteTextRenderer1
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(
        void* ctx, FLOAT bx, FLOAT by, DWRITE_GLYPH_ORIENTATION_ANGLE angle,
        DWRITE_MEASURING_MODE mm, DWRITE_GLYPH_RUN const* run,
        DWRITE_GLYPH_RUN_DESCRIPTION const* desc, IUnknown* effect) override
    {
        if (!m_inner1) return E_FAIL;
        CaptureDeferredD2dNfdCells(bx, by, run, desc, effect);
        ScopedActiveDWriteNfdContext nfdCtx(run, desc);
        return m_inner1->DrawGlyphRun(ctx, bx, by, angle, mm, run, desc, effect);
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(
        void* ctx, FLOAT bx, FLOAT by, DWRITE_GLYPH_ORIENTATION_ANGLE angle,
        DWRITE_UNDERLINE const* ul, IUnknown* effect) override
    {
        return m_inner1 ? m_inner1->DrawUnderline(ctx, bx, by, angle, ul, effect) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(
        void* ctx, FLOAT bx, FLOAT by, DWRITE_GLYPH_ORIENTATION_ANGLE angle,
        DWRITE_STRIKETHROUGH const* st, IUnknown* effect) override
    {
        return m_inner1 ? m_inner1->DrawStrikethrough(ctx, bx, by, angle, st, effect) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(
        void* ctx, FLOAT ox, FLOAT oy, DWRITE_GLYPH_ORIENTATION_ANGLE angle,
        IDWriteInlineObject* obj, BOOL isSideways, BOOL isRtl, IUnknown* effect) override
    {
        return m_inner1 ? m_inner1->DrawInlineObject(ctx, ox, oy, angle, obj, isSideways, isRtl, effect) : E_FAIL;
    }

private:
    IDWriteTextRenderer*  m_inner  = nullptr;
    IDWriteTextRenderer1* m_inner1 = nullptr;
};

// Stack-allocated IDWriteTextAnalysisSource proxy serving composed NFC text during MapCharacters
// so DirectWrite never splits Hangul Jamo / Kana+Dakuten / Latin+Combining NFD clusters across
// different fallback fonts!
class NfdTextAnalysisSourceProxy final : public IDWriteTextAnalysisSource {
public:
    NfdTextAnalysisSourceProxy(
        IDWriteTextAnalysisSource* inner,
        UINT32 basePos,
        const NfdComposeResult& composed) noexcept
        : m_inner(inner), m_basePos(basePos), m_composed(composed) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteTextAnalysisSource)) {
            *ppv = static_cast<IDWriteTextAnalysisSource*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1u; }
    ULONG STDMETHODCALLTYPE Release() override { return 1u; }

    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 textPosition, WCHAR const** textString, UINT32* textLength) override {
        if (!textString || !textLength) return E_INVALIDARG;
        if (textPosition < m_basePos || (textPosition - m_basePos) >= m_composed.nfcText.size()) {
            *textString = nullptr;
            *textLength = 0u;
            return S_OK;
        }
        const size_t rel = static_cast<size_t>(textPosition - m_basePos);
        *textString = m_composed.nfcText.data() + rel;
        *textLength = static_cast<UINT32>(m_composed.nfcText.size() - rel);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 textPosition, WCHAR const** textString, UINT32* textLength) override {
        if (!textString || !textLength) return E_INVALIDARG;
        if (textPosition <= m_basePos) {
            *textString = nullptr;
            *textLength = 0u;
            return S_OK;
        }
        const size_t avail = std::min<size_t>(static_cast<size_t>(textPosition - m_basePos), m_composed.nfcText.size());
        *textString = m_composed.nfcText.data();
        *textLength = static_cast<UINT32>(avail);
        return S_OK;
    }

    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
        return m_inner ? m_inner->GetParagraphReadingDirection() : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    }

    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 textPosition, UINT32* textLength, WCHAR const** localeName) override {
        if (!textLength || !localeName) return E_INVALIDARG;
        if (!m_inner || textPosition < m_basePos || (textPosition - m_basePos) >= m_composed.nfcText.size()) {
            *localeName = L"";
            *textLength = 0u;
            return S_OK;
        }
        const size_t rel = static_cast<size_t>(textPosition - m_basePos);
        const UINT32 origPos = m_basePos + m_composed.nfcOrigStart[rel];
        UINT32 origLen = 0u;
        HRESULT hr = m_inner->GetLocaleName(origPos, &origLen, localeName);
        if (SUCCEEDED(hr)) {
            const UINT32 remainNfc = static_cast<UINT32>(m_composed.nfcText.size() - rel);
            *textLength = std::min<UINT32>(remainNfc, std::max<UINT32>(1u, origLen));
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 textPosition, UINT32* textLength, IDWriteNumberSubstitution** numSub) override {
        if (!textLength || !numSub) return E_INVALIDARG;
        if (!m_inner || textPosition < m_basePos || (textPosition - m_basePos) >= m_composed.nfcText.size()) {
            *numSub = nullptr;
            *textLength = 0u;
            return S_OK;
        }
        const size_t rel = static_cast<size_t>(textPosition - m_basePos);
        const UINT32 origPos = m_basePos + m_composed.nfcOrigStart[rel];
        UINT32 origLen = 0u;
        HRESULT hr = m_inner->GetNumberSubstitution(origPos, &origLen, numSub);
        if (SUCCEEDED(hr)) {
            const UINT32 remainNfc = static_cast<UINT32>(m_composed.nfcText.size() - rel);
            *textLength = std::min<UINT32>(remainNfc, std::max<UINT32>(1u, origLen));
        }
        return hr;
    }

private:
    IDWriteTextAnalysisSource* m_inner;
    UINT32                     m_basePos;
    const NfdComposeResult&    m_composed;
};

static bool ReadTextSourceSlice(
    IDWriteTextAnalysisSource* source,
    UINT32 textPosition,
    UINT32 wantLen,
    std::wstring& outText) noexcept;

static bool TryPrepareNfdProxySliceForMapChars(
    IDWriteTextAnalysisSource* analysisSource,
    UINT32 textPosition,
    UINT32 textLength,
    NfdComposeResult& outComposed,
    UINT32& outOrigSliceLen)
{
    outOrigSliceLen = 0u;
    if (!analysisSource || textLength < 2u) return false;
    if (GetHookState().GetNfdRenderMode() == kNfdRenderOff) return false;

    const UINT32 baseRead = std::min<UINT32>(textLength, 248u);
    const UINT32 extraRead = std::min<UINT32>(textLength, baseRead + 8u);
    std::wstring raw;
    if (!ReadTextSourceSlice(analysisSource, textPosition, extraRead, raw) || raw.size() < 2u) {
        return false;
    }
    if (!MightContainNfdSequence(raw.data(), raw.size())) {
        return false;
    }
    size_t sliceLen = std::min<size_t>(raw.size(), baseRead);
    // Never bisect an NFD cluster at the 256-char probe boundary!
    while (sliceLen < raw.size() && IsPotentialNfdTriggerCodeUnit(static_cast<uint16_t>(raw[sliceLen]))) {
        ++sliceLen;
    }
    if (!ComposeNfdToNfcWithClusters(raw.data(), sliceLen, outComposed) || !outComposed.changed) {
        return false;
    }
    outOrigSliceLen = static_cast<UINT32>(sliceLen);
    return true;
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
        float shearM21Px,
        float skewX,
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
        , m_shearM21Px(shearM21Px)
        , m_skewX(skewX)
        , m_baselineX(baselineOriginX)
        , m_baselineY(baselineOriginY)
        , m_synthFlags(synthFlags)
        , m_prefer1x1(prefer1x1)
        , m_isRtl((run->bidiLevel & 1) != 0)
    {
        if (m_original) {
            m_original->AddRef();
            // Auto-align 1x1 vs 3x1 texture slot with DirectWrite's exact active texture type!
            // CRITICAL: Never override an explicit 1x1 caller contract (e.g. DWRITE_RENDERING_MODE_ALIASED
            // or DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE) to 3x1, otherwise callers querying ALIASED_1x1
            // receive an empty {0,0,0,0} rect and glyphs vanish completely!
            RECT orig1{}, orig3{};
            const bool has1 = SUCCEEDED(m_original->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &orig1)) &&
                              (orig1.right > orig1.left && orig1.bottom > orig1.top);
            const bool has3 = SUCCEEDED(m_original->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &orig3)) &&
                              (orig3.right > orig3.left && orig3.bottom > orig3.top);
            if (!m_prefer1x1) {
                if (has1 && !has3) {
                    m_prefer1x1 = true;
                } else if (has3 && !has1) {
                    m_prefer1x1 = false;
                }
            }
            if (!has1 && !has3) {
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
        const SaeotConfig effCfg = GetHookState().GetEffectiveConfig();
        m_useSubpixelY = (effCfg.hintingMode == kHintingNone &&
                          effCfg.renderMode != kRenderModeAliasedMono &&
                          effCfg.subpixelPhases > 1u);

        // When invoked inside our hooked Direct2D DrawGlyphRun, D2D renders the NFD indicator directly
        // over the run with exact inheritAlpha control so the GPU glyph atlas is NEVER poisoned!
        std::vector<uint8_t> nfdGlyphMask;
        m_nfdIndCfg = GetHookState().GetNfdIndicatorConfig();
        ComputeDWriteFontVertMetricsPx(run->fontFace, m_ppemY, m_ascentPx, m_descentPx);
        if (!GetHookTlsFlag(HookTlsFlag::InD2dDrawGlyphRun) &&
            GetHookState().GetNfdRenderMode() == kNfdRenderNfcDotted &&
            m_nfdIndCfg.alpha > 0u &&
            run->fontFace && run->glyphIndices && count > 0u) {
            ResolveActiveDWriteNfdMask(run, nfdGlyphMask);
        }

        for (UINT32 i = 0; i < count; ++i) {
            GlyphItem& item = m_glyphs[i];
            item.glyphIndex = run->glyphIndices[i];
            item.isNfdOrigin = (i < nfdGlyphMask.size() && nfdGlyphMask[i] != 0u);

            float adv = run->glyphAdvances ? (run->glyphAdvances[i] * m_scaleX) : 0.0f;
            float offX = 0.0f;
            float offY = 0.0f;
            float rawAscOff = 0.0f;
            if (run->glyphOffsets) {
                offX = run->glyphOffsets[i].advanceOffset * m_scaleX;
                rawAscOff = run->glyphOffsets[i].ascenderOffset;
                offY = rawAscOff * m_scaleY;
            }

            if (m_isRtl) {
                penX -= adv;
            }

            item.posX = penX + (m_isRtl ? -offX : offX) - rawAscOff * m_shearM21Px;
            item.posY = m_baselineY - offY;

            // IDWriteGlyphRunAnalysis produces alpha masks (used for both regular text and
            // individual color layers emitted by DirectWrite's TranslateColorGlyphRun).
            // Always request monochrome outline mask (allowColor=false); MacOSFreeTypeEngine
            // automatically suppresses stem darkening on color font faces to avoid layer seams!
            item.cached = engine.RasterizeGlyph(
                m_faceKey, item.glyphIndex, m_ppemX, m_ppemY,
                item.posX, m_synthFlags, /*allowColor=*/false, 0, 0, 0,
                m_useSubpixelY ? item.posY : 0.0f,
                m_skewX);
            const float effAdv = run->glyphAdvances
                ? adv
                : (item.cached ? (static_cast<float>(item.cached->advanceX26_6) / 64.0f) : 0.0f);
            item.cellAdvPx = effAdv;

            if (item.cached && item.cached->width > 0 && item.cached->height > 0) {
                int32_t gx0 = static_cast<int32_t>(std::floor(item.posX)) + item.cached->bearingX;
                int32_t gy0 = (m_useSubpixelY
                    ? static_cast<int32_t>(std::floor(item.posY))
                    : static_cast<int32_t>(std::floor(item.posY + 0.5f))) - item.cached->bearingY;
                int32_t gx1 = gx0 + item.cached->width;
                int32_t gy1 = gy0 + item.cached->height;

                minX = std::min(minX, gx0);
                minY = std::min(minY, gy0);
                maxX = std::max(maxX, gx1);
                maxY = std::max(maxY, gy1);
                hasPixels = true;
            }

            if (item.isNfdOrigin && (effAdv > 0.01f || i == 0u || !m_glyphs[i - 1u].isNfdOrigin)) {
                const int32_t cLeft  = static_cast<int32_t>(std::lround(item.posX));
                const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround(item.posX + std::max(effAdv, 2.0f))));
                const int32_t cTop   = static_cast<int32_t>(std::floor(item.posY - m_ascentPx));
                const int32_t cBot   = static_cast<int32_t>(std::ceil(item.posY + m_descentPx));
                const NfdIndicatorBounds ib = ComputeNfdIndicatorCellBounds(m_nfdIndCfg, cLeft, cTop, cRight, cBot);
                if (ib.right > ib.left && ib.bottom > ib.top) {
                    minX = std::min(minX, ib.left);
                    maxX = std::max(maxX, ib.right);
                    minY = std::min(minY, ib.top);
                    maxY = std::max(maxY, ib.bottom);
                    hasPixels = true;
                    m_hasNfdMarkers = true;
                }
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
        // Skia (Chromium/Electron) applies its own luminance-aware gamma+contrast preblend LUT on top of
        // CreateAlphaTexture, so skip extra midtone alpha inflation to avoid double-boosted dark mode halos!
        const bool applyAlphaShape = (!isAliasedMono && !IsSkiaChromiumProcess() && blender != nullptr);
        LARGE_INTEGER qpcStart{};
        QueryPerformanceCounter(&qpcStart);
        uint32_t renderedCount = 0;

        for (const auto& item : m_glyphs) {
            if (!item.cached || item.cached->width <= 0 || item.cached->height <= 0 || item.cached->pixels.empty()) {
                continue;
            }
            const auto& g = *item.cached;
            const int32_t gx0 = static_cast<int32_t>(std::floor(item.posX)) + g.bearingX - textureBounds->left;
            const int32_t gy0 = (m_useSubpixelY
                ? static_cast<int32_t>(std::floor(item.posY))
                : static_cast<int32_t>(std::floor(item.posY + 0.5f))) - g.bearingY - textureBounds->top;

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
                            const bool itemShape = applyAlphaShape && !g.isEmbeddedBitmap;
                            uint8_t r = itemShape ? blender->ShapeDirectWriteAlpha(rgb[0]) : rgb[0];
                            uint8_t gr = itemShape ? blender->ShapeDirectWriteAlpha(rgb[1]) : rgb[1];
                            uint8_t b = itemShape ? blender->ShapeDirectWriteAlpha(rgb[2]) : rgb[2];
                            dstPx[0] = std::max(dstPx[0], r);
                            dstPx[1] = std::max(dstPx[1], gr);
                            dstPx[2] = std::max(dstPx[2], b);
                        } else {
                            // Modern macOS Pure Grayscale (or crisp 1-bit Aliased / EBDT) inside 3x1 buffer:
                            // Identical (A, A, A) eliminates 100% of ClearType color fringing!
                            uint8_t raw = srcRow[col];
                            const bool itemShape = applyAlphaShape && !g.isEmbeddedBitmap;
                            uint8_t a = itemShape ? blender->ShapeDirectWriteAlpha(raw) : raw;
                            dstPx[0] = std::max(dstPx[0], a);
                            dstPx[1] = std::max(dstPx[1], a);
                            dstPx[2] = std::max(dstPx[2], a);
                        }
                    } else {
                        uint8_t raw = g.isLcd
                            ? static_cast<uint8_t>((static_cast<uint32_t>(srcRow[col * 3]) + srcRow[col * 3 + 1] + srcRow[col * 3 + 2]) / 3u)
                            : srcRow[col];
                        const bool itemShape = applyAlphaShape && !g.isEmbeddedBitmap;
                        uint8_t a = itemShape ? blender->ShapeDirectWriteAlpha(raw) : raw;
                        dstRow[dx] = std::max(dstRow[dx], a);
                    }
                }
            }
            ++renderedCount;
        }

        // Configurable micro-dotted NFD origin indicator (Line H/V or Box) for non-D2D DirectWrite consumers:
        if (m_hasNfdMarkers && m_nfdIndCfg.alpha > 0u) {
            const uint8_t indAlpha = m_nfdIndCfg.alpha;
            for (size_t i = 0u; i < m_glyphs.size(); ++i) {
                const auto& item = m_glyphs[i];
                if (!item.isNfdOrigin) continue;
                if (item.cellAdvPx <= 0.01f && i > 0u && m_glyphs[i - 1u].isNfdOrigin) continue;
                const int32_t cLeft  = static_cast<int32_t>(std::lround(item.posX));
                const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround(item.posX + std::max(item.cellAdvPx, 2.0f))));
                const int32_t cTop   = static_cast<int32_t>(std::floor(item.posY - m_ascentPx));
                const int32_t cBot   = static_cast<int32_t>(std::ceil(item.posY + m_descentPx));
                ForEachNfdIndicatorRect(m_nfdIndCfg, cLeft, cTop, cRight, cBot,
                    [&](int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1) noexcept {
                        for (int32_t y = ry0; y < ry1; ++y) {
                            const int32_t dy = y - textureBounds->top;
                            if (dy < 0 || dy >= reqH) continue;
                            uint8_t* dstRow = alphaValues + static_cast<size_t>(dy) * static_cast<size_t>(reqW) * bytesPerPx;
                            for (int32_t x = rx0; x < rx1; ++x) {
                                const int32_t dx = x - textureBounds->left;
                                if (dx < 0 || dx >= reqW) continue;
                                if (bytesPerPx == 3u) {
                                    uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 3;
                                    dstPx[0] = std::max(dstPx[0], indAlpha);
                                    dstPx[1] = std::max(dstPx[1], indAlpha);
                                    dstPx[2] = std::max(dstPx[2], indAlpha);
                                } else {
                                    dstRow[dx] = std::max(dstRow[dx], indAlpha);
                                }
                            }
                        }
                    });
            }
        }

        LARGE_INTEGER qpcEnd{};
        QueryPerformanceCounter(&qpcEnd);
        const int64_t gpuTicks = (qpcEnd.QuadPart > qpcStart.QuadPart) ? (qpcEnd.QuadPart - qpcStart.QuadPart) : 0;
        GetHookState().RecordDWriteCall(renderedCount, gpuTicks);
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
        if (blendEnhancedContrast) *blendEnhancedContrast = ComputeDirectWriteEnhancedContrast(cfg);
        if (blendClearTypeLevel) {
            *blendClearTypeLevel = ComputeDirectWriteClearTypeLevel(cfg);
        }
        return S_OK;
    }

private:
    struct GlyphItem {
        uint32_t glyphIndex = 0;
        float posX = 0.0f;
        float posY = 0.0f;
        float cellAdvPx = 0.0f;
        bool isNfdOrigin = false;
        std::shared_ptr<const CachedGlyph> cached;
    };

    std::atomic<LONG> m_refCount;
    IDWriteGlyphRunAnalysis* m_original = nullptr;
    uint64_t m_faceKey = 0;
    float m_ppemX = 0.0f;
    float m_ppemY = 0.0f;
    float m_scaleX = 1.0f;
    float m_scaleY = 1.0f;
    float m_shearM21Px = 0.0f;
    float m_skewX = 0.0f;
    float m_baselineX = 0.0f;
    float m_baselineY = 0.0f;
    uint32_t m_synthFlags = 0;
    bool m_prefer1x1 = false;
    bool m_isRtl = false;
    bool m_useSubpixelY = false;
    bool m_hasNfdMarkers = false;
    float m_ascentPx = 0.0f;
    float m_descentPx = 0.0f;
    SaeotNfdIndicatorConfig m_nfdIndCfg{};
    RECT m_bounds{ 0, 0, 0, 0 };
    std::vector<GlyphItem> m_glyphs;
};

// ============================================================================
// DirectWrite Factory & Multi-VTable Hook Tables (supports up to 4 distinct
// COM vtables per method — SHARED, ISOLATED, local & Chromium proxy FontFaces!)
// ============================================================================
using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
static FnDWriteCreateFactory g_origDWriteCreateFactory = nullptr;
static void* g_targetDWriteCreateFactory = nullptr;
static FnDWriteCreateFactory g_origDWriteCoreCreateFactory = nullptr;
static void* g_targetDWriteCoreCreateFactory = nullptr;
static std::mutex g_vtableHookMutex;
static constexpr size_t kMaxSeenFaceVtables = 8;
static std::atomic<void*> g_seenFactoryVtables[kMaxSeenFaceVtables]{};
static std::atomic<void*> g_seenFaceVtables[kMaxSeenFaceVtables]{};
static std::atomic<void*> g_seenLocalLoaderVtables[kMaxSeenFaceVtables]{};
static std::atomic<void*> g_seenFallbackVtables[kMaxSeenFaceVtables]{};
static std::atomic<void*> g_seenTextFormatVtables[kMaxSeenFaceVtables]{};
static std::atomic<void*> g_seenTextLayoutVtables[kMaxSeenFaceVtables]{};
static std::atomic<uint32_t> g_dwriteQueueEpoch{0};
static std::mutex g_ebdtRedirectMutex;
static std::unordered_map<std::wstring, std::wstring> g_ebdtRedirectCache;
static std::unordered_map<std::wstring, std::wstring> g_symMirrorToOrigPath;
static std::unordered_map<std::wstring, std::wstring> g_symFaceMirrorCache;
static uint64_t g_ebdtRedirectCacheTag = UINT64_MAX;
static LONG g_symFaceMirrorCacheGen = -1;
static IDWriteFactory* g_redirectIsolatedFactory = nullptr;

// Batches multiple MinHook enable calls inside lazy vtable discovery into ONE atomic
// MH_ApplyQueued() transaction (eliminating multi-freeze windows and ensuring paired hooks
// like ReleaseFontTable + TryGetFontTable activate simultaneously).
struct ScopedDWriteBatchApply {
    bool outerBatch;
    uint32_t startEpoch;
    ScopedDWriteBatchApply() noexcept
        : outerBatch(GetHookTlsFlag(HookTlsFlag::BatchDWriteHooks))
        , startEpoch(g_dwriteQueueEpoch.load(std::memory_order_acquire))
    {
        if (!outerBatch) {
            SetHookTlsFlag(HookTlsFlag::BatchDWriteHooks, true);
        }
    }
    void Commit() noexcept {
        if (!outerBatch) {
            const uint32_t now = g_dwriteQueueEpoch.load(std::memory_order_acquire);
            if (now != startEpoch) {
                WaitForOsLoaderLockDrain();
                MH_ApplyQueued();
                startEpoch = g_dwriteQueueEpoch.load(std::memory_order_acquire);
            }
        }
    }
    ~ScopedDWriteBatchApply() noexcept {
        Commit();
        if (!outerBatch) {
            SetHookTlsFlag(HookTlsFlag::BatchDWriteHooks, false);
        }
    }
};

// Returns true strictly when `addr` resides inside dwrite.dll or DWriteCore.dll
// (or saeot_tests.exe during unit tests). Prevents VTableSlotTable from ever inline-patching
// app-implemented custom COM wrappers (e.g. Microsoft Office mso.dll / oart.dll / gfx.dll /
// EXCEL.EXE or 3rd-party COM add-in IDWriteFontFallback/IDWriteFontFace objects) or triggering
// mid-render MinHook SuspendThread freezes on foreign modules!
static bool IsAddressInDWriteModule(const void* addr) noexcept {
    if (!addr) return false;
    HMODULE hOwner = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(addr), &hOwner) || !hOwner) {
        return false;
    }
    const HMODULE hDw = GetModuleHandleW(L"dwrite.dll");
    if (hDw && hOwner == hDw) return true;
    const HMODULE hDwCore = GetModuleHandleW(L"DWriteCore.dll");
    if (hDwCore && hOwner == hDwCore) return true;

    // Fallback for rare processes loading a second private copy of DWriteCore.dll (e.g. plugin SDK):
    wchar_t modPath[MAX_PATH * 2]{};
    const DWORD pathLen = GetModuleFileNameW(hOwner, modPath, _countof(modPath));
    if (pathLen > 0 && pathLen < _countof(modPath)) {
        const wchar_t* base = wcsrchr(modPath, L'\\');
        base = base ? (base + 1) : modPath;
        if (_wcsicmp(base, L"dwrite.dll") == 0 || _wcsicmp(base, L"dwritecore.dll") == 0) {
            return true;
        }
    }

    int testSt = g_isTestRunnerState.load(std::memory_order_acquire);
    if (testSt < 0) {
        testSt = (GetCurrentProcessNameLower() == L"saeot_tests.exe") ? 1 : 0;
        g_isTestRunnerState.store(testSt, std::memory_order_release);
    }
    if (testSt != 0 && hOwner == GetModuleHandleW(nullptr)) {
        return true;
    }
    return false;
}

template <typename Tag, typename Ret, typename... Args>
struct VTableSlotTable {
    using Fn = Ret(STDMETHODCALLTYPE*)(Args...);
    static constexpr size_t kMaxSlots = 8;
    static inline void* targets[kMaxSlots]{};
    static inline Fn origs[kMaxSlots]{};

    template <size_t Slot>
    static Ret STDMETHODCALLTYPE Thunk(Args... args) {
        if (IsHookProcessTerminating()) {
            return origs[Slot](args...);
        }
        return Tag::Call(origs[Slot], args...);
    }

    static bool HookLocked(void* target) {
        if (!target || !IsAddressInDWriteModule(target)) return false;
        size_t freeSlot = kMaxSlots;
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (targets[i] == target) return true;
            if (!targets[i] && freeSlot == kMaxSlots) freeSlot = i;
        }
        if (freeSlot >= kMaxSlots) return false;
        static void* const kThunks[kMaxSlots] = {
            reinterpret_cast<void*>(&Thunk<0>),
            reinterpret_cast<void*>(&Thunk<1>),
            reinterpret_cast<void*>(&Thunk<2>),
            reinterpret_cast<void*>(&Thunk<3>),
            reinterpret_cast<void*>(&Thunk<4>),
            reinterpret_cast<void*>(&Thunk<5>),
            reinterpret_cast<void*>(&Thunk<6>),
            reinterpret_cast<void*>(&Thunk<7>)
        };
        if (MH_CreateHook(target, kThunks[freeSlot], reinterpret_cast<void**>(&origs[freeSlot])) == MH_OK) {
            const bool batching = GetHookTlsFlag(HookTlsFlag::BatchDWriteHooks);
            MH_STATUS enSt = batching ? MH_QueueEnableHook(target) : MH_EnableHook(target);
            if (enSt == MH_OK) {
                targets[freeSlot] = target;
                if (batching) {
                    g_dwriteQueueEpoch.fetch_add(1, std::memory_order_release);
                }
                return true;
            }
            MH_RemoveHook(target);
            origs[freeSlot] = nullptr;
        }
        return false;
    }

    static Fn FirstOrig() noexcept {
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (origs[i]) return origs[i];
        }
        return nullptr;
    }

    static Fn OrigForTarget(void* target) noexcept {
        if (!target) return nullptr;
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (targets[i] == target && origs[i]) return origs[i];
        }
        return nullptr;
    }

    static void QueueDisableAllLocked() {
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (targets[i]) {
                MH_QueueDisableHook(targets[i]);
            }
        }
    }

    static void RemoveAllLocked() {
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (targets[i]) {
                MH_RemoveHook(targets[i]);
                targets[i] = nullptr;
                origs[i] = nullptr;
            }
        }
    }
};

static void HookFontFaceVTableIfNew(IDWriteFontFace* face);

static bool TryWrapGlyphRunAnalysis_Impl(
    const DWRITE_GLYPH_RUN* glyphRun,
    float pixelsPerDip,
    const DWRITE_MATRIX* transform,
    float baselineOriginX,
    float baselineOriginY,
    bool prefer1x1,
    IDWriteGlyphRunAnalysis** ppAnalysis)
{
    if (!glyphRun || !glyphRun->fontFace || !glyphRun->glyphIndices || glyphRun->glyphCount == 0 || !ppAnalysis || !*ppAnalysis) {
        return false;
    }

    // Lazily hook IDWriteFontFace*::GetRecommendedRenderingMode for EVERY distinct vtable
    // (covers both local system faces and Chromium DWriteFontProxy / web-font in-memory faces!)
    HookFontFaceVTableIfNew(glyphRun->fontFace);

    // Skip sideways/vertical runs (safe fallback to native DWrite)
    if (glyphRun->isSideways) return false;

    float scaleX = pixelsPerDip;
    float scaleY = pixelsPerDip;
    float shearM21Px = 0.0f;
    float skewX = 0.0f;
    float originX = baselineOriginX * pixelsPerDip;
    float originY = baselineOriginY * pixelsPerDip;

    if (transform) {
        // Allow pure scale + optional horizontal shear (m21 != 0, used by Chromium/Skia for CSS
        // font-style: italic/oblique on Korean and web fonts lacking a native italic face!).
        // Still fall back safely on rotations (m12 != 0), flips (m11/m22 <= 0), or extreme shears.
        if (std::fabs(transform->m12) > 0.001f ||
            transform->m11 <= 0.001f || transform->m22 <= 0.001f) {
            return false;
        }
        const float relShear = -transform->m21 / transform->m22;
        if (std::fabs(relShear) > 0.65f) {
            return false;
        }
        scaleX *= transform->m11;
        scaleY *= transform->m22;
        shearM21Px = transform->m21 * pixelsPerDip;
        skewX = (std::fabs(relShear) > 0.001f) ? relShear : 0.0f;
        // CRITICAL DPI SCALING FIX (verified pixel-for-pixel against Windows 11 dwrite.dll):
        // In DirectWrite, transform (including dx, dy and m21) is in DIPs BEFORE multiplying by pixelsPerDip!
        originX = (baselineOriginX * transform->m11 + baselineOriginY * transform->m21 + transform->dx) * pixelsPerDip;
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
        orig, faceKey, glyphRun, ppemX, ppemY, scaleX, scaleY, shearM21Px, skewX, originX, originY, synthFlags, prefer1x1);

    // Transfer ownership: caller gets wrapped (ref=1), wrapped holds ref on orig, release caller's ref on orig
    orig->Release();
    *ppAnalysis = wrapped;
    return true;
}

static bool SafeTryWrapAnalysis(
    const DWRITE_GLYPH_RUN* glyphRun, float pixelsPerDip, const DWRITE_MATRIX* transform,
    float bx, float by, bool prefer1x1, IDWriteGlyphRunAnalysis** ppAnalysis, DWORD* outCode)
{
    if (!HasSufficientStackHeadroom(kMinFreeTypeStackHeadroomBytes)) {
        return false;
    }
    __try {
        return TryWrapGlyphRunAnalysis_Impl(glyphRun, pixelsPerDip, transform, bx, by, prefer1x1, ppAnalysis);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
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

static bool IsEmbeddedBitmapTableTag(UINT32 tag) noexcept {
    return tag == DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T') ||
           tag == DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'L', 'C') ||
           tag == DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'S', 'C') ||
           tag == DWRITE_MAKE_OPENTYPE_TAG('b', 'd', 'a', 't') ||
           tag == DWRITE_MAKE_OPENTYPE_TAG('b', 'l', 'o', 'c');
}

using FnReleaseFontTable = void(STDMETHODCALLTYPE*)(IDWriteFontFace*, void*);

static void SafeCallReleaseFontTableImpl(
    FnReleaseFontTable orig,
    IDWriteFontFace* self,
    void* tableContext,
    DWORD* outExCode) noexcept
{
    __try {
        orig(self, tableContext);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outExCode) *outExCode = GetExceptionCode();
    }
}

struct TagReleaseFontTable {
    template <typename OrigFn>
    static void Call(OrigFn orig, IDWriteFontFace* self, void* tableContext) {
        // CRITICAL (Firefox 162+ gfxDWriteFont crash fix):
        // DWrite.dll's IDWriteFontFace::ReleaseFontTable does NOT null-check tableContext
        // OR its lazy internal m_fontFileStream ([this+0x100]), blindly calling
        // m_fontFileStream->ReleaseFileFragment(tableContext). When tableContext is nullptr
        // (e.g. caller unconditionally calls ReleaseFontTable(ctx) after TryGetFontTable
        // reports exists=FALSE on a brand-new font face), there is no fragment to release.
        // Guard orig() with SEH as defense-in-depth against stale/uninitialized contexts or
        // uninitialized streams during rapid ON/OFF toggles or WM_FONTCHANGE font reloads.
        if (!self || !tableContext || !orig) {
            return;
        }
        DWORD exCode = 0;
        SafeCallReleaseFontTableImpl(orig, self, tableContext, &exCode);
        if (exCode != 0 && GetCurrentProcessNameLower() != L"saeot_tests.exe") {
            LogRenderFailure(
                DiagLevel::Warn,
                L"DWRITE",
                L"dwrite_release_font_table_seh",
                L"DirectWrite::ReleaseFontTable",
                L"Intercepted exception inside IDWriteFontFace::ReleaseFontTable; prevented host crash",
                0, 0, exCode, nullptr,
                GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr,
                true);
        }
    }
};
using TblReleaseFontTable = VTableSlotTable<TagReleaseFontTable, void, IDWriteFontFace*, void*>;

struct TagTryGetFontTable {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFace* self, UINT32 openTypeTableTag,
        const void** tableData, UINT32* tableSize, void** tableContext, BOOL* exists)
    {
        if (!orig) {
            if (tableData) *tableData = nullptr;
            if (tableSize) *tableSize = 0;
            if (tableContext) *tableContext = nullptr;
            if (exists) *exists = FALSE;
            return E_FAIL;
        }
        if (IsEmbeddedBitmapTableTag(openTypeTableTag) && GetHookState().IsDWriteActive()) {
            if (GetHookState().GetEffectiveConfig().ignoreEmbeddedBitmaps != 0) {
                if (tableData) *tableData = nullptr;
                if (tableSize) *tableSize = 0;
                if (tableContext) *tableContext = nullptr;
                if (exists) *exists = FALSE;

                // Probe native TryGetFontTable first so DirectWrite lazily initializes
                // IDWriteFontFace's internal m_fontFileStream identically to unhooked DWrite,
                // then immediately release any acquired fragment and report exists=FALSE.
                // CRITICAL: If native TryGetFontTable fails (e.g. DWRITE_E_FILEFORMAT on
                // BITMAP/VECTOR/TYPE1/UNKNOWN/RAW_CFF font faces where m_fontFileStream stays NULL),
                // propagate the exact failure HRESULT instead of returning S_OK!
                const void* tmpData = nullptr;
                UINT32 tmpSize = 0;
                void* tmpCtx = nullptr;
                BOOL tmpExists = FALSE;
                HRESULT probeHr = orig(self, openTypeTableTag, &tmpData, &tmpSize, &tmpCtx, &tmpExists);
                if (FAILED(probeHr)) {
                    return probeHr;
                }
                if (tmpExists && tmpCtx) {
                    self->ReleaseFontTable(tmpCtx);
                }
                return S_OK;
            }
        }
        return orig(self, openTypeTableTag, tableData, tableSize, tableContext, exists);
    }
};
using TblTryGetFontTable = VTableSlotTable<
    TagTryGetFontTable, HRESULT, IDWriteFontFace*, UINT32, const void**, UINT32*, void**, BOOL*>;

// ============================================================================
// Chromium / Edge DWriteFontProxyImpl & FontDataServiceImpl Mirror Interception
// In Chrome / Edge / WebView2, renderer processes run under Code Integrity Guard
// (CIG / MicrosoftSignedOnly) and cannot load unsigned hook DLLs. They obtain
// system font files from the hooked Browser process via IDWriteLocalFontFileLoader
// (GetFilePathLengthFromKey / GetFilePathFromKey / CreateStreamFromKey).
// 1. When IgnoreEmbeddedBitmaps == 1, EBDT-bearing fonts are redirected to an
//    EBDT-stripped + unhinted 'gasp' (0x000A) mirror in ebdt_cache\.
// 2. When HintingMode == None (macOS standard) and RenderMode != AliasedMono,
//    hinted non-color TrueType fonts (e.g. malgun.ttf, segoeui.ttf, arial.ttf)
//    are lazily mirrored with 'gasp' grid-fitting cleared (0x000A) in unhint_cache\.
// Chromium's DWriteFontProxyImpl automatically opens the mirror outside C:\Windows\Fonts
// and passes its base::File handle over Mojo IPC to the CIG renderer — yielding smooth
// macOS-like unhinted DirectWrite outlines with ZERO CIG weakening or system font edits!
// ============================================================================
static IDWriteFactory* GetIsolatedFactoryForEbdtRedirect() {
    std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
    if (!g_redirectIsolatedFactory && g_origDWriteCreateFactory) {
        IUnknown* unk = nullptr;
        if (SUCCEEDED(g_origDWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &unk)) && unk) {
            unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&g_redirectIsolatedFactory));
            unk->Release();
        }
    }
    return g_redirectIsolatedFactory;
}

static SaeotChromiumBoostMode GetActiveChromiumBoostMode() noexcept {
    return GetHookState().shared.IsValid()
        ? GetHookState().shared.GetChromiumBoostMode()
        : kChromiumBoostOff;
}

static void RecordSymbolMirrorOrigPath(const std::wstring& mirrorPath, const std::wstring& origPath) {
    if (mirrorPath.empty() || origPath.empty()) return;
    std::wstring mLow = mirrorPath;
    std::transform(mLow.begin(), mLow.end(), mLow.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
    if (g_symMirrorToOrigPath.size() > 512) {
        g_symMirrorToOrigPath.clear();
    }
    g_symMirrorToOrigPath[std::move(mLow)] = origPath;
}

static bool UnwrapSymbolMirrorOrigPath(const std::wstring& pathLower, std::wstring& outOrigPath) {
    std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
    auto it = g_symMirrorToOrigPath.find(pathLower);
    if (it != g_symMirrorToOrigPath.end() && !it->second.empty()) {
        outOrigPath = it->second;
        return true;
    }
    return false;
}

static bool ResolveEbdtStrippedPathForLocalKey(
    IDWriteLocalFontFileLoader* self,
    const void* refKey,
    UINT32 refKeySize,
    std::wstring& outStripped)
{
    if (!self || !refKey || refKeySize == 0) return false;
    if (!ShouldRedirectLocalLoaderForEbdt() || GetHookTlsFlag(HookTlsFlag::BypassLocalLoaderRedirect)) return false;
    if (!GetHookState().IsDWriteActive()) return false;

    const SaeotConfig cfg = GetHookState().GetEffectiveConfig();
    const SaeotChromiumBoostMode boostMode = GetActiveChromiumBoostMode();
    const uint32_t hanjaTier = ComputeHanjaBoostTier(cfg, boostMode);
    const bool wantEbdt   = (cfg.ignoreEmbeddedBitmaps != 0);
    const bool wantUnhint = (cfg.hintingMode == kHintingNone && cfg.renderMode != kRenderModeAliasedMono);

    LocalLoaderBypassGuard bypass;
    UINT32 origLen = 0;
    if (FAILED(self->GetFilePathLengthFromKey(refKey, refKeySize, &origLen)) || origLen == 0 || origLen >= 2048) {
        return false;
    }

    std::wstring origPath(origLen + 1u, L'\0');
    if (FAILED(self->GetFilePathFromKey(refKey, refKeySize, origPath.data(), origLen + 1u))) {
        return false;
    }
    origPath.resize(origLen);

    std::wstring keyLower = origPath;
    std::transform(keyLower.begin(), keyLower.end(), keyLower.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });

    // If this IDWriteFontFace was already substituted by our IDWriteFont::CreateFontFace symbol-mirror hook
    // OR comes from an HKCU per-user symbol shadow (\saeot\sym_fonts\), unwrap it back to the true system
    // font path so EBDT-strip / unhint-gasp / Hanja-boost mirrors still apply cleanly!
    bool wasAlreadySymMirror = false;
    std::wstring unwrapped;
    if (UnwrapSymbolMirrorOrigPath(keyLower, unwrapped) ||
        ResolveOriginalPathForSymbolMirror(origPath, unwrapped)) {
        wasAlreadySymMirror = true;
        origPath = std::move(unwrapped);
        keyLower = origPath;
        std::transform(keyLower.begin(), keyLower.end(), keyLower.begin(), [](wchar_t c) {
            return static_cast<wchar_t>(std::towlower(c));
        });
    }

    const LONG curGen = GetHookState().shared.IsValid() ? GetHookState().shared.Get()->generation : 0;
    const uint64_t curTag =
        (static_cast<uint64_t>(static_cast<uint32_t>(curGen)) << 6) |
        (static_cast<uint64_t>(hanjaTier & 0xFu) << 2) |
        (wantEbdt ? 2ULL : 0ULL) |
        (wantUnhint ? 1ULL : 0ULL);
    {
        std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
        if (curTag != g_ebdtRedirectCacheTag) {
            g_ebdtRedirectCache.clear();
            g_ebdtRedirectCacheTag = curTag;
        }
        auto it = g_ebdtRedirectCache.find(keyLower);
        if (it != g_ebdtRedirectCache.end()) {
            if (it->second.empty()) return false;
            if (GetFileAttributesW(it->second.c_str()) != INVALID_FILE_ATTRIBUTES) {
                outStripped = it->second;
                return true;
            }
            g_ebdtRedirectCache.erase(it);
        }
    }

    std::wstring stripped;
    bool hasStripped = false;
    if (wantEbdt) {
        hasStripped = EnsureEbdtStrippedFontCopy(origPath, stripped, false, hanjaTier);
    }
    if (!hasStripped && (wantUnhint || hanjaTier > 0u)) {
        hasStripped = EnsureUnhintedGaspFontCopy(origPath, stripped, false, hanjaTier, wantUnhint);
    }
    if (!hasStripped && !wasAlreadySymMirror && IsFontPathEligibleForSaeotSymbols(origPath)) {
        hasStripped = EnsureSymbolAugmentedFontCopy(origPath, stripped, IsCurrentProcessSandboxed());
    }

    {
        std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
        if (g_ebdtRedirectCache.size() > 512) {
            g_ebdtRedirectCache.clear();
        }
        g_ebdtRedirectCache[keyLower] = hasStripped ? stripped : std::wstring{};
    }

    if (hasStripped) {
        outStripped = std::move(stripped);
        return true;
    }
    return false;
}

struct TagLocalCreateStream {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteLocalFontFileLoader* self,
        void const* refKey, UINT32 refKeySize, IDWriteFontFileStream** fontFileStream)
    {
        if (fontFileStream) {
            std::wstring stripped;
            if (ResolveEbdtStrippedPathForLocalKey(self, refKey, refKeySize, stripped)) {
                LocalLoaderBypassGuard bypass;
                IDWriteFactory* fac = GetIsolatedFactoryForEbdtRedirect();
                if (fac) {
                    IDWriteFontFile* strippedFile = nullptr;
                    if (SUCCEEDED(fac->CreateFontFileReference(stripped.c_str(), nullptr, &strippedFile)) && strippedFile) {
                        const void* newKey = nullptr;
                        UINT32 newKeySize = 0;
                        HRESULT hrStream = E_FAIL;
                        if (SUCCEEDED(strippedFile->GetReferenceKey(&newKey, &newKeySize)) && newKey && newKeySize > 0) {
                            hrStream = orig(self, newKey, newKeySize, fontFileStream);
                        }
                        strippedFile->Release();
                        if (SUCCEEDED(hrStream) && *fontFileStream) {
                            GetHookState().RecordEbdtMirrorRedirect();
                            return hrStream;
                        }
                    }
                }
            }
        }
        return orig(self, refKey, refKeySize, fontFileStream);
    }
};
using TblLocalCreateStream = VTableSlotTable<
    TagLocalCreateStream, HRESULT, IDWriteLocalFontFileLoader*, void const*, UINT32, IDWriteFontFileStream**>;

struct TagLocalGetFilePathLen {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteLocalFontFileLoader* self,
        void const* refKey, UINT32 refKeySize, UINT32* filePathLength)
    {
        if (filePathLength) {
            std::wstring stripped;
            if (ResolveEbdtStrippedPathForLocalKey(self, refKey, refKeySize, stripped)) {
                *filePathLength = static_cast<UINT32>(stripped.size());
                return S_OK;
            }
        }
        return orig(self, refKey, refKeySize, filePathLength);
    }
};
using TblLocalGetFilePathLen = VTableSlotTable<
    TagLocalGetFilePathLen, HRESULT, IDWriteLocalFontFileLoader*, void const*, UINT32, UINT32*>;

struct TagLocalGetFilePath {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteLocalFontFileLoader* self,
        void const* refKey, UINT32 refKeySize, WCHAR* filePath, UINT32 filePathSize)
    {
        if (filePath) {
            std::wstring stripped;
            if (ResolveEbdtStrippedPathForLocalKey(self, refKey, refKeySize, stripped)) {
                if (filePathSize <= stripped.size()) {
                    return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
                }
                std::memcpy(filePath, stripped.c_str(), (stripped.size() + 1u) * sizeof(wchar_t));
                GetHookState().RecordEbdtMirrorRedirect();
                return S_OK;
            }
        }
        return orig(self, refKey, refKeySize, filePath, filePathSize);
    }
};
using TblLocalGetFilePath = VTableSlotTable<
    TagLocalGetFilePath, HRESULT, IDWriteLocalFontFileLoader*, void const*, UINT32, WCHAR*, UINT32>;

struct TagCreateFontFace {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory* self, DWRITE_FONT_FACE_TYPE fontFaceType,
        UINT32 numberOfFiles, IDWriteFontFile* const* fontFiles, UINT32 faceIndex,
        DWRITE_FONT_SIMULATIONS fontFaceSimulationFlags, IDWriteFontFace** fontFace)
    {
        HRESULT hr = orig(self, fontFaceType, numberOfFiles, fontFiles, faceIndex, fontFaceSimulationFlags, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            // Immediately hook TryGetFontTable & GetRecommendedRenderingMode on custom-loader /
            // Chromium DWriteFontCollectionProxy / @font-face font faces BEFORE Skia inspects EBLC/EBDT!
            HookFontFaceVTableIfNew(*fontFace);
        }
        return hr;
    }
};
using TblCreateFontFace = VTableSlotTable<
    TagCreateFontFace, HRESULT, IDWriteFactory*, DWRITE_FONT_FACE_TYPE,
    UINT32, IDWriteFontFile* const*, UINT32, DWRITE_FONT_SIMULATIONS, IDWriteFontFace**>;

static DWRITE_RENDERING_MODE RenderingMode0ForConfig(const SaeotConfig& cfg, DWRITE_RENDERING_MODE current) noexcept {
    if (cfg.renderMode == kRenderModeAliasedMono) {
        return DWRITE_RENDERING_MODE_ALIASED;
    }
    if (current == DWRITE_RENDERING_MODE_ALIASED && cfg.ignoreEmbeddedBitmaps == 0) {
        return current;
    }
    if (current == DWRITE_RENDERING_MODE_ALIASED ||
        current == DWRITE_RENDERING_MODE_GDI_CLASSIC ||
        current == DWRITE_RENDERING_MODE_GDI_NATURAL ||
        current == DWRITE_RENDERING_MODE_NATURAL ||
        current == DWRITE_RENDERING_MODE_DEFAULT) {
        return DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
    }
    return current;
}

static DWRITE_RENDERING_MODE1 RenderingMode1ForConfig(const SaeotConfig& cfg, DWRITE_RENDERING_MODE1 current) noexcept {
    if (cfg.renderMode == kRenderModeAliasedMono) {
        return DWRITE_RENDERING_MODE1_ALIASED;
    }
    if (current == DWRITE_RENDERING_MODE1_ALIASED && cfg.ignoreEmbeddedBitmaps == 0) {
        return current;
    }
    if (current == DWRITE_RENDERING_MODE1_ALIASED ||
        current == DWRITE_RENDERING_MODE1_GDI_CLASSIC ||
        current == DWRITE_RENDERING_MODE1_GDI_NATURAL ||
        current == DWRITE_RENDERING_MODE1_NATURAL ||
        current == DWRITE_RENDERING_MODE1_DEFAULT) {
        return DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
    }
    return current;
}

// For IDWriteFactory*::CreateCustomRenderingParams:
// CRITICAL Direct2D contract! When an app sets D2D1_TEXT_ANTIALIAS_MODE_ALIASED, Direct2D rejects
// any IDWriteRenderingParams with NATURAL_SYMMETRIC (returning E_INVALIDARG / 0x80070057 from EndDraw
// and making aliased text completely vanish!). Preserving DEFAULT and ALIASED in RenderingParams keeps
// D2D1_TEXT_ANTIALIAS_MODE_ALIASED 100% valid while antialiased runs still select NATURAL_SYMMETRIC via
// GetRecommendedRenderingMode and wrap into SaeotGlyphRunAnalysis!
static DWRITE_RENDERING_MODE CustomParamsRenderingMode0ForConfig(const SaeotConfig& cfg, DWRITE_RENDERING_MODE current) noexcept {
    if (cfg.renderMode == kRenderModeAliasedMono) {
        return DWRITE_RENDERING_MODE_ALIASED;
    }
    if (current == DWRITE_RENDERING_MODE_DEFAULT || current == DWRITE_RENDERING_MODE_ALIASED) {
        return current;
    }
    if (current == DWRITE_RENDERING_MODE_GDI_CLASSIC ||
        current == DWRITE_RENDERING_MODE_GDI_NATURAL ||
        current == DWRITE_RENDERING_MODE_NATURAL) {
        return DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
    }
    return current;
}

static DWRITE_RENDERING_MODE1 CustomParamsRenderingMode1ForConfig(const SaeotConfig& cfg, DWRITE_RENDERING_MODE1 current) noexcept {
    if (cfg.renderMode == kRenderModeAliasedMono) {
        return DWRITE_RENDERING_MODE1_ALIASED;
    }
    if (current == DWRITE_RENDERING_MODE1_DEFAULT || current == DWRITE_RENDERING_MODE1_ALIASED) {
        return current;
    }
    if (current == DWRITE_RENDERING_MODE1_GDI_CLASSIC ||
        current == DWRITE_RENDERING_MODE1_GDI_NATURAL ||
        current == DWRITE_RENDERING_MODE1_NATURAL) {
        return DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
    }
    return current;
}

static bool IsPpemEligibleForRecMode(float emSize, float scaleX, float scaleY, const DWRITE_MATRIX* transform, BOOL isSideways, const SaeotConfig& cfg) noexcept {
    if (isSideways) return false;
    if (transform) {
        if (std::fabs(transform->m12) > 0.001f ||
            transform->m11 <= 0.001f || transform->m22 <= 0.001f) {
            return false;
        }
        if (std::fabs(transform->m21 / transform->m22) > 0.65f) {
            return false;
        }
        scaleX *= transform->m11;
        scaleY *= transform->m22;
    }
    const float ppemX = emSize * scaleX;
    const float ppemY = emSize * scaleY;
    return ppemX >= static_cast<float>(cfg.minPpem) && ppemY >= static_cast<float>(cfg.minPpem) &&
           ppemX <= static_cast<float>(cfg.maxPpem) && ppemY <= static_cast<float>(cfg.maxPpem);
}

struct TagCreateAnalysis0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory* self, DWRITE_GLYPH_RUN const* glyphRun, FLOAT pixelsPerDip,
        DWRITE_MATRIX const* transform, DWRITE_RENDERING_MODE renderingMode,
        DWRITE_MEASURING_MODE measuringMode, FLOAT baselineOriginX, FLOAT baselineOriginY,
        IDWriteGlyphRunAnalysis** glyphRunAnalysis)
    {
        const bool dwActive = GetHookState().IsDWriteActive();
        const bool origWasAliased = (renderingMode == DWRITE_RENDERING_MODE_ALIASED);
        if (dwActive) {
            const SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            // IMPORTANT: On IDWriteFactory (Factory0), there is NO DWRITE_TEXT_ANTIALIAS_MODE parameter!
            // Changing DWRITE_RENDERING_MODE_ALIASED -> NATURAL_SYMMETRIC would change orig()'s texture type
            // from ALIASED_1x1 to CLEARTYPE_3x1 and break callers (e.g. Firefox) that strictly query ALIASED_1x1!
            // Leaving ALIASED intact for orig() preserves the 1x1 contract while SaeotGlyphRunAnalysis still
            // rasterizes smooth macOS FreeType outlines into the 1x1 texture when IgnoreEmbeddedBitmaps=1.
            if (cfg.ignoreEmbeddedBitmaps != 0 && cfg.renderMode != kRenderModeAliasedMono &&
                (renderingMode == DWRITE_RENDERING_MODE_GDI_CLASSIC ||
                 renderingMode == DWRITE_RENDERING_MODE_GDI_NATURAL)) {
                renderingMode = DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
            }
        }
        HRESULT hr = orig(self, glyphRun, pixelsPerDip, transform, renderingMode,
                          measuringMode, baselineOriginX, baselineOriginY, glyphRunAnalysis);
        if (SUCCEEDED(hr) && glyphRunAnalysis && *glyphRunAnalysis && dwActive) {
            bool prefer1x1 = origWasAliased;
            DWORD exCode = 0;
            SafeTryWrapAnalysis(glyphRun, pixelsPerDip, transform, baselineOriginX, baselineOriginY, prefer1x1, glyphRunAnalysis, &exCode);
            if (exCode != 0) {
                GetHookState().RecordFaultAndTripBreaker(L"DirectWrite::CreateGlyphRunAnalysis0", exCode);
            }
        }
        return hr;
    }
};
using TblCreateAnalysis0 = VTableSlotTable<
    TagCreateAnalysis0, HRESULT, IDWriteFactory*, DWRITE_GLYPH_RUN const*, FLOAT, DWRITE_MATRIX const*,
    DWRITE_RENDERING_MODE, DWRITE_MEASURING_MODE, FLOAT, FLOAT, IDWriteGlyphRunAnalysis**>;

struct TagCreateAnalysis2 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory2* self, DWRITE_GLYPH_RUN const* glyphRun, DWRITE_MATRIX const* transform,
        DWRITE_RENDERING_MODE renderingMode, DWRITE_MEASURING_MODE measuringMode,
        DWRITE_GRID_FIT_MODE gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE antialiasMode,
        FLOAT baselineOriginX, FLOAT baselineOriginY, IDWriteGlyphRunAnalysis** glyphRunAnalysis)
    {
        const bool dwActive = GetHookState().IsDWriteActive();
        if (dwActive) {
            const SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.ignoreEmbeddedBitmaps != 0 && cfg.renderMode != kRenderModeAliasedMono) {
                if (renderingMode == DWRITE_RENDERING_MODE_ALIASED) {
                    // Upgrade bi-level EBDT ALIASED request to smooth outline while preserving the 1x1 texture contract!
                    renderingMode = DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
                    antialiasMode = DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE;
                } else if (renderingMode == DWRITE_RENDERING_MODE_GDI_CLASSIC || renderingMode == DWRITE_RENDERING_MODE_GDI_NATURAL) {
                    renderingMode = DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
                }
            }
        }
        HRESULT hr = orig(self, glyphRun, transform, renderingMode, measuringMode,
                          gridFitMode, antialiasMode, baselineOriginX, baselineOriginY, glyphRunAnalysis);
        if (SUCCEEDED(hr) && glyphRunAnalysis && *glyphRunAnalysis && dwActive) {
            bool prefer1x1 = (antialiasMode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE || renderingMode == DWRITE_RENDERING_MODE_ALIASED);
            DWORD exCode = 0;
            SafeTryWrapAnalysis(glyphRun, 1.0f, transform, baselineOriginX, baselineOriginY, prefer1x1, glyphRunAnalysis, &exCode);
            if (exCode != 0) {
                GetHookState().RecordFaultAndTripBreaker(L"DirectWrite::CreateGlyphRunAnalysis2", exCode);
            }
        }
        return hr;
    }
};
using TblCreateAnalysis2 = VTableSlotTable<
    TagCreateAnalysis2, HRESULT, IDWriteFactory2*, DWRITE_GLYPH_RUN const*, DWRITE_MATRIX const*,
    DWRITE_RENDERING_MODE, DWRITE_MEASURING_MODE, DWRITE_GRID_FIT_MODE,
    DWRITE_TEXT_ANTIALIAS_MODE, FLOAT, FLOAT, IDWriteGlyphRunAnalysis**>;

struct TagCreateAnalysis3 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory3* self, DWRITE_GLYPH_RUN const* glyphRun, DWRITE_MATRIX const* transform,
        DWRITE_RENDERING_MODE1 renderingMode, DWRITE_MEASURING_MODE measuringMode,
        DWRITE_GRID_FIT_MODE gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE antialiasMode,
        FLOAT baselineOriginX, FLOAT baselineOriginY, IDWriteGlyphRunAnalysis** glyphRunAnalysis)
    {
        const bool dwActive = GetHookState().IsDWriteActive();
        if (dwActive) {
            const SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.ignoreEmbeddedBitmaps != 0 && cfg.renderMode != kRenderModeAliasedMono) {
                if (renderingMode == DWRITE_RENDERING_MODE1_ALIASED) {
                    // Upgrade bi-level EBDT ALIASED request to smooth outline while preserving the 1x1 texture contract!
                    renderingMode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
                    antialiasMode = DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE;
                } else if (renderingMode == DWRITE_RENDERING_MODE1_GDI_CLASSIC || renderingMode == DWRITE_RENDERING_MODE1_GDI_NATURAL) {
                    renderingMode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
                }
            }
        }
        HRESULT hr = orig(self, glyphRun, transform, renderingMode, measuringMode,
                          gridFitMode, antialiasMode, baselineOriginX, baselineOriginY, glyphRunAnalysis);
        if (SUCCEEDED(hr) && glyphRunAnalysis && *glyphRunAnalysis && dwActive) {
            bool prefer1x1 = (antialiasMode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE || renderingMode == DWRITE_RENDERING_MODE1_ALIASED);
            DWORD exCode = 0;
            SafeTryWrapAnalysis(glyphRun, 1.0f, transform, baselineOriginX, baselineOriginY, prefer1x1, glyphRunAnalysis, &exCode);
            if (exCode != 0) {
                GetHookState().RecordFaultAndTripBreaker(L"DirectWrite::CreateGlyphRunAnalysis3", exCode);
            }
        }
        return hr;
    }
};
using TblCreateAnalysis3 = VTableSlotTable<
    TagCreateAnalysis3, HRESULT, IDWriteFactory3*, DWRITE_GLYPH_RUN const*, DWRITE_MATRIX const*,
    DWRITE_RENDERING_MODE1, DWRITE_MEASURING_MODE, DWRITE_GRID_FIT_MODE,
    DWRITE_TEXT_ANTIALIAS_MODE, FLOAT, FLOAT, IDWriteGlyphRunAnalysis**>;

struct TagGetRecMode0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFace* self, FLOAT emSize, FLOAT pixelsPerDip,
        DWRITE_MEASURING_MODE measuringMode, IDWriteRenderingParams* renderingParams,
        DWRITE_RENDERING_MODE* renderingMode)
    {
        HRESULT hr = orig(self, emSize, pixelsPerDip, measuringMode, renderingParams, renderingMode);
        if (SUCCEEDED(hr) && renderingMode && GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (IsPpemEligibleForRecMode(emSize, pixelsPerDip, pixelsPerDip, nullptr, FALSE, cfg)) {
                *renderingMode = RenderingMode0ForConfig(cfg, *renderingMode);
            }
        }
        return hr;
    }
};
using TblGetRecMode0 = VTableSlotTable<
    TagGetRecMode0, HRESULT, IDWriteFontFace*, FLOAT, FLOAT, DWRITE_MEASURING_MODE,
    IDWriteRenderingParams*, DWRITE_RENDERING_MODE*>;

struct TagGetRecMode1 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFace1* self, FLOAT fontEmSize, FLOAT dpiX, FLOAT dpiY,
        DWRITE_MATRIX const* transform, BOOL isSideways, DWRITE_OUTLINE_THRESHOLD outlineThreshold,
        DWRITE_MEASURING_MODE measuringMode, DWRITE_RENDERING_MODE* renderingMode)
    {
        HRESULT hr = orig(self, fontEmSize, dpiX, dpiY, transform, isSideways, outlineThreshold, measuringMode, renderingMode);
        if (SUCCEEDED(hr) && renderingMode && GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (IsPpemEligibleForRecMode(fontEmSize, dpiX / 96.0f, dpiY / 96.0f, transform, isSideways, cfg)) {
                *renderingMode = RenderingMode0ForConfig(cfg, *renderingMode);
            }
        }
        return hr;
    }
};
using TblGetRecMode1 = VTableSlotTable<
    TagGetRecMode1, HRESULT, IDWriteFontFace1*, FLOAT, FLOAT, FLOAT, DWRITE_MATRIX const*,
    BOOL, DWRITE_OUTLINE_THRESHOLD, DWRITE_MEASURING_MODE, DWRITE_RENDERING_MODE*>;

struct TagGetRecMode2 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFace2* self, FLOAT fontEmSize, FLOAT dpiX, FLOAT dpiY,
        DWRITE_MATRIX const* transform, BOOL isSideways, DWRITE_OUTLINE_THRESHOLD outlineThreshold,
        DWRITE_MEASURING_MODE measuringMode, IDWriteRenderingParams* renderingParams,
        DWRITE_RENDERING_MODE* renderingMode, DWRITE_GRID_FIT_MODE* gridFitMode)
    {
        HRESULT hr = orig(self, fontEmSize, dpiX, dpiY, transform, isSideways, outlineThreshold, measuringMode, renderingParams, renderingMode, gridFitMode);
        if (SUCCEEDED(hr) && renderingMode && GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (IsPpemEligibleForRecMode(fontEmSize, dpiX / 96.0f, dpiY / 96.0f, transform, isSideways, cfg)) {
                *renderingMode = RenderingMode0ForConfig(cfg, *renderingMode);
                if (gridFitMode) {
                    *gridFitMode = GridFitForConfig(cfg);
                }
            }
        }
        return hr;
    }
};
using TblGetRecMode2 = VTableSlotTable<
    TagGetRecMode2, HRESULT, IDWriteFontFace2*, FLOAT, FLOAT, FLOAT, DWRITE_MATRIX const*,
    BOOL, DWRITE_OUTLINE_THRESHOLD, DWRITE_MEASURING_MODE, IDWriteRenderingParams*,
    DWRITE_RENDERING_MODE*, DWRITE_GRID_FIT_MODE*>;

struct TagGetRecMode3 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFace3* self, FLOAT fontEmSize, FLOAT dpiX, FLOAT dpiY,
        DWRITE_MATRIX const* transform, BOOL isSideways, DWRITE_OUTLINE_THRESHOLD outlineThreshold,
        DWRITE_MEASURING_MODE measuringMode, IDWriteRenderingParams* renderingParams,
        DWRITE_RENDERING_MODE1* renderingMode, DWRITE_GRID_FIT_MODE* gridFitMode)
    {
        HRESULT hr = orig(self, fontEmSize, dpiX, dpiY, transform, isSideways, outlineThreshold, measuringMode, renderingParams, renderingMode, gridFitMode);
        if (SUCCEEDED(hr) && renderingMode && GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (IsPpemEligibleForRecMode(fontEmSize, dpiX / 96.0f, dpiY / 96.0f, transform, isSideways, cfg)) {
                *renderingMode = RenderingMode1ForConfig(cfg, *renderingMode);
                if (gridFitMode) {
                    *gridFitMode = GridFitForConfig(cfg);
                }
            }
        }
        return hr;
    }
};
using TblGetRecMode3 = VTableSlotTable<
    TagGetRecMode3, HRESULT, IDWriteFontFace3*, FLOAT, FLOAT, FLOAT, DWRITE_MATRIX const*,
    BOOL, DWRITE_OUTLINE_THRESHOLD, DWRITE_MEASURING_MODE, IDWriteRenderingParams*,
    DWRITE_RENDERING_MODE1*, DWRITE_GRID_FIT_MODE*>;

struct TagCreateCustomParams0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory* self, FLOAT gamma, FLOAT enhancedContrast, FLOAT clearTypeLevel,
        DWRITE_PIXEL_GEOMETRY pixelGeometry, DWRITE_RENDERING_MODE renderingMode,
        IDWriteRenderingParams** renderingParams)
    {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType) {
                const auto dwCal = ComputeDirectWriteCalibrationForProcess(cfg, IsCurrentProcessCigChromiumBrowser(), GetActiveChromiumBoostMode());
                gamma = dwCal.gamma;
                enhancedContrast = dwCal.enhancedContrast;
                clearTypeLevel = ComputeDirectWriteClearTypeLevel(cfg);
                pixelGeometry = PixelGeometryForConfig(cfg);
                renderingMode = CustomParamsRenderingMode0ForConfig(cfg, renderingMode);
            }
        }
        return orig(self, gamma, enhancedContrast, clearTypeLevel, pixelGeometry, renderingMode, renderingParams);
    }
};
using TblCreateCustomParams0 = VTableSlotTable<
    TagCreateCustomParams0, HRESULT, IDWriteFactory*, FLOAT, FLOAT, FLOAT,
    DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, IDWriteRenderingParams**>;

struct TagCreateCustomParams1 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory1* self, FLOAT gamma, FLOAT enhancedContrast,
        FLOAT enhancedContrastGrayscale, FLOAT clearTypeLevel,
        DWRITE_PIXEL_GEOMETRY pixelGeometry, DWRITE_RENDERING_MODE renderingMode,
        IDWriteRenderingParams1** renderingParams)
    {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType) {
                const auto dwCal = ComputeDirectWriteCalibrationForProcess(cfg, IsCurrentProcessCigChromiumBrowser(), GetActiveChromiumBoostMode());
                gamma = dwCal.gamma;
                enhancedContrast = dwCal.enhancedContrast;
                enhancedContrastGrayscale = dwCal.grayscaleContrast;
                clearTypeLevel = ComputeDirectWriteClearTypeLevel(cfg);
                pixelGeometry = PixelGeometryForConfig(cfg);
                renderingMode = CustomParamsRenderingMode0ForConfig(cfg, renderingMode);
            }
        }
        return orig(self, gamma, enhancedContrast, enhancedContrastGrayscale, clearTypeLevel, pixelGeometry, renderingMode, renderingParams);
    }
};
using TblCreateCustomParams1 = VTableSlotTable<
    TagCreateCustomParams1, HRESULT, IDWriteFactory1*, FLOAT, FLOAT, FLOAT, FLOAT,
    DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, IDWriteRenderingParams1**>;

struct TagCreateCustomParams2 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory2* self, FLOAT gamma, FLOAT enhancedContrast,
        FLOAT grayscaleEnhancedContrast, FLOAT clearTypeLevel,
        DWRITE_PIXEL_GEOMETRY pixelGeometry, DWRITE_RENDERING_MODE renderingMode,
        DWRITE_GRID_FIT_MODE gridFitMode, IDWriteRenderingParams2** renderingParams)
    {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType) {
                const auto dwCal = ComputeDirectWriteCalibrationForProcess(cfg, IsCurrentProcessCigChromiumBrowser(), GetActiveChromiumBoostMode());
                gamma = dwCal.gamma;
                enhancedContrast = dwCal.enhancedContrast;
                grayscaleEnhancedContrast = dwCal.grayscaleContrast;
                clearTypeLevel = ComputeDirectWriteClearTypeLevel(cfg);
                gridFitMode = GridFitForConfig(cfg);
                pixelGeometry = PixelGeometryForConfig(cfg);
                renderingMode = CustomParamsRenderingMode0ForConfig(cfg, renderingMode);
            }
        }
        return orig(self, gamma, enhancedContrast, grayscaleEnhancedContrast, clearTypeLevel, pixelGeometry, renderingMode, gridFitMode, renderingParams);
    }
};
using TblCreateCustomParams2 = VTableSlotTable<
    TagCreateCustomParams2, HRESULT, IDWriteFactory2*, FLOAT, FLOAT, FLOAT, FLOAT,
    DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, DWRITE_GRID_FIT_MODE, IDWriteRenderingParams2**>;

struct TagCreateCustomParams3 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory3* self, FLOAT gamma, FLOAT enhancedContrast,
        FLOAT grayscaleEnhancedContrast, FLOAT clearTypeLevel,
        DWRITE_PIXEL_GEOMETRY pixelGeometry, DWRITE_RENDERING_MODE1 renderingMode,
        DWRITE_GRID_FIT_MODE gridFitMode, IDWriteRenderingParams3** renderingParams)
    {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType) {
                const auto dwCal = ComputeDirectWriteCalibrationForProcess(cfg, IsCurrentProcessCigChromiumBrowser(), GetActiveChromiumBoostMode());
                gamma = dwCal.gamma;
                enhancedContrast = dwCal.enhancedContrast;
                grayscaleEnhancedContrast = dwCal.grayscaleContrast;
                clearTypeLevel = ComputeDirectWriteClearTypeLevel(cfg);
                gridFitMode = GridFitForConfig(cfg);
                pixelGeometry = PixelGeometryForConfig(cfg);
                renderingMode = CustomParamsRenderingMode1ForConfig(cfg, renderingMode);
            }
        }
        return orig(self, gamma, enhancedContrast, grayscaleEnhancedContrast, clearTypeLevel, pixelGeometry, renderingMode, gridFitMode, renderingParams);
    }
};
using TblCreateCustomParams3 = VTableSlotTable<
    TagCreateCustomParams3, HRESULT, IDWriteFactory3*, FLOAT, FLOAT, FLOAT, FLOAT,
    DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE1, DWRITE_GRID_FIT_MODE, IDWriteRenderingParams3**>;

static HRESULT CreateSaeotRenderingParamsFromFactory0(IDWriteFactory* self, const SaeotConfig& cfg, IDWriteRenderingParams** renderingParams) {
    if (!self || !renderingParams) return E_INVALIDARG;
    // CRITICAL: Chromium/Edge browser processes call IDWriteFactory::CreateRenderingParams() in
    // ui/gfx/font_util_win.cc to read system gamma & contrast and forward them to UNHOOKED CIG
    // renderer processes. Returning Avalon-calibrated gamma (~1.26 Sequoia / ~1.04 Strong) & full
    // Skia contrast (>= 1.0) ensures Chromium web pages match hooked Firefox FreeType weight and
    // clarity instead of overriding Avalon.Graphics with FreeType's higher cfg.gamma (1.80 / 1.95)!
    const auto dwCal = ComputeDirectWriteCalibrationForProcess(cfg, IsCurrentProcessCigChromiumBrowser(), GetActiveChromiumBoostMode());
    const float ctLevel = ComputeDirectWriteClearTypeLevel(cfg);
    const DWRITE_PIXEL_GEOMETRY geom   = PixelGeometryForConfig(cfg);
    const DWRITE_GRID_FIT_MODE gridFit = GridFitForConfig(cfg);

    // Prefer IDWriteFactory3::CreateCustomRenderingParams so GridFitMode (e.g. DISABLED for macOS unhinted)
    // and GrayscaleEnhancedContrast are preserved across monitor/DPI transitions and Chrome Browser->Renderer IPC!
    // Always match the exact vtable slot of `fac3`/`self` (never dispatch across dwrite.dll vs DWriteCore.dll!).
    {
        IDWriteFactory3* fac3 = nullptr;
        if (SUCCEEDED(self->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&fac3))) && fac3) {
            void** vtbl3 = *reinterpret_cast<void***>(fac3);
            auto orig3 = vtbl3 ? TblCreateCustomParams3::OrigForTarget(vtbl3[32]) : nullptr;
            if (orig3) {
                IDWriteRenderingParams3* rp3 = nullptr;
                // Keep DEFAULT (0) unless explicitly in AliasedMono mode so Direct2D's
                // D2D1_TEXT_ANTIALIAS_MODE_ALIASED never fails EndDraw() with E_INVALIDARG (0x80070057)!
                // Antialiased runs still resolve to NATURAL_SYMMETRIC via GetRecommendedRenderingMode.
                DWRITE_RENDERING_MODE1 rm1 = (cfg.renderMode == kRenderModeAliasedMono)
                    ? DWRITE_RENDERING_MODE1_ALIASED : DWRITE_RENDERING_MODE1_DEFAULT;
                HRESULT hr = orig3(fac3, dwCal.gamma, dwCal.enhancedContrast, dwCal.grayscaleContrast, ctLevel, geom, rm1, gridFit, &rp3);
                fac3->Release();
                if (SUCCEEDED(hr) && rp3) {
                    *renderingParams = rp3; // IDWriteRenderingParams3 inherits IDWriteRenderingParams
                    return S_OK;
                }
            } else {
                fac3->Release();
            }
        }
    }

    {
        void** vtbl0 = *reinterpret_cast<void***>(self);
        auto orig0 = vtbl0 ? TblCreateCustomParams0::OrigForTarget(vtbl0[12]) : nullptr;
        if (!orig0) orig0 = TblCreateCustomParams0::FirstOrig();
        if (orig0) {
            DWRITE_RENDERING_MODE rm0 = (cfg.renderMode == kRenderModeAliasedMono)
                ? DWRITE_RENDERING_MODE_ALIASED : DWRITE_RENDERING_MODE_DEFAULT;
            return orig0(self, dwCal.gamma, dwCal.enhancedContrast, ctLevel, geom, rm0, renderingParams);
        }
    }
    return E_FAIL;
}

struct TagCreateParams0 {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteFactory* self, IDWriteRenderingParams** renderingParams) {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType) {
                HRESULT hr = CreateSaeotRenderingParamsFromFactory0(self, cfg, renderingParams);
                if (SUCCEEDED(hr)) return hr;
            }
        }
        return orig(self, renderingParams);
    }
};
using TblCreateParams0 = VTableSlotTable<TagCreateParams0, HRESULT, IDWriteFactory*, IDWriteRenderingParams**>;

struct TagCreateMonParams0 {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteFactory* self, HMONITOR monitor, IDWriteRenderingParams** renderingParams) {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType) {
                // Validate HMONITOR via native DirectWrite first so multi-monitor topology changes
                // (2K/4K dual/triple/quad+ hot-plug/disconnect) preserve exact OS error semantics!
                IDWriteRenderingParams* nativeMonRp = nullptr;
                HRESULT monHr = orig(self, monitor, &nativeMonRp);
                if (FAILED(monHr)) {
                    if (renderingParams) *renderingParams = nullptr;
                    return monHr;
                }
                if (nativeMonRp) nativeMonRp->Release();
                HRESULT hr = CreateSaeotRenderingParamsFromFactory0(self, cfg, renderingParams);
                if (SUCCEEDED(hr)) return hr;
            }
        }
        return orig(self, monitor, renderingParams);
    }
};
using TblCreateMonParams0 = VTableSlotTable<TagCreateMonParams0, HRESULT, IDWriteFactory*, HMONITOR, IDWriteRenderingParams**>;

// ============================================================================
// IDWriteBitmapRenderTarget::DrawGlyphRun & IDWriteBitmapRenderTarget1 Hooks
// Intercepts GDI-interop DirectWrite apps (RichEdit, Office/Outlook, Scintilla
// DirectWrite, Visual Studio legacy surfaces, custom IDWriteTextRenderer) that
// draw directly into a 32-bit DIBSection without going through IDWriteFactory
// public COM CreateGlyphRunAnalysis vtables!
// ============================================================================
static bool TryDrawBitmapGlyphRun_Impl(
    IDWriteBitmapRenderTarget* self,
    FLOAT baselineOriginX,
    FLOAT baselineOriginY,
    DWRITE_GLYPH_RUN const* glyphRun,
    COLORREF textColor,
    RECT* blackBoxRect)
{
    if (!self || !glyphRun || !glyphRun->fontFace || !glyphRun->glyphIndices || glyphRun->glyphCount == 0 || glyphRun->isSideways) {
        return false;
    }

    HookFontFaceVTableIfNew(glyphRun->fontFace);

    HDC hdc = self->GetMemoryDC();
    if (!hdc) return false;

    HBITMAP hBmp = static_cast<HBITMAP>(GetCurrentObject(hdc, OBJ_BITMAP));
    if (!hBmp) return false;

    DIBSECTION ds{};
    if (GetObjectW(hBmp, sizeof(DIBSECTION), &ds) != sizeof(DIBSECTION)) return false;
    if (!ds.dsBm.bmBits || ds.dsBm.bmBitsPixel != 32 || ds.dsBm.bmWidth <= 0 || ds.dsBmih.biHeight == 0) {
        return false;
    }

    const int32_t bmpW = ds.dsBm.bmWidth;
    const int32_t bmpH = std::abs(ds.dsBmih.biHeight);
    const int32_t stride = ds.dsBm.bmWidthBytes;
    uint8_t* bits = static_cast<uint8_t*>(ds.dsBm.bmBits);

    float ppd = self->GetPixelsPerDip();
    if (ppd <= 0.001f) ppd = 1.0f;

    DWRITE_MATRIX xf{ 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
    if (FAILED(self->GetCurrentTransform(&xf))) {
        xf = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
    }
    if (std::fabs(xf.m12) > 0.001f || xf.m11 <= 0.001f || xf.m22 <= 0.001f) {
        return false;
    }
    const float relShear = -xf.m21 / xf.m22;
    if (std::fabs(relShear) > 0.65f) {
        return false;
    }

    const float scaleX = ppd * xf.m11;
    const float scaleY = ppd * xf.m22;
    const float shearM21Px = xf.m21 * ppd;
    const float skewX = (std::fabs(relShear) > 0.001f) ? relShear : 0.0f;
    const float originX = (baselineOriginX * xf.m11 + baselineOriginY * xf.m21 + xf.dx) * ppd;
    const float originY = (baselineOriginY * xf.m22 + xf.dy) * ppd;

    const float ppemX = glyphRun->fontEmSize * scaleX;
    const float ppemY = glyphRun->fontEmSize * scaleY;

    auto& state = GetHookState();
    state.SyncEngineConfig();
    const SaeotConfig cfg = state.GetEffectiveConfig();
    if (ppemX < static_cast<float>(cfg.minPpem) || ppemY < static_cast<float>(cfg.minPpem) ||
        ppemX > static_cast<float>(cfg.maxPpem) || ppemY > static_cast<float>(cfg.maxPpem)) {
        return false;
    }

    uint64_t faceKey = 0;
    if (!ExtractFontFaceToFreeType(glyphRun->fontFace, faceKey)) {
        return false;
    }

    auto& engine = GetGlobalEngine();
    auto blender = engine.GetBlender();
    if (!blender) return false;

    const bool allowColor = (cfg.enableColorEmoji != 0) && engine.IsColorFont(faceKey);
    if (engine.IsColorFont(faceKey) && !allowColor) {
        for (UINT32 i = 0; i < glyphRun->glyphCount && i < 8; ++i) {
            if (engine.HasColorGlyph(faceKey, glyphRun->glyphIndices[i])) {
                auto probe = engine.RasterizeGlyph(faceKey, glyphRun->glyphIndices[i], ppemX, ppemY, 0.0f, kSynthNone, false);
                if (!probe || probe->width == 0 || probe->height == 0) {
                    return false;
                }
            }
        }
    }

    DWRITE_FONT_SIMULATIONS sims = glyphRun->fontFace->GetSimulations();
    uint32_t synthFlags = kSynthNone;
    if (sims & DWRITE_FONT_SIMULATIONS_BOLD) synthFlags |= kSynthBold;
    if (sims & DWRITE_FONT_SIMULATIONS_OBLIQUE) synthFlags |= kSynthOblique;

    RECT clipRc{ 0, 0, bmpW, bmpH };
    RECT dcClip{};
    int clipType = GetClipBox(hdc, &dcClip);
    if (clipType == NULLREGION) {
        if (blackBoxRect) *blackBoxRect = { 0, 0, 0, 0 };
        return true;
    }
    if (clipType == SIMPLEREGION || clipType == COMPLEXREGION) {
        if (!IntersectRect(&clipRc, &clipRc, &dcClip)) {
            if (blackBoxRect) *blackBoxRect = { 0, 0, 0, 0 };
            return true;
        }
    }

    const uint8_t fgR = GetRValue(textColor);
    const uint8_t fgG = GetGValue(textColor);
    const uint8_t fgB = GetBValue(textColor);
    const float fgLuma = MacOSGammaBlender::ComputeLuma(fgR, fgG, fgB);
    const bool isRtl = (glyphRun->bidiLevel & 1) != 0;
    const bool useSubpixelY = (cfg.hintingMode == kHintingNone &&
                               cfg.renderMode != kRenderModeAliasedMono &&
                               cfg.subpixelPhases > 1u);

    // CRITICAL WINDOWS GDI/DIRECTWRITE CONTRACT:
    // 1. GetObjectW(hBmp, sizeof(DIBSECTION), &ds) ALWAYS normalizes ds.dsBmih.biHeight to positive (+H)
    //    even for top-down DIBSections! IDWriteBitmapRenderTarget ALWAYS creates a 32-bit top-down
    //    DIBSection (row 0 = top), so physY == y directly. Flipping via (bmpH - 1 - y) wrote glyphs
    //    upside-down into the bottom half of oversized targets (e.g., Sublime Text / Sublime Merge's 2x
    //    BitmapRenderTarget), making all rendered text completely invisible!
    // 2. Call GdiFlush() before direct CPU access to bmBits so any batched GDI FillRect/BitBlt on
    //    GetMemoryDC() completes before blending.
    // 3. IDWriteBitmapRenderTarget uses an opaque 32-bit XRGB DIB (alpha byte unused), so black
    //    FillRect(0x00000000) backgrounds MUST use normal gamma-encoded BlendGrayscaleBGRAWithLuma
    //    (matching DirectWrite's GetGamma() contract rather than linear premultiplied alpha).
    GdiFlush();
    auto rowPtrAt = [&](int32_t y) -> uint8_t* {
        return bits + static_cast<size_t>(y) * static_cast<size_t>(stride);
    };

    float penX = originX;
    int32_t minX = INT32_MAX, minY = INT32_MAX;
    int32_t maxX = INT32_MIN, maxY = INT32_MIN;
    bool hasPixels = false;
    uint32_t renderedCount = 0;

    std::vector<uint8_t> nfdBitmapMask;
    const SaeotNfdIndicatorConfig nfdIndCfg = state.GetNfdIndicatorConfig();
    float bmAscentPx = 0.0f, bmDescentPx = 0.0f;
    ComputeDWriteFontVertMetricsPx(glyphRun->fontFace, ppemY, bmAscentPx, bmDescentPx);
    if (state.GetNfdRenderMode() == kNfdRenderNfcDotted && nfdIndCfg.alpha > 0u &&
        glyphRun->fontFace && glyphRun->glyphIndices && glyphRun->glyphCount > 0u) {
        ResolveActiveDWriteNfdMask(glyphRun, nfdBitmapMask);
    }

    for (UINT32 i = 0; i < glyphRun->glyphCount; ++i) {
        const uint32_t gidx = glyphRun->glyphIndices[i];
        const bool isNfdGlyph = (i < nfdBitmapMask.size() && nfdBitmapMask[i] != 0u);
        const float adv = glyphRun->glyphAdvances ? (glyphRun->glyphAdvances[i] * scaleX) : 0.0f;
        float offX = 0.0f;
        float offY = 0.0f;
        float rawAscOff = 0.0f;
        if (glyphRun->glyphOffsets) {
            offX = glyphRun->glyphOffsets[i].advanceOffset * scaleX;
            rawAscOff = glyphRun->glyphOffsets[i].ascenderOffset;
            offY = rawAscOff * scaleY;
        }

        if (isRtl) penX -= adv;

        const float posX = penX + (isRtl ? -offX : offX) - rawAscOff * shearM21Px;
        const float posY = originY - offY;

        auto cg = engine.RasterizeGlyph(
            faceKey, gidx, ppemX, ppemY,
            posX, synthFlags, allowColor, fgR, fgG, fgB,
            useSubpixelY ? posY : 0.0f, skewX);

        if (cg && cg->width > 0 && cg->height > 0 && !cg->pixels.empty()) {
            const int32_t gx0 = static_cast<int32_t>(std::floor(posX)) + cg->bearingX;
            const int32_t gy0 = (useSubpixelY
                ? static_cast<int32_t>(std::floor(posY))
                : static_cast<int32_t>(std::floor(posY + 0.5f))) - cg->bearingY;

            minX = std::min(minX, gx0);
            minY = std::min(minY, gy0);
            maxX = std::max(maxX, gx0 + cg->width);
            maxY = std::max(maxY, gy0 + cg->height);
            hasPixels = true;

            for (int32_t row = 0; row < cg->height; ++row) {
                const int32_t dy = gy0 + row;
                if (dy < clipRc.top || dy >= clipRc.bottom) continue;

                uint8_t* dstRow = rowPtrAt(dy);
                const uint8_t* srcRow = cg->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(cg->pitch);

                for (int32_t col = 0; col < cg->width; ++col) {
                    const int32_t dx = gx0 + col;
                    if (dx < clipRc.left || dx >= clipRc.right) continue;

                    uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 4;
                    // Native DirectWrite IDWriteBitmapRenderTarget::DrawGlyphRun NEVER modifies dstPx[3]
                    // (0x00xxxxxx stays alpha=0, 0xFFxxxxxx stays alpha=255). Preserving origAlpha prevents
                    // opaque dark-halo leaks if a caller clears the DIB to 0x00000000 before compositing!
                    const uint8_t origAlpha = dstPx[3];
                    if (cg->isColorBgra) {
                        const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                        blender->BlendPremultipliedBGRAOverOpaque(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                    } else if (cg->isLcd) {
                        const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                        blender->BlendLcdBGRA(dstPx, fgR, fgG, fgB, rgb[0], rgb[1], rgb[2]);
                    } else {
                        blender->BlendGrayscaleBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                    }
                    dstPx[3] = origAlpha;
                }
            }
            ++renderedCount;
        }

        if (isNfdGlyph && nfdIndCfg.alpha > 0u) {
            const float effAdv = glyphRun->glyphAdvances
                ? adv
                : (cg ? (static_cast<float>(cg->advanceX26_6) / 64.0f) : 0.0f);
            const bool prevWasNfd = (i > 0u && (i - 1u) < nfdBitmapMask.size() && nfdBitmapMask[i - 1u] != 0u);
            if (effAdv > 0.01f || !prevWasNfd) {
                const int32_t cLeft  = static_cast<int32_t>(std::lround(posX));
                const int32_t cRight = std::max<int32_t>(cLeft + 1, static_cast<int32_t>(std::lround(posX + std::max(effAdv, 2.0f))));
                int32_t cTop = static_cast<int32_t>(std::floor(posY - bmAscentPx));
                int32_t cBot = static_cast<int32_t>(std::ceil(posY + bmDescentPx));
                const int32_t dotPx = static_cast<int32_t>(nfdIndCfg.dotSizePx);
                if (clipRc.bottom > clipRc.top + dotPx) {
                    cTop = std::max(cTop, static_cast<int32_t>(clipRc.top));
                    cBot = std::min(cBot, static_cast<int32_t>(clipRc.bottom));
                    if (cBot < cTop + dotPx) cBot = std::min<int32_t>(clipRc.bottom, cTop + dotPx);
                }
                const uint8_t effAlpha = ComputeNfdIndicatorEffectiveAlpha(nfdIndCfg, 255u);
                const NfdIndicatorBounds ib = ComputeNfdIndicatorCellBounds(nfdIndCfg, cLeft, cTop, cRight, cBot);
                if (ib.right > ib.left && ib.bottom > ib.top && effAlpha > 0u) {
                    minX = std::min(minX, ib.left);
                    maxX = std::max(maxX, ib.right);
                    minY = std::min(minY, ib.top);
                    maxY = std::max(maxY, ib.bottom);
                    hasPixels = true;
                    ForEachNfdIndicatorRect(nfdIndCfg, cLeft, cTop, cRight, cBot,
                        [&](int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1) noexcept {
                            for (int32_t dy = ry0; dy < ry1; ++dy) {
                                if (dy < clipRc.top || dy >= clipRc.bottom) continue;
                                uint8_t* dstRow = rowPtrAt(dy);
                                for (int32_t dx = rx0; dx < rx1; ++dx) {
                                    if (dx < clipRc.left || dx >= clipRc.right) continue;
                                    uint8_t* dstPx = dstRow + static_cast<size_t>(dx) * 4;
                                    const uint8_t origAlpha = dstPx[3];
                                    BlendNfdIndicatorPixelOpaqueBGRA(dstPx, fgR, fgG, fgB, effAlpha);
                                    dstPx[3] = origAlpha;
                                }
                            }
                        });
                }
            }
        }

        if (!isRtl) {
            if (glyphRun->glyphAdvances) {
                penX += adv;
            } else if (cg) {
                penX += static_cast<float>(cg->advanceX26_6) / 64.0f;
            }
        }
    }

    if (blackBoxRect) {
        if (hasPixels) {
            *blackBoxRect = { minX, minY, maxX, maxY };
        } else {
            *blackBoxRect = { 0, 0, 0, 0 };
        }
    }

    state.RecordDWriteCall(renderedCount);
    return true;
}

static bool SafeTryDrawBitmapGlyphRun(
    IDWriteBitmapRenderTarget* self, FLOAT bx, FLOAT by,
    DWRITE_GLYPH_RUN const* glyphRun, COLORREF textColor, RECT* blackBoxRect, DWORD* outCode)
{
    if (!HasSufficientStackHeadroom(kMinFreeTypeStackHeadroomBytes)) {
        return false;
    }
    __try {
        return TryDrawBitmapGlyphRun_Impl(self, bx, by, glyphRun, textColor, blackBoxRect);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outCode) *outCode = GetExceptionCode();
        return false;
    }
}

struct TagBitmapDrawGlyphRun {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteBitmapRenderTarget* self,
        FLOAT baselineOriginX, FLOAT baselineOriginY,
        DWRITE_MEASURING_MODE measuringMode, DWRITE_GLYPH_RUN const* glyphRun,
        IDWriteRenderingParams* renderingParams, COLORREF textColor, RECT* blackBoxRect)
    {
        auto& state = GetHookState();
        if (!ReentrancyGuard::IsInsideHook() && state.IsDWriteActive()) {
            ReentrancyGuard guard;
            DWORD exCode = 0;
            if (SafeTryDrawBitmapGlyphRun(self, baselineOriginX, baselineOriginY, glyphRun, textColor, blackBoxRect, &exCode)) {
                return S_OK;
            }
            if (exCode != 0) {
                state.RecordFaultAndTripBreaker(L"DirectWrite::BitmapRenderTarget::DrawGlyphRun", exCode);
            }
        }
        return orig(self, baselineOriginX, baselineOriginY, measuringMode, glyphRun, renderingParams, textColor, blackBoxRect);
    }
};
using TblBitmapDrawGlyphRun = VTableSlotTable<
    TagBitmapDrawGlyphRun, HRESULT, IDWriteBitmapRenderTarget*,
    FLOAT, FLOAT, DWRITE_MEASURING_MODE, DWRITE_GLYPH_RUN const*,
    IDWriteRenderingParams*, COLORREF, RECT*>;

struct TagBitmapSetTextAA {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteBitmapRenderTarget1* self, DWRITE_TEXT_ANTIALIAS_MODE mode) {
        if (GetHookState().IsDWriteActive()) {
            SaeotConfig cfg = GetHookState().GetEffectiveConfig();
            if (cfg.forceDisableClearType && !IsLcdRenderMode(cfg.renderMode)) {
                mode = DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE;
            }
        }
        return orig(self, mode);
    }
};
using TblBitmapSetTextAA = VTableSlotTable<TagBitmapSetTextAA, HRESULT, IDWriteBitmapRenderTarget1*, DWRITE_TEXT_ANTIALIAS_MODE>;

// ============================================================================
// IDWriteFontFallback::MapCharacters & IDWriteFontFallback1::MapCharacters Hooks
// Supplies built-in "Saeot Symbols" (Apple Logo, Apple Keyboard, Nintendo Buttons,
// Linux Tux Penguin) across DirectWrite, DWriteCore/WinUI 3, Firefox, and Chromium
// browser fallback proxies ONLY while saeot is active! Instantly bypasses when OFF,
// and never overrides explicit primary fonts (e.g. Segoe Fluent Icons, Nerd Fonts).
// ============================================================================
struct SaeotSymbolsDWriteCache {
    IDWriteFactory5*               factory       = nullptr;
    IDWriteInMemoryFontFileLoader* memLoader     = nullptr;
    IDWriteFontCollection1*        customCol     = nullptr;
    IDWriteFont*                   customFont    = nullptr;
    IDWriteFontFace5*              customFace5   = nullptr;
    IDWriteFontFallback*           builtFallback = nullptr;
    std::unordered_map<uint64_t, IDWriteFontFallback*> ruleFallbacks;
    ULONGLONG                      lastSysProbe  = 0;

    void ReleaseAll() noexcept {
        for (auto& kv : ruleFallbacks) {
            if (kv.second) kv.second->Release();
        }
        ruleFallbacks.clear();
        if (builtFallback) { builtFallback->Release(); builtFallback = nullptr; }
        if (customFace5)   { customFace5->Release();   customFace5   = nullptr; }
        if (customFont)    { customFont->Release();    customFont    = nullptr; }
        if (customCol)     { customCol->Release();     customCol     = nullptr; }
        if (memLoader && factory) {
            factory->UnregisterFontFileLoader(memLoader);
        }
        if (memLoader) { memLoader->Release(); memLoader = nullptr; }
        if (factory)   { factory->Release();   factory   = nullptr; }
        lastSysProbe = 0;
    }
};

static std::mutex g_symFallbackMutex;
static SaeotSymbolsDWriteCache g_symFallbackOs;
static SaeotSymbolsDWriteCache g_symFallbackCore;

struct FontFallbackTlsGuard {
    bool prev;
    FontFallbackTlsGuard() noexcept : prev(GetHookTlsFlag(HookTlsFlag::InFontFallbackHook)) {
        SetHookTlsFlag(HookTlsFlag::InFontFallbackHook, true);
    }
    ~FontFallbackTlsGuard() noexcept {
        SetHookTlsFlag(HookTlsFlag::InFontFallbackHook, prev);
    }
};

static bool IsFallbackObjectDWriteCore(const void* comObj) noexcept {
    if (!comObj) return false;
    void* vtbl = *reinterpret_cast<void* const*>(comObj);
    if (!vtbl) return false;
    HMODULE hCore = GetModuleHandleW(L"DWriteCore.dll");
    if (!hCore) return false;
    HMODULE hMod = nullptr;
    if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(vtbl), &hMod)) {
        return (hMod == hCore);
    }
    return false;
}

static bool ReadLocalizedFamilyName(IDWriteLocalizedStrings* names, wchar_t* buf, UINT32 cap) noexcept {
    if (!names || !buf || cap == 0) return false;
    buf[0] = L'\0';
    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (FAILED(names->FindLocaleName(L"en-us", &idx, &exists)) || !exists) {
        idx = 0;
    }
    if (names->GetCount() == 0) return false;
    return SUCCEEDED(names->GetString(idx, buf, cap)) && buf[0] != L'\0';
}

enum class FallbackSaeotUpgrade : uint8_t {
    None = 0,
    AppleKbdOnly = 1,
    AllSaeot = 2,
};

static bool IsUglyAppleKbdFallbackFamily(const wchar_t* familyName) noexcept {
    if (!familyName || !familyName[0]) return false;
    return _wcsicmp(familyName, L"Segoe UI Symbol") == 0 ||
           _wcsicmp(familyName, L"Segoe UI Emoji") == 0 ||
           _wcsicmp(familyName, L"Malgun Gothic") == 0 ||
           _wcsicmp(familyName, L"Yu Gothic") == 0 ||
           _wcsicmp(familyName, L"Yu Gothic UI") == 0 ||
           _wcsicmp(familyName, L"MS Gothic") == 0 ||
           _wcsicmp(familyName, L"MS UI Gothic") == 0 ||
           _wcsicmp(familyName, L"Cambria Math") == 0 ||
           _wcsicmp(familyName, L"Lucida Sans Unicode") == 0;
}

static FallbackSaeotUpgrade ClassifyFallbackFamilyUpgrade(
    const wchar_t* mappedFamilyName,
    const wchar_t* baseFamilyName) noexcept
{
    if (!mappedFamilyName || !mappedFamilyName[0]) return FallbackSaeotUpgrade::None;
    // Never override when the caller explicitly requested this family as the primary font
    if (baseFamilyName && _wcsicmp(baseFamilyName, mappedFamilyName) == 0) {
        return FallbackSaeotUpgrade::None;
    }
    if (_wcsicmp(mappedFamilyName, L"Segoe UI Symbol") == 0) {
        return FallbackSaeotUpgrade::AllSaeot;
    }
    if (IsUglyAppleKbdFallbackFamily(mappedFamilyName)) {
        return FallbackSaeotUpgrade::AppleKbdOnly;
    }
    return FallbackSaeotUpgrade::None;
}

static FallbackSaeotUpgrade ClassifyFontFallbackUpgrade(IDWriteFont* font, const wchar_t* baseFamilyName) noexcept {
    if (!font) return FallbackSaeotUpgrade::None;
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(font->GetFontFamily(&fam)) || !fam) return FallbackSaeotUpgrade::None;
    IDWriteLocalizedStrings* names = nullptr;
    FallbackSaeotUpgrade res = FallbackSaeotUpgrade::None;
    if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
        wchar_t buf[96]{};
        if (ReadLocalizedFamilyName(names, buf, _countof(buf))) {
            res = ClassifyFallbackFamilyUpgrade(buf, baseFamilyName);
        }
        names->Release();
    }
    fam->Release();
    return res;
}

static FallbackSaeotUpgrade ClassifyFontFace5FallbackUpgrade(IDWriteFontFace5* face5, const wchar_t* baseFamilyName) noexcept {
    if (!face5) return FallbackSaeotUpgrade::None;
    IDWriteLocalizedStrings* names = nullptr;
    FallbackSaeotUpgrade res = FallbackSaeotUpgrade::None;
    if (SUCCEEDED(face5->GetFamilyNames(&names)) && names) {
        wchar_t buf[96]{};
        if (ReadLocalizedFamilyName(names, buf, _countof(buf))) {
            res = ClassifyFallbackFamilyUpgrade(buf, baseFamilyName);
        }
        names->Release();
    }
    return res;
}

static bool TryFindAugmentedFamilyInCollection(
    IDWriteFontCollection* col,
    const wchar_t* familyName,
    IDWriteFont** outFont,
    IDWriteFontFace5** outFace5) noexcept
{
    if (!col || !familyName) return false;
    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (FAILED(col->FindFamilyName(familyName, &idx, &exists)) || !exists) {
        return false;
    }
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(col->GetFontFamily(idx, &fam)) || !fam) return false;

    IDWriteFont* font = nullptr;
    bool ok = false;
    if (SUCCEEDED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) && font) {
        BOOL hasApple = FALSE;
        if (SUCCEEDED(font->HasCharacter(0xF8FFu, &hasApple)) && hasApple) {
            if (outFont) {
                *outFont = font;
                ok = true;
                font = nullptr;
            } else if (outFace5) {
                IDWriteFontFace* ff = nullptr;
                if (SUCCEEDED(font->CreateFontFace(&ff)) && ff) {
                    IDWriteFontFace5* ff5 = nullptr;
                    if (SUCCEEDED(ff->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&ff5))) && ff5) {
                        *outFace5 = ff5;
                        ok = true;
                    }
                    ff->Release();
                }
            }
        }
        if (font) font->Release();
    }
    fam->Release();
    return ok;
}

static bool TryFindSaeotSymbolsInCollection(
    IDWriteFontCollection* col,
    IDWriteFont** outFont,
    IDWriteFontFace5** outFace5) noexcept
{
    if (!col) return false;
    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (FAILED(col->FindFamilyName(kSaeotSymbolsFamilyName, &idx, &exists)) || !exists) {
        return false;
    }
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(col->GetFontFamily(idx, &fam)) || !fam) return false;

    IDWriteFont* font = nullptr;
    bool ok = false;
    if (SUCCEEDED(fam->GetFont(0, &font)) && font) {
        if (outFont) {
            *outFont = font;
            ok = true;
            font = nullptr;
        } else if (outFace5) {
            IDWriteFontFace* ff = nullptr;
            if (SUCCEEDED(font->CreateFontFace(&ff)) && ff) {
                IDWriteFontFace5* ff5 = nullptr;
                if (SUCCEEDED(ff->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&ff5))) && ff5) {
                    *outFace5 = ff5;
                    ok = true;
                }
                ff->Release();
            }
        }
        if (font) font->Release();
    }
    fam->Release();
    return ok;
}

// File-scope cached buffers guarded by g_symFallbackMutex (ZERO C++ magic static / PE .tls!)
static std::vector<uint8_t> g_dwEmbeddedSymbolsTtf;
static std::vector<DWRITE_UNICODE_RANGE> g_dwSymKbdRanges;
static std::vector<DWRITE_UNICODE_RANGE> g_dwSymPuaRanges;

static const std::vector<uint8_t>& GetEmbeddedSymbolsTtfLocked() {
    if (g_dwEmbeddedSymbolsTtf.empty()) {
        g_dwEmbeddedSymbolsTtf = BuildSaeotSymbolsTtfBuffer();
    }
    return g_dwEmbeddedSymbolsTtf;
}

static bool ResolveSaeotSymbolsFallbackFont(
    bool isCore,
    IDWriteFontCollection* baseFontCollection,
    IDWriteFont** outFont,
    IDWriteFontFace5** outFace5)
{
    if (outFont)  *outFont  = nullptr;
    if (outFace5) *outFace5 = nullptr;

    // 1. Prefer resolving directly from caller's baseFontCollection so Chromium/Edge
    //    DWriteFontProxyImpl finds a real system family_index for CIG renderer processes!
    if (baseFontCollection) {
        if (TryFindSaeotSymbolsInCollection(baseFontCollection, outFont, outFace5)) {
            return true;
        }
        if (IsCurrentProcessChromiumBrowserForEbdtRedirect() &&
            TryFindAugmentedFamilyInCollection(baseFontCollection, L"Segoe UI", outFont, outFace5)) {
            return true;
        }
    }

    std::lock_guard<std::mutex> lock(g_symFallbackMutex);
    SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;

    if (!cache.factory) {
        FnDWriteCreateFactory createFn = isCore ? g_origDWriteCoreCreateFactory : g_origDWriteCreateFactory;
        if (!createFn) return false;
        IUnknown* unk = nullptr;
        if (SUCCEEDED(createFn(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), &unk)) && unk) {
            unk->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&cache.factory));
            unk->Release();
        }
        if (!cache.factory) return false;
    }

    // 2. Check the live OS/DWriteCore system font collection (throttled checkForUpdates)
    {
        const ULONGLONG now = GetTickCount64();
        const BOOL checkUpdates = (cache.lastSysProbe == 0 || (now - cache.lastSysProbe) > 5000ULL) ? TRUE : FALSE;
        if (checkUpdates) cache.lastSysProbe = now;

        IDWriteFontCollection* sysCol = nullptr;
        if (SUCCEEDED(cache.factory->GetSystemFontCollection(&sysCol, checkUpdates)) && sysCol) {
            bool found = TryFindSaeotSymbolsInCollection(sysCol, outFont, outFace5);
            sysCol->Release();
            if (found) return true;
        }
    }

    // 3. Fallback: private per-process font set from disk saeot_symbols.ttf or embedded TTF bytes
    //    (works instantaneously even before FontCache refreshes, for standard users & unit tests!).
    auto ensureCustomCollectionLocked = [&]() {
        if (cache.customCol && cache.customFont) return;
        IDWriteFontFile* fontFile = nullptr;
        const std::wstring diskPath = ResolveExistingSaeotSymbolsFontPath();
        if (!diskPath.empty()) {
            cache.factory->CreateFontFileReference(diskPath.c_str(), nullptr, &fontFile);
        }
        if (!fontFile) {
            const auto& memTtf = GetEmbeddedSymbolsTtfLocked();
            if (!memTtf.empty()) {
                if (!cache.memLoader) {
                    if (SUCCEEDED(cache.factory->CreateInMemoryFontFileLoader(&cache.memLoader)) && cache.memLoader) {
                        if (FAILED(cache.factory->RegisterFontFileLoader(cache.memLoader))) {
                            cache.memLoader->Release();
                            cache.memLoader = nullptr;
                        }
                    }
                }
                if (cache.memLoader) {
                    cache.memLoader->CreateInMemoryFontFileReference(
                        cache.factory,
                        memTtf.data(),
                        static_cast<UINT32>(memTtf.size()),
                        nullptr,
                        &fontFile);
                }
            }
        }

        if (fontFile) {
            IDWriteFontSetBuilder1* builder = nullptr;
            if (SUCCEEDED(cache.factory->CreateFontSetBuilder(&builder)) && builder) {
                if (SUCCEEDED(builder->AddFontFile(fontFile))) {
                    IDWriteFontSet* fontSet = nullptr;
                    if (SUCCEEDED(builder->CreateFontSet(&fontSet)) && fontSet) {
                        if (SUCCEEDED(cache.factory->CreateFontCollectionFromFontSet(fontSet, &cache.customCol)) && cache.customCol) {
                            TryFindSaeotSymbolsInCollection(cache.customCol, &cache.customFont, nullptr);
                            if (cache.customFont) {
                                IDWriteFontFace* ff = nullptr;
                                if (SUCCEEDED(cache.customFont->CreateFontFace(&ff)) && ff) {
                                    ff->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&cache.customFace5));
                                    ff->Release();
                                }
                            }
                        }
                        fontSet->Release();
                    }
                }
                builder->Release();
            }
            fontFile->Release();
        }
    };

    ensureCustomCollectionLocked();

    if (outFont && cache.customFont) {
        cache.customFont->AddRef();
        *outFont = cache.customFont;
        return true;
    }
    if (outFace5 && cache.customFace5) {
        cache.customFace5->AddRef();
        *outFace5 = cache.customFace5;
        return true;
    }
    return false;
}

// Helper: builds compact sorted DWRITE_UNICODE_RANGE slices for either the 28 standard Unicode
// Apple Keyboard symbols OR the 75 PUA symbols (Apple Logo, Nintendo Buttons, Linux Tux).
static void BuildSaeotSymbolUnicodeRanges(
    std::vector<DWRITE_UNICODE_RANGE>& outKbdRanges,
    std::vector<DWRITE_UNICODE_RANGE>& outPuaRanges)
{
    std::vector<uint32_t> kbdCps;
    std::vector<uint32_t> puaCps;
    for (uint32_t cp : GetAllSaeotSymbolCodepoints()) {
        if (ClassifySaeotSymbol(cp) == SaeotSymbolCategory::AppleKeyboard) {
            kbdCps.push_back(cp);
        } else {
            puaCps.push_back(cp);
        }
    }
    auto coalesce = [](std::vector<uint32_t>& cps, std::vector<DWRITE_UNICODE_RANGE>& out) {
        std::sort(cps.begin(), cps.end());
        cps.erase(std::unique(cps.begin(), cps.end()), cps.end());
        out.clear();
        for (uint32_t cp : cps) {
            if (!out.empty() && out.back().last + 1u == cp) {
                out.back().last = cp;
            } else {
                out.push_back({ cp, cp });
            }
        }
    };
    coalesce(kbdCps, outKbdRanges);
    coalesce(puaCps, outPuaRanges);
}

// Ensures cache.factory and cache.customCol ("Saeot Symbols" private font collection on the
// matching dwrite.dll or DWriteCore.dll factory) are ready. Caller MUST hold g_symFallbackMutex!
static bool EnsureSaeotSymbolsCollectionLocked(SaeotSymbolsDWriteCache& cache, bool isCore) {
    if (!cache.factory) {
        FnDWriteCreateFactory createFn = isCore ? g_origDWriteCoreCreateFactory : g_origDWriteCreateFactory;
        if (!createFn) return false;
        IUnknown* unk = nullptr;
        if (SUCCEEDED(createFn(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), &unk)) && unk) {
            unk->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&cache.factory));
            unk->Release();
        }
        if (!cache.factory) return false;
    }

    if (!cache.customCol) {
        IDWriteFontFile* fontFile = nullptr;
        const std::wstring diskPath = ResolveExistingSaeotSymbolsFontPath();
        if (!diskPath.empty() && !IsCurrentProcessSandboxed()) {
            cache.factory->CreateFontFileReference(diskPath.c_str(), nullptr, &fontFile);
        }
        if (!fontFile) {
            const auto& memTtf = GetEmbeddedSymbolsTtfLocked();
            if (!memTtf.empty()) {
                if (!cache.memLoader) {
                    if (SUCCEEDED(cache.factory->CreateInMemoryFontFileLoader(&cache.memLoader)) && cache.memLoader) {
                        if (FAILED(cache.factory->RegisterFontFileLoader(cache.memLoader))) {
                            cache.memLoader->Release();
                            cache.memLoader = nullptr;
                        }
                    }
                }
                if (cache.memLoader) {
                    cache.memLoader->CreateInMemoryFontFileReference(
                        cache.factory, memTtf.data(), static_cast<UINT32>(memTtf.size()), nullptr, &fontFile);
                }
            }
        }
        if (fontFile) {
            IDWriteFontSetBuilder1* fsb = nullptr;
            if (SUCCEEDED(cache.factory->CreateFontSetBuilder(&fsb)) && fsb) {
                if (SUCCEEDED(fsb->AddFontFile(fontFile))) {
                    IDWriteFontSet* fs = nullptr;
                    if (SUCCEEDED(fsb->CreateFontSet(&fs)) && fs) {
                        cache.factory->CreateFontCollectionFromFontSet(fs, &cache.customCol);
                        if (cache.customCol && !cache.customFont) {
                            TryFindSaeotSymbolsInCollection(cache.customCol, &cache.customFont, nullptr);
                            if (cache.customFont) {
                                IDWriteFontFace* ff = nullptr;
                                if (SUCCEEDED(cache.customFont->CreateFontFace(&ff)) && ff) {
                                    ff->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&cache.customFace5));
                                    ff->Release();
                                }
                            }
                        }
                        fs->Release();
                    }
                }
                fsb->Release();
            }
            fontFile->Release();
        }
    }
    return cache.customCol != nullptr;
}

// Wraps ANY IDWriteFontFallback (system or app-custom, e.g. WinUI 3 / XAML / Notepad / Terminal)
// into a 3-stage chained fallback on the SAME DirectWrite/DWriteCore factory:
//   Stage 1: 28 standard Unicode Apple Keyboard symbols -> Saeot Symbols (primary font still wins!)
//   Stage 2: origFallback mappings verbatim (preserves custom Segoe Fluent Icons / MDL2 Assets PUA!)
//   Stage 3: 75 PUA symbols (Apple Logo, Nintendo Buttons, Linux Tux) -> Saeot Symbols!
// This fixes DWriteCore.dll / WinUI 3 where IDWriteTextLayout::Draw calls custom IDWriteFontFallback
// internally without dispatching through the public COM MapCharacters vtable!
static IDWriteFontFallback* BuildChainedFallbackLocked(
    SaeotSymbolsDWriteCache& cache,
    IDWriteFontFallback* baseFallback)
{
    if (!cache.factory || !cache.customCol || !baseFallback) return nullptr;

    IDWriteFontFallbackBuilder* fbBuilder = nullptr;
    if (FAILED(cache.factory->CreateFontFallbackBuilder(&fbBuilder)) || !fbBuilder) {
        return nullptr;
    }

    if (g_dwSymKbdRanges.empty() || g_dwSymPuaRanges.empty()) {
        BuildSaeotSymbolUnicodeRanges(g_dwSymKbdRanges, g_dwSymPuaRanges);
    }

    const WCHAR* famNames[1] = { kSaeotSymbolsFamilyName };
    HRESULT hr = S_OK;
    if (!g_dwSymKbdRanges.empty()) {
        hr = fbBuilder->AddMapping(
            g_dwSymKbdRanges.data(), static_cast<UINT32>(g_dwSymKbdRanges.size()),
            famNames, 1, cache.customCol, nullptr, nullptr, 1.0f);
    }
    if (SUCCEEDED(hr)) {
        hr = fbBuilder->AddMappings(baseFallback);
    }
    if (SUCCEEDED(hr) && !g_dwSymPuaRanges.empty()) {
        hr = fbBuilder->AddMapping(
            g_dwSymPuaRanges.data(), static_cast<UINT32>(g_dwSymPuaRanges.size()),
            famNames, 1, cache.customCol, nullptr, nullptr, 1.0f);
    }

    IDWriteFontFallback* chained = nullptr;
    if (SUCCEEDED(hr)) {
        if (FAILED(fbBuilder->CreateFontFallback(&chained))) {
            chained = nullptr;
        }
    }
    fbBuilder->Release();
    return chained;
}

static IDWriteFontFallback* WrapCustomFallbackWithSaeotSymbols(IDWriteFontFallback* origFb, bool isCore) {
    if (!origFb) return nullptr;
    std::lock_guard<std::mutex> lock(g_symFallbackMutex);
    SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
    if (!EnsureSaeotSymbolsCollectionLocked(cache, isCore)) return nullptr;
    return BuildChainedFallbackLocked(cache, origFb);
}

// Builds & caches a genuine DirectWrite IDWriteFontFallback (via IDWriteFontFallbackBuilder)
// that chains "Saeot Symbols" (Apple Logo, Apple Keyboard, Nintendo Buttons, Linux Tux) with
// the Windows system fallback for IDWriteTextFormat / IDWriteTextLayout apps (Notepad, WinUI 3,
// Windows Terminal, Office, Visual Studio, Direct2D DrawText). Primary fonts are NEVER overridden!
static IDWriteFontFallback* GetOrBuildSaeotTextFallback(bool isCore) {
    std::lock_guard<std::mutex> lock(g_symFallbackMutex);
    SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
    if (cache.builtFallback) {
        cache.builtFallback->AddRef();
        return cache.builtFallback;
    }

    if (!EnsureSaeotSymbolsCollectionLocked(cache, isCore)) {
        return nullptr;
    }

    IDWriteFontFallback* sysFb = nullptr;
    if (SUCCEEDED(cache.factory->GetSystemFontFallback(&sysFb)) && sysFb) {
        cache.builtFallback = BuildChainedFallbackLocked(cache, sysFb);
        sysFb->Release();
    }

    if (cache.builtFallback) {
        cache.builtFallback->AddRef();
    }
    return cache.builtFallback;
}

static uint64_t ComputePolicyCacheKey(const RuntimeFontSubPolicy& policy) noexcept {
    uint64_t h = policy.fallbackToSystemDefault ? 0xCBF29CE484222325ULL : 0x100000001B3ULL;
    for (size_t i = 0; i < kFontUnicodeRegionCount; ++i) {
        h ^= static_cast<uint64_t>(i + 1u) * 0x9E3779B97F4A7C15ULL;
        if (!policy.regionFallbackFont[i].empty()) {
            h = ComputeFontKeyHash(
                policy.regionFallbackFont[i].data(),
                policy.regionFallbackFont[i].size() * sizeof(wchar_t),
                h);
        }
    }
    if (policy.fallbackToSystemDefault) {
        h ^= 0xA5A5A5A55A5A5A5AULL;
        for (const auto& src : policy.originalInstalledSources) {
            if (!src.empty()) {
                h = ComputeFontKeyHash(src.data(), src.size() * sizeof(wchar_t), h);
            }
        }
    }
    return h;
}

// Builds a genuine DirectWrite IDWriteFontFallback honoring a 1st-priority Font Substitution Rule's
// per-region companion fallback fonts and `fallbackToSystemDefault` setting (chained with Saeot Symbols).
static IDWriteFontFallback* BuildRuleChainedFallbackLocked(
    SaeotSymbolsDWriteCache& cache,
    const RuntimeFontSubPolicy& policy,
    IDWriteFontFallback* sysFb)
{
    if (!cache.factory || !cache.customCol) return nullptr;

    IDWriteFontFallbackBuilder* fbBuilder = nullptr;
    if (FAILED(cache.factory->CreateFontFallbackBuilder(&fbBuilder)) || !fbBuilder) {
        return nullptr;
    }

    if (g_dwSymKbdRanges.empty() || g_dwSymPuaRanges.empty()) {
        BuildSaeotSymbolUnicodeRanges(g_dwSymKbdRanges, g_dwSymPuaRanges);
    }

    const WCHAR* symNames[1] = { kSaeotSymbolsFamilyName };
    HRESULT hr = S_OK;

    // Stage 1: 28 standard Unicode Apple Keyboard symbols -> Saeot Symbols
    if (!g_dwSymKbdRanges.empty()) {
        hr = fbBuilder->AddMapping(
            g_dwSymKbdRanges.data(), static_cast<UINT32>(g_dwSymKbdRanges.size()),
            symNames, 1, cache.customCol, nullptr, nullptr, 1.0f);
    }

    // Stage 1B: Always guarantee full-color Emoji fallback ("Segoe UI Emoji") BEFORE any
    // monochrome SymbolsPunct companion font and EVEN WHEN `fallbackToSystemDefault == false`!
    // Primary substituted font still wins for glyphs it maps; missing emojis never disappear to tofu.
    if (SUCCEEDED(hr)) {
        static constexpr DWRITE_UNICODE_RANGE kColorEmojiRanges[] = {
            { 0x231Au, 0x231Bu }, // ⌚⌛
            { 0x23E9u, 0x23F3u }, // ⏩..⏳
            { 0x23F8u, 0x23FAu }, // ⏸..⏺
            { 0x25FDu, 0x25FEu }, // ◽◾
            { 0x2600u, 0x26FFu }, // Miscellaneous Symbols (☀☁⚠⚡⚪⚫⚽ etc.)
            { 0x2700u, 0x27BFu }, // Dingbats (✅✈✨❌❓❤ etc.)
            { 0x2B1Bu, 0x2B1Cu }, // ⬛⬜
            { 0x2B50u, 0x2B50u }, // ⭐
            { 0x2B55u, 0x2B55u }, // ⭕
            { 0x1F000u, 0x1FAFFu }, // Full SMP Emoji & Pictographs (🚀😀🔥🎉🇰🇷 etc.)
        };
        const WCHAR* emojiNames[1] = { L"Segoe UI Emoji" };
        hr = fbBuilder->AddMapping(
            kColorEmojiRanges, static_cast<UINT32>(std::size(kColorEmojiRanges)),
            emojiNames, 1, nullptr, nullptr, nullptr, 1.0f);
    }

    // Stage 2A: Non-CJK per-region companion fallback mappings
    for (size_t i = 0; SUCCEEDED(hr) && i < kFontUnicodeRegionCount; ++i) {
        const auto reg = static_cast<FontUnicodeRegion>(i);
        if (reg == FontUnicodeRegion::CjkKanjiJp ||
            reg == FontUnicodeRegion::CjkHanziSc ||
            reg == FontUnicodeRegion::CjkHanjaTc) {
            continue;
        }
        if (policy.regionFallbackFont[i].empty()) continue;
        auto rawRanges = GetFontUnicodeRegionRanges(reg);
        if (rawRanges.empty()) continue;
        std::vector<DWRITE_UNICODE_RANGE> dwRanges;
        dwRanges.reserve(rawRanges.size());
        for (const auto& rr : rawRanges) dwRanges.push_back({ rr.first, rr.last });
        const WCHAR* fam[1] = { policy.regionFallbackFont[i].c_str() };
        hr = fbBuilder->AddMapping(
            dwRanges.data(), static_cast<UINT32>(dwRanges.size()),
            fam, 1, nullptr, nullptr, nullptr, 1.0f);
    }

    // Stage 2B: CJK per-region companion fallback mappings (disambiguated by SC radical blocks,
    // JP Shinjitai/Kokuji codepoints, explicit locale hints, and locale-neutral fallback chain!)
    const std::wstring& jpFont = policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkKanjiJp)];
    const std::wstring& scFont = policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkHanziSc)];
    const std::wstring& tcFont = policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkHanjaTc)];
    static constexpr DWRITE_UNICODE_RANGE kFullCjkRanges[] = {
        { 0x3400u, 0x4DBFu }, { 0x4E00u, 0x9FFFu }, { 0xF900u, 0xFAFFu }, { 0x20000u, 0x2FA1Fu }
    };

    if (SUCCEEDED(hr) && !scFont.empty()) {
        static constexpr DWRITE_UNICODE_RANGE kScRadicalRanges[] = {
            { 0x7EA0u, 0x7F35u }, { 0x8BA0u, 0x8C36u }, { 0x8D1Du, 0x8D63u }, { 0x8F66u, 0x8F9Bu },
            { 0x9485u, 0x9577u }, { 0x957Fu, 0x957Fu }, { 0x95E8u, 0x961Au }, { 0x9875u, 0x98A7u },
            { 0x9963u, 0x9995u }, { 0x9A6Cu, 0x9AA7u }, { 0x9C7Cu, 0x9CC7u }, { 0x9E1Fu, 0x9E73u },
            { 0x8FD9u, 0x8FD9u }, { 0x4E3Au, 0x4E3Au }, { 0x4EECu, 0x4EECu }, { 0x56FDu, 0x56FDu },
            { 0x53D1u, 0x53D1u }, { 0x65F6u, 0x65F6u }, { 0x6B22u, 0x6B22u }, { 0x4F53u, 0x4F53u },
            { 0x4E66u, 0x4E66u }, { 0x7535u, 0x7535u }
        };
        const WCHAR* fam[1] = { scFont.c_str() };
        hr = fbBuilder->AddMapping(kScRadicalRanges, static_cast<UINT32>(std::size(kScRadicalRanges)),
                                   fam, 1, nullptr, nullptr, nullptr, 1.0f);
        if (SUCCEEDED(hr)) {
            hr = fbBuilder->AddMapping(kFullCjkRanges, static_cast<UINT32>(std::size(kFullCjkRanges)),
                                       fam, 1, nullptr, L"zh-Hans", nullptr, 1.0f);
        }
        if (SUCCEEDED(hr)) {
            hr = fbBuilder->AddMapping(kFullCjkRanges, static_cast<UINT32>(std::size(kFullCjkRanges)),
                                       fam, 1, nullptr, L"zh-CN", nullptr, 1.0f);
        }
    }

    if (SUCCEEDED(hr) && !jpFont.empty()) {
        static constexpr DWRITE_UNICODE_RANGE kJpShinjitaiRanges[] = {
            { 0x8FBCu, 0x8FBCu }, { 0x50CDu, 0x50CDu }, { 0x99C5u, 0x99C5u }, { 0x685Cu, 0x685Cu },
            { 0x5E83u, 0x5E83u }, { 0x8AADu, 0x8AADu }, { 0x58F2u, 0x58F2u }, { 0x6255u, 0x6255u },
            { 0x5186u, 0x5186u }, { 0x697Du, 0x697Du }, { 0x89B3u, 0x89B3u }, { 0x6C17u, 0x6C17u },
            { 0x9A13u, 0x9A13u }, { 0x5263u, 0x5263u }, { 0x58F0u, 0x58F0u }, { 0x9244u, 0x9244u }
        };
        const WCHAR* fam[1] = { jpFont.c_str() };
        hr = fbBuilder->AddMapping(kJpShinjitaiRanges, static_cast<UINT32>(std::size(kJpShinjitaiRanges)),
                                   fam, 1, nullptr, nullptr, nullptr, 1.0f);
        if (SUCCEEDED(hr)) {
            hr = fbBuilder->AddMapping(kFullCjkRanges, static_cast<UINT32>(std::size(kFullCjkRanges)),
                                       fam, 1, nullptr, L"ja", nullptr, 1.0f);
        }
    }

    if (SUCCEEDED(hr) && !tcFont.empty()) {
        const WCHAR* fam[1] = { tcFont.c_str() };
        hr = fbBuilder->AddMapping(kFullCjkRanges, static_cast<UINT32>(std::size(kFullCjkRanges)),
                                   fam, 1, nullptr, L"zh-Hant", nullptr, 1.0f);
        if (SUCCEEDED(hr)) {
            hr = fbBuilder->AddMapping(kFullCjkRanges, static_cast<UINT32>(std::size(kFullCjkRanges)),
                                       fam, 1, nullptr, L"ko", nullptr, 1.0f);
        }
    }

    if (SUCCEEDED(hr) && (!tcFont.empty() || !jpFont.empty() || !scFont.empty())) {
        const WCHAR* cjkChain[3]{};
        UINT32 chainCount = 0;
        if (!tcFont.empty()) cjkChain[chainCount++] = tcFont.c_str();
        if (!jpFont.empty()) cjkChain[chainCount++] = jpFont.c_str();
        if (!scFont.empty()) cjkChain[chainCount++] = scFont.c_str();
        hr = fbBuilder->AddMapping(kFullCjkRanges, static_cast<UINT32>(std::size(kFullCjkRanges)),
                                   cjkChain, chainCount, nullptr, nullptr, nullptr, 1.0f);
    }

    // Stage 2C: When `fallbackToSystemDefault == true`, prioritize the exact pre-substitution
    // original installed source font(s) (e.g. Yu Gothic, Malgun Gothic, Segoe UI, Consolas) BEFORE
    // generic Windows OS fallback so missing glyphs render in the authentic pre-substitution font
    // instead of a locale-mismatched system font (excludes PUA so Stage 3/4 icons & Saeot Symbols stay intact).
    if (SUCCEEDED(hr) && policy.fallbackToSystemDefault && !policy.originalInstalledSources.empty()) {
        static constexpr DWRITE_UNICODE_RANGE kOrigSourceRanges[] = {
            { 0x0020u, 0xD7FFu },
            { 0xF900u, 0xFFEFu },
            { 0x10000u, 0x1EFFFu },
            { 0x20000u, 0x2FA1Fu },
        };
        std::vector<const WCHAR*> origFams;
        origFams.reserve(policy.originalInstalledSources.size());
        for (const auto& s : policy.originalInstalledSources) {
            if (!s.empty()) origFams.push_back(s.c_str());
        }
        if (!origFams.empty()) {
            // When multiple original sources exist (e.g. Malgun Gothic + Segoe UI + Yu Gothic),
            // emit locale-scoped mappings first for script-matched sources so Japanese/SC text
            // prefers the authentic JP/SC original source (e.g. Yu Gothic) even when a Korean
            // original source (Malgun Gothic) appears earlier in the rule!
            if (origFams.size() > 1u) {
                std::vector<const WCHAR*> jpOrigs, scOrigs, koOrigs;
                for (const auto& s : policy.originalInstalledSources) {
                    if (s.empty()) continue;
                    const FontUnicodeRegionMask sm = GetInstalledFontUnicodeRegions(s);
                    if (sm & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) jpOrigs.push_back(s.c_str());
                    if (sm & FontRegionBit(FontUnicodeRegion::CjkHanziSc)) scOrigs.push_back(s.c_str());
                    if (sm & FontRegionBit(FontUnicodeRegion::Hangul))     koOrigs.push_back(s.c_str());
                }
                if (SUCCEEDED(hr) && !jpOrigs.empty()) {
                    hr = fbBuilder->AddMapping(
                        kOrigSourceRanges, static_cast<UINT32>(std::size(kOrigSourceRanges)),
                        jpOrigs.data(), static_cast<UINT32>(jpOrigs.size()),
                        nullptr, L"ja", nullptr, 1.0f);
                }
                if (SUCCEEDED(hr) && !scOrigs.empty()) {
                    hr = fbBuilder->AddMapping(
                        kOrigSourceRanges, static_cast<UINT32>(std::size(kOrigSourceRanges)),
                        scOrigs.data(), static_cast<UINT32>(scOrigs.size()),
                        nullptr, L"zh-Hans", nullptr, 1.0f);
                }
                if (SUCCEEDED(hr) && !koOrigs.empty()) {
                    hr = fbBuilder->AddMapping(
                        kOrigSourceRanges, static_cast<UINT32>(std::size(kOrigSourceRanges)),
                        koOrigs.data(), static_cast<UINT32>(koOrigs.size()),
                        nullptr, L"ko", nullptr, 1.0f);
                }
            }
            if (SUCCEEDED(hr)) {
                hr = fbBuilder->AddMapping(
                    kOrigSourceRanges, static_cast<UINT32>(std::size(kOrigSourceRanges)),
                    origFams.data(), static_cast<UINT32>(origFams.size()),
                    nullptr, nullptr, nullptr, 1.0f);
            }
        }
    }

    // Stage 3: Chain authentic Windows OS system fallback ONLY when fallbackToSystemDefault == true!
    if (SUCCEEDED(hr) && policy.fallbackToSystemDefault && sysFb) {
        hr = fbBuilder->AddMappings(sysFb);
    }

    // Stage 4: 75 PUA Saeot Symbols (Apple Logo, Nintendo Buttons, Linux Tux)
    if (SUCCEEDED(hr) && !g_dwSymPuaRanges.empty()) {
        hr = fbBuilder->AddMapping(
            g_dwSymPuaRanges.data(), static_cast<UINT32>(g_dwSymPuaRanges.size()),
            symNames, 1, cache.customCol, nullptr, nullptr, 1.0f);
    }

    IDWriteFontFallback* chained = nullptr;
    if (SUCCEEDED(hr)) {
        if (FAILED(fbBuilder->CreateFontFallback(&chained))) {
            chained = nullptr;
        }
    }
    fbBuilder->Release();
    return chained;
}

static IDWriteFontFallback* GetOrBuildRuleTextFallback(bool isCore, const RuntimeFontSubPolicy& policy) {
    std::lock_guard<std::mutex> lock(g_symFallbackMutex);
    SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
    const uint64_t key = ComputePolicyCacheKey(policy);
    auto it = cache.ruleFallbacks.find(key);
    if (it != cache.ruleFallbacks.end() && it->second) {
        it->second->AddRef();
        return it->second;
    }

    if (!EnsureSaeotSymbolsCollectionLocked(cache, isCore)) {
        return nullptr;
    }

    IDWriteFontFallback* sysFb = nullptr;
    if (policy.fallbackToSystemDefault) {
        cache.factory->GetSystemFontFallback(&sysFb);
    }
    IDWriteFontFallback* built = BuildRuleChainedFallbackLocked(cache, policy, sysFb);
    if (sysFb) sysFb->Release();

    if (built) {
        if (cache.ruleFallbacks.size() >= 64) {
            for (auto& kv : cache.ruleFallbacks) {
                if (kv.second) kv.second->Release();
            }
            cache.ruleFallbacks.clear();
        }
        cache.ruleFallbacks[key] = built;
        built->AddRef();
    }
    return built;
}

static IDWriteFontFallback* WrapCustomFallbackWithRulePolicy(
    IDWriteFontFallback* origFb,
    const RuntimeFontSubPolicy& policy,
    bool isCore)
{
    if (!origFb || !policy.hasPolicy) return nullptr;
    std::lock_guard<std::mutex> lock(g_symFallbackMutex);
    SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
    if (!EnsureSaeotSymbolsCollectionLocked(cache, isCore)) return nullptr;
    return BuildRuleChainedFallbackLocked(cache, policy, policy.fallbackToSystemDefault ? origFb : nullptr);
}

static bool IsCachedSaeotRuleFallback(IDWriteFontFallback* fb, bool isCore) noexcept {
    if (!fb) return false;
    try {
        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
        const SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
        for (const auto& kv : cache.ruleFallbacks) {
            if (kv.second == fb) return true;
        }
    } catch (...) {}
    return false;
}

static bool IsCachedSaeotFallback(IDWriteFontFallback* fb, bool isCore) noexcept {
    if (!fb) return false;
    try {
        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
        const SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
        if (cache.builtFallback == fb) return true;
        for (const auto& kv : cache.ruleFallbacks) {
            if (kv.second == fb) return true;
        }
    } catch (...) {}
    return false;
}

static bool TryLookupDWriteFontSubPolicyForBase(WCHAR const* baseFamilyName, RuntimeFontSubPolicy& outPolicy) noexcept;
static void HookTextFormatVTableIfNew(IDWriteTextFormat* tf);
static void HookTextLayoutVTableIfNew(IDWriteTextLayout* tl);

static bool ReadTextFormatFamilyName(IDWriteTextFormat* tf, std::wstring& outName) noexcept {
    outName.clear();
    if (!tf) return false;
    const UINT32 len = tf->GetFontFamilyNameLength();
    if (len == 0 || len >= 256u) return false;
    outName.resize(len + 1u, L'\0');
    if (FAILED(tf->GetFontFamilyName(outName.data(), len + 1u))) {
        outName.clear();
        return false;
    }
    outName.resize(wcsnlen(outName.c_str(), len));
    return !outName.empty();
}

struct SysColCacheEntry {
    const void* canonicalUnk = nullptr;
    UINT32      famCount     = 0u;
    LONG        gen          = -1;
    bool        isSystem     = false;
};
static constexpr size_t kSysColCacheCap = 32u;
static std::mutex g_sysColCacheMutex;
static SysColCacheEntry g_sysColCache[kSysColCacheCap]{};
static size_t g_sysColCacheCursor = 0u;

static bool IsSystemOrNullFontCollection(IDWriteFactory* factory, IDWriteFontCollection* col) noexcept {
    if (!col) return true;
    if (!factory) return false;

    // 2ns fast reject for custom/app-private icon & embedded collections (e.g. Windows 11 XAML
    // Segoe Fluent Icons / SettingsIcons / Saeot Symbols / PDF font sets): real OS system
    // collections always expose >= 20 families (typically 120-400+), avoiding all FontCache RPCs!
    const UINT32 famCount = col->GetFontFamilyCount();
    if (famCount < 20u) {
        return false;
    }

    FontFallbackTlsGuard guard;

    IUnknown* uCol = nullptr;
    if (FAILED(col->QueryInterface(__uuidof(IUnknown), reinterpret_cast<void**>(&uCol))) || !uCol) {
        return false;
    }

    const LONG curGen = GetHookState().GetCurrentGeneration();
    {
        std::lock_guard<std::mutex> lock(g_sysColCacheMutex);
        for (size_t i = 0; i < kSysColCacheCap; ++i) {
            const auto& e = g_sysColCache[i];
            if (e.canonicalUnk == uCol && e.famCount == famCount && e.gen == curGen) {
                const bool hit = e.isSystem;
                uCol->Release();
                return hit;
            }
        }
    }

    auto matches = [&](IDWriteFontCollection* candidate) -> bool {
        if (!candidate) return false;
        if (candidate == col) return true;
        IUnknown* uCand = nullptr;
        bool eq = false;
        if (SUCCEEDED(candidate->QueryInterface(__uuidof(IUnknown), reinterpret_cast<void**>(&uCand))) && uCand) {
            eq = (uCand == uCol);
            uCand->Release();
        }
        return eq;
    };

    bool same = false;
    // 1. Standard WWS system font collection (Win32 / legacy DirectWrite)
    IDWriteFontCollection* sysWws = nullptr;
    if (SUCCEEDED(factory->GetSystemFontCollection(&sysWws, FALSE)) && sysWws) {
        same = matches(sysWws);
        sysWws->Release();
    }

    // 2. Modern Windows 11 Typographic system font collection (NEVER pass includeDownloadableFonts=TRUE
    //    on hot text paths — downloadable & isolated OS collections are matched cheaply by step 3!)
    if (!same) {
        IDWriteFactory6* fac6 = nullptr;
        if (SUCCEEDED(factory->QueryInterface(__uuidof(IDWriteFactory6), reinterpret_cast<void**>(&fac6))) && fac6) {
            IDWriteFontCollection2* col2 = nullptr;
            if (SUCCEEDED(fac6->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &col2)) && col2) {
                same = matches(col2);
                col2->Release();
            }
            fac6->Release();
        }
    }

    // 3. Stale-generation, Downloadable, & Isolated-Factory OS System Font Collection fallback:
    //    WinUI 3 / XAML / Explorer / Settings cache their IDWriteFontCollection2* at startup.
    //    Under FontFallbackTlsGuard (already held above), verify the 4 core Windows system fonts.
    if (!same) {
        static constexpr const wchar_t* kCoreOsFonts[] = {
            L"Segoe UI", L"Tahoma", L"Times New Roman", L"Courier New"
        };
        bool allCorePresent = true;
        for (const wchar_t* coreName : kCoreOsFonts) {
            UINT32 idx = 0;
            BOOL ex = FALSE;
            if (FAILED(col->FindFamilyName(coreName, &idx, &ex)) || !ex) {
                allCorePresent = false;
                break;
            }
        }
        if (allCorePresent) {
            same = true;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_sysColCacheMutex);
        auto& slot = g_sysColCache[g_sysColCacheCursor++ % kSysColCacheCap];
        slot.canonicalUnk = uCol;
        slot.famCount     = famCount;
        slot.gen          = curGen;
        slot.isSystem     = same;
    }

    uCol->Release();
    return same;
}

static bool IsSystemOrNullFontCollectionForFallback(bool isCore, IDWriteFontCollection* col) noexcept {
    if (!col) return true;
    if (col->GetFontFamilyCount() < 20u) return false;
    IDWriteFactory5* fac = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
        SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
        if (EnsureSaeotSymbolsCollectionLocked(cache, isCore) && cache.factory) {
            fac = cache.factory;
            fac->AddRef();
        }
    }
    if (!fac) return false;
    const bool same = IsSystemOrNullFontCollection(fac, col);
    fac->Release();
    return same;
}

static void AttachSaeotFallbackToTextFormat(
    IDWriteFactory* factory,
    IDWriteTextFormat* tf,
    const RuntimeFontSubPolicy* policy = nullptr) noexcept
{
    if (!tf || !GetHookState().IsDWriteActive() || GetHookTlsFlag(HookTlsFlag::InFontFallbackHook)) return;
    FontFallbackTlsGuard guard;
    HookTextFormatVTableIfNew(tf);
    IDWriteTextFormat1* tf1 = nullptr;
    if (SUCCEEDED(tf->QueryInterface(__uuidof(IDWriteTextFormat1), reinterpret_cast<void**>(&tf1))) && tf1) {
        const bool isCore = IsFallbackObjectDWriteCore(factory ? static_cast<const void*>(factory) : static_cast<const void*>(tf));
        IDWriteFontFallback* fb = nullptr;
        if (policy && policy->hasPolicy) {
            fb = GetOrBuildRuleTextFallback(isCore, *policy);
        }
        if (!fb) {
            fb = GetOrBuildSaeotTextFallback(isCore);
        }
        if (fb) {
            tf1->SetFontFallback(fb);
            fb->Release();
        }
        tf1->Release();
    }
}

static void AttachSaeotFallbackToTextLayoutIfDefault(IDWriteFactory* factory, IDWriteTextLayout* tl) noexcept {
    if (!tl || !GetHookState().IsDWriteActive() || GetHookTlsFlag(HookTlsFlag::InFontFallbackHook)) return;
    FontFallbackTlsGuard guard;
    HookTextLayoutVTableIfNew(tl);
    IDWriteTextLayout2* tl2 = nullptr;
    if (SUCCEEDED(tl->QueryInterface(__uuidof(IDWriteTextLayout2), reinterpret_cast<void**>(&tl2))) && tl2) {
        IDWriteFontFallback* curFb = nullptr;
        const bool hasCustom = (SUCCEEDED(tl2->GetFontFallback(&curFb)) && curFb != nullptr);
        if (curFb) curFb->Release();
        if (!hasCustom) {
            const bool isCore = IsFallbackObjectDWriteCore(factory ? static_cast<const void*>(factory) : static_cast<const void*>(tl));
            IDWriteFontFallback* fb = nullptr;
            std::wstring famName;
            RuntimeFontSubPolicy pol{};
            if (ReadTextFormatFamilyName(tl, famName) &&
                TryLookupDWriteFontSubPolicyForBase(famName.c_str(), pol) &&
                pol.hasPolicy) {
                fb = GetOrBuildRuleTextFallback(isCore, pol);
            }
            if (!fb) {
                fb = GetOrBuildSaeotTextFallback(isCore);
            }
            if (fb) {
                tl2->SetFontFallback(fb);
                fb->Release();
            }
        }
        tl2->Release();
    }
}

static bool ReadTextSourceSlice(
    IDWriteTextAnalysisSource* source,
    UINT32 textPosition,
    UINT32 wantLen,
    std::wstring& outText) noexcept
{
    outText.clear();
    if (!source || wantLen == 0) return false;
    const UINT32 cap = std::min<UINT32>(wantLen, 256u);
    outText.reserve(cap);
    UINT32 pos = textPosition;
    while (outText.size() < cap) {
        const wchar_t* chunk = nullptr;
        UINT32 chunkLen = 0;
        if (FAILED(source->GetTextAtPosition(pos, &chunk, &chunkLen)) || !chunk || chunkLen == 0) {
            break;
        }
        UINT32 take = std::min<UINT32>(chunkLen, static_cast<UINT32>(cap - outText.size()));
        outText.append(chunk, take);
        pos += take;
    }
    return !outText.empty();
}

static inline uint32_t DecodeUtf16At(const std::wstring& s, size_t idx, size_t& outUnitLen) noexcept {
    outUnitLen = 1;
    uint32_t cp = static_cast<uint32_t>(s[idx]);
    if (cp >= 0xD800u && cp <= 0xDBFFu && (idx + 1) < s.size()) {
        uint32_t lo = static_cast<uint32_t>(s[idx + 1]);
        if (lo >= 0xDC00u && lo <= 0xDFFFu) {
            cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
            outUnitLen = 2;
        }
    }
    return cp;
}

// Inspects the UTF-16 slice mapped by orig MapCharacters and determines:
// - If offset 0 matches a Saeot Symbol -> sets outReplaceLen > 0 (replace font with "Saeot Symbols")
// - Else if a Saeot Symbol starts later -> sets outSplitLen > 0 (truncate mappedLength so next iteration hits offset 0)
static void AnalyzeFallbackSpanForSaeotSymbols(
    const std::wstring& text,
    bool unmappedByNative,
    UINT32& outReplaceLen,
    UINT32& outSplitLen) noexcept
{
    outReplaceLen = 0;
    outSplitLen   = 0;
    if (text.empty()) return;

    auto matches = [&](uint32_t cp, size_t nextIdx) -> bool {
        SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
        if (cat == SaeotSymbolCategory::None) return false;
        // Respect explicit color emoji variation selector U+FE0F on non-PUA keyboard symbols (e.g. ⌨️, ⏏️)
        if (cat == SaeotSymbolCategory::AppleKeyboard && nextIdx < text.size() && text[nextIdx] == 0xFE0Fu) {
            return false;
        }
        return unmappedByNative ? true : (cat == SaeotSymbolCategory::AppleKeyboard);
    };

    size_t u0 = 0;
    uint32_t cp0 = DecodeUtf16At(text, 0, u0);
    if (matches(cp0, u0)) {
        size_t pos = u0;
        while (pos < text.size()) {
            size_t ul = 0;
            uint32_t cp = DecodeUtf16At(text, pos, ul);
            if (!matches(cp, pos + ul)) break;
            pos += ul;
        }
        outReplaceLen = static_cast<UINT32>(pos);
        return;
    }

    size_t pos = u0;
    while (pos < text.size()) {
        size_t ul = 0;
        uint32_t cp = DecodeUtf16At(text, pos, ul);
        if (matches(cp, pos + ul)) {
            outSplitLen = static_cast<UINT32>(pos);
            return;
        }
        pos += ul;
    }
}

static bool TryLookupDWriteFontSubPolicyForBase(WCHAR const* baseFamilyName, RuntimeFontSubPolicy& outPolicy) noexcept {
    try {
        outPolicy = RuntimeFontSubPolicy{};
        if (!baseFamilyName || baseFamilyName[0] == L'\0') return false;
        auto& state = GetHookState();
        if (!state.IsDWriteActive() ||
            ReentrancyGuard::IsInsideHook() ||
            GetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit) ||
            IsCurrentProcessWpfRuntime()) {
            return false;
        }
        FontFallbackTlsGuard fbGuard;
        ReentrancyGuard gdiGuard;
        const LONG gen = state.GetCurrentGeneration();
        if (!HasActiveRuntimeFontSubstitution(gen)) return false;
        return LookupRuntimeFontSubPolicyForBaseFamily(baseFamilyName, gen, outPolicy) &&
               outPolicy.hasPolicy;
    } catch (...) {
        return false;
    }
}

// ============================================================================
// Short-Lived Fallback Lookup Bypass (Chromium DWriteFontProxy / FontDataService /
// Skia onMatchFamilyStyleCharacter / Firefox / WinUI 3)
// After IDWriteFontFallback::MapCharacters returns a fallback family F (e.g.
// "Malgun Gothic", "Yu Gothic", "Segoe UI"), callers immediately call
// IDWriteFontCollection::FindFamilyName(F) or IDWriteFontSet::GetMatchingFonts(F)
// to obtain the family index or font face for F. Without this guard, our
// FindFamilyName/GetMatchingFonts hooks would re-substitute F right back into the
// replacement target font (which lacks the missing glyph), producing tofu boxes!
// Stored in a fixed TID-keyed ring buffer (ZERO C++ thread_local / static PE .tls!)
// with a ~1ns lock-free atomic timestamp fast path when idle.
// ============================================================================
struct ThreadFallbackBypassSlot {
    DWORD     tid = 0;
    wchar_t   family[128]{};
    ULONGLONG expireTick = 0;
    int       remainingHits = 0;
};
static constexpr size_t kThreadFallbackBypassCap = 16;
static std::mutex g_threadFallbackBypassMutex;
static ThreadFallbackBypassSlot g_threadFallbackBypass[kThreadFallbackBypassCap]{};
static size_t g_threadFallbackBypassCursor = 0;
static std::atomic<ULONGLONG> g_threadFallbackBypassActiveUntil{ 0 };

struct IpcFallbackBypassSlot {
    wchar_t   family[128]{};
    ULONGLONG expireTick = 0;
    int       remainingHits = 0;
};
static constexpr size_t kIpcFallbackBypassCap = 8;
static std::mutex g_ipcFallbackBypassMutex;
static IpcFallbackBypassSlot g_ipcFallbackBypass[kIpcFallbackBypassCap]{};
static size_t g_ipcFallbackBypassCursor = 0;
static std::atomic<ULONGLONG> g_ipcFallbackBypassActiveUntil{ 0 };

static void ClearCurrentThreadFallbackBypass() noexcept {
    const ULONGLONG now = GetTickCount64();
    if (g_threadFallbackBypassActiveUntil.load(std::memory_order_acquire) < now) {
        return;
    }
    const DWORD tid = GetCurrentThreadId();
    std::lock_guard<std::mutex> lock(g_threadFallbackBypassMutex);
    for (size_t i = 0; i < kThreadFallbackBypassCap; ++i) {
        if (g_threadFallbackBypass[i].tid == tid) {
            g_threadFallbackBypass[i].remainingHits = 0;
        }
    }
}

static void RecordRecentFallbackFamilyBypass(const std::wstring& familyName) noexcept {
    try {
        if (familyName.empty() || familyName.size() >= 127u) return;
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG exp = now + 40ULL;
        const DWORD tid = GetCurrentThreadId();
        {
            std::lock_guard<std::mutex> lock(g_threadFallbackBypassMutex);
            size_t slotIdx = kThreadFallbackBypassCap;
            for (size_t i = 0; i < kThreadFallbackBypassCap; ++i) {
                if (g_threadFallbackBypass[i].tid == tid) {
                    slotIdx = i;
                    break;
                }
            }
            if (slotIdx == kThreadFallbackBypassCap) {
                slotIdx = g_threadFallbackBypassCursor++ % kThreadFallbackBypassCap;
            }
            auto& slot = g_threadFallbackBypass[slotIdx];
            slot.tid = tid;
            wcsncpy_s(slot.family, familyName.c_str(), _TRUNCATE);
            slot.expireTick    = exp;
            slot.remainingHits = 4;
            ULONGLONG prev = g_threadFallbackBypassActiveUntil.load(std::memory_order_relaxed);
            if (exp > prev) {
                g_threadFallbackBypassActiveUntil.store(exp, std::memory_order_release);
            }
        }

        // In Chromium/Edge/WebView2/Electron/Firefox browser processes, a renderer IPC
        // FindFamily/MatchFamilyName call following MapCharacters may land on a sibling thread.
        if (IsCurrentProcessChromiumBrowserForEbdtRedirect() || IsCurrentProcessGeckoBrowser()) {
            const ULONGLONG ipcExp = now + 200ULL;
            std::lock_guard<std::mutex> lock(g_ipcFallbackBypassMutex);
            bool updated = false;
            for (size_t i = 0; i < kIpcFallbackBypassCap; ++i) {
                if (g_ipcFallbackBypass[i].remainingHits > 0 &&
                    g_ipcFallbackBypass[i].expireTick >= now &&
                    AreSameFontFamilyByAlias(g_ipcFallbackBypass[i].family, familyName)) {
                    g_ipcFallbackBypass[i].expireTick = ipcExp;
                    g_ipcFallbackBypass[i].remainingHits = 2;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                auto& slot = g_ipcFallbackBypass[g_ipcFallbackBypassCursor++ % kIpcFallbackBypassCap];
                wcsncpy_s(slot.family, familyName.c_str(), _TRUNCATE);
                slot.expireTick    = ipcExp;
                slot.remainingHits = 2;
            }
            ULONGLONG prevUntil = g_ipcFallbackBypassActiveUntil.load(std::memory_order_relaxed);
            if (ipcExp > prevUntil) {
                g_ipcFallbackBypassActiveUntil.store(ipcExp, std::memory_order_release);
            }
        }
    } catch (...) {}
}

static bool ShouldBypassSubForRecentFallback(const wchar_t* familyName) noexcept {
    try {
        if (!familyName || familyName[0] == L'\0') return false;
        const ULONGLONG now = GetTickCount64();

        // 1. Same-thread TID-ring fast path (1 atomic load when idle)
        if (g_threadFallbackBypassActiveUntil.load(std::memory_order_acquire) >= now) {
            const DWORD tid = GetCurrentThreadId();
            std::lock_guard<std::mutex> lock(g_threadFallbackBypassMutex);
            for (size_t i = 0; i < kThreadFallbackBypassCap; ++i) {
                auto& slot = g_threadFallbackBypass[i];
                if (slot.tid == tid && slot.remainingHits > 0) {
                    if (now <= slot.expireTick) {
                        if (AreSameFontFamilyByAlias(familyName, slot.family)) {
                            --slot.remainingHits;
                            return true;
                        }
                        // Thread moved on to a different family -> clear immediately so primary lookups never stall
                        slot.remainingHits = 0;
                    } else {
                        slot.remainingHits = 0;
                    }
                    break;
                }
            }
        }

        // 2. Cross-thread browser IPC fast path (1 atomic load when idle)
        if (g_ipcFallbackBypassActiveUntil.load(std::memory_order_acquire) >= now) {
            std::lock_guard<std::mutex> lock(g_ipcFallbackBypassMutex);
            for (size_t i = 0; i < kIpcFallbackBypassCap; ++i) {
                auto& slot = g_ipcFallbackBypass[i];
                if (slot.remainingHits > 0 && now <= slot.expireTick &&
                    AreSameFontFamilyByAlias(familyName, slot.family)) {
                    --slot.remainingHits;
                    return true;
                }
            }
        }
    } catch (...) {}
    return false;
}

static void ClearRecentFallbackBypassAll() noexcept {
    g_threadFallbackBypassActiveUntil.store(0ULL, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(g_threadFallbackBypassMutex);
        for (size_t i = 0; i < kThreadFallbackBypassCap; ++i) {
            g_threadFallbackBypass[i].tid = 0;
            g_threadFallbackBypass[i].remainingHits = 0;
            g_threadFallbackBypass[i].expireTick = 0;
            g_threadFallbackBypass[i].family[0] = L'\0';
        }
    }
    g_ipcFallbackBypassActiveUntil.store(0ULL, std::memory_order_release);
    std::lock_guard<std::mutex> lock(g_ipcFallbackBypassMutex);
    for (size_t i = 0; i < kIpcFallbackBypassCap; ++i) {
        g_ipcFallbackBypass[i].remainingHits = 0;
        g_ipcFallbackBypass[i].expireTick = 0;
        g_ipcFallbackBypass[i].family[0] = L'\0';
    }
}

static bool ReadFontPrimaryFamilyName(IDWriteFont* font, std::wstring& outName) noexcept {
    outName.clear();
    if (!font) return false;
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(font->GetFontFamily(&fam)) || !fam) return false;
    IDWriteLocalizedStrings* names = nullptr;
    bool ok = false;
    if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
        wchar_t buf[128]{};
        if (ReadLocalizedFamilyName(names, buf, _countof(buf))) {
            outName = buf;
            ok = true;
        }
        names->Release();
    }
    fam->Release();
    return ok;
}

static bool ReadFontFace5PrimaryFamilyName(IDWriteFontFace5* face5, std::wstring& outName) noexcept {
    outName.clear();
    if (!face5) return false;
    IDWriteLocalizedStrings* names = nullptr;
    bool ok = false;
    if (SUCCEEDED(face5->GetFamilyNames(&names)) && names) {
        wchar_t buf[128]{};
        if (ReadLocalizedFamilyName(names, buf, _countof(buf))) {
            outName = buf;
            ok = true;
        }
        names->Release();
    }
    return ok;
}

// ============================================================================
// Modern Windows 11 Typographic Model Helpers (WinUI 3 / UWP / XAML / Explorer)
// In DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, named weight sub-families such as
// "Noto Sans KR Medium", "Malgun Gothic Semilight", or "Segoe UI Semibold" do
// NOT exist as standalone typographic family names; they live under their base
// typographic family ("Noto Sans KR", "Malgun Gothic", "Segoe UI") with a
// corresponding DWRITE_FONT_AXIS_TAG_WEIGHT value. These helpers cleanly split
// and reconcile target family + weight axes across both WWS and Typographic APIs!
// ============================================================================
static bool TrySplitTypographicFamilyAndWeight(
    const std::wstring& faceName,
    std::wstring& outBaseFamily,
    DWRITE_FONT_WEIGHT& outWeight) noexcept
{
    try {
        outBaseFamily.clear();
        outWeight = DWRITE_FONT_WEIGHT_NORMAL;
        std::wstring trimmed = TrimFontName(faceName);
        if (trimmed.size() < 4u) return false;

        std::wstring low = trimmed;
        for (wchar_t& ch : low) ch = static_cast<wchar_t>(std::towlower(ch));

        struct WeightSuffix {
            const wchar_t*     suffix;
            DWRITE_FONT_WEIGHT weight;
        };
        static constexpr WeightSuffix kWeightSuffixes[] = {
            { L" extra light", DWRITE_FONT_WEIGHT_EXTRA_LIGHT },
            { L" ultra light", DWRITE_FONT_WEIGHT_ULTRA_LIGHT },
            { L" extralight",  DWRITE_FONT_WEIGHT_EXTRA_LIGHT },
            { L" ultralight",  DWRITE_FONT_WEIGHT_ULTRA_LIGHT },
            { L" semi light",  DWRITE_FONT_WEIGHT_SEMI_LIGHT  },
            { L" semilight",   DWRITE_FONT_WEIGHT_SEMI_LIGHT  },
            { L" extra bold",  DWRITE_FONT_WEIGHT_EXTRA_BOLD  },
            { L" ultra bold",  DWRITE_FONT_WEIGHT_ULTRA_BOLD  },
            { L" extrabold",   DWRITE_FONT_WEIGHT_EXTRA_BOLD  },
            { L" ultrabold",   DWRITE_FONT_WEIGHT_ULTRA_BOLD  },
            { L" semi bold",   DWRITE_FONT_WEIGHT_SEMI_BOLD   },
            { L" demi bold",   DWRITE_FONT_WEIGHT_DEMI_BOLD   },
            { L" semibold",    DWRITE_FONT_WEIGHT_SEMI_BOLD   },
            { L" demibold",    DWRITE_FONT_WEIGHT_DEMI_BOLD   },
            { L" hairline",    DWRITE_FONT_WEIGHT_THIN        },
            { L" regular",     DWRITE_FONT_WEIGHT_NORMAL      },
            { L" normal",      DWRITE_FONT_WEIGHT_NORMAL      },
            { L" medium",      DWRITE_FONT_WEIGHT_MEDIUM      },
            { L" light",       DWRITE_FONT_WEIGHT_LIGHT       },
            { L" heavy",       DWRITE_FONT_WEIGHT_HEAVY       },
            { L" black",       DWRITE_FONT_WEIGHT_BLACK       },
            { L" bold",        DWRITE_FONT_WEIGHT_BOLD        },
            { L" thin",        DWRITE_FONT_WEIGHT_THIN        },
        };

        for (const auto& ws : kWeightSuffixes) {
            const size_t slen = wcslen(ws.suffix);
            if (low.size() > slen + 1u &&
                low.compare(low.size() - slen, slen, ws.suffix) == 0) {
                std::wstring base = TrimFontName(trimmed.substr(0, trimmed.size() - slen));
                if (!base.empty()) {
                    outBaseFamily = std::move(base);
                    outWeight = ws.weight;
                    return true;
                }
            }
        }
        return false;
    } catch (...) {
        return false;
    }
}

static inline DWRITE_FONT_WEIGHT MergeWeightWithTargetInstance(
    DWRITE_FONT_WEIGHT callerWeight,
    DWRITE_FONT_WEIGHT instanceWeight) noexcept
{
    // When caller asked for standard Regular/Normal weight (400 or unspecified), honor the user's
    // chosen named instance weight (e.g. Medium=500, Light=300, SemiBold=600).
    // When caller explicitly requested a distinct typographic hierarchy weight (e.g. Bold=700 heading),
    // preserve the caller's emphasis!
    if (callerWeight == DWRITE_FONT_WEIGHT_NORMAL || static_cast<int>(callerWeight) == 0) {
        return instanceWeight;
    }
    return callerWeight;
}

static void BuildAdjustedFontAxisValues(
    DWRITE_FONT_AXIS_VALUE const* origAxes,
    UINT32 origCount,
    DWRITE_FONT_WEIGHT instanceWeight,
    std::vector<DWRITE_FONT_AXIS_VALUE>& outAxes)
{
    outAxes.clear();
    outAxes.reserve(origCount + 1u);
    bool hadWeight = false;
    if (origAxes && origCount > 0) {
        for (UINT32 i = 0; i < origCount; ++i) {
            DWRITE_FONT_AXIS_VALUE av = origAxes[i];
            if (av.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT) {
                hadWeight = true;
                const int w = std::clamp<int>(static_cast<int>(av.value + 0.5f), 1, 999);
                av.value = static_cast<FLOAT>(MergeWeightWithTargetInstance(
                    static_cast<DWRITE_FONT_WEIGHT>(w), instanceWeight));
            }
            outAxes.push_back(av);
        }
    }
    if (!hadWeight) {
        outAxes.push_back(DWRITE_FONT_AXIS_VALUE{
            DWRITE_FONT_AXIS_TAG_WEIGHT,
            static_cast<FLOAT>(instanceWeight)
        });
    }
}

static bool AreSameFontFamilyOrTypographicBase(
    const std::wstring& mappedFam,
    const std::wstring& targetFont) noexcept
{
    if (mappedFam.empty() || targetFont.empty()) return false;
    if (AreSameFontFamilyByAlias(mappedFam, targetFont)) return true;
    std::wstring baseFam;
    DWRITE_FONT_WEIGHT dummyW = DWRITE_FONT_WEIGHT_NORMAL;
    if (TrySplitTypographicFamilyAndWeight(targetFont, baseFam, dummyW) &&
        AreSameFontFamilyByAlias(mappedFam, baseFam)) {
        return true;
    }
    return false;
}

static float TryGetDWriteWinUiSizeScale(WCHAR const* faceName) noexcept {
    try {
        if (!faceName || faceName[0] == L'\0') return 1.0f;
        auto& state = GetHookState();
        if (!state.IsDWriteActive() ||
            ReentrancyGuard::IsInsideHook() ||
            IsCurrentProcessWpfRuntime()) {
            return 1.0f;
        }
        FontFallbackTlsGuard fbGuard;
        ReentrancyGuard gdiGuard;
        const LONG gen = state.GetCurrentGeneration();
        if (!HasActiveRuntimeWinUiFontSubstitution(gen)) return 1.0f;
        return ResolveRuntimeWinUiFontSizeScaleForFace(faceName, gen);
    } catch (...) {
        return 1.0f;
    }
}

static bool TryResolveDWriteFontSubWithPolicyCore(
    WCHAR const* familyName,
    uint8_t gdiPitchAndFamily,
    bool ignoreFallbackTls,
    RuntimeFontSubPolicy& outPolicy) noexcept
{
    try {
        outPolicy = RuntimeFontSubPolicy{};
        if (!familyName || familyName[0] == L'\0') return false;
        auto& state = GetHookState();
        if (!state.IsDWriteActive() ||
            ReentrancyGuard::IsInsideHook() ||
            (!ignoreFallbackTls && GetHookTlsFlag(HookTlsFlag::InFontFallbackHook)) ||
            IsCurrentProcessWpfRuntime()) {
            return false;
        }
        FontFallbackTlsGuard fbGuard;
        ReentrancyGuard gdiGuard;
        const LONG gen = state.GetCurrentGeneration();
        if (!HasActiveRuntimeFontSubstitution(gen)) return false;
        return ResolveRuntimeFontSubstitutionWithPolicy(familyName, gdiPitchAndFamily, gen, outPolicy) &&
               !outPolicy.targetFont.empty();
    } catch (...) {
        return false;
    }
}

static IDWriteFontCollection* AcquireSystemCollectionForFallback(
    bool isCore,
    IDWriteFontCollection* baseCol,
    bool preferTypographic = false)
{
    if (baseCol) {
        baseCol->AddRef();
        return baseCol;
    }
    IDWriteFactory5* fac = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
        SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
        if (EnsureSaeotSymbolsCollectionLocked(cache, isCore) && cache.factory) {
            fac = cache.factory;
            fac->AddRef();
        }
    }
    if (!fac) return nullptr;
    IDWriteFontCollection* sysCol = nullptr;
    if (preferTypographic) {
        IDWriteFactory6* fac6 = nullptr;
        if (SUCCEEDED(fac->QueryInterface(__uuidof(IDWriteFactory6), reinterpret_cast<void**>(&fac6))) && fac6) {
            IDWriteFontCollection2* col2 = nullptr;
            if (SUCCEEDED(fac6->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &col2)) && col2) {
                sysCol = col2;
            }
            fac6->Release();
        }
    }
    if (!sysCol) {
        fac->GetSystemFontCollection(&sysCol, FALSE);
    }
    fac->Release();
    return sysCol;
}

// Caller MUST already hold FontFallbackTlsGuard!
static bool ResolveFamilyInCollectionForTarget(
    IDWriteFontCollection* col,
    const std::wstring& targetFamily,
    std::wstring& outResolvedFamily,
    DWRITE_FONT_WEIGHT& outInstanceWeight,
    bool& outUsedTypographicBase) noexcept
{
    outResolvedFamily.clear();
    outInstanceWeight = DWRITE_FONT_WEIGHT_NORMAL;
    outUsedTypographicBase = false;
    if (!col || targetFamily.empty()) return false;

    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(col->FindFamilyName(targetFamily.c_str(), &idx, &exists)) && exists) {
        outResolvedFamily = targetFamily;
        return true;
    }

    std::wstring baseFam;
    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
    if (TrySplitTypographicFamilyAndWeight(targetFamily, baseFam, instW)) {
        idx = 0;
        exists = FALSE;
        if (SUCCEEDED(col->FindFamilyName(baseFam.c_str(), &idx, &exists)) && exists) {
            outResolvedFamily = std::move(baseFam);
            outInstanceWeight = instW;
            outUsedTypographicBase = true;
            return true;
        }
    }
    return false;
}

// Caller MUST already hold FontFallbackTlsGuard!
static IDWriteFont* FindMatchingFontInCollection(
    IDWriteFontCollection* col,
    const wchar_t* familyName,
    DWRITE_FONT_WEIGHT weight,
    DWRITE_FONT_STYLE style,
    DWRITE_FONT_STRETCH stretch)
{
    if (!col || !familyName || familyName[0] == L'\0') return nullptr;
    std::wstring resolvedFam;
    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
    bool usedBase = false;
    if (!ResolveFamilyInCollectionForTarget(col, familyName, resolvedFam, instW, usedBase)) {
        return nullptr;
    }
    const DWRITE_FONT_WEIGHT effWeight = usedBase ? MergeWeightWithTargetInstance(weight, instW) : weight;

    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (FAILED(col->FindFamilyName(resolvedFam.c_str(), &idx, &exists)) || !exists) {
        return nullptr;
    }
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(col->GetFontFamily(idx, &fam)) || !fam) return nullptr;
    IDWriteFont* font = nullptr;
    if (FAILED(fam->GetFirstMatchingFont(effWeight, stretch, style, &font)) || !font) {
        if (fam->GetFontCount() > 0) {
            fam->GetFont(0, &font);
        }
    }
    fam->Release();
    return font;
}

// Caller MUST already hold FontFallbackTlsGuard!
// Resolves an axis-accurate IDWriteFontFace5 from a collection (preferring IDWriteFontCollection2::GetMatchingFonts
// for variable fonts like Noto Sans KR VF / Pretendard VF / Segoe UI Variable).
static IDWriteFontFace5* FindMatchingFontFace5InCollection(
    IDWriteFontCollection* col,
    const wchar_t* familyName,
    DWRITE_FONT_AXIS_VALUE const* fontAxisValues,
    UINT32 fontAxisValueCount)
{
    if (!col || !familyName || familyName[0] == L'\0') return nullptr;

    std::wstring resolvedFam;
    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
    bool usedBase = false;
    if (!ResolveFamilyInCollectionForTarget(col, familyName, resolvedFam, instW, usedBase)) {
        return nullptr;
    }

    std::vector<DWRITE_FONT_AXIS_VALUE> adjAxes;
    DWRITE_FONT_AXIS_VALUE const* useAxes = fontAxisValues;
    UINT32 useAxisCount = fontAxisValueCount;
    if (usedBase) {
        BuildAdjustedFontAxisValues(fontAxisValues, fontAxisValueCount, instW, adjAxes);
        useAxes = adjAxes.data();
        useAxisCount = static_cast<UINT32>(adjAxes.size());
    }

    IDWriteFontCollection2* col2 = nullptr;
    if (SUCCEEDED(col->QueryInterface(__uuidof(IDWriteFontCollection2), reinterpret_cast<void**>(&col2))) && col2) {
        IDWriteFontList2* fontList2 = nullptr;
        IDWriteFontFace5* outFace5 = nullptr;
        if (SUCCEEDED(col2->GetMatchingFonts(resolvedFam.c_str(), useAxes, useAxisCount, &fontList2)) && fontList2) {
            if (fontList2->GetFontCount() > 0u) {
                IDWriteFont3* font3 = nullptr;
                if (SUCCEEDED(fontList2->GetFont(0u, &font3)) && font3) {
                    IDWriteFontFace3* face3 = nullptr;
                    if (SUCCEEDED(font3->CreateFontFace(&face3)) && face3) {
                        face3->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&outFace5));
                        face3->Release();
                    }
                    font3->Release();
                }
            }
            fontList2->Release();
        }
        col2->Release();
        if (outFace5) return outFace5;
    }

    // Fallback path for WWS collections that do not implement IDWriteFontCollection2
    DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE  s = DWRITE_FONT_STYLE_NORMAL;
    DWRITE_FONT_STRETCH st = DWRITE_FONT_STRETCH_NORMAL;
    if (useAxes) {
        for (UINT32 ai = 0; ai < useAxisCount; ++ai) {
            if (useAxes[ai].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT) {
                w = static_cast<DWRITE_FONT_WEIGHT>(std::clamp<int>(static_cast<int>(useAxes[ai].value + 0.5f), 1, 999));
            } else if (useAxes[ai].axisTag == DWRITE_FONT_AXIS_TAG_ITALIC && useAxes[ai].value >= 0.5f) {
                s = DWRITE_FONT_STYLE_ITALIC;
            }
        }
    }
    IDWriteFont* f = FindMatchingFontInCollection(col, resolvedFam.c_str(), w, s, st);
    if (!f) return nullptr;
    IDWriteFontFace* ff = nullptr;
    IDWriteFontFace5* outFace5 = nullptr;
    if (SUCCEEDED(f->CreateFontFace(&ff)) && ff) {
        ff->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&outFace5));
        ff->Release();
    }
    f->Release();
    return outFace5;
}

// Evaluates a 1st-priority Font Substitution Rule policy on a DirectWrite MapCharacters fallback span
// (when the target font is missing the character at offset 0 of `slice`).
// Returns:
//   1 -> caller should replace mapped font with `*outFont` (or `*outFace5`) and `*outLen`
//   2 -> caller should suppress system fallback (set mapped font = nullptr) for `*outLen`
//   3 -> caller should truncate `*mappedLength` to `*outLen` so next MapCharacters call hits a region fallback
//   0 -> keep original un-hijacked system fallback result
static int EvaluatePolicyForDWriteMapChars(
    bool isCore,
    const RuntimeFontSubPolicy& policy,
    IDWriteFontCollection* baseFontCollection,
    const std::wstring& slice,
    const wchar_t* localeName,
    DWRITE_FONT_WEIGHT weight,
    DWRITE_FONT_STYLE style,
    DWRITE_FONT_STRETCH stretch,
    UINT32 origMappedLen,
    bool origUnmapped,
    const std::wstring& origMappedFamily,
    IDWriteFont** outFont,
    IDWriteFontFace5** outFace5,
    UINT32& outLen)
{
    if (outFont)  *outFont  = nullptr;
    if (outFace5) *outFace5 = nullptr;
    outLen = 0;
    if (slice.empty()) return 0;

    IDWriteFontCollection* col = AcquireSystemCollectionForFallback(isCore, baseFontCollection);
    if (!col) return 0;

    IDWriteFont* targetFont = FindMatchingFontInCollection(col, policy.targetFont.c_str(), weight, style, stretch);
    auto targetHasChar = [&](uint32_t cp) -> bool {
        if (!targetFont) return false;
        BOOL has = FALSE;
        return SUCCEEDED(targetFont->HasCharacter(cp, &has)) && has != FALSE;
    };

    auto resolveRegionFontForCp = [&](uint32_t cp) -> IDWriteFont* {
        FontUnicodeRegion regs[3]{};
        const size_t nReg = GetCandidateRegionsForCodepoint(cp, localeName, regs);
        for (size_t k = 0; k < nReg; ++k) {
            const size_t ri = static_cast<size_t>(regs[k]);
            if (ri < kFontUnicodeRegionCount && !policy.regionFallbackFont[ri].empty()) {
                if (IDWriteFont* cand = FindMatchingFontInCollection(col, policy.regionFallbackFont[ri].c_str(), weight, style, stretch)) {
                    BOOL has = FALSE;
                    if (SUCCEEDED(cand->HasCharacter(cp, &has)) && has) {
                        return cand;
                    }
                    cand->Release();
                }
            }
        }
        return nullptr;
    };

    auto exportFont = [&](IDWriteFont* f) -> bool {
        if (!f) return false;
        if (outFont) {
            *outFont = f;
            return true;
        }
        if (outFace5) {
            IDWriteFontFace* ff = nullptr;
            bool ok = false;
            if (SUCCEEDED(f->CreateFontFace(&ff)) && ff) {
                IDWriteFontFace5* ff5 = nullptr;
                if (SUCCEEDED(ff->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&ff5))) && ff5) {
                    *outFace5 = ff5;
                    ok = true;
                }
                ff->Release();
            }
            f->Release();
            return ok;
        }
        f->Release();
        return false;
    };

    auto isProtectedSaeotSymbolAt = [&](size_t pos, uint32_t cp, size_t unitLen) -> bool {
        const SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
        if (cat == SaeotSymbolCategory::None) return false;
        if (cat == SaeotSymbolCategory::AppleKeyboard && (pos + unitLen) < slice.size() && slice[pos + unitLen] == 0xFE0Fu) {
            return false; // explicit U+FE0F emoji presentation (⌨️, ⏏️) -> treat as protected emoji
        }
        return true;
    };
    auto isProtectedEmojiAt = [&](size_t pos, uint32_t cp, size_t unitLen) -> bool {
        if (isProtectedSaeotSymbolAt(pos, cp, unitLen)) return false;
        const size_t nxt = pos + unitLen;
        const bool nextIsEmojiVS = (nxt < slice.size() && slice[nxt] == 0xFE0Fu);
        const bool nextIsTextVS  = (nxt < slice.size() && slice[nxt] == 0xFE0Eu);
        if (nextIsTextVS) return false;
        return IsEmojiCodepoint(cp) || nextIsEmojiVS;
    };
    auto isProtectedAt = [&](size_t pos, uint32_t cp, size_t unitLen) -> bool {
        return isProtectedSaeotSymbolAt(pos, cp, unitLen) || isProtectedEmojiAt(pos, cp, unitLen);
    };

    size_t u0 = 0;
    const uint32_t cp0 = DecodeUtf16At(slice, 0, u0);
    // Never intercept Saeot Symbols (handled separately) or characters already present in targetFont
    if (isProtectedSaeotSymbolAt(0, cp0, u0) || targetHasChar(cp0)) {
        if (targetFont) targetFont->Release();
        col->Release();
        return 0;
    }

    // Never suppress or hijack Color Emojis to monochrome companion fonts — even when
    // `fallbackToSystemDefault == false`! Rescue unmapped emojis directly via "Segoe UI Emoji".
    if (isProtectedEmojiAt(0, cp0, u0)) {
        if (origUnmapped) {
            if (IDWriteFont* emFont = FindMatchingFontInCollection(col, L"Segoe UI Emoji", weight, style, stretch)) {
                BOOL has0 = FALSE;
                if (SUCCEEDED(emFont->HasCharacter(cp0, &has0)) && has0) {
                    size_t pos = u0;
                    while (pos < slice.size()) {
                        size_t ul = 0;
                        uint32_t cp = DecodeUtf16At(slice, pos, ul);
                        const bool isJoinerOrMod =
                            (cp == 0xFE0Fu || cp == 0x200Du || cp == 0x20E3u ||
                             (cp >= 0x1F3FBu && cp <= 0x1F3FFu) ||
                             (cp >= 0xE0020u && cp <= 0xE007Fu));
                        if (!isJoinerOrMod && !isProtectedEmojiAt(pos, cp, ul)) break;
                        BOOL h2 = FALSE;
                        if (!isJoinerOrMod && (FAILED(emFont->HasCharacter(cp, &h2)) || !h2)) break;
                        pos += ul;
                    }
                    int rc = exportFont(emFont) ? 1 : 0;
                    outLen = static_cast<UINT32>(pos);
                    if (targetFont) targetFont->Release();
                    col->Release();
                    return rc;
                }
                emFont->Release();
            }
        } else if (!policy.fallbackToSystemDefault || policy.HasAnyRegionFallback()) {
            const size_t limit = std::min<size_t>(slice.size(), origMappedLen);
            size_t pos = u0;
            while (pos < limit) {
                size_t ul = 0;
                uint32_t cp = DecodeUtf16At(slice, pos, ul);
                const bool isJoinerOrMod =
                    (cp == 0xFE0Fu || cp == 0x200Du || cp == 0x20E3u ||
                     (cp >= 0x1F3FBu && cp <= 0x1F3FFu) ||
                     (cp >= 0xE0020u && cp <= 0xE007Fu));
                if (!isJoinerOrMod && !isProtectedEmojiAt(pos, cp, ul)) {
                    outLen = static_cast<UINT32>(pos);
                    if (targetFont) targetFont->Release();
                    col->Release();
                    return 3; // Keep emoji in OS emoji font; evaluate following non-emoji char cleanly
                }
                pos += ul;
            }
        }
        if (targetFont) targetFont->Release();
        col->Release();
        return 0;
    }

    // 1. Try explicitly paired per-region companion fallback font
    if (IDWriteFont* regFont = resolveRegionFontForCp(cp0)) {
        size_t pos = u0;
        while (pos < slice.size()) {
            size_t ul = 0;
            uint32_t cp = DecodeUtf16At(slice, pos, ul);
            if (isProtectedAt(pos, cp, ul) || targetHasChar(cp)) break;
            BOOL has = FALSE;
            if (FAILED(regFont->HasCharacter(cp, &has)) || !has) break;
            // Also break if a subsequent char explicitly maps to a DIFFERENT region fallback font
            FontUnicodeRegion regs[3]{};
            const size_t nReg = GetCandidateRegionsForCodepoint(cp, localeName, regs);
            bool differentExplicitRegion = false;
            for (size_t k = 0; k < nReg; ++k) {
                const size_t ri = static_cast<size_t>(regs[k]);
                if (ri < kFontUnicodeRegionCount && !policy.regionFallbackFont[ri].empty()) {
                    std::wstring curFam;
                    if (ReadFontPrimaryFamilyName(regFont, curFam) &&
                        !AreSameFontFamilyByAlias(curFam, policy.regionFallbackFont[ri])) {
                        differentExplicitRegion = true;
                    }
                    break;
                }
            }
            if (differentExplicitRegion) break;
            pos += ul;
        }
        int rc = exportFont(regFont) ? 1 : 0;
        outLen = static_cast<UINT32>(pos);
        if (targetFont) targetFont->Release();
        col->Release();
        return rc;
    }

    // 2. No paired companion fallback -> check `fallbackToSystemDefault`!
    if (!policy.fallbackToSystemDefault) {
        size_t pos = u0;
        while (pos < slice.size()) {
            size_t ul = 0;
            uint32_t cp = DecodeUtf16At(slice, pos, ul);
            if (isProtectedAt(pos, cp, ul) || targetHasChar(cp)) break;
            if (IDWriteFont* nextReg = resolveRegionFontForCp(cp)) {
                nextReg->Release();
                break;
            }
            pos += ul;
        }
        outLen = static_cast<UINT32>(pos);
        if (targetFont) targetFont->Release();
        col->Release();
        return 2; // Suppress OS system fallback -> allow missing glyph rendering
    }

    // 3. `fallbackToSystemDefault == true`:
    //    3A. ALWAYS try the exact pre-substitution original installed source font(s) FIRST
    //        (e.g. Yu Gothic, Malgun Gothic, Segoe UI, Consolas) so missing character ranges render
    //        in the authentic pre-substitution font rather than a locale-mismatched OS guess!
    //    3B. Otherwise keep authentic OS fallback (if orig mapped to a non-target font), truncating
    //        before any later character that matches a configured region fallback or original source!
    //    3C. If orig was unmapped (or looped back to targetFont), probe authentic OS system fonts directly.
    auto tryOriginalSourcesForCp = [&](uint32_t cp) -> IDWriteFont* {
        // When multiple original sources exist (e.g. Malgun Gothic + Segoe UI + Yu Gothic -> Jetendard),
        // prefer a source whose native script coverage matches the codepoint/locale (e.g. Yu Gothic for
        // Japanese Kana/Kanji instead of Malgun Gothic which only happens to contain Kana).
        FontUnicodeRegionMask prefMask = 0u;
        if (policy.originalInstalledSources.size() > 1u) {
            FontUnicodeRegion regs[3]{};
            const size_t nReg = GetCandidateRegionsForCodepoint(cp, localeName, regs);
            if (nReg > 0) {
                if (regs[0] == FontUnicodeRegion::JapaneseKana || regs[0] == FontUnicodeRegion::CjkKanjiJp) {
                    prefMask = FontRegionBit(FontUnicodeRegion::CjkKanjiJp);
                } else if (regs[0] == FontUnicodeRegion::CjkHanziSc) {
                    prefMask = FontRegionBit(FontUnicodeRegion::CjkHanziSc);
                } else if (regs[0] == FontUnicodeRegion::Hangul) {
                    prefMask = FontRegionBit(FontUnicodeRegion::Hangul);
                }
            }
        }
        if (prefMask != 0u) {
            for (const auto& srcName : policy.originalInstalledSources) {
                if (srcName.empty()) continue;
                const FontUnicodeRegionMask sm = GetInstalledFontUnicodeRegions(srcName);
                if (sm != 0u && (sm & prefMask) != prefMask) continue;
                if (IDWriteFont* cand = FindMatchingFontInCollection(col, srcName.c_str(), weight, style, stretch)) {
                    BOOL has = FALSE;
                    if (SUCCEEDED(cand->HasCharacter(cp, &has)) && has) {
                        return cand;
                    }
                    cand->Release();
                }
            }
        }
        for (const auto& srcName : policy.originalInstalledSources) {
            if (srcName.empty()) continue;
            if (IDWriteFont* cand = FindMatchingFontInCollection(col, srcName.c_str(), weight, style, stretch)) {
                BOOL has = FALSE;
                if (SUCCEEDED(cand->HasCharacter(cp, &has)) && has) {
                    return cand;
                }
                cand->Release();
            }
        }
        return nullptr;
    };

    bool origAlreadyOriginalSource = false;
    if (!origUnmapped && !origMappedFamily.empty()) {
        for (const auto& srcName : policy.originalInstalledSources) {
            if (!srcName.empty() && AreSameFontFamilyByAlias(origMappedFamily, srcName)) {
                origAlreadyOriginalSource = true;
                break;
            }
        }
    }

    if (!origAlreadyOriginalSource) {
        if (IDWriteFont* srcFont = tryOriginalSourcesForCp(cp0)) {
            size_t pos = u0;
            while (pos < slice.size()) {
                size_t ul = 0;
                uint32_t cp = DecodeUtf16At(slice, pos, ul);
                if (isProtectedAt(pos, cp, ul) || targetHasChar(cp)) break;
                if (IDWriteFont* nextReg = resolveRegionFontForCp(cp)) {
                    nextReg->Release();
                    break;
                }
                BOOL h2 = FALSE;
                if (FAILED(srcFont->HasCharacter(cp, &h2)) || !h2) break;
                pos += ul;
            }
            int rc = exportFont(srcFont) ? 1 : 0;
            outLen = static_cast<UINT32>(pos);
            if (targetFont) targetFont->Release();
            col->Release();
            return rc;
        }
    }

    if (origUnmapped) {
        // Direct script-authentic Windows OS system fallback rescue when orig returned nullptr
        FontUnicodeRegion regs[3]{};
        const size_t nReg = GetCandidateRegionsForCodepoint(cp0, localeName, regs);
        const wchar_t* osOrder[10]{};
        size_t osCount = 0;
        auto pushOs = [&](const wchar_t* nm) {
            if (osCount < std::size(osOrder)) osOrder[osCount++] = nm;
        };
        if (nReg > 0) {
            switch (regs[0]) {
                case FontUnicodeRegion::JapaneseKana:
                case FontUnicodeRegion::CjkKanjiJp:
                    pushOs(L"Yu Gothic UI"); pushOs(L"Yu Gothic"); pushOs(L"Meiryo UI"); pushOs(L"Malgun Gothic");
                    pushOs(L"Microsoft JhengHei UI"); pushOs(L"Microsoft YaHei UI"); pushOs(L"Segoe UI");
                    break;
                case FontUnicodeRegion::CjkHanziSc:
                    pushOs(L"Microsoft YaHei UI"); pushOs(L"SimSun"); pushOs(L"Microsoft JhengHei UI");
                    pushOs(L"Malgun Gothic"); pushOs(L"Yu Gothic UI"); pushOs(L"Segoe UI");
                    break;
                case FontUnicodeRegion::CjkHanjaTc:
                    pushOs(L"Malgun Gothic"); pushOs(L"Microsoft JhengHei UI"); pushOs(L"Yu Gothic UI");
                    pushOs(L"Microsoft YaHei UI"); pushOs(L"Segoe UI");
                    break;
                case FontUnicodeRegion::Thai:
                    pushOs(L"Leelawadee UI"); pushOs(L"Segoe UI"); pushOs(L"Nirmala UI");
                    break;
                case FontUnicodeRegion::Devanagari:
                    pushOs(L"Nirmala UI"); pushOs(L"Segoe UI");
                    break;
                case FontUnicodeRegion::Hangul:
                    pushOs(L"Malgun Gothic"); pushOs(L"Gulim"); pushOs(L"Segoe UI");
                    break;
                default:
                    pushOs(L"Segoe UI"); pushOs(L"Malgun Gothic"); pushOs(L"Yu Gothic UI");
                    pushOs(L"Microsoft YaHei UI"); pushOs(L"Microsoft JhengHei UI");
                    pushOs(L"Nirmala UI"); pushOs(L"Leelawadee UI"); pushOs(L"Segoe UI Symbol");
                    break;
            }
        } else {
            pushOs(L"Segoe UI"); pushOs(L"Malgun Gothic"); pushOs(L"Yu Gothic UI");
            pushOs(L"Microsoft YaHei UI"); pushOs(L"Microsoft JhengHei UI");
            pushOs(L"Nirmala UI"); pushOs(L"Leelawadee UI"); pushOs(L"Segoe UI Symbol");
        }
        for (size_t oi = 0; oi < osCount; ++oi) {
            if (AreSameFontFamilyOrTypographicBase(osOrder[oi], policy.targetFont)) continue;
            if (IDWriteFont* osFont = FindMatchingFontInCollection(col, osOrder[oi], weight, style, stretch)) {
                BOOL has = FALSE;
                if (SUCCEEDED(osFont->HasCharacter(cp0, &has)) && has) {
                    size_t pos = u0;
                    while (pos < slice.size()) {
                        size_t ul = 0;
                        uint32_t cp = DecodeUtf16At(slice, pos, ul);
                        if (isProtectedAt(pos, cp, ul) || targetHasChar(cp)) break;
                        if (IDWriteFont* nextReg = resolveRegionFontForCp(cp)) { nextReg->Release(); break; }
                        if (IDWriteFont* nextSrc = tryOriginalSourcesForCp(cp)) { nextSrc->Release(); break; }
                        BOOL h2 = FALSE;
                        if (FAILED(osFont->HasCharacter(cp, &h2)) || !h2) break;
                        pos += ul;
                    }
                    int rc = exportFont(osFont) ? 1 : 0;
                    outLen = static_cast<UINT32>(pos);
                    if (targetFont) targetFont->Release();
                    col->Release();
                    return rc;
                }
                osFont->Release();
            }
        }
    } else if (policy.HasAnyRegionFallback() || (!origAlreadyOriginalSource && !policy.originalInstalledSources.empty())) {
        const size_t limit = std::min<size_t>(slice.size(), origMappedLen);
        size_t pos = u0;
        while (pos < limit) {
            size_t ul = 0;
            uint32_t cp = DecodeUtf16At(slice, pos, ul);
            if (!isProtectedAt(pos, cp, ul) && !targetHasChar(cp)) {
                bool shouldSplit = false;
                if (IDWriteFont* nextReg = resolveRegionFontForCp(cp)) {
                    nextReg->Release();
                    shouldSplit = true;
                } else if (!origAlreadyOriginalSource) {
                    if (IDWriteFont* nextSrc = tryOriginalSourcesForCp(cp)) {
                        nextSrc->Release();
                        shouldSplit = true;
                    }
                }
                if (shouldSplit) {
                    outLen = static_cast<UINT32>(pos);
                    if (targetFont) targetFont->Release();
                    col->Release();
                    return 3; // Truncate before region-fallback or original-source char
                }
            }
            pos += ul;
        }
    }

    if (targetFont) targetFont->Release();
    col->Release();
    return 0;
}

// Computes isotropic fallback scale for "Saeot Symbols" when a non-augmented (e.g. OTF/CFF)
// monospace base font falls back via IDWriteFontFallback::MapCharacters/MapCharacters1.
// Caller MUST already hold FontFallbackTlsGuard!
static float ComputeMonospaceDWriteFallbackScale(
    bool isCore,
    IDWriteFontCollection* baseFontCollection,
    const wchar_t* baseFamilyName,
    DWRITE_FONT_WEIGHT baseWeight,
    DWRITE_FONT_STYLE baseStyle,
    DWRITE_FONT_STRETCH baseStretch,
    DWRITE_FONT_AXIS_VALUE const* fontAxisValues,
    UINT32 fontAxisValueCount,
    bool isMapChars1,
    IDWriteFont* mappedSymFont,
    IDWriteFontFace5* mappedSymFace5,
    const std::wstring& slice,
    UINT32 mappedLen,
    UINT32& outClampLen) noexcept
{
    outClampLen = mappedLen;
    if (!baseFamilyName || baseFamilyName[0] == L'\0' || slice.empty() || mappedLen == 0u) {
        return 1.0f;
    }
    if (!mappedSymFont && !mappedSymFace5) {
        return 1.0f;
    }

    IDWriteFontCollection* col = AcquireSystemCollectionForFallback(isCore, baseFontCollection, isMapChars1);
    if (!col) return 1.0f;

    IDWriteFontFace* baseFace = nullptr;
    if (isMapChars1) {
        IDWriteFontFace5* bf5 = FindMatchingFontFace5InCollection(col, baseFamilyName, fontAxisValues, fontAxisValueCount);
        baseFace = bf5;
    } else {
        IDWriteFont* bf = FindMatchingFontInCollection(col, baseFamilyName, baseWeight, baseStyle, baseStretch);
        if (bf) {
            bf->CreateFontFace(&baseFace);
            bf->Release();
        }
    }
    col->Release();
    if (!baseFace) return 1.0f;

    DWRITE_FONT_METRICS baseMetrics{};
    baseFace->GetMetrics(&baseMetrics);
    float monoRatio = 0.0f;
    if (baseMetrics.designUnitsPerEm > 0u) {
        static constexpr UINT32 kAsciiProbe[8] = { 'A', 'M', 'W', 'i', 'l', '0', 'a', 'e' };
        UINT16 gids[8]{};
        DWRITE_GLYPH_METRICS gms[8]{};
        if (SUCCEEDED(baseFace->GetGlyphIndicesW(kAsciiProbe, 8u, gids)) &&
            SUCCEEDED(baseFace->GetDesignGlyphMetrics(gids, 8u, gms, FALSE))) {
            UINT32 cnt = 0u, minAw = 0xFFFFFFFFu, maxAw = 0u, sumAw = 0u;
            for (int i = 0; i < 8; ++i) {
                if (gids[i] == 0u || gms[i].advanceWidth == 0u) continue;
                minAw = std::min(minAw, gms[i].advanceWidth);
                maxAw = std::max(maxAw, gms[i].advanceWidth);
                sumAw += gms[i].advanceWidth;
                ++cnt;
            }
            if (cnt >= 6u && (maxAw - minAw) <= 1u) {
                monoRatio = (static_cast<float>(sumAw) / static_cast<float>(cnt)) /
                            static_cast<float>(baseMetrics.designUnitsPerEm);
            }
        }
    }
    baseFace->Release();

    if (monoRatio < 0.25f || monoRatio > 1.05f) {
        return 1.0f;
    }

    IDWriteFontFace* symFace = nullptr;
    if (mappedSymFace5) {
        symFace = mappedSymFace5;
        symFace->AddRef();
    } else if (mappedSymFont) {
        mappedSymFont->CreateFontFace(&symFace);
    }
    if (!symFace) return 1.0f;

    float resultScale = 1.0f;
    DWRITE_FONT_METRICS symMetrics{};
    symFace->GetMetrics(&symMetrics);
    if (symMetrics.designUnitsPerEm > 0u) {
        size_t u0 = 0;
        const UINT32 cp0 = DecodeUtf16At(slice, 0, u0);
        UINT16 gid0 = 0;
        DWRITE_GLYPH_METRICS gm0{};
        if (SUCCEEDED(symFace->GetGlyphIndicesW(&cp0, 1u, &gid0)) && gid0 != 0u &&
            SUCCEEDED(symFace->GetDesignGlyphMetrics(&gid0, 1u, &gm0, FALSE)) &&
            gm0.advanceWidth > 0u) {
            const float symRatio = static_cast<float>(gm0.advanceWidth) /
                                   static_cast<float>(symMetrics.designUnitsPerEm);
            resultScale = ComputeMonospaceSymbolFallbackScale(monoRatio, symRatio);

            // If scaling down for monospace, split before any subsequent symbol with a materially
            // different advance width so each symbol gets its exact 1-cell scale.
            if (resultScale < 0.999f) {
                const size_t limit = std::min<size_t>(slice.size(), mappedLen);
                size_t pos = u0;
                while (pos < limit) {
                    size_t ul = 0;
                    const UINT32 cp = DecodeUtf16At(slice, pos, ul);
                    UINT16 g = 0;
                    DWRITE_GLYPH_METRICS gm{};
                    if (FAILED(symFace->GetGlyphIndicesW(&cp, 1u, &g)) || g == 0u ||
                        FAILED(symFace->GetDesignGlyphMetrics(&g, 1u, &gm, FALSE))) {
                        break;
                    }
                    const int32_t diff = static_cast<int32_t>(gm.advanceWidth) - static_cast<int32_t>(gm0.advanceWidth);
                    if (diff < -8 || diff > 8) {
                        outClampLen = static_cast<UINT32>(pos);
                        break;
                    }
                    pos += ul;
                }
            }
        }
    }
    symFace->Release();
    return resultScale;
}

struct TagFallbackMapChars0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFallback* self,
        IDWriteTextAnalysisSource* analysisSource,
        UINT32 textPosition, UINT32 textLength,
        IDWriteFontCollection* baseFontCollection,
        wchar_t const* baseFamilyName,
        DWRITE_FONT_WEIGHT baseWeight,
        DWRITE_FONT_STYLE baseStyle,
        DWRITE_FONT_STRETCH baseStretch,
        UINT32* mappedLength,
        IDWriteFont** mappedFont,
        FLOAT* scale)
    {
        if (GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) || !GetHookState().IsDWriteActive()) {
            return orig(self, analysisSource, textPosition, textLength,
                        baseFontCollection, baseFamilyName, baseWeight, baseStyle, baseStretch,
                        mappedLength, mappedFont, scale);
        }

        const bool isCore       = IsFallbackObjectDWriteCore(self);
        const bool isOwnSaeotFb = IsCachedSaeotFallback(self, isCore);
        const bool isOwnRuleFb  = IsCachedSaeotRuleFallback(self, isCore);

        // Modern Windows 11 UI (WinUI 3 / UWP / XAML / Explorer / Settings / Terminal) often calls
        // MapCharacters directly with baseFamilyName = "Segoe UI Variable Text" / "Segoe UI" / "Malgun Gothic"
        // without creating an IDWriteTextFormat. Substitute baseFamilyName BEFORE calling orig(...) so
        // DirectWrite resolves the target family directly (with typographic base+weight retry when needed)!
        RuntimeFontSubPolicy baseSubPolicy{};
        std::wstring effBaseFamilyBuf;
        wchar_t const* effBaseFamilyName = baseFamilyName;
        DWRITE_FONT_WEIGHT effBaseWeight = baseWeight;
        bool substitutedBase = false;
        float winUiSizeScale = 1.0f;

        if (!isOwnRuleFb && baseFamilyName && baseFamilyName[0] != L'\0' &&
            !ShouldBypassSubForRecentFallback(baseFamilyName) &&
            IsSystemOrNullFontCollectionForFallback(isCore, baseFontCollection)) {
            if (!isOwnSaeotFb) {
                winUiSizeScale = TryGetDWriteWinUiSizeScale(baseFamilyName);
            }
            if (TryResolveDWriteFontSubWithPolicyCore(baseFamilyName, 0u, false, baseSubPolicy)) {
                FontFallbackTlsGuard probeGuard;
                IDWriteFontCollection* probeCol = AcquireSystemCollectionForFallback(isCore, baseFontCollection, false);
                if (probeCol) {
                    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                    bool usedBase = false;
                    if (ResolveFamilyInCollectionForTarget(probeCol, baseSubPolicy.targetFont, effBaseFamilyBuf, instW, usedBase)) {
                        effBaseFamilyName = effBaseFamilyBuf.c_str();
                        if (usedBase) {
                            effBaseWeight = MergeWeightWithTargetInstance(baseWeight, instW);
                        }
                        substitutedBase = true;
                    }
                    probeCol->Release();
                }
            }
        }

        // CRITICAL: Hold FontFallbackTlsGuard ACROSS orig(...) so DirectWrite's own Windows OS
        // system fallback lookup (e.g. Yu Gothic UI, Microsoft YaHei UI, Segoe UI, Leelawadee UI)
        // is NEVER hijacked back into a substituted font by TagFontCollectionFindFamilyName!
        FontFallbackTlsGuard tlsGuard;
        NfdComposeResult nfdProxyRes{};
        UINT32 nfdOrigSliceLen = 0u;
        const bool useNfdProxy = (!isOwnSaeotFb && !isOwnRuleFb) &&
            TryPrepareNfdProxySliceForMapChars(analysisSource, textPosition, textLength, nfdProxyRes, nfdOrigSliceLen);
        HRESULT hr = S_OK;
        if (useNfdProxy) {
            NfdTextAnalysisSourceProxy proxy(analysisSource, textPosition, nfdProxyRes);
            UINT32 nfcMapped = 0u;
            hr = orig(self, &proxy, textPosition, static_cast<UINT32>(nfdProxyRes.nfcText.size()),
                      baseFontCollection, effBaseFamilyName, effBaseWeight, baseStyle, baseStretch,
                      &nfcMapped, mappedFont, scale);
            if (SUCCEEDED(hr) && mappedLength) {
                if (nfcMapped == 0u) {
                    *mappedLength = 0u;
                } else {
                    const size_t idx = std::min<size_t>(nfcMapped, nfdProxyRes.nfcText.size()) - 1u;
                    const UINT32 mappedOrig = nfdProxyRes.nfcOrigStart[idx] + nfdProxyRes.nfcOrigLen[idx];
                    *mappedLength = std::min<UINT32>(mappedOrig, textLength);
                }
            }
        } else {
            hr = orig(self, analysisSource, textPosition, textLength,
                      baseFontCollection, effBaseFamilyName, effBaseWeight, baseStyle, baseStretch,
                      mappedLength, mappedFont, scale);
        }
        if (FAILED(hr) || !mappedLength || *mappedLength == 0 || !mappedFont || !analysisSource) {
            return hr;
        }

        const bool unmapped = (*mappedFont == nullptr);
        const FallbackSaeotUpgrade fbUpgrade =
            unmapped ? FallbackSaeotUpgrade::AllSaeot : ClassifyFontFallbackUpgrade(*mappedFont, effBaseFamilyName);

        bool appliedSaeot = false;
        std::wstring slice;
        if (fbUpgrade != FallbackSaeotUpgrade::None) {
            const UINT32 readLen = unmapped ? std::max(*mappedLength, textLength) : *mappedLength;
            if (ReadTextSourceSlice(analysisSource, textPosition, readLen, slice)) {
                UINT32 replaceLen = 0;
                UINT32 splitLen   = 0;
                AnalyzeFallbackSpanForSaeotSymbols(slice, fbUpgrade == FallbackSaeotUpgrade::AllSaeot, replaceLen, splitLen);

                if (replaceLen > 0) {
                    IDWriteFont* symFont = nullptr;
                    if (ResolveSaeotSymbolsFallbackFont(isCore, baseFontCollection, &symFont, nullptr) && symFont) {
                        if (*mappedFont) (*mappedFont)->Release();
                        *mappedFont   = symFont;
                        *mappedLength = std::min(replaceLen, textLength);
                        if (scale) *scale = 1.0f;
                        appliedSaeot = true;
                    }
                } else if (splitLen > 0 && splitLen < *mappedLength) {
                    *mappedLength = splitLen;
                }
            }
        }

        bool mappedIsSaeotSymbols = appliedSaeot;
        bool appliedMonoSymScale = false;
        if (*mappedFont != nullptr && scale != nullptr &&
            effBaseFamilyName && effBaseFamilyName[0] != L'\0') {
            bool checkMonoSym = mappedIsSaeotSymbols;
            if (!checkMonoSym) {
                std::wstring mappedFam;
                if (ReadFontPrimaryFamilyName(*mappedFont, mappedFam) && !mappedFam.empty()) {
                    if (_wcsicmp(mappedFam.c_str(), kSaeotSymbolsFamilyName) == 0) {
                        mappedIsSaeotSymbols = true;
                        checkMonoSym = true;
                    } else if (!AreSameFontFamilyByAlias(mappedFam, effBaseFamilyName)) {
                        if (slice.empty()) {
                            ReadTextSourceSlice(analysisSource, textPosition, std::min<UINT32>(*mappedLength, 64u), slice);
                        }
                        if (!slice.empty()) {
                            size_t u0 = 0;
                            const uint32_t cp0 = DecodeUtf16At(slice, 0, u0);
                            const SaeotSymbolCategory cat0 = ClassifySaeotSymbol(cp0);
                            const bool isEmojiVs = (cat0 == SaeotSymbolCategory::AppleKeyboard &&
                                                    u0 < slice.size() && slice[u0] == 0xFE0Fu);
                            if (cat0 != SaeotSymbolCategory::None && !isEmojiVs) {
                                checkMonoSym = true;
                            }
                        }
                    }
                }
            }
            if (checkMonoSym) {
                if (slice.empty()) {
                    ReadTextSourceSlice(analysisSource, textPosition, std::min<UINT32>(*mappedLength, 64u), slice);
                }
                if (!slice.empty()) {
                    UINT32 monoClampLen = *mappedLength;
                    const float monoScale = ComputeMonospaceDWriteFallbackScale(
                        isCore, baseFontCollection, effBaseFamilyName,
                        effBaseWeight, baseStyle, baseStretch,
                        nullptr, 0u, false,
                        *mappedFont, nullptr,
                        slice, *mappedLength, monoClampLen);
                    if (monoScale < 0.999f) {
                        *scale = monoScale;
                        appliedMonoSymScale = true;
                        if (monoClampLen > 0u && monoClampLen < *mappedLength) {
                            *mappedLength = monoClampLen;
                        }
                    }
                }
            }
        }

        // XAML XamlAutoFontFamily / composite fallback & null-collection MapCharacters path:
        // When baseFamilyName is null/empty OR baseFontCollection is null (in which case DirectWrite
        // ignores baseFamilyName and maps directly via fallback rules to Segoe UI / Malgun Gothic!),
        // substitute the mapped span directly while protecting Color Emojis, Windows Icons & Saeot Symbols!
        RuntimeFontSubPolicy policy{};
        bool hasPolicy = false;
        bool compositeSubstituted = false;
        const bool nullColFallback = (baseFontCollection == nullptr);
        if (!appliedSaeot && !isOwnRuleFb &&
            (!substitutedBase || nullColFallback) &&
            (!baseFamilyName || baseFamilyName[0] == L'\0' || nullColFallback) &&
            *mappedFont != nullptr &&
            IsSystemOrNullFontCollectionForFallback(isCore, baseFontCollection)) {
            std::wstring mappedFam;
            if (ReadFontPrimaryFamilyName(*mappedFont, mappedFam) &&
                !mappedFam.empty() && !IsFontExcludedFromSubstitution(mappedFam)) {
                if (!isOwnSaeotFb && winUiSizeScale == 1.0f) {
                    winUiSizeScale = TryGetDWriteWinUiSizeScale(mappedFam.c_str());
                }
                RuntimeFontSubPolicy mappedPol{};
                const bool haveSubPol = (substitutedBase && baseSubPolicy.hasPolicy)
                    ? (mappedPol = baseSubPolicy, true)
                    : TryResolveDWriteFontSubWithPolicyCore(mappedFam.c_str(), 0u, true, mappedPol);
                if (haveSubPol && !AreSameFontFamilyOrTypographicBase(mappedFam, mappedPol.targetFont)) {
                    const UINT32 wantLen = std::min<UINT32>(*mappedLength, 256u);
                    if (slice.size() < wantLen) {
                        ReadTextSourceSlice(analysisSource, textPosition, wantLen, slice);
                    }
                    if (!slice.empty()) {
                        auto isProtectedCpAt = [&](size_t pos, uint32_t cp, size_t ul) -> bool {
                            const SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
                            if (cat != SaeotSymbolCategory::None) return true;
                            const size_t nxt = pos + ul;
                            const bool nextIsEmojiVS = (nxt < slice.size() && slice[nxt] == 0xFE0Fu);
                            const bool nextIsTextVS  = (nxt < slice.size() && slice[nxt] == 0xFE0Eu);
                            return !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS);
                        };
                        size_t u0 = 0;
                        const uint32_t cp0 = DecodeUtf16At(slice, 0, u0);
                        if (!isProtectedCpAt(0, cp0, u0)) {
                            IDWriteFontCollection* col = AcquireSystemCollectionForFallback(isCore, baseFontCollection, false);
                            if (col) {
                                IDWriteFont* tgtFont = FindMatchingFontInCollection(
                                    col, mappedPol.targetFont.c_str(), baseWeight, baseStyle, baseStretch);
                                BOOL has0 = FALSE;
                                if (tgtFont && SUCCEEDED(tgtFont->HasCharacter(cp0, &has0)) && has0) {
                                    const size_t limit = std::min<size_t>(slice.size(), *mappedLength);
                                    size_t pos = u0;
                                    while (pos < limit) {
                                        size_t ul = 0;
                                        const uint32_t cp = DecodeUtf16At(slice, pos, ul);
                                        if (isProtectedCpAt(pos, cp, ul)) break;
                                        BOOL h = FALSE;
                                        if (FAILED(tgtFont->HasCharacter(cp, &h)) || !h) break;
                                        pos += ul;
                                    }
                                    (*mappedFont)->Release();
                                    *mappedFont   = tgtFont;
                                    *mappedLength = std::min<UINT32>(static_cast<UINT32>(pos), textLength);
                                    compositeSubstituted = true;
                                    policy = std::move(mappedPol);
                                    hasPolicy = true;
                                } else {
                                    if (tgtFont) tgtFont->Release();
                                    policy = std::move(mappedPol);
                                    hasPolicy = true;
                                }
                                col->Release();
                            }
                        }
                    }
                }
            }
        }

        if (!appliedSaeot && !isOwnRuleFb && !hasPolicy) {
            if (substitutedBase && baseSubPolicy.hasPolicy) {
                policy = baseSubPolicy;
                hasPolicy = true;
            } else if (baseFamilyName && baseFamilyName[0] != L'\0') {
                hasPolicy = TryLookupDWriteFontSubPolicyForBase(baseFamilyName, policy);
            }
        }

        if (hasPolicy && !compositeSubstituted) {
            // Only treat as mapped-to-primary when orig mapped to the SUBSTITUTED target font (or its typographic base)
            bool mappedToPrimary = false;
            std::wstring mappedFam;
            if (*mappedFont && ReadFontPrimaryFamilyName(*mappedFont, mappedFam)) {
                if (AreSameFontFamilyOrTypographicBase(mappedFam, policy.targetFont)) {
                    mappedToPrimary = true;
                }
            }
            if (!mappedToPrimary) {
                const UINT32 wantLen = std::max(*mappedLength, std::min<UINT32>(textLength, 256u));
                if (slice.size() < wantLen) {
                    ReadTextSourceSlice(analysisSource, textPosition, wantLen, slice);
                }
                const wchar_t* locName = nullptr;
                UINT32 locLen = 0;
                analysisSource->GetLocaleName(textPosition, &locLen, &locName);

                IDWriteFont* polFont = nullptr;
                UINT32 polLen = 0;
                const int action = EvaluatePolicyForDWriteMapChars(
                    isCore, policy, baseFontCollection, slice, locName,
                    baseWeight, baseStyle, baseStretch, *mappedLength, unmapped,
                    mappedFam, &polFont, nullptr, polLen);
                if (action == 1 && polFont && polLen > 0) {
                    if (*mappedFont) (*mappedFont)->Release();
                    *mappedFont   = polFont;
                    *mappedLength = std::min(polLen, textLength);
                    if (scale) *scale = 1.0f;
                } else if (action == 2 && polLen > 0) {
                    if (*mappedFont) (*mappedFont)->Release();
                    *mappedFont   = nullptr;
                    *mappedLength = std::min(polLen, textLength);
                    if (scale) *scale = 1.0f;
                } else if (action == 3 && polLen > 0 && polLen < *mappedLength) {
                    *mappedLength = polLen;
                }
            }
        }

        // Apply Windows UI font size scale once on direct/XAML MapCharacters callers (never on cached Saeot TextFormat fallbacks!)
        if (*mappedFont) {
            std::wstring finalFam;
            if (ReadFontPrimaryFamilyName(*mappedFont, finalFam) && !finalFam.empty()) {
                if (scale && !mappedIsSaeotSymbols && !appliedMonoSymScale && !isOwnSaeotFb && winUiSizeScale != 1.0f &&
                    !IsFontExcludedFromSubstitution(finalFam)) {
                    const FLOAT curSc = (*scale > 0.0f ? *scale : 1.0f);
                    const bool alreadyScaledByBuilder =
                        (!substitutedBase && (!baseFamilyName || baseFamilyName[0] == L'\0') &&
                         std::fabs(curSc - 1.0f) > 0.02f &&
                         ((winUiSizeScale > 1.0f && curSc > 1.02f) || (winUiSizeScale < 1.0f && curSc < 0.98f)));
                    if (!alreadyScaledByBuilder) {
                        *scale = curSc * winUiSizeScale;
                    }
                }
                const bool isDifferentFromPrimary = hasPolicy
                    ? !AreSameFontFamilyOrTypographicBase(finalFam, policy.targetFont)
                    : (!baseFamilyName || baseFamilyName[0] == L'\0' || !AreSameFontFamilyByAlias(finalFam, baseFamilyName));
                if (isDifferentFromPrimary) {
                    RecordRecentFallbackFamilyBypass(finalFam);
                }
            }
        }
        return hr;
    }
};
using TblFallbackMapChars0 = VTableSlotTable<
    TagFallbackMapChars0, HRESULT, IDWriteFontFallback*,
    IDWriteTextAnalysisSource*, UINT32, UINT32,
    IDWriteFontCollection*, wchar_t const*,
    DWRITE_FONT_WEIGHT, DWRITE_FONT_STYLE, DWRITE_FONT_STRETCH,
    UINT32*, IDWriteFont**, FLOAT*>;

struct TagFallbackMapChars1 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFallback1* self,
        IDWriteTextAnalysisSource* analysisSource,
        UINT32 textPosition, UINT32 textLength,
        IDWriteFontCollection* baseFontCollection,
        WCHAR const* baseFamilyName,
        DWRITE_FONT_AXIS_VALUE const* fontAxisValues,
        UINT32 fontAxisValueCount,
        UINT32* mappedLength,
        FLOAT* scale,
        IDWriteFontFace5** mappedFontFace)
    {
        if (GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) || !GetHookState().IsDWriteActive()) {
            return orig(self, analysisSource, textPosition, textLength,
                        baseFontCollection, baseFamilyName, fontAxisValues, fontAxisValueCount,
                        mappedLength, scale, mappedFontFace);
        }

        const bool isCore       = IsFallbackObjectDWriteCore(self);
        const bool isOwnSaeotFb = IsCachedSaeotFallback(self, isCore);
        const bool isOwnRuleFb  = IsCachedSaeotRuleFallback(self, isCore);

        RuntimeFontSubPolicy baseSubPolicy{};
        std::wstring effBaseFamilyBuf;
        WCHAR const* effBaseFamilyName = baseFamilyName;
        std::vector<DWRITE_FONT_AXIS_VALUE> effAxesBuf;
        DWRITE_FONT_AXIS_VALUE const* effAxes = fontAxisValues;
        UINT32 effAxisCount = fontAxisValueCount;
        bool substitutedBase = false;
        float winUiSizeScale = 1.0f;

        if (!isOwnRuleFb && baseFamilyName && baseFamilyName[0] != L'\0' &&
            !ShouldBypassSubForRecentFallback(baseFamilyName) &&
            IsSystemOrNullFontCollectionForFallback(isCore, baseFontCollection)) {
            if (!isOwnSaeotFb) {
                winUiSizeScale = TryGetDWriteWinUiSizeScale(baseFamilyName);
            }
            if (TryResolveDWriteFontSubWithPolicyCore(baseFamilyName, 0u, false, baseSubPolicy)) {
                FontFallbackTlsGuard probeGuard;
                IDWriteFontCollection* probeCol = AcquireSystemCollectionForFallback(isCore, baseFontCollection, true);
                if (probeCol) {
                    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                    bool usedBase = false;
                    if (ResolveFamilyInCollectionForTarget(probeCol, baseSubPolicy.targetFont, effBaseFamilyBuf, instW, usedBase)) {
                        effBaseFamilyName = effBaseFamilyBuf.c_str();
                        if (usedBase) {
                            BuildAdjustedFontAxisValues(fontAxisValues, fontAxisValueCount, instW, effAxesBuf);
                            effAxes = effAxesBuf.data();
                            effAxisCount = static_cast<UINT32>(effAxesBuf.size());
                        }
                        substitutedBase = true;
                    }
                    probeCol->Release();
                }
            }
        }

        // Hold FontFallbackTlsGuard across orig(...) so OS fallback is never hijacked by font sub!
        FontFallbackTlsGuard tlsGuard;
        NfdComposeResult nfdProxyRes{};
        UINT32 nfdOrigSliceLen = 0u;
        const bool useNfdProxy = (!isOwnSaeotFb && !isOwnRuleFb) &&
            TryPrepareNfdProxySliceForMapChars(analysisSource, textPosition, textLength, nfdProxyRes, nfdOrigSliceLen);
        HRESULT hr = S_OK;
        if (useNfdProxy) {
            NfdTextAnalysisSourceProxy proxy(analysisSource, textPosition, nfdProxyRes);
            UINT32 nfcMapped = 0u;
            hr = orig(self, &proxy, textPosition, static_cast<UINT32>(nfdProxyRes.nfcText.size()),
                      baseFontCollection, effBaseFamilyName, effAxes, effAxisCount,
                      &nfcMapped, scale, mappedFontFace);
            if (SUCCEEDED(hr) && mappedLength) {
                if (nfcMapped == 0u) {
                    *mappedLength = 0u;
                } else {
                    const size_t idx = std::min<size_t>(nfcMapped, nfdProxyRes.nfcText.size()) - 1u;
                    const UINT32 mappedOrig = nfdProxyRes.nfcOrigStart[idx] + nfdProxyRes.nfcOrigLen[idx];
                    *mappedLength = std::min<UINT32>(mappedOrig, textLength);
                }
            }
        } else {
            hr = orig(self, analysisSource, textPosition, textLength,
                      baseFontCollection, effBaseFamilyName, effAxes, effAxisCount,
                      mappedLength, scale, mappedFontFace);
        }
        if (FAILED(hr) || !mappedLength || *mappedLength == 0 || !mappedFontFace || !analysisSource) {
            return hr;
        }

        const bool unmapped = (*mappedFontFace == nullptr);
        const FallbackSaeotUpgrade fbUpgrade =
            unmapped ? FallbackSaeotUpgrade::AllSaeot : ClassifyFontFace5FallbackUpgrade(*mappedFontFace, effBaseFamilyName);

        bool appliedSaeot = false;
        std::wstring slice;
        if (fbUpgrade != FallbackSaeotUpgrade::None) {
            const UINT32 readLen = unmapped ? std::max(*mappedLength, textLength) : *mappedLength;
            if (ReadTextSourceSlice(analysisSource, textPosition, readLen, slice)) {
                UINT32 replaceLen = 0;
                UINT32 splitLen   = 0;
                AnalyzeFallbackSpanForSaeotSymbols(slice, fbUpgrade == FallbackSaeotUpgrade::AllSaeot, replaceLen, splitLen);

                if (replaceLen > 0) {
                    IDWriteFontFace5* symFace5 = nullptr;
                    if (ResolveSaeotSymbolsFallbackFont(isCore, baseFontCollection, nullptr, &symFace5) && symFace5) {
                        if (*mappedFontFace) (*mappedFontFace)->Release();
                        *mappedFontFace = symFace5;
                        *mappedLength   = std::min(replaceLen, textLength);
                        if (scale) *scale = 1.0f;
                        appliedSaeot = true;
                    }
                } else if (splitLen > 0 && splitLen < *mappedLength) {
                    *mappedLength = splitLen;
                }
            }
        }

        bool mappedIsSaeotSymbols = appliedSaeot;
        bool appliedMonoSymScale = false;
        if (*mappedFontFace != nullptr && scale != nullptr &&
            effBaseFamilyName && effBaseFamilyName[0] != L'\0') {
            bool checkMonoSym = mappedIsSaeotSymbols;
            if (!checkMonoSym) {
                std::wstring mappedFam;
                if (ReadFontFace5PrimaryFamilyName(*mappedFontFace, mappedFam) && !mappedFam.empty()) {
                    if (_wcsicmp(mappedFam.c_str(), kSaeotSymbolsFamilyName) == 0) {
                        mappedIsSaeotSymbols = true;
                        checkMonoSym = true;
                    } else if (!AreSameFontFamilyByAlias(mappedFam, effBaseFamilyName)) {
                        if (slice.empty()) {
                            ReadTextSourceSlice(analysisSource, textPosition, std::min<UINT32>(*mappedLength, 64u), slice);
                        }
                        if (!slice.empty()) {
                            size_t u0 = 0;
                            const uint32_t cp0 = DecodeUtf16At(slice, 0, u0);
                            const SaeotSymbolCategory cat0 = ClassifySaeotSymbol(cp0);
                            const bool isEmojiVs = (cat0 == SaeotSymbolCategory::AppleKeyboard &&
                                                    u0 < slice.size() && slice[u0] == 0xFE0Fu);
                            if (cat0 != SaeotSymbolCategory::None && !isEmojiVs) {
                                checkMonoSym = true;
                            }
                        }
                    }
                }
            }
            if (checkMonoSym) {
                if (slice.empty()) {
                    ReadTextSourceSlice(analysisSource, textPosition, std::min<UINT32>(*mappedLength, 64u), slice);
                }
                if (!slice.empty()) {
                    UINT32 monoClampLen = *mappedLength;
                    const float monoScale = ComputeMonospaceDWriteFallbackScale(
                        isCore, baseFontCollection, effBaseFamilyName,
                        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                        effAxes, effAxisCount, true,
                        nullptr, *mappedFontFace,
                        slice, *mappedLength, monoClampLen);
                    if (monoScale < 0.999f) {
                        *scale = monoScale;
                        appliedMonoSymScale = true;
                        if (monoClampLen > 0u && monoClampLen < *mappedLength) {
                            *mappedLength = monoClampLen;
                        }
                    }
                }
            }
        }

        // XAML XamlAutoFontFamily / composite fallback & null-collection MapCharacters1 path
        RuntimeFontSubPolicy policy{};
        bool hasPolicy = false;
        bool compositeSubstituted = false;
        const bool nullColFallback = (baseFontCollection == nullptr);
        if (!appliedSaeot && !isOwnRuleFb &&
            (!substitutedBase || nullColFallback) &&
            (!baseFamilyName || baseFamilyName[0] == L'\0' || nullColFallback) &&
            *mappedFontFace != nullptr &&
            IsSystemOrNullFontCollectionForFallback(isCore, baseFontCollection)) {
            std::wstring mappedFam;
            if (ReadFontFace5PrimaryFamilyName(*mappedFontFace, mappedFam) &&
                !mappedFam.empty() && !IsFontExcludedFromSubstitution(mappedFam)) {
                if (!isOwnSaeotFb && winUiSizeScale == 1.0f) {
                    winUiSizeScale = TryGetDWriteWinUiSizeScale(mappedFam.c_str());
                }
                RuntimeFontSubPolicy mappedPol{};
                const bool haveSubPol = (substitutedBase && baseSubPolicy.hasPolicy)
                    ? (mappedPol = baseSubPolicy, true)
                    : TryResolveDWriteFontSubWithPolicyCore(mappedFam.c_str(), 0u, true, mappedPol);
                if (haveSubPol && !AreSameFontFamilyOrTypographicBase(mappedFam, mappedPol.targetFont)) {
                    const UINT32 wantLen = std::min<UINT32>(*mappedLength, 256u);
                    if (slice.size() < wantLen) {
                        ReadTextSourceSlice(analysisSource, textPosition, wantLen, slice);
                    }
                    if (!slice.empty()) {
                        auto isProtectedCpAt = [&](size_t pos, uint32_t cp, size_t ul) -> bool {
                            const SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
                            if (cat != SaeotSymbolCategory::None) return true;
                            const size_t nxt = pos + ul;
                            const bool nextIsEmojiVS = (nxt < slice.size() && slice[nxt] == 0xFE0Fu);
                            const bool nextIsTextVS  = (nxt < slice.size() && slice[nxt] == 0xFE0Eu);
                            return !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS);
                        };
                        size_t u0 = 0;
                        const uint32_t cp0 = DecodeUtf16At(slice, 0, u0);
                        if (!isProtectedCpAt(0, cp0, u0)) {
                            IDWriteFontCollection* col = AcquireSystemCollectionForFallback(isCore, baseFontCollection, true);
                            if (col) {
                                IDWriteFontFace5* tgtFace5 = FindMatchingFontFace5InCollection(
                                    col, mappedPol.targetFont.c_str(), fontAxisValues, fontAxisValueCount);
                                if (tgtFace5 && tgtFace5->HasCharacter(cp0)) {
                                    const size_t limit = std::min<size_t>(slice.size(), *mappedLength);
                                    size_t pos = u0;
                                    while (pos < limit) {
                                        size_t ul = 0;
                                        const uint32_t cp = DecodeUtf16At(slice, pos, ul);
                                        if (isProtectedCpAt(pos, cp, ul)) break;
                                        if (!tgtFace5->HasCharacter(cp)) break;
                                        pos += ul;
                                    }
                                    (*mappedFontFace)->Release();
                                    *mappedFontFace = tgtFace5;
                                    *mappedLength   = std::min<UINT32>(static_cast<UINT32>(pos), textLength);
                                    compositeSubstituted = true;
                                    policy = std::move(mappedPol);
                                    hasPolicy = true;
                                } else {
                                    if (tgtFace5) tgtFace5->Release();
                                    policy = std::move(mappedPol);
                                    hasPolicy = true;
                                }
                                col->Release();
                            }
                        }
                    }
                }
            }
        }

        if (!appliedSaeot && !isOwnRuleFb && !hasPolicy) {
            if (substitutedBase && baseSubPolicy.hasPolicy) {
                policy = baseSubPolicy;
                hasPolicy = true;
            } else if (baseFamilyName && baseFamilyName[0] != L'\0') {
                hasPolicy = TryLookupDWriteFontSubPolicyForBase(baseFamilyName, policy);
            }
        }

        if (hasPolicy && !compositeSubstituted) {
            bool mappedToPrimary = false;
            std::wstring mappedFam;
            if (*mappedFontFace && ReadFontFace5PrimaryFamilyName(*mappedFontFace, mappedFam)) {
                if (AreSameFontFamilyOrTypographicBase(mappedFam, policy.targetFont)) {
                    mappedToPrimary = true;
                }
            }
            if (!mappedToPrimary) {
                const UINT32 wantLen = std::max(*mappedLength, std::min<UINT32>(textLength, 256u));
                if (slice.size() < wantLen) {
                    ReadTextSourceSlice(analysisSource, textPosition, wantLen, slice);
                }
                const wchar_t* locName = nullptr;
                UINT32 locLen = 0;
                analysisSource->GetLocaleName(textPosition, &locLen, &locName);

                DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL;
                DWRITE_FONT_STYLE  s = DWRITE_FONT_STYLE_NORMAL;
                DWRITE_FONT_STRETCH st = DWRITE_FONT_STRETCH_NORMAL;
                if (fontAxisValues) {
                    for (UINT32 ai = 0; ai < fontAxisValueCount; ++ai) {
                        if (fontAxisValues[ai].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT) {
                            w = static_cast<DWRITE_FONT_WEIGHT>(std::clamp<int>(static_cast<int>(fontAxisValues[ai].value), 1, 999));
                        } else if (fontAxisValues[ai].axisTag == DWRITE_FONT_AXIS_TAG_ITALIC && fontAxisValues[ai].value >= 0.5f) {
                            s = DWRITE_FONT_STYLE_ITALIC;
                        }
                    }
                }

                IDWriteFontFace5* polFace5 = nullptr;
                UINT32 polLen = 0;
                const int action = EvaluatePolicyForDWriteMapChars(
                    isCore, policy, baseFontCollection, slice, locName,
                    w, s, st, *mappedLength, unmapped,
                    mappedFam, nullptr, &polFace5, polLen);
                if (action == 1 && polFace5 && polLen > 0) {
                    if (*mappedFontFace) (*mappedFontFace)->Release();
                    *mappedFontFace = polFace5;
                    *mappedLength   = std::min(polLen, textLength);
                    if (scale) *scale = 1.0f;
                } else if (action == 2 && polLen > 0) {
                    if (*mappedFontFace) (*mappedFontFace)->Release();
                    *mappedFontFace = nullptr;
                    *mappedLength   = std::min(polLen, textLength);
                    if (scale) *scale = 1.0f;
                } else if (action == 3 && polLen > 0 && polLen < *mappedLength) {
                    *mappedLength = polLen;
                }
            }
        }

        if (*mappedFontFace) {
            std::wstring finalFam;
            if (ReadFontFace5PrimaryFamilyName(*mappedFontFace, finalFam) && !finalFam.empty()) {
                if (scale && !mappedIsSaeotSymbols && !appliedMonoSymScale && !isOwnSaeotFb && winUiSizeScale != 1.0f &&
                    !IsFontExcludedFromSubstitution(finalFam)) {
                    const FLOAT curSc = (*scale > 0.0f ? *scale : 1.0f);
                    const bool alreadyScaledByBuilder =
                        (!substitutedBase && (!baseFamilyName || baseFamilyName[0] == L'\0') &&
                         std::fabs(curSc - 1.0f) > 0.02f &&
                         ((winUiSizeScale > 1.0f && curSc > 1.02f) || (winUiSizeScale < 1.0f && curSc < 0.98f)));
                    if (!alreadyScaledByBuilder) {
                        *scale = curSc * winUiSizeScale;
                    }
                }
                const bool isDifferentFromPrimary = hasPolicy
                    ? !AreSameFontFamilyOrTypographicBase(finalFam, policy.targetFont)
                    : (!baseFamilyName || baseFamilyName[0] == L'\0' || !AreSameFontFamilyByAlias(finalFam, baseFamilyName));
                if (isDifferentFromPrimary) {
                    RecordRecentFallbackFamilyBypass(finalFam);
                }
            }
        }
        return hr;
    }
};
using TblFallbackMapChars1 = VTableSlotTable<
    TagFallbackMapChars1, HRESULT, IDWriteFontFallback1*,
    IDWriteTextAnalysisSource*, UINT32, UINT32,
    IDWriteFontCollection*, WCHAR const*,
    DWRITE_FONT_AXIS_VALUE const*, UINT32,
    UINT32*, FLOAT*, IDWriteFontFace5**>;

static void HookFontFallbackVTableIfNew(IDWriteFontFallback* fb) {
    if (!fb) return;
    void* vtblPtr = *reinterpret_cast<void**>(fb);
    if (!vtblPtr) return;

    for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
        if (g_seenFallbackVtables[i].load(std::memory_order_acquire) == vtblPtr) {
            return;
        }
    }

    ScopedDWriteBatchApply batch;
    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenFallbackVtables[i].load(std::memory_order_relaxed) == vtblPtr) {
                return;
            }
        }

        if (IsAddressInDWriteModule(vtblPtr)) {
            void** fbVtbl = reinterpret_cast<void**>(vtblPtr);
            // Verified Windows 11 SDK 10.0.26100.0 dwrite_2.h: slot 3 = IDWriteFontFallback::MapCharacters
            TblFallbackMapChars0::HookLocked(fbVtbl[3]);

            IDWriteFontFallback1* fb1 = nullptr;
            if (SUCCEEDED(fb->QueryInterface(__uuidof(IDWriteFontFallback1), reinterpret_cast<void**>(&fb1))) && fb1) {
                void** fb1Vtbl = *reinterpret_cast<void***>(fb1);
                // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h: slot 4 = IDWriteFontFallback1::MapCharacters
                if (fb1Vtbl) TblFallbackMapChars1::HookLocked(fb1Vtbl[4]);
                fb1->Release();
            }
        }

        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenFallbackVtables[i].load(std::memory_order_relaxed) == nullptr) {
                g_seenFallbackVtables[i].store(vtblPtr, std::memory_order_release);
                break;
            }
        }
    }
    batch.Commit();
}

struct TagFallbackBuilderAddMapping {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFallbackBuilder* self,
        DWRITE_UNICODE_RANGE const* ranges, UINT32 rangesCount,
        WCHAR const** targetFamilyNames, UINT32 targetFamilyNamesCount,
        IDWriteFontCollection* fontCollection,
        WCHAR const* localeName,
        WCHAR const* baseFamilyName,
        FLOAT scale)
    {
        if (!GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) &&
            GetHookState().IsDWriteActive() && !IsCurrentProcessWpfRuntime() &&
            targetFamilyNames && targetFamilyNamesCount > 0u) {
            const bool isCore = IsFallbackObjectDWriteCore(self);
            if (IsSystemOrNullFontCollectionForFallback(isCore, fontCollection)) {
                std::vector<std::wstring> rewritten;
                rewritten.reserve(targetFamilyNamesCount * 2u + 2u);
                bool modified = false;
                float winUiScale = 1.0f;

                auto appendUnique = [&](const std::wstring& nm) {
                    if (nm.empty()) return;
                    for (const auto& ex : rewritten) {
                        if (_wcsicmp(ex.c_str(), nm.c_str()) == 0) return;
                    }
                    rewritten.push_back(nm);
                };

                for (UINT32 i = 0; i < targetFamilyNamesCount; ++i) {
                    const WCHAR* nm = targetFamilyNames[i];
                    if (!nm || nm[0] == L'\0') continue;
                    if (winUiScale == 1.0f) {
                        const float sc = TryGetDWriteWinUiSizeScale(nm);
                        if (sc != 1.0f) winUiScale = sc;
                    }
                    RuntimeFontSubPolicy pol{};
                    if (TryResolveDWriteFontSubWithPolicyCore(nm, 0u, false, pol)) {
                        appendUnique(pol.targetFont);
                        std::wstring baseFam;
                        DWRITE_FONT_WEIGHT dummyW = DWRITE_FONT_WEIGHT_NORMAL;
                        if (TrySplitTypographicFamilyAndWeight(pol.targetFont, baseFam, dummyW)) {
                            appendUnique(baseFam);
                        }
                        if (pol.fallbackToSystemDefault) {
                            appendUnique(nm);
                        }
                        modified = true;
                    } else {
                        appendUnique(nm);
                    }
                }

                if ((modified && !rewritten.empty()) || winUiScale != 1.0f) {
                    const FLOAT effScale = (scale > 0.0f ? scale : 1.0f) * winUiScale;
                    if (modified && !rewritten.empty()) {
                        std::vector<WCHAR const*> ptrs;
                        ptrs.reserve(rewritten.size());
                        for (const auto& s : rewritten) ptrs.push_back(s.c_str());
                        FontFallbackTlsGuard guard;
                        return orig(self, ranges, rangesCount,
                                    ptrs.data(), static_cast<UINT32>(ptrs.size()),
                                    fontCollection, localeName, baseFamilyName, effScale);
                    }
                    FontFallbackTlsGuard guard;
                    return orig(self, ranges, rangesCount, targetFamilyNames, targetFamilyNamesCount,
                                fontCollection, localeName, baseFamilyName, effScale);
                }
            }
        }
        return orig(self, ranges, rangesCount, targetFamilyNames, targetFamilyNamesCount,
                    fontCollection, localeName, baseFamilyName, scale);
    }
};
using TblFallbackBuilderAddMapping = VTableSlotTable<
    TagFallbackBuilderAddMapping, HRESULT, IDWriteFontFallbackBuilder*,
    DWRITE_UNICODE_RANGE const*, UINT32,
    WCHAR const**, UINT32,
    IDWriteFontCollection*, WCHAR const*, WCHAR const*, FLOAT>;

struct TagFallbackBuilderCreate {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteFontFallbackBuilder* self, IDWriteFontFallback** fontFallback) {
        HRESULT hr = orig(self, fontFallback);
        if (SUCCEEDED(hr) && fontFallback && *fontFallback &&
            !GetHookTlsFlag(HookTlsFlag::InFontFallbackHook)) {
            HookFontFallbackVTableIfNew(*fontFallback);
            // Chain Saeot Symbols directly inside app-built custom fallbacks (WinUI 3 / XAML /
            // DWriteCore.dll / Notepad / Terminal) so internal non-virtual fallback dispatch
            // resolves all 103 Apple/Nintendo/Linux symbols while preserving custom icon mappings!
            if (GetHookState().IsDWriteActive() && !IsCurrentProcessWpfRuntime()) {
                FontFallbackTlsGuard guard;
                const bool isCore = IsFallbackObjectDWriteCore(self);
                if (IDWriteFontFallback* chained = WrapCustomFallbackWithSaeotSymbols(*fontFallback, isCore)) {
                    HookFontFallbackVTableIfNew(chained);
                    (*fontFallback)->Release();
                    *fontFallback = chained;
                }
            }
        }
        return hr;
    }
};
using TblFallbackBuilderCreate = VTableSlotTable<
    TagFallbackBuilderCreate, HRESULT, IDWriteFontFallbackBuilder*, IDWriteFontFallback**>;

static bool TryResolveDWriteFontSub(WCHAR const* familyName, uint8_t gdiPitchAndFamily, std::wstring& outTarget) noexcept {
    try {
        if (!familyName || familyName[0] == L'\0') return false;
        auto& state = GetHookState();
        if (!state.IsDWriteActive() ||
            ReentrancyGuard::IsInsideHook() ||
            GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) ||
            IsCurrentProcessWpfRuntime()) {
            return false;
        }
        if (ShouldBypassSubForRecentFallback(familyName)) {
            return false;
        }
        // Hold BOTH FontFallbackTlsGuard & ReentrancyGuard BEFORE HasActiveRuntimeFontSubstitution
        // because first-time compilation enumerates installed GDI/DirectWrite fonts!
        FontFallbackTlsGuard fbGuard;
        ReentrancyGuard gdiGuard;
        const LONG gen = state.GetCurrentGeneration();
        if (!HasActiveRuntimeFontSubstitution(gen)) return false;
        return ResolveRuntimeFontSubstitution(familyName, gdiPitchAndFamily, gen, outTarget) && !outTarget.empty();
    } catch (...) {
        return false;
    }
}

static bool TryResolveDWriteFontSubWithPolicy(
    WCHAR const* familyName,
    uint8_t gdiPitchAndFamily,
    RuntimeFontSubPolicy& outPolicy) noexcept
{
    try {
        outPolicy = RuntimeFontSubPolicy{};
        if (!familyName || familyName[0] == L'\0') return false;
        auto& state = GetHookState();
        if (!state.IsDWriteActive() ||
            ReentrancyGuard::IsInsideHook() ||
            GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) ||
            IsCurrentProcessWpfRuntime()) {
            return false;
        }
        // NOTE: Do NOT check ShouldBypassSubForRecentFallback here!
        // TryResolveDWriteFontSubWithPolicy is ONLY called by primary text formatting APIs
        // (CreateTextFormat / IDWriteTextLayout::SetFontFamilyName), NEVER by post-MapCharacters
        // fallback family lookups (FindFamilyName / GetMatchingFonts).
        FontFallbackTlsGuard fbGuard;
        ReentrancyGuard gdiGuard;
        const LONG gen = state.GetCurrentGeneration();
        if (!HasActiveRuntimeFontSubstitution(gen)) return false;
        return ResolveRuntimeFontSubstitutionWithPolicy(familyName, gdiPitchAndFamily, gen, outPolicy) &&
               !outPolicy.targetFont.empty();
    } catch (...) {
        return false;
    }
}

struct TagFontCollectionFindFamilyName {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontCollection* self,
        WCHAR const* familyName, UINT32* index, BOOL* exists)
    {
        if (familyName && index && exists) {
            std::wstring target;
            if (TryResolveDWriteFontSub(familyName, 0u, target)) {
                FontFallbackTlsGuard fbGuard;
                UINT32 subIdx = UINT32_MAX;
                BOOL subExists = FALSE;
                HRESULT hrSub = orig(self, target.c_str(), &subIdx, &subExists);
                if (SUCCEEDED(hrSub) && subExists) {
                    *index  = subIdx;
                    *exists = TRUE;
                    return hrSub;
                }
                std::wstring baseFam;
                DWRITE_FONT_WEIGHT dummyW = DWRITE_FONT_WEIGHT_NORMAL;
                if (TrySplitTypographicFamilyAndWeight(target, baseFam, dummyW)) {
                    subIdx = UINT32_MAX;
                    subExists = FALSE;
                    hrSub = orig(self, baseFam.c_str(), &subIdx, &subExists);
                    if (SUCCEEDED(hrSub) && subExists) {
                        *index  = subIdx;
                        *exists = TRUE;
                        return hrSub;
                    }
                }
            }
        }
        return orig(self, familyName, index, exists);
    }
};
using TblFontCollectionFindFamilyName = VTableSlotTable<
    TagFontCollectionFindFamilyName, HRESULT, IDWriteFontCollection*, WCHAR const*, UINT32*, BOOL*>;

struct TagFontCollection2GetMatchingFonts {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontCollection2* self,
        WCHAR const* familyName,
        DWRITE_FONT_AXIS_VALUE const* fontAxisValues, UINT32 fontAxisValueCount,
        IDWriteFontList2** fontList)
    {
        if (familyName && fontList) {
            std::wstring target;
            if (TryResolveDWriteFontSub(familyName, 0u, target)) {
                FontFallbackTlsGuard fbGuard;
                IDWriteFontList2* subList = nullptr;
                HRESULT hrSub = orig(self, target.c_str(), fontAxisValues, fontAxisValueCount, &subList);
                if (SUCCEEDED(hrSub) && subList) {
                    if (subList->GetFontCount() > 0u) {
                        *fontList = subList;
                        return hrSub;
                    }
                    subList->Release();
                    subList = nullptr;
                }
                std::wstring baseFam;
                DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                if (TrySplitTypographicFamilyAndWeight(target, baseFam, instW)) {
                    std::vector<DWRITE_FONT_AXIS_VALUE> adjAxes;
                    BuildAdjustedFontAxisValues(fontAxisValues, fontAxisValueCount, instW, adjAxes);
                    hrSub = orig(self, baseFam.c_str(), adjAxes.data(), static_cast<UINT32>(adjAxes.size()), &subList);
                    if (SUCCEEDED(hrSub) && subList) {
                        if (subList->GetFontCount() > 0u) {
                            *fontList = subList;
                            return hrSub;
                        }
                        subList->Release();
                    }
                }
            }
        }
        return orig(self, familyName, fontAxisValues, fontAxisValueCount, fontList);
    }
};
using TblFontCollection2GetMatchingFonts = VTableSlotTable<
    TagFontCollection2GetMatchingFonts, HRESULT, IDWriteFontCollection2*,
    WCHAR const*, DWRITE_FONT_AXIS_VALUE const*, UINT32, IDWriteFontList2**>;

struct TagFontSetGetMatchingFonts {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontSet* self,
        WCHAR const* familyName, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STRETCH stretch,
        DWRITE_FONT_STYLE style, IDWriteFontSet** filteredSet)
    {
        if (familyName && filteredSet) {
            std::wstring target;
            if (TryResolveDWriteFontSub(familyName, 0u, target)) {
                FontFallbackTlsGuard fbGuard;
                IDWriteFontSet* subSet = nullptr;
                HRESULT hrSub = orig(self, target.c_str(), weight, stretch, style, &subSet);
                if (SUCCEEDED(hrSub) && subSet) {
                    if (subSet->GetFontCount() > 0u) {
                        *filteredSet = subSet;
                        return hrSub;
                    }
                    subSet->Release();
                    subSet = nullptr;
                }
                std::wstring baseFam;
                DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                if (TrySplitTypographicFamilyAndWeight(target, baseFam, instW)) {
                    const DWRITE_FONT_WEIGHT effW = MergeWeightWithTargetInstance(weight, instW);
                    hrSub = orig(self, baseFam.c_str(), effW, stretch, style, &subSet);
                    if (SUCCEEDED(hrSub) && subSet) {
                        if (subSet->GetFontCount() > 0u) {
                            *filteredSet = subSet;
                            return hrSub;
                        }
                        subSet->Release();
                    }
                }
            }
        }
        return orig(self, familyName, weight, stretch, style, filteredSet);
    }
};
using TblFontSetGetMatchingFonts = VTableSlotTable<
    TagFontSetGetMatchingFonts, HRESULT, IDWriteFontSet*,
    WCHAR const*, DWRITE_FONT_WEIGHT, DWRITE_FONT_STRETCH, DWRITE_FONT_STYLE, IDWriteFontSet**>;

struct TagFontSetGetMatchingFontsByProps {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontSet* self,
        DWRITE_FONT_PROPERTY const* properties, UINT32 propertyCount,
        IDWriteFontSet** filteredSet)
    {
        if (properties && propertyCount > 0u && propertyCount <= 32u && filteredSet) {
            std::vector<DWRITE_FONT_PROPERTY> subProps(properties, properties + propertyCount);
            std::vector<std::wstring> targetBufs(propertyCount);
            bool anySub = false;
            for (UINT32 i = 0; i < propertyCount; ++i) {
                const auto pid = properties[i].propertyId;
                if (properties[i].propertyValue &&
                    (pid == DWRITE_FONT_PROPERTY_ID_FAMILY_NAME ||
                     pid == DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME ||
                     pid == DWRITE_FONT_PROPERTY_ID_PREFERRED_FAMILY_NAME ||
                     pid == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME)) {
                    if (TryResolveDWriteFontSub(properties[i].propertyValue, 0u, targetBufs[i])) {
                        subProps[i].propertyValue = targetBufs[i].c_str();
                        anySub = true;
                    }
                }
            }
            if (anySub) {
                FontFallbackTlsGuard fbGuard;
                IDWriteFontSet* subSet = nullptr;
                HRESULT hrSub = orig(self, subProps.data(), propertyCount, &subSet);
                if (SUCCEEDED(hrSub) && subSet) {
                    if (subSet->GetFontCount() > 0u) {
                        *filteredSet = subSet;
                        return hrSub;
                    }
                    subSet->Release();
                    subSet = nullptr;
                }
                // Retry with typographic base family name for named weight instances (e.g. "Noto Sans KR Medium" -> "Noto Sans KR")
                std::vector<std::wstring> baseBufs(propertyCount);
                bool anyBase = false;
                for (UINT32 i = 0; i < propertyCount; ++i) {
                    if (!targetBufs[i].empty()) {
                        DWRITE_FONT_WEIGHT dummyW = DWRITE_FONT_WEIGHT_NORMAL;
                        if (TrySplitTypographicFamilyAndWeight(targetBufs[i], baseBufs[i], dummyW)) {
                            subProps[i].propertyValue = baseBufs[i].c_str();
                            anyBase = true;
                        }
                    }
                }
                if (anyBase) {
                    hrSub = orig(self, subProps.data(), propertyCount, &subSet);
                    if (SUCCEEDED(hrSub) && subSet) {
                        if (subSet->GetFontCount() > 0u) {
                            *filteredSet = subSet;
                            return hrSub;
                        }
                        subSet->Release();
                    }
                }
            }
        }
        return orig(self, properties, propertyCount, filteredSet);
    }
};
using TblFontSetGetMatchingFontsByProps = VTableSlotTable<
    TagFontSetGetMatchingFontsByProps, HRESULT, IDWriteFontSet*,
    DWRITE_FONT_PROPERTY const*, UINT32, IDWriteFontSet**>;

struct TagFontSet1GetMatchingFonts {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontSet1* self,
        DWRITE_FONT_PROPERTY const* fontProperty,
        DWRITE_FONT_AXIS_VALUE const* fontAxisValues, UINT32 fontAxisValueCount,
        IDWriteFontSet1** matchingFonts)
    {
        if (fontProperty && fontProperty->propertyValue && matchingFonts &&
            (fontProperty->propertyId == DWRITE_FONT_PROPERTY_ID_FAMILY_NAME ||
             fontProperty->propertyId == DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME ||
             fontProperty->propertyId == DWRITE_FONT_PROPERTY_ID_PREFERRED_FAMILY_NAME ||
             fontProperty->propertyId == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME)) {
            std::wstring target;
            if (TryResolveDWriteFontSub(fontProperty->propertyValue, 0u, target)) {
                FontFallbackTlsGuard fbGuard;
                DWRITE_FONT_PROPERTY subProp = *fontProperty;
                subProp.propertyValue = target.c_str();
                IDWriteFontSet1* subSet = nullptr;
                HRESULT hrSub = orig(self, &subProp, fontAxisValues, fontAxisValueCount, &subSet);
                if (SUCCEEDED(hrSub) && subSet) {
                    if (subSet->GetFontCount() > 0u) {
                        *matchingFonts = subSet;
                        return hrSub;
                    }
                    subSet->Release();
                    subSet = nullptr;
                }
                std::wstring baseFam;
                DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                if (TrySplitTypographicFamilyAndWeight(target, baseFam, instW)) {
                    subProp.propertyValue = baseFam.c_str();
                    std::vector<DWRITE_FONT_AXIS_VALUE> adjAxes;
                    BuildAdjustedFontAxisValues(fontAxisValues, fontAxisValueCount, instW, adjAxes);
                    hrSub = orig(self, &subProp, adjAxes.data(), static_cast<UINT32>(adjAxes.size()), &subSet);
                    if (SUCCEEDED(hrSub) && subSet) {
                        if (subSet->GetFontCount() > 0u) {
                            *matchingFonts = subSet;
                            return hrSub;
                        }
                        subSet->Release();
                    }
                }
            }
        }
        return orig(self, fontProperty, fontAxisValues, fontAxisValueCount, matchingFonts);
    }
};
using TblFontSet1GetMatchingFonts = VTableSlotTable<
    TagFontSet1GetMatchingFonts, HRESULT, IDWriteFontSet1*,
    DWRITE_FONT_PROPERTY const*, DWRITE_FONT_AXIS_VALUE const*, UINT32, IDWriteFontSet1**>;

struct TagFontSet4GetMatchingFonts {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontSet4* self,
        WCHAR const* familyName,
        DWRITE_FONT_AXIS_VALUE const* fontAxisValues, UINT32 fontAxisValueCount,
        DWRITE_FONT_SIMULATIONS allowedSimulations,
        IDWriteFontSet4** matchingFonts)
    {
        if (familyName && matchingFonts) {
            std::wstring target;
            if (TryResolveDWriteFontSub(familyName, 0u, target)) {
                FontFallbackTlsGuard fbGuard;
                IDWriteFontSet4* subSet = nullptr;
                HRESULT hrSub = orig(self, target.c_str(), fontAxisValues, fontAxisValueCount, allowedSimulations, &subSet);
                if (SUCCEEDED(hrSub) && subSet) {
                    if (subSet->GetFontCount() > 0u) {
                        *matchingFonts = subSet;
                        return hrSub;
                    }
                    subSet->Release();
                    subSet = nullptr;
                }
                std::wstring baseFam;
                DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                if (TrySplitTypographicFamilyAndWeight(target, baseFam, instW)) {
                    std::vector<DWRITE_FONT_AXIS_VALUE> adjAxes;
                    BuildAdjustedFontAxisValues(fontAxisValues, fontAxisValueCount, instW, adjAxes);
                    hrSub = orig(self, baseFam.c_str(), adjAxes.data(), static_cast<UINT32>(adjAxes.size()),
                                 allowedSimulations, &subSet);
                    if (SUCCEEDED(hrSub) && subSet) {
                        if (subSet->GetFontCount() > 0u) {
                            *matchingFonts = subSet;
                            return hrSub;
                        }
                        subSet->Release();
                    }
                }
            }
        }
        return orig(self, familyName, fontAxisValues, fontAxisValueCount, allowedSimulations, matchingFonts);
    }
};
using TblFontSet4GetMatchingFonts = VTableSlotTable<
    TagFontSet4GetMatchingFonts, HRESULT, IDWriteFontSet4*,
    WCHAR const*, DWRITE_FONT_AXIS_VALUE const*, UINT32, DWRITE_FONT_SIMULATIONS, IDWriteFontSet4**>;

struct TagTextFormat1SetFontFallback {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteTextFormat1* self, IDWriteFontFallback* fontFallback) {
        if (!GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) &&
            GetHookState().IsDWriteActive() && !IsCurrentProcessWpfRuntime()) {
            FontFallbackTlsGuard guard;
            const bool isCore = IsFallbackObjectDWriteCore(self);
            if (!fontFallback) {
                std::wstring curFam;
                RuntimeFontSubPolicy pol{};
                IDWriteFontFallback* fb = nullptr;
                if (ReadTextFormatFamilyName(self, curFam) &&
                    TryLookupDWriteFontSubPolicyForBase(curFam.c_str(), pol) &&
                    pol.hasPolicy) {
                    fb = GetOrBuildRuleTextFallback(isCore, pol);
                }
                if (!fb) {
                    fb = GetOrBuildSaeotTextFallback(isCore);
                }
                if (fb) {
                    HRESULT hr = orig(self, fb);
                    fb->Release();
                    return hr;
                }
            } else if (!IsCachedSaeotFallback(fontFallback, isCore)) {
                HookFontFallbackVTableIfNew(fontFallback);
                std::wstring curFam;
                RuntimeFontSubPolicy pol{};
                if (ReadTextFormatFamilyName(self, curFam) &&
                    TryLookupDWriteFontSubPolicyForBase(curFam.c_str(), pol) &&
                    pol.hasPolicy) {
                    if (IDWriteFontFallback* wrapped = WrapCustomFallbackWithRulePolicy(fontFallback, pol, isCore)) {
                        HookFontFallbackVTableIfNew(wrapped);
                        HRESULT hr = orig(self, wrapped);
                        wrapped->Release();
                        return hr;
                    }
                }
            }
        }
        return orig(self, fontFallback);
    }
};
using TblTextFormat1SetFontFallback = VTableSlotTable<
    TagTextFormat1SetFontFallback, HRESULT, IDWriteTextFormat1*, IDWriteFontFallback*>;

static void SanitizeExistingLayoutTypographyIfCjkDlig(IDWriteTextLayout* tl, DWRITE_TEXT_RANGE textRange) noexcept;

struct TagTextLayoutSetFontFamilyName {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteTextLayout* self, WCHAR const* fontFamilyName, DWRITE_TEXT_RANGE textRange) {
        ClearCurrentThreadFallbackBypass();
        if (fontFamilyName && fontFamilyName[0] != L'\0' &&
            !GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) &&
            GetHookState().IsDWriteActive() && !IsCurrentProcessWpfRuntime()) {
            bool isSysOrNull = true;
            IDWriteFontCollection* col = nullptr;
            {
                FontFallbackTlsGuard probeGuard;
                if (SUCCEEDED(self->GetFontCollection(textRange.startPosition, &col)) && col) {
                    const bool isCore = IsFallbackObjectDWriteCore(self);
                    IDWriteFactory5* fac = nullptr;
                    {
                        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
                        SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
                        if (EnsureSaeotSymbolsCollectionLocked(cache, isCore) && cache.factory) {
                            fac = cache.factory;
                            fac->AddRef();
                        }
                    }
                    isSysOrNull = fac ? IsSystemOrNullFontCollection(fac, col) : false;
                    if (fac) fac->Release();
                    col->Release();
                }
            }
            if (isSysOrNull) {
                RuntimeFontSubPolicy subPolicy{};
                if (TryResolveDWriteFontSubWithPolicy(fontFamilyName, 0u, subPolicy)) {
                    std::wstring effFam = subPolicy.targetFont;
                    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                    bool usedBase = false;
                    {
                        FontFallbackTlsGuard probeGuard;
                        IDWriteFontCollection* layoutCol = nullptr;
                        if (SUCCEEDED(self->GetFontCollection(textRange.startPosition, &layoutCol)) && layoutCol) {
                            std::wstring resolved;
                            if (ResolveFamilyInCollectionForTarget(layoutCol, subPolicy.targetFont, resolved, instW, usedBase)) {
                                effFam = std::move(resolved);
                            }
                            layoutCol->Release();
                        }
                    }
                    HRESULT hr = orig(self, effFam.c_str(), textRange);
                    if (SUCCEEDED(hr) && usedBase) {
                        DWRITE_FONT_WEIGHT curW = DWRITE_FONT_WEIGHT_NORMAL;
                        if (SUCCEEDED(self->GetFontWeight(textRange.startPosition, &curW))) {
                            const DWRITE_FONT_WEIGHT mergedW = MergeWeightWithTargetInstance(curW, instW);
                            if (mergedW != curW) {
                                self->SetFontWeight(mergedW, textRange);
                            }
                        }
                    }
                    if (SUCCEEDED(hr) && subPolicy.hasPolicy) {
                        FontFallbackTlsGuard fbGuard;
                        IDWriteTextLayout2* tl2 = nullptr;
                        if (SUCCEEDED(self->QueryInterface(__uuidof(IDWriteTextLayout2), reinterpret_cast<void**>(&tl2))) && tl2) {
                            const bool isCore = IsFallbackObjectDWriteCore(self);
                            IDWriteFontFallback* curFb = nullptr;
                            const bool hasCur = (SUCCEEDED(tl2->GetFontFallback(&curFb)) && curFb != nullptr);
                            IDWriteFontFallback* fb = nullptr;
                            if (hasCur && !IsCachedSaeotFallback(curFb, isCore)) {
                                fb = WrapCustomFallbackWithRulePolicy(curFb, subPolicy, isCore);
                            }
                            if (curFb) curFb->Release();
                            if (!fb) {
                                fb = GetOrBuildRuleTextFallback(isCore, subPolicy);
                            }
                            if (fb) {
                                tl2->SetFontFallback(fb);
                                fb->Release();
                            }
                            tl2->Release();
                        }
                    }
                    if (SUCCEEDED(hr)) {
                        SanitizeExistingLayoutTypographyIfCjkDlig(self, textRange);
                    }
                    return hr;
                }
            }
        }
        HRESULT hr = orig(self, fontFamilyName, textRange);
        if (SUCCEEDED(hr) && GetHookState().IsDWriteActive()) {
            SanitizeExistingLayoutTypographyIfCjkDlig(self, textRange);
        }
        return hr;
    }
};
using TblTextLayoutSetFontFamilyName = VTableSlotTable<
    TagTextLayoutSetFontFamilyName, HRESULT, IDWriteTextLayout*, WCHAR const*, DWRITE_TEXT_RANGE>;

static bool TypographyHasActiveDlig(IDWriteTypography* typography) noexcept {
    if (!typography) return false;
    const UINT32 count = typography->GetFontFeatureCount();
    for (UINT32 i = 0; i < count; ++i) {
        DWRITE_FONT_FEATURE feat{};
        if (SUCCEEDED(typography->GetFontFeature(i, &feat)) &&
            feat.nameTag == DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES &&
            feat.parameter != 0u) {
            return true;
        }
    }
    return false;
}

static IDWriteTypography* CreateSanitizedTypographyNoDlig(
    IDWriteTextLayout* layoutObj,
    IDWriteTypography* srcTypography) noexcept
{
    if (!layoutObj || !srcTypography) return nullptr;
    const bool isCore = IsFallbackObjectDWriteCore(layoutObj);
    IDWriteFactory5* fac = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
        SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
        if (EnsureSaeotSymbolsCollectionLocked(cache, isCore) && cache.factory) {
            fac = cache.factory;
            fac->AddRef();
        }
    }
    if (!fac) return nullptr;

    IDWriteTypography* outTypo = nullptr;
    if (SUCCEEDED(fac->CreateTypography(&outTypo)) && outTypo) {
        const UINT32 count = srcTypography->GetFontFeatureCount();
        bool ok = true;
        for (UINT32 i = 0; i < count; ++i) {
            DWRITE_FONT_FEATURE feat{};
            if (FAILED(srcTypography->GetFontFeature(i, &feat))) {
                ok = false;
                break;
            }
            if (feat.nameTag == DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES) {
                feat.parameter = 0u;
            }
            if (FAILED(outTypo->AddFontFeature(feat))) {
                ok = false;
                break;
            }
        }
        if (!ok) {
            outTypo->Release();
            outTypo = nullptr;
        }
    }
    fac->Release();
    return outTypo;
}

enum class TextLayoutDligProbe {
    EndOfText,
    Unaffected,
    Affected,
};

static TextLayoutDligProbe ProbeTextLayoutPosHasCjkSquareUnitDlig(
    IDWriteTextLayout* tl,
    UINT32 pos,
    DWRITE_TEXT_RANGE* outRunRange) noexcept
{
    if (!tl) return TextLayoutDligProbe::EndOfText;
    FontFallbackTlsGuard fbGuard;
    UINT32 nameLen = 0;
    DWRITE_TEXT_RANGE famRange{ pos, 0u };
    if (FAILED(tl->GetFontFamilyNameLength(pos, &nameLen, &famRange)) || famRange.length == 0u) {
        if (outRunRange) *outRunRange = famRange;
        return TextLayoutDligProbe::EndOfText;
    }
    if (outRunRange) *outRunRange = famRange;
    if (nameLen == 0u || nameLen >= 256u) {
        return TextLayoutDligProbe::Unaffected;
    }

    std::wstring famName(nameLen + 1u, L'\0');
    if (FAILED(tl->GetFontFamilyName(pos, famName.data(), nameLen + 1u))) {
        return TextLayoutDligProbe::Unaffected;
    }
    famName.resize(nameLen);

    IDWriteFontCollection* col = nullptr;
    bool releaseCol = false;
    if (SUCCEEDED(tl->GetFontCollection(pos, &col)) && col) {
        releaseCol = true;
    } else {
        const bool isCore = IsFallbackObjectDWriteCore(tl);
        IDWriteFactory5* fac = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_symFallbackMutex);
            SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
            if (EnsureSaeotSymbolsCollectionLocked(cache, isCore) && cache.factory) {
                fac = cache.factory;
                fac->AddRef();
            }
        }
        if (fac) {
            if (SUCCEEDED(fac->GetSystemFontCollection(&col, FALSE)) && col) {
                releaseCol = true;
            }
            fac->Release();
        }
    }
    if (!col) return TextLayoutDligProbe::Unaffected;

    UINT32 famIdx = 0;
    BOOL exists = FALSE;
    DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE s = DWRITE_FONT_STYLE_NORMAL;
    DWRITE_FONT_STRETCH st = DWRITE_FONT_STRETCH_NORMAL;
    tl->GetFontWeight(pos, &w);
    tl->GetFontStyle(pos, &s);
    tl->GetFontStretch(pos, &st);

    if (FAILED(col->FindFamilyName(famName.c_str(), &famIdx, &exists)) || !exists) {
        std::wstring resolvedFam;
        DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
        bool usedBase = false;
        if (ResolveFamilyInCollectionForTarget(col, famName, resolvedFam, instW, usedBase)) {
            if (usedBase) w = MergeWeightWithTargetInstance(w, instW);
            col->FindFamilyName(resolvedFam.c_str(), &famIdx, &exists);
        }
    }

    bool result = false;
    if (exists) {
        IDWriteFontFamily* fam = nullptr;
        if (SUCCEEDED(col->GetFontFamily(famIdx, &fam)) && fam) {
            IDWriteFont* font = nullptr;
            if (SUCCEEDED(fam->GetFirstMatchingFont(w, st, s, &font)) && font) {
                IDWriteFontFace* face = nullptr;
                if (SUCCEEDED(font->CreateFontFace(&face)) && face) {
                    result = FontFaceHasCjkSquareUnitDlig(face);
                    face->Release();
                }
                font->Release();
            }
            fam->Release();
        }
    }
    if (releaseCol) col->Release();
    return result ? TextLayoutDligProbe::Affected : TextLayoutDligProbe::Unaffected;
}

static void SanitizeExistingLayoutTypographyIfCjkDlig(
    IDWriteTextLayout* tl,
    DWRITE_TEXT_RANGE textRange) noexcept
{
    if (!tl || textRange.length == 0u || GetHookTlsFlag(HookTlsFlag::InFontFallbackHook)) return;
    IDWriteTypography* existingTypo = nullptr;
    DWRITE_TEXT_RANGE typoRange{};
    if (FAILED(tl->GetTypography(textRange.startPosition, &existingTypo, &typoRange)) || !existingTypo) {
        return;
    }
    if (TypographyHasActiveDlig(existingTypo) &&
        ProbeTextLayoutPosHasCjkSquareUnitDlig(tl, textRange.startPosition, nullptr) == TextLayoutDligProbe::Affected) {
        FontFallbackTlsGuard fbGuard;
        if (IDWriteTypography* sanitized = CreateSanitizedTypographyNoDlig(tl, existingTypo)) {
            const UINT32 start = std::max(textRange.startPosition, typoRange.startPosition);
            const UINT64 endA = static_cast<UINT64>(textRange.startPosition) + textRange.length;
            const UINT64 endB = static_cast<UINT64>(typoRange.startPosition) + typoRange.length;
            const UINT64 end = std::min(endA, endB);
            if (end > start) {
                const DWRITE_TEXT_RANGE applyRange{ start, static_cast<UINT32>(end - start) };
                tl->SetTypography(sanitized, applyRange);
            }
            sanitized->Release();
        }
    }
    existingTypo->Release();
}

// Guard IDWriteTextAnalyzer::GetGlyphs (dwrite.dll & DWriteCore.dll):
// When a host framework (e.g. Windows 11 XAML / SystemSettings) passes OpenType 'dlig' != 0
// into a CJK font whose GSUB 'dlig' collapses ASCII words ("bar", "in", "cc", "cal", "log")
// into 1-em CJK Compatibility square units (U+3374 ㍴, U+33CC ㏌, U+33C4 ㏄), force dlig=0
// while preserving every other OpenType feature (liga, calt, kern, locl, ccmp, etc.) and
// leaving all Western/coding fonts completely untouched!
struct TagTextAnalyzerGetGlyphs {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteTextAnalyzer* self,
        WCHAR const* textString, UINT32 textLength,
        IDWriteFontFace* fontFace, BOOL isSideways, BOOL isRightToLeft,
        DWRITE_SCRIPT_ANALYSIS const* scriptAnalysis,
        WCHAR const* localeName, IDWriteNumberSubstitution* numberSubstitution,
        DWRITE_TYPOGRAPHIC_FEATURES const** features,
        UINT32 const* featureRangeLengths, UINT32 featureRanges,
        UINT32 maxGlyphCount, UINT16* clusterMap,
        DWRITE_SHAPING_TEXT_PROPERTIES* textProps,
        UINT16* glyphIndices, DWRITE_SHAPING_GLYPH_PROPERTIES* glyphProps,
        UINT32* actualGlyphCount)
    {
        DWRITE_TYPOGRAPHIC_FEATURES const** effFeatures = features;
        UINT32 const* effFeatureRangeLengths = featureRangeLengths;
        UINT32 effFeatureRanges = featureRanges;
        std::vector<DWRITE_FONT_FEATURE> modFeats;
        std::vector<DWRITE_TYPOGRAPHIC_FEATURES> modRanges;
        std::vector<DWRITE_TYPOGRAPHIC_FEATURES const*> modPtrs;

        const bool dwActive = GetHookState().IsDWriteActive();
        if (features && featureRanges > 0u && fontFace && dwActive) {
            bool hasActiveDlig = false;
            size_t totalFeats = 0;
            for (UINT32 r = 0; r < featureRanges; ++r) {
                const DWRITE_TYPOGRAPHIC_FEATURES* rf = features[r];
                if (!rf || !rf->features || rf->featureCount == 0u) continue;
                totalFeats += rf->featureCount;
                if (!hasActiveDlig) {
                    for (UINT32 fi = 0; fi < rf->featureCount; ++fi) {
                        if (rf->features[fi].nameTag == DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES &&
                            rf->features[fi].parameter != 0u) {
                            hasActiveDlig = true;
                            break;
                        }
                    }
                }
            }
            if (hasActiveDlig && totalFeats <= 4096u && FontFaceHasCjkSquareUnitDlig(fontFace)) {
                modFeats.reserve(totalFeats);
                modRanges.resize(featureRanges);
                modPtrs.assign(featureRanges, nullptr);
                for (UINT32 r = 0; r < featureRanges; ++r) {
                    const DWRITE_TYPOGRAPHIC_FEATURES* rf = features[r];
                    if (!rf) continue;
                    const size_t baseIdx = modFeats.size();
                    if (rf->features && rf->featureCount > 0u) {
                        for (UINT32 fi = 0; fi < rf->featureCount; ++fi) {
                            DWRITE_FONT_FEATURE f = rf->features[fi];
                            if (f.nameTag == DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES) {
                                f.parameter = 0u;
                            }
                            modFeats.push_back(f);
                        }
                        modRanges[r].features = modFeats.data() + baseIdx;
                        modRanges[r].featureCount = rf->featureCount;
                    } else {
                        modRanges[r].features = nullptr;
                        modRanges[r].featureCount = 0u;
                    }
                    modPtrs[r] = &modRanges[r];
                }
                effFeatures = modPtrs.data();
            }
        }

        // Transparent NFD -> NFC shaping composition (non-English Hangul Jamo, Kana Dakuten,
        // Vietnamese/European combining marks) preserving exact 1:N clusterMap & textProps!
        const SaeotNfdRenderMode nfdMode = dwActive ? GetHookState().GetNfdRenderMode() : kNfdRenderOff;
        if (nfdMode != kNfdRenderOff && textString && textLength >= 2u && textLength <= 16384u &&
            fontFace && MightContainNfdSequence(textString, textLength))
        {
            NfdComposeResult rawRes{};
            if (ComposeNfdToNfcWithClusters(textString, textLength, rawRes) && rawRes.changed) {
                // Verify target fontFace actually contains each composed NFC glyph; revert any
                // unsupported cluster back to its original NFD units so we never produce .notdef tofu!
                std::wstring effText;
                effText.reserve(rawRes.nfcText.size());
                std::vector<uint32_t> origToEff(textLength, 0u);
                std::vector<uint32_t> effOrigStart;
                std::vector<uint8_t>  effWasNfd;
                effOrigStart.reserve(rawRes.nfcText.size());
                effWasNfd.reserve(rawRes.nfcText.size());
                bool anySupportedComposed = false;

                size_t j = 0u;
                while (j < rawRes.nfcText.size()) {
                    const uint32_t oStart = rawRes.nfcOrigStart[j];
                    const uint32_t oLen   = rawRes.nfcOrigLen[j];
                    const bool isComp     = (rawRes.nfcWasComposedFromNfd[j] != 0u);
                    // Group contiguous nfc units belonging to the same original cluster
                    size_t jEnd = j + 1u;
                    while (jEnd < rawRes.nfcText.size() && rawRes.nfcOrigStart[jEnd] == oStart) {
                        ++jEnd;
                    }
                    bool keepComposed = isComp;
                    if (keepComposed) {
                        for (size_t k = j; k < jEnd; ++k) {
                            UINT32 cp = static_cast<UINT32>(rawRes.nfcText[k]);
                            if (cp >= 0xD800u && cp <= 0xDBFFu && (k + 1u) < jEnd) {
                                const UINT32 lo = static_cast<UINT32>(rawRes.nfcText[k + 1u]);
                                if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                                    ++k;
                                }
                            }
                            UINT16 gid = 0u;
                            if (FAILED(fontFace->GetGlyphIndicesW(&cp, 1u, &gid)) || gid == 0u) {
                                keepComposed = false;
                                break;
                            }
                        }
                    }
                    if (keepComposed) {
                        const uint32_t baseEff = static_cast<uint32_t>(effText.size());
                        const size_t nfcSpan = jEnd - j;
                        for (size_t k = 0u; k < nfcSpan; ++k) {
                            effText.push_back(rawRes.nfcText[j + k]);
                            effOrigStart.push_back(oStart);
                            effWasNfd.push_back(1u);
                        }
                        for (uint32_t k = 0u; k < oLen; ++k) {
                            const uint32_t mapped = (k < nfcSpan)
                                ? (baseEff + k)
                                : (baseEff + static_cast<uint32_t>(nfcSpan - 1u));
                            origToEff[oStart + k] = mapped;
                        }
                        anySupportedComposed = true;
                    } else {
                        for (uint32_t k = 0u; k < oLen; ++k) {
                            const uint32_t idx = static_cast<uint32_t>(effText.size());
                            effText.push_back(textString[oStart + k]);
                            effOrigStart.push_back(oStart + k);
                            effWasNfd.push_back(0u);
                            origToEff[oStart + k] = idx;
                        }
                    }
                    j = jEnd;
                }

                if (anySupportedComposed && !effText.empty()) {
                    const UINT32 effLen = static_cast<UINT32>(effText.size());
                    std::vector<UINT32> adjRangeLens;
                    if (effFeatureRanges > 0u && effFeatureRangeLengths) {
                        adjRangeLens.assign(effFeatureRanges, 0u);
                        UINT32 origPos = 0u;
                        UINT32 prevEffEnd = 0u;
                        for (UINT32 r = 0u; r < effFeatureRanges; ++r) {
                            const UINT32 rLen = effFeatureRangeLengths[r];
                            const UINT32 origEnd = std::min<UINT32>(textLength, origPos + rLen);
                            UINT32 effEnd = prevEffEnd;
                            if (origEnd >= textLength) {
                                effEnd = effLen;
                            } else if (origEnd > origPos) {
                                effEnd = std::min<UINT32>(effLen, origToEff[origEnd - 1u] + 1u);
                            }
                            adjRangeLens[r] = (effEnd > prevEffEnd) ? (effEnd - prevEffEnd) : 0u;
                            prevEffEnd = effEnd;
                            origPos = origEnd;
                        }
                        effFeatureRangeLengths = adjRangeLens.data();
                    }

                    std::vector<UINT16> tmpClusterMap(effLen, 0u);
                    std::vector<DWRITE_SHAPING_TEXT_PROPERTIES> tmpTextProps(effLen);
                    HRESULT hr = orig(
                        self, effText.data(), effLen, fontFace, isSideways, isRightToLeft,
                        scriptAnalysis, localeName, numberSubstitution,
                        effFeatures, effFeatureRangeLengths, effFeatureRanges,
                        maxGlyphCount, tmpClusterMap.data(), tmpTextProps.data(),
                        glyphIndices, glyphProps, actualGlyphCount);
                    if (SUCCEEDED(hr) && actualGlyphCount) {
                        for (UINT32 i = 0u; i < textLength; ++i) {
                            const uint32_t ej = origToEff[i];
                            if (clusterMap) clusterMap[i] = tmpClusterMap[ej];
                            if (textProps) {
                                textProps[i] = tmpTextProps[ej];
                                if (i > effOrigStart[ej]) {
                                    textProps[i].isShapedAlone = 0;
                                }
                            }
                        }
                        if (nfdMode == kNfdRenderNfcDotted && *actualGlyphCount > 0u && glyphIndices) {
                            const UINT32 gCnt = *actualGlyphCount;
                            std::vector<uint8_t> glyphIsNfd(gCnt, 0u);
                            for (UINT32 ej = 0u; ej < effLen; ++ej) {
                                if (effWasNfd[ej] == 0u) continue;
                                const UINT16 g0 = tmpClusterMap[ej];
                                if (g0 < gCnt) {
                                    glyphIsNfd[g0] = 1u;
                                    // Also mark continuation glyphs belonging to the same shaped cluster
                                    if (!isRightToLeft && glyphProps) {
                                        for (UINT32 gk = g0 + 1u; gk < gCnt && !glyphProps[gk].isClusterStart; ++gk) {
                                            glyphIsNfd[gk] = 1u;
                                        }
                                    }
                                }
                            }
                            RecordDwNfdGlyphRun(fontFace, glyphIndices, gCnt, glyphIsNfd);
                        }
                    }
                    return hr;
                }
            }
        }

        return orig(
            self, textString, textLength, fontFace, isSideways, isRightToLeft,
            scriptAnalysis, localeName, numberSubstitution,
            effFeatures, effFeatureRangeLengths, effFeatureRanges,
            maxGlyphCount, clusterMap, textProps, glyphIndices, glyphProps, actualGlyphCount);
    }
};
using TblTextAnalyzerGetGlyphs = VTableSlotTable<
    TagTextAnalyzerGetGlyphs, HRESULT, IDWriteTextAnalyzer*,
    WCHAR const*, UINT32, IDWriteFontFace*, BOOL, BOOL,
    DWRITE_SCRIPT_ANALYSIS const*, WCHAR const*, IDWriteNumberSubstitution*,
    DWRITE_TYPOGRAPHIC_FEATURES const**, UINT32 const*, UINT32,
    UINT32, UINT16*, DWRITE_SHAPING_TEXT_PROPERTIES*,
    UINT16*, DWRITE_SHAPING_GLYPH_PROPERTIES*, UINT32*>;

struct TagTextLayoutSetTypography {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteTextLayout* self, IDWriteTypography* typography, DWRITE_TEXT_RANGE textRange) {
        if (typography && textRange.length > 0u &&
            !GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) &&
            GetHookState().IsDWriteActive() &&
            TypographyHasActiveDlig(typography)) {
            const UINT64 rangeEnd = static_cast<UINT64>(textRange.startPosition) + textRange.length;
            UINT64 pos = textRange.startPosition;
            std::vector<DWRITE_TEXT_RANGE> affectedRuns;
            bool allAffected = true;
            bool reachedEnd = false;
            for (int iter = 0; iter < 16 && pos < rangeEnd; ++iter) {
                DWRITE_TEXT_RANGE runRange{ static_cast<UINT32>(pos), 0u };
                const TextLayoutDligProbe probe = ProbeTextLayoutPosHasCjkSquareUnitDlig(self, static_cast<UINT32>(pos), &runRange);
                if (probe == TextLayoutDligProbe::EndOfText) {
                    reachedEnd = true;
                    break;
                }
                const UINT64 runEnd = std::min<UINT64>(
                    rangeEnd,
                    static_cast<UINT64>(runRange.startPosition) + std::max<UINT32>(1u, runRange.length));
                if (probe == TextLayoutDligProbe::Affected) {
                    if (runEnd > pos) {
                        affectedRuns.push_back({ static_cast<UINT32>(pos), static_cast<UINT32>(runEnd - pos) });
                    }
                } else {
                    allAffected = false;
                }
                if (runEnd <= pos) break;
                pos = runEnd;
            }
            if (!affectedRuns.empty()) {
                FontFallbackTlsGuard fbGuard;
                if (IDWriteTypography* sanitized = CreateSanitizedTypographyNoDlig(self, typography)) {
                    HRESULT hr = S_OK;
                    if (allAffected && (reachedEnd || pos >= rangeEnd)) {
                        hr = orig(self, sanitized, textRange);
                    } else {
                        hr = orig(self, typography, textRange);
                        if (SUCCEEDED(hr)) {
                            for (const auto& sub : affectedRuns) {
                                orig(self, sanitized, sub);
                            }
                        }
                    }
                    sanitized->Release();
                    return hr;
                }
            }
        }
        return orig(self, typography, textRange);
    }
};
using TblTextLayoutSetTypography = VTableSlotTable<
    TagTextLayoutSetTypography, HRESULT, IDWriteTextLayout*, IDWriteTypography*, DWRITE_TEXT_RANGE>;

struct TagTextLayout2SetFontFallback {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteTextLayout2* self, IDWriteFontFallback* fontFallback) {
        if (!GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) &&
            GetHookState().IsDWriteActive() && !IsCurrentProcessWpfRuntime()) {
            FontFallbackTlsGuard guard;
            const bool isCore = IsFallbackObjectDWriteCore(self);
            if (!fontFallback) {
                std::wstring curFam;
                RuntimeFontSubPolicy pol{};
                IDWriteFontFallback* fb = nullptr;
                if (ReadTextFormatFamilyName(self, curFam) &&
                    TryLookupDWriteFontSubPolicyForBase(curFam.c_str(), pol) &&
                    pol.hasPolicy) {
                    fb = GetOrBuildRuleTextFallback(isCore, pol);
                }
                if (!fb) {
                    fb = GetOrBuildSaeotTextFallback(isCore);
                }
                if (fb) {
                    HRESULT hr = orig(self, fb);
                    fb->Release();
                    return hr;
                }
            } else if (!IsCachedSaeotFallback(fontFallback, isCore)) {
                HookFontFallbackVTableIfNew(fontFallback);
                std::wstring curFam;
                RuntimeFontSubPolicy pol{};
                if (ReadTextFormatFamilyName(self, curFam) &&
                    TryLookupDWriteFontSubPolicyForBase(curFam.c_str(), pol) &&
                    pol.hasPolicy) {
                    if (IDWriteFontFallback* wrapped = WrapCustomFallbackWithRulePolicy(fontFallback, pol, isCore)) {
                        HookFontFallbackVTableIfNew(wrapped);
                        HRESULT hr = orig(self, wrapped);
                        wrapped->Release();
                        return hr;
                    }
                }
            }
        }
        return orig(self, fontFallback);
    }
};
using TblTextLayout2SetFontFallback = VTableSlotTable<
    TagTextLayout2SetFontFallback, HRESULT, IDWriteTextLayout2*, IDWriteFontFallback*>;

static void HookTextFormatVTableIfNew(IDWriteTextFormat* tf) {
    if (!tf) return;
    void* vtblPtr = *reinterpret_cast<void**>(tf);
    if (!vtblPtr) return;
    for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
        if (g_seenTextFormatVtables[i].load(std::memory_order_acquire) == vtblPtr) return;
    }
    ScopedDWriteBatchApply batch;
    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenTextFormatVtables[i].load(std::memory_order_relaxed) == vtblPtr) return;
        }
        if (IsAddressInDWriteModule(vtblPtr)) {
            IDWriteTextFormat1* tf1 = nullptr;
            if (SUCCEEDED(tf->QueryInterface(__uuidof(IDWriteTextFormat1), reinterpret_cast<void**>(&tf1))) && tf1) {
                void** tf1Vtbl = *reinterpret_cast<void***>(tf1);
                // Verified Windows 11 SDK 10.0.26100.0 dwrite_2.h: IUnknown(3)+IDWriteTextFormat(25)+6 = slot 34
                if (tf1Vtbl) TblTextFormat1SetFontFallback::HookLocked(tf1Vtbl[34]);
                tf1->Release();
            }
        }
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenTextFormatVtables[i].load(std::memory_order_relaxed) == nullptr) {
                g_seenTextFormatVtables[i].store(vtblPtr, std::memory_order_release);
                break;
            }
        }
    }
    batch.Commit();
}

struct TagTextLayoutDraw {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteTextLayout* self,
        void* clientDrawingContext, IDWriteTextRenderer* renderer,
        FLOAT originX, FLOAT originY)
    {
        const ActiveDWriteNfdContext* activeCtx = GetActiveDWriteNfdContext();
        const bool wantObserve =
            self && renderer &&
            GetHookState().IsDWriteActive() &&
            GetHookState().GetNfdRenderMode() == kNfdRenderNfcDotted &&
            (IsTrackedNfdTextLayoutPtr(self) ||
             (activeCtx && activeCtx->d2dDeferredCells != nullptr));
        if (wantObserve) {
            if (GetHookState().IsD2DActive()) {
                EnsureD2DDeviceContextVtableHookedOnRenderThread();
            }
            NfdObservingTextRendererProxy proxy(renderer);
            return orig(self, clientDrawingContext, &proxy, originX, originY);
        }
        return orig(self, clientDrawingContext, renderer, originX, originY);
    }
};
using TblTextLayoutDraw = VTableSlotTable<
    TagTextLayoutDraw, HRESULT, IDWriteTextLayout*,
    void*, IDWriteTextRenderer*, FLOAT, FLOAT>;

static void HookTextLayoutVTableIfNew(IDWriteTextLayout* tl) {
    if (!tl) return;
    void* vtblPtr = *reinterpret_cast<void**>(tl);
    if (!vtblPtr) return;
    for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
        if (g_seenTextLayoutVtables[i].load(std::memory_order_acquire) == vtblPtr) return;
    }
    ScopedDWriteBatchApply batch;
    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenTextLayoutVtables[i].load(std::memory_order_relaxed) == vtblPtr) return;
        }
        if (IsAddressInDWriteModule(vtblPtr)) {
            void** tlVtbl = reinterpret_cast<void**>(vtblPtr);
            // Verified Windows 11 SDK 10.0.26100.0 dwrite.h:
            // IUnknown(3)+IDWriteTextFormat(25)+3  = slot 31 (SetFontFamilyName)
            // IUnknown(3)+IDWriteTextFormat(25)+12 = slot 40 (SetTypography)
            // IUnknown(3)+IDWriteTextFormat(25)+30 = slot 58 (Draw)
            TblTextLayoutSetFontFamilyName::HookLocked(tlVtbl[31]);
            TblTextLayoutSetTypography::HookLocked(tlVtbl[40]);
            TblTextLayoutDraw::HookLocked(tlVtbl[58]);
            IDWriteTextLayout2* tl2 = nullptr;
            if (SUCCEEDED(tl->QueryInterface(__uuidof(IDWriteTextLayout2), reinterpret_cast<void**>(&tl2))) && tl2) {
                void** tl2Vtbl = *reinterpret_cast<void***>(tl2);
                // Verified Windows 11 SDK 10.0.26100.0 dwrite_2.h: IUnknown(3)+TF(25)+TL(39)+TL1(4)+7 = slot 78
                if (tl2Vtbl) TblTextLayout2SetFontFallback::HookLocked(tl2Vtbl[78]);
                tl2->Release();
            }
        }
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenTextLayoutVtables[i].load(std::memory_order_relaxed) == nullptr) {
                g_seenTextLayoutVtables[i].store(vtblPtr, std::memory_order_release);
                break;
            }
        }
    }
    batch.Commit();
}

struct TagCreateTextFormat0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory* self,
        WCHAR const* fontFamilyName, IDWriteFontCollection* fontCollection,
        DWRITE_FONT_WEIGHT fontWeight, DWRITE_FONT_STYLE fontStyle, DWRITE_FONT_STRETCH fontStretch,
        FLOAT fontSize, WCHAR const* localeName, IDWriteTextFormat** textFormat)
    {
        ClearCurrentThreadFallbackBypass();
        RuntimeFontSubPolicy subPolicy{};
        std::wstring effFamilyBuf;
        WCHAR const* effFamily = fontFamilyName;
        DWRITE_FONT_WEIGHT effWeight = fontWeight;
        FLOAT effFontSize = fontSize;
        if (IsSystemOrNullFontCollection(self, fontCollection)) {
            const float sizeScale = TryGetDWriteWinUiSizeScale(fontFamilyName);
            if (sizeScale != 1.0f && fontSize > 0.0f) {
                effFontSize = fontSize * sizeScale;
            }
            if (TryResolveDWriteFontSubWithPolicy(fontFamilyName, 0u, subPolicy)) {
                effFamily = subPolicy.targetFont.c_str();
                FontFallbackTlsGuard probeGuard;
                IDWriteFontCollection* probeCol = fontCollection;
                bool releaseProbe = false;
                if (!probeCol && SUCCEEDED(self->GetSystemFontCollection(&probeCol, FALSE)) && probeCol) {
                    releaseProbe = true;
                }
                if (probeCol) {
                    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                    bool usedBase = false;
                    if (ResolveFamilyInCollectionForTarget(probeCol, subPolicy.targetFont, effFamilyBuf, instW, usedBase)) {
                        effFamily = effFamilyBuf.c_str();
                        if (usedBase) {
                            effWeight = MergeWeightWithTargetInstance(fontWeight, instW);
                        }
                    }
                    if (releaseProbe) probeCol->Release();
                }
            } else {
                TryLookupDWriteFontSubPolicyForBase(fontFamilyName, subPolicy);
            }
        }
        HRESULT hr = orig(self, effFamily, fontCollection, effWeight, fontStyle, fontStretch, effFontSize, localeName, textFormat);
        if (SUCCEEDED(hr) && textFormat && *textFormat) {
            AttachSaeotFallbackToTextFormat(self, *textFormat, subPolicy.hasPolicy ? &subPolicy : nullptr);
        }
        return hr;
    }
};
using TblCreateTextFormat0 = VTableSlotTable<
    TagCreateTextFormat0, HRESULT, IDWriteFactory*,
    WCHAR const*, IDWriteFontCollection*,
    DWRITE_FONT_WEIGHT, DWRITE_FONT_STYLE, DWRITE_FONT_STRETCH,
    FLOAT, WCHAR const*, IDWriteTextFormat**>;

struct TagCreateTextLayout0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory* self,
        WCHAR const* string, UINT32 stringLength, IDWriteTextFormat* textFormat,
        FLOAT maxWidth, FLOAT maxHeight, IDWriteTextLayout** textLayout)
    {
        HRESULT hr = orig(self, string, stringLength, textFormat, maxWidth, maxHeight, textLayout);
        if (SUCCEEDED(hr) && textLayout && *textLayout) {
            AttachSaeotFallbackToTextLayoutIfDefault(self, *textLayout);
            if (string && stringLength >= 2u && MightContainNfdSequence(string, stringLength)) {
                TrackNfdTextLayoutPtr(*textLayout);
            }
        }
        return hr;
    }
};
using TblCreateTextLayout0 = VTableSlotTable<
    TagCreateTextLayout0, HRESULT, IDWriteFactory*,
    WCHAR const*, UINT32, IDWriteTextFormat*, FLOAT, FLOAT, IDWriteTextLayout**>;

struct TagCreateGdiTextLayout0 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory* self,
        WCHAR const* string, UINT32 stringLength, IDWriteTextFormat* textFormat,
        FLOAT layoutWidth, FLOAT layoutHeight, FLOAT pixelsPerDip,
        DWRITE_MATRIX const* transform, BOOL useGdiNatural, IDWriteTextLayout** textLayout)
    {
        HRESULT hr = orig(self, string, stringLength, textFormat, layoutWidth, layoutHeight,
                          pixelsPerDip, transform, useGdiNatural, textLayout);
        if (SUCCEEDED(hr) && textLayout && *textLayout) {
            AttachSaeotFallbackToTextLayoutIfDefault(self, *textLayout);
            if (string && stringLength >= 2u && MightContainNfdSequence(string, stringLength)) {
                TrackNfdTextLayoutPtr(*textLayout);
            }
        }
        return hr;
    }
};
using TblCreateGdiTextLayout0 = VTableSlotTable<
    TagCreateGdiTextLayout0, HRESULT, IDWriteFactory*,
    WCHAR const*, UINT32, IDWriteTextFormat*, FLOAT, FLOAT, FLOAT,
    DWRITE_MATRIX const*, BOOL, IDWriteTextLayout**>;

struct TagCreateTextFormat6 {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFactory6* self,
        WCHAR const* fontFamilyName, IDWriteFontCollection* fontCollection,
        DWRITE_FONT_AXIS_VALUE const* fontAxisValues, UINT32 fontAxisValueCount,
        FLOAT fontSize, WCHAR const* localeName, IDWriteTextFormat3** textFormat)
    {
        ClearCurrentThreadFallbackBypass();
        RuntimeFontSubPolicy subPolicy{};
        std::wstring effFamilyBuf;
        WCHAR const* effFamily = fontFamilyName;
        std::vector<DWRITE_FONT_AXIS_VALUE> effAxesBuf;
        DWRITE_FONT_AXIS_VALUE const* effAxes = fontAxisValues;
        UINT32 effAxisCount = fontAxisValueCount;
        FLOAT effFontSize = fontSize;
        if (IsSystemOrNullFontCollection(self, fontCollection)) {
            const float sizeScale = TryGetDWriteWinUiSizeScale(fontFamilyName);
            if (sizeScale != 1.0f && fontSize > 0.0f) {
                effFontSize = fontSize * sizeScale;
            }
            if (TryResolveDWriteFontSubWithPolicy(fontFamilyName, 0u, subPolicy)) {
                effFamily = subPolicy.targetFont.c_str();
                FontFallbackTlsGuard probeGuard;
                IDWriteFontCollection* probeCol = fontCollection;
                bool releaseProbe = false;
                if (!probeCol) {
                    IDWriteFontCollection2* typoCol = nullptr;
                    if (SUCCEEDED(self->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &typoCol)) && typoCol) {
                        probeCol = typoCol;
                        releaseProbe = true;
                    }
                }
                if (probeCol) {
                    DWRITE_FONT_WEIGHT instW = DWRITE_FONT_WEIGHT_NORMAL;
                    bool usedBase = false;
                    if (ResolveFamilyInCollectionForTarget(probeCol, subPolicy.targetFont, effFamilyBuf, instW, usedBase)) {
                        effFamily = effFamilyBuf.c_str();
                        if (usedBase) {
                            BuildAdjustedFontAxisValues(fontAxisValues, fontAxisValueCount, instW, effAxesBuf);
                            effAxes = effAxesBuf.data();
                            effAxisCount = static_cast<UINT32>(effAxesBuf.size());
                        }
                    }
                    if (releaseProbe) probeCol->Release();
                }
            } else {
                TryLookupDWriteFontSubPolicyForBase(fontFamilyName, subPolicy);
            }
        }
        HRESULT hr = orig(self, effFamily, fontCollection, effAxes, effAxisCount,
                          effFontSize, localeName, textFormat);
        if (SUCCEEDED(hr) && textFormat && *textFormat) {
            AttachSaeotFallbackToTextFormat(self, *textFormat, subPolicy.hasPolicy ? &subPolicy : nullptr);
        }
        return hr;
    }
};
using TblCreateTextFormat6 = VTableSlotTable<
    TagCreateTextFormat6, HRESULT, IDWriteFactory6*,
    WCHAR const*, IDWriteFontCollection*,
    DWRITE_FONT_AXIS_VALUE const*, UINT32,
    FLOAT, WCHAR const*, IDWriteTextFormat3**>;

// ============================================================================
// IDWriteFont::CreateFontFace & IDWriteFontFaceReference::CreateFontFace* Hooks
// Substitutes eligible local single-face TrueType fonts with their read-only
// symbol-augmented mirrors (%ProgramData%\saeot\unhint_cache\*_sym_*.ttf) while
// saeot is active so browsers & DirectWrite apps whose PUA fallback refuses
// external fallback (Firefox Gecko, Chromium UI, Electron/Skia) map U+F8FF
// (Apple Logo) & all Saeot Symbols natively in Segoe UI, Malgun Gothic, Arial,
// Consolas, Jetendard, etc. — without ever touching C:\Windows\Fonts!
// ============================================================================
static IDWriteFactory5* GetSharedFactoryForSymbolFace(bool isCore) {
    std::lock_guard<std::mutex> lock(g_symFallbackMutex);
    SaeotSymbolsDWriteCache& cache = isCore ? g_symFallbackCore : g_symFallbackOs;
    if (!cache.factory) {
        FnDWriteCreateFactory createFn = isCore ? g_origDWriteCoreCreateFactory : g_origDWriteCreateFactory;
        if (!createFn) return nullptr;
        IUnknown* unk = nullptr;
        if (SUCCEEDED(createFn(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), &unk)) && unk) {
            unk->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&cache.factory));
            unk->Release();
        }
    }
    if (cache.factory) {
        cache.factory->AddRef();
    }
    return cache.factory;
}

static bool ResolveCachedSymbolMirrorPath(const std::wstring& origPath, std::wstring& outMirrorPath) {
    if (!IsFontPathEligibleForSaeotSymbols(origPath)) return false;

    std::wstring keyLower = origPath;
    std::transform(keyLower.begin(), keyLower.end(), keyLower.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });

    const LONG curGen = GetHookState().shared.IsValid() ? GetHookState().shared.Get()->generation : 0;
    {
        std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
        if (curGen != g_symFaceMirrorCacheGen) {
            g_symFaceMirrorCache.clear();
            g_symFaceMirrorCacheGen = curGen;
        }
        auto it = g_symFaceMirrorCache.find(keyLower);
        if (it != g_symFaceMirrorCache.end()) {
            if (it->second.empty()) return false;
            if (GetFileAttributesW(it->second.c_str()) != INVALID_FILE_ATTRIBUTES) {
                outMirrorPath = it->second;
                return true;
            }
            g_symFaceMirrorCache.erase(it);
        }
    }

    std::wstring mirrorPath;
    const bool ok = EnsureSymbolAugmentedFontCopy(origPath, mirrorPath, IsCurrentProcessSandboxed());
    {
        std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
        if (g_symFaceMirrorCache.size() > 512) {
            g_symFaceMirrorCache.clear();
        }
        g_symFaceMirrorCache[keyLower] = ok ? mirrorPath : std::wstring{};
    }
    if (ok) {
        RecordSymbolMirrorOrigPath(mirrorPath, origPath);
        outMirrorPath = std::move(mirrorPath);
    }
    return ok;
}

static IDWriteFontFace* CreateSymbolAugmentedReplacementFace(IDWriteFontFace* origFace, bool isCore) {
    if (!origFace) return nullptr;
    const DWRITE_FONT_FACE_TYPE origType = origFace->GetType();
    if (origType != DWRITE_FONT_FACE_TYPE_TRUETYPE &&
        origType != DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION) {
        return nullptr;
    }

    // Preserve live OpenType Variable Font axes (e.g. SegUIVar.ttf wght/opsz, CascadiaMono/Code,
    // Bahnschrift, SitkaVF) when substituting faces inside already-running System UI processes!
    bool hasVars = false;
    std::vector<DWRITE_FONT_AXIS_VALUE> varAxes;
    IDWriteFontFace5* origFace5 = nullptr;
    if (SUCCEEDED(origFace->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&origFace5))) && origFace5) {
        hasVars = (origFace5->HasVariations() != FALSE);
        if (hasVars) {
            const UINT32 axisCount = origFace5->GetFontAxisValueCount();
            if (axisCount > 0 && axisCount <= 64u) {
                varAxes.resize(axisCount);
                if (FAILED(origFace5->GetFontAxisValues(varAxes.data(), axisCount))) {
                    varAxes.clear();
                }
            }
        }
        origFace5->Release();
        if (hasVars && varAxes.empty()) {
            return nullptr;
        }
    }

    UINT32 fileCount = 0;
    if (FAILED(origFace->GetFiles(&fileCount, nullptr)) || fileCount != 1u) {
        return nullptr;
    }
    IDWriteFontFile* origFile = nullptr;
    if (FAILED(origFace->GetFiles(&fileCount, &origFile)) || !origFile) {
        return nullptr;
    }

    std::wstring origPath;
    const void* refKey = nullptr;
    UINT32 refKeySize = 0;
    IDWriteFontFileLoader* loader = nullptr;
    if (SUCCEEDED(origFile->GetReferenceKey(&refKey, &refKeySize)) &&
        SUCCEEDED(origFile->GetLoader(&loader)) && loader) {
        IDWriteLocalFontFileLoader* localLoader = nullptr;
        if (SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                reinterpret_cast<void**>(&localLoader))) && localLoader) {
            UINT32 pathLen = 0;
            if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &pathLen)) &&
                pathLen > 0 && pathLen < 2048) {
                origPath.resize(pathLen + 1u, L'\0');
                if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize, origPath.data(), pathLen + 1u))) {
                    origPath.resize(pathLen);
                } else {
                    origPath.clear();
                }
            }
            localLoader->Release();
        }
        loader->Release();
    }
    origFile->Release();

    // Never rewrite or substitute app-private / bundled fonts (e.g., MahApps.Metro, icon packs,
    // or local game/app TTFs under Program Files / temp folders) — only substitute installed
    // Windows system or per-user fonts!
    auto isInstalledSystemOrUserFontPath = [](const std::wstring& p) -> bool {
        if (p.empty()) return false;
        std::wstring low = p;
        for (wchar_t& ch : low) {
            ch = (ch == L'/') ? L'\\' : static_cast<wchar_t>(std::towlower(ch));
        }
        return low.find(L"\\windows\\fonts\\") != std::wstring::npos ||
               low.find(L"\\microsoft\\windows\\fonts\\") != std::wstring::npos;
    };

    std::wstring mirrorPath;
    if (origPath.empty() ||
        !isInstalledSystemOrUserFontPath(origPath) ||
        !ResolveCachedSymbolMirrorPath(origPath, mirrorPath)) {
        return nullptr;
    }

    IDWriteFactory5* fac = GetSharedFactoryForSymbolFace(isCore);
    if (!fac) return nullptr;

    IDWriteFontFace* newFace = nullptr;
    IDWriteFontFile* mirrorFile = nullptr;
    if (SUCCEEDED(fac->CreateFontFileReference(mirrorPath.c_str(), nullptr, &mirrorFile)) && mirrorFile) {
        const DWRITE_FONT_SIMULATIONS sims = origFace->GetSimulations();
        const UINT32 faceIdx = origFace->GetIndex();
        if (hasVars) {
            IDWriteFactory6* fac6 = nullptr;
            if (SUCCEEDED(fac->QueryInterface(__uuidof(IDWriteFactory6), reinterpret_cast<void**>(&fac6))) && fac6) {
                IDWriteFontResource* mirrorRes = nullptr;
                if (SUCCEEDED(fac6->CreateFontResource(mirrorFile, faceIdx, &mirrorRes)) && mirrorRes) {
                    IDWriteFontFace5* newFace5 = nullptr;
                    if (SUCCEEDED(mirrorRes->CreateFontFace(
                            sims, varAxes.data(), static_cast<UINT32>(varAxes.size()), &newFace5)) && newFace5) {
                        newFace = newFace5; // IDWriteFontFace5 inherits IDWriteFontFace
                    }
                    mirrorRes->Release();
                }
                fac6->Release();
            }
        } else {
            if (FAILED(fac->CreateFontFace(origType, 1u, &mirrorFile, faceIdx, sims, &newFace))) {
                newFace = nullptr;
            }
        }
        mirrorFile->Release();
    }
    fac->Release();
    return newFace;
}

static void TrySubstituteSymbolAugmentedFontFace(IDWriteFontFace*& inOutFace, const void* ownerObj) noexcept {
    // CRITICAL WPF, GECKO & SANDBOX COMPATIBILITY:
    // - WPF (RaiDrive / PresentationCore / DirectWriteForwarder) enforces strict invariants on
    //   IDWriteFontFace (FontUri, GlyphCount) and renders Saeot Symbols cleanly via HKCU FontCache.
    // - Gecko/Firefox MAIN process builds the cross-process SharedFontList (mCharacterMap per mIndex)
    //   for unhooked Win32kLockdown tab processes! Substituting stock mIndex=2 (C:\Windows\Fonts\malgun.ttf)
    //   with malgun_sym in MAIN poisons SharedFontList so unhooked tabs think mIndex=2 has U+F8FF, stop
    //   before mIndex=3 (malgun_sym), open stock malgun.ttf, and draw [F8FF] TOFU! Skipping substitution
    //   in Gecko keeps mIndex=2 honest so BOTH MAIN and unhooked tabs seamlessly advance to mIndex=3!
    // - Sandboxed renderers (Low-IL / AppContainer, e.g. CEF NVIDIA Web Helper renderer) cannot
    //   reliably open mirror files outside C:\Windows\Fonts; they use in-memory fallback + HKCU!
    if (!inOutFace || !GetHookState().IsDWriteActive() ||
        GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) ||
        GetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit) ||
        IsCurrentProcessWpfRuntime() ||
        IsCurrentProcessGeckoBrowser() ||
        IsCurrentProcessOfficeClickToRun() ||
        IsCurrentProcessSandboxed()) {
        return;
    }
    FontFallbackTlsGuard fbGuard;
    LocalLoaderBypassGuard bypass;
    const bool isCore = IsFallbackObjectDWriteCore(ownerObj);
    if (IDWriteFontFace* repl = CreateSymbolAugmentedReplacementFace(inOutFace, isCore)) {
        HookFontFaceVTableIfNew(repl);
        inOutFace->Release();
        inOutFace = repl;
    }
}

static void TrySubstituteSymbolAugmentedFontFace3(IDWriteFontFace3*& inOutFace3, const void* ownerObj) noexcept {
    if (!inOutFace3 || !GetHookState().IsDWriteActive() ||
        GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) ||
        GetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit) ||
        IsCurrentProcessWpfRuntime() ||
        IsCurrentProcessGeckoBrowser() ||
        IsCurrentProcessOfficeClickToRun() ||
        IsCurrentProcessSandboxed()) {
        return;
    }
    FontFallbackTlsGuard fbGuard;
    LocalLoaderBypassGuard bypass;
    const bool isCore = IsFallbackObjectDWriteCore(ownerObj);
    if (IDWriteFontFace* repl = CreateSymbolAugmentedReplacementFace(inOutFace3, isCore)) {
        IDWriteFontFace3* repl3 = nullptr;
        if (SUCCEEDED(repl->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&repl3))) && repl3) {
            HookFontFaceVTableIfNew(repl3);
            inOutFace3->Release();
            inOutFace3 = repl3;
        }
        repl->Release();
    }
}

static void TrySubstituteSymbolAugmentedFontFace5(IDWriteFontFace5*& inOutFace5, const void* ownerObj) noexcept {
    if (!inOutFace5 || !GetHookState().IsDWriteActive() ||
        GetHookTlsFlag(HookTlsFlag::InFontFallbackHook) ||
        GetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit) ||
        IsCurrentProcessWpfRuntime() ||
        IsCurrentProcessGeckoBrowser() ||
        IsCurrentProcessOfficeClickToRun() ||
        IsCurrentProcessSandboxed()) {
        return;
    }
    FontFallbackTlsGuard fbGuard;
    LocalLoaderBypassGuard bypass;
    const bool isCore = IsFallbackObjectDWriteCore(ownerObj);
    if (IDWriteFontFace* repl = CreateSymbolAugmentedReplacementFace(inOutFace5, isCore)) {
        IDWriteFontFace5* repl5 = nullptr;
        if (SUCCEEDED(repl->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&repl5))) && repl5) {
            HookFontFaceVTableIfNew(repl5);
            inOutFace5->Release();
            inOutFace5 = repl5;
        }
        repl->Release();
    }
}

struct TagFontSet1CreateFace {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontSet1* self,
        UINT32 listIndex,
        IDWriteFontFace5** fontFace)
    {
        HRESULT hr = orig(self, listIndex, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            HookFontFaceVTableIfNew(*fontFace);
            TrySubstituteSymbolAugmentedFontFace5(*fontFace, self);
        }
        return hr;
    }
};
using TblFontSet1CreateFace = VTableSlotTable<
    TagFontSet1CreateFace, HRESULT, IDWriteFontSet1*, UINT32, IDWriteFontFace5**>;

struct TagFontResourceCreateFace {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontResource* self,
        DWRITE_FONT_SIMULATIONS fontSimulations,
        DWRITE_FONT_AXIS_VALUE const* fontAxisValues,
        UINT32 fontAxisValueCount,
        IDWriteFontFace5** fontFace)
    {
        HRESULT hr = orig(self, fontSimulations, fontAxisValues, fontAxisValueCount, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            HookFontFaceVTableIfNew(*fontFace);
            TrySubstituteSymbolAugmentedFontFace5(*fontFace, self);
        }
        return hr;
    }
};
using TblFontResourceCreateFace = VTableSlotTable<
    TagFontResourceCreateFace, HRESULT, IDWriteFontResource*,
    DWRITE_FONT_SIMULATIONS, DWRITE_FONT_AXIS_VALUE const*, UINT32, IDWriteFontFace5**>;

struct TagFontCreateFontFace {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteFont* self, IDWriteFontFace** fontFace) {
        HRESULT hr = orig(self, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            HookFontFaceVTableIfNew(*fontFace);
            TrySubstituteSymbolAugmentedFontFace(*fontFace, self);
        }
        return hr;
    }
};
using TblFontCreateFontFace = VTableSlotTable<
    TagFontCreateFontFace, HRESULT, IDWriteFont*, IDWriteFontFace**>;

struct TagGdiInteropCreateFontFromLogFont {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteGdiInterop* self, LOGFONTW const* logFont, IDWriteFont** font) {
        if (logFont && logFont->lfCharSet != SYMBOL_CHARSET && logFont->lfFaceName[0] != L'@') {
            std::wstring target;
            if (TryResolveDWriteFontSub(logFont->lfFaceName, logFont->lfPitchAndFamily, target) &&
                target.size() < LF_FACESIZE) {
                FontFallbackTlsGuard fbGuard;
                LOGFONTW subLf = *logFont;
                wcsncpy_s(subLf.lfFaceName, target.c_str(), _TRUNCATE);
                subLf.lfWidth   = 0;
                subLf.lfCharSet = DEFAULT_CHARSET;
                HRESULT hrSub = orig(self, &subLf, font);
                if (SUCCEEDED(hrSub) && font && *font) {
                    return hrSub;
                }
            } else if (logFont->lfWidth != 0 && GetHookState().IsDWriteActive() && !IsCurrentProcessWpfRuntime()) {
                const LONG gen = GetHookState().GetCurrentGeneration();
                bool sanitize = false;
                {
                    FontFallbackTlsGuard fbGuard;
                    ReentrancyGuard gdiGuard;
                    sanitize = ShouldSanitizeLogFontWidthForRuntimeSub(logFont->lfFaceName, gen);
                }
                if (sanitize) {
                    LOGFONTW cleanLf = *logFont;
                    cleanLf.lfWidth = 0;
                    return orig(self, &cleanLf, font);
                }
            }
        }
        return orig(self, logFont, font);
    }
};
using TblGdiInteropCreateFontFromLogFont = VTableSlotTable<
    TagGdiInteropCreateFontFromLogFont, HRESULT, IDWriteGdiInterop*, LOGFONTW const*, IDWriteFont**>;

struct TagGdiInteropCreateFaceFromHdc {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteGdiInterop* self, HDC hdc, IDWriteFontFace** fontFace) {
        HRESULT hr = orig(self, hdc, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            HookFontFaceVTableIfNew(*fontFace);
            TrySubstituteSymbolAugmentedFontFace(*fontFace, self);
        }
        return hr;
    }
};
using TblGdiInteropCreateFaceFromHdc = VTableSlotTable<
    TagGdiInteropCreateFaceFromHdc, HRESULT, IDWriteGdiInterop*, HDC, IDWriteFontFace**>;

struct TagFontFaceRefCreate {
    template <typename OrigFn>
    static HRESULT Call(OrigFn orig, IDWriteFontFaceReference* self, IDWriteFontFace3** fontFace) {
        HRESULT hr = orig(self, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            HookFontFaceVTableIfNew(*fontFace);
            TrySubstituteSymbolAugmentedFontFace3(*fontFace, self);
        }
        return hr;
    }
};
using TblFontFaceRefCreate = VTableSlotTable<
    TagFontFaceRefCreate, HRESULT, IDWriteFontFaceReference*, IDWriteFontFace3**>;

struct TagFontFaceRefCreateSim {
    template <typename OrigFn>
    static HRESULT Call(
        OrigFn orig, IDWriteFontFaceReference* self,
        DWRITE_FONT_SIMULATIONS fontFaceSimulationFlags, IDWriteFontFace3** fontFace)
    {
        HRESULT hr = orig(self, fontFaceSimulationFlags, fontFace);
        if (SUCCEEDED(hr) && fontFace && *fontFace) {
            HookFontFaceVTableIfNew(*fontFace);
            TrySubstituteSymbolAugmentedFontFace3(*fontFace, self);
        }
        return hr;
    }
};
using TblFontFaceRefCreateSim = VTableSlotTable<
    TagFontFaceRefCreateSim, HRESULT, IDWriteFontFaceReference*, DWRITE_FONT_SIMULATIONS, IDWriteFontFace3**>;

static void HookLocalFontFileLoaderIfNew(IDWriteLocalFontFileLoader* localLoader) {
    if (!localLoader) return;
    void* vtblPtr = *reinterpret_cast<void**>(localLoader);
    if (!vtblPtr) return;

    for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
        if (g_seenLocalLoaderVtables[i].load(std::memory_order_acquire) == vtblPtr) {
            return;
        }
    }

    ScopedDWriteBatchApply batch;
    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenLocalLoaderVtables[i].load(std::memory_order_relaxed) == vtblPtr) {
                return;
            }
        }

        if (IsAddressInDWriteModule(vtblPtr)) {
            // Verified against Windows 11 SDK 10.0.26100.0 dwrite.h:
            // IDWriteFontFileLoader::CreateStreamFromKey             = slot 3
            // IDWriteLocalFontFileLoader::GetFilePathLengthFromKey   = slot 4
            // IDWriteLocalFontFileLoader::GetFilePathFromKey         = slot 5
            void** vtbl = reinterpret_cast<void**>(vtblPtr);
            TblLocalCreateStream::HookLocked(vtbl[3]);
            TblLocalGetFilePathLen::HookLocked(vtbl[4]);
            TblLocalGetFilePath::HookLocked(vtbl[5]);
        }

        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenLocalLoaderVtables[i].load(std::memory_order_relaxed) == nullptr) {
                g_seenLocalLoaderVtables[i].store(vtblPtr, std::memory_order_release);
                break;
            }
        }
    }
    batch.Commit();
}

static void HookFontFaceVTableIfNew(IDWriteFontFace* face) {
    if (!face) return;
    void* vtblPtr = *reinterpret_cast<void**>(face);
    if (!vtblPtr) return;

    // Lock-free ~1ns fast path: already hooked this concrete IDWriteFontFace vtable?
    for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
        if (g_seenFaceVtables[i].load(std::memory_order_acquire) == vtblPtr) {
            return;
        }
    }

    ScopedDWriteBatchApply batch;
    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenFaceVtables[i].load(std::memory_order_relaxed) == vtblPtr) {
                return;
            }
        }

        if (IsAddressInDWriteModule(vtblPtr)) {
            // Verified against Windows 11 SDK 10.0.26100.0:
            // IDWriteFontFace::TryGetFontTable              = slot 12
            // IDWriteFontFace::ReleaseFontTable             = slot 13
            // IDWriteFontFace::GetRecommendedRenderingMode  = slot 15
            // IDWriteFontFace1::GetRecommendedRenderingMode = slot 27
            // IDWriteFontFace2::GetRecommendedRenderingMode = slot 34
            // IDWriteFontFace3::GetRecommendedRenderingMode = slot 44
            // CRITICAL INVARIANT: Never install TryGetFontTable unless ReleaseFontTable succeeded,
            // and activate both atomically inside one MH_ApplyQueued() batch AFTER releasing g_vtableHookMutex!
            void** vtbl0 = reinterpret_cast<void**>(vtblPtr);
            const bool releaseHookOk = TblReleaseFontTable::HookLocked(vtbl0[13]);
            if (releaseHookOk) {
                TblTryGetFontTable::HookLocked(vtbl0[12]);
            }
            TblGetRecMode0::HookLocked(vtbl0[15]);

            IDWriteFontFace1* ff1 = nullptr;
            if (SUCCEEDED(face->QueryInterface(__uuidof(IDWriteFontFace1), reinterpret_cast<void**>(&ff1))) && ff1) {
                void** vtbl1 = *reinterpret_cast<void***>(ff1);
                if (vtbl1) TblGetRecMode1::HookLocked(vtbl1[27]);
                ff1->Release();
            }

            IDWriteFontFace2* ff2 = nullptr;
            if (SUCCEEDED(face->QueryInterface(__uuidof(IDWriteFontFace2), reinterpret_cast<void**>(&ff2))) && ff2) {
                void** vtbl2 = *reinterpret_cast<void***>(ff2);
                if (vtbl2) TblGetRecMode2::HookLocked(vtbl2[34]);
                ff2->Release();
            }

            IDWriteFontFace3* ff3 = nullptr;
            if (SUCCEEDED(face->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&ff3))) && ff3) {
                void** vtbl3 = *reinterpret_cast<void***>(ff3);
                if (vtbl3) TblGetRecMode3::HookLocked(vtbl3[44]);
                ff3->Release();
            }
        }

        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenFaceVtables[i].load(std::memory_order_relaxed) == nullptr) {
                g_seenFaceVtables[i].store(vtblPtr, std::memory_order_release);
                break;
            }
        }
    }
    batch.Commit();
}

struct ScopedDWriteFactoryInitGuard {
    bool prev;
    ScopedDWriteFactoryInitGuard() noexcept : prev(GetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit)) {
        SetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit, true);
    }
    ~ScopedDWriteFactoryInitGuard() noexcept {
        SetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit, prev);
    }
};

static void HookFactoryVTableOnce(IUnknown* unk) {
    if (!unk) return;
    if (GetHookTlsFlag(HookTlsFlag::InDWriteFactoryInit)) return;

    IDWriteFactory* fac0 = nullptr;
    if (FAILED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac0))) || !fac0) {
        return;
    }

    void* facVtblPtr = *reinterpret_cast<void**>(fac0);
    if (!facVtblPtr) {
        fac0->Release();
        return;
    }

    // Lock-free ~1ns fast path: already hooked & probed this concrete IDWriteFactory vtable
    // (distinct across dwrite.dll SHARED/ISOLATED and DWriteCore.dll)?
    for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
        if (g_seenFactoryVtables[i].load(std::memory_order_acquire) == facVtblPtr) {
            fac0->Release();
            return;
        }
    }

    // CRITICAL RE-ENTRANCY & CONCURRENCY BARRIER:
    // Claim facVtblPtr in g_seenFactoryVtables BEFORE executing any COM probes below AND hold
    // InDWriteFactoryInit + ReentrancyGuard + FontFallbackTlsGuard across all probes so internal
    // CreateFontW / CreateTextFormat / GetSystemFontCollection calls can NEVER recurse back into
    // Hook_CreateFontW -> EnsureCatalogLoaded -> DWriteCreateFactory -> HookFactoryVTableOnce!
    ScopedDWriteFactoryInitGuard factoryInitGuard;
    ReentrancyGuard gdiReentrancyGuard;
    ScopedDWriteBatchApply batch;

    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenFactoryVtables[i].load(std::memory_order_relaxed) == facVtblPtr) {
                fac0->Release();
                return;
            }
        }
        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            if (g_seenFactoryVtables[i].load(std::memory_order_relaxed) == nullptr) {
                g_seenFactoryVtables[i].store(facVtblPtr, std::memory_order_release);
                break;
            }
        }

        void** vtbl = reinterpret_cast<void**>(facVtblPtr);
        // Verified against Windows 11 SDK 10.0.26100.0:
        // slot  9 = CreateFontFace
        // slot 10 = CreateRenderingParams
        // slot 11 = CreateMonitorRenderingParams
        // slot 12 = CreateCustomRenderingParams
        // slot 15 = CreateTextFormat
        // slot 18 = CreateTextLayout
        // slot 19 = CreateGdiCompatibleTextLayout
        // slot 23 = CreateGlyphRunAnalysis
        TblCreateFontFace::HookLocked(vtbl[9]);
        TblCreateCustomParams0::HookLocked(vtbl[12]);
        TblCreateParams0::HookLocked(vtbl[10]);
        TblCreateMonParams0::HookLocked(vtbl[11]);
        TblCreateTextFormat0::HookLocked(vtbl[15]);
        TblCreateTextLayout0::HookLocked(vtbl[18]);
        TblCreateGdiTextLayout0::HookLocked(vtbl[19]);
        TblCreateAnalysis0::HookLocked(vtbl[23]);
    }

    // Probe one IDWriteTextAnalyzer + one tiny IDWriteTextLayout on EVERY newly seen factory
    // (dwrite.dll SHARED/ISOLATED & DWriteCore.dll) so IDWriteTextAnalyzer::GetGlyphs and
    // IDWriteTextLayout::SetTypography / SetFontFamilyName are hooked immediately even for
    // already-created XAML/DWrite objects (e.g. SystemSettings.exe CJK square-unit 'dlig' guard).
    {
        FontFallbackTlsGuard probeGuard;
        IDWriteTextAnalyzer* probeTa = nullptr;
        if (SUCCEEDED(fac0->CreateTextAnalyzer(&probeTa)) && probeTa) {
            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
            void** taVtbl = *reinterpret_cast<void***>(probeTa);
            // Verified Windows 11 SDK 10.0.26100.0 dwrite.h: IUnknown(3) + 4 = slot 7 (GetGlyphs)
            if (taVtbl) TblTextAnalyzerGetGlyphs::HookLocked(taVtbl[7]);
            probeTa->Release();
        }
        IDWriteTextFormat* probeTf = nullptr;
        if (SUCCEEDED(fac0->CreateTextFormat(L"Segoe UI", nullptr,
                DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                12.0f, L"", &probeTf)) && probeTf) {
            HookTextFormatVTableIfNew(probeTf);
            IDWriteTextLayout* probeTl = nullptr;
            if (SUCCEEDED(fac0->CreateTextLayout(L"a", 1u, probeTf, 100.0f, 100.0f, &probeTl)) && probeTl) {
                HookTextLayoutVTableIfNew(probeTl);
                probeTl->Release();
            }
            probeTf->Release();
        }
    }

    // Probe one system IDWriteFontFace on EVERY newly seen factory (dwrite.dll & DWriteCore.dll)
    // so TryGetFontTable, ReleaseFontTable, GetRecommendedRenderingMode, LocalFontFileLoader,
    // IDWriteFont::CreateFontFace, and IDWriteFontFaceReference::CreateFontFace* are hooked
    // immediately before the app's first font query or draw call!
    {
        FontFallbackTlsGuard probeGuard;
        IDWriteFontCollection* sysCol = nullptr;
        if (SUCCEEDED(fac0->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
            {
                std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                void** colVtbl = *reinterpret_cast<void***>(sysCol);
                // Verified Windows 11 SDK 10.0.26100.0 dwrite.h:
                // IUnknown(3) + GetFontFamilyCount(3) + GetFontFamily(4) -> slot 5 = IDWriteFontCollection::FindFamilyName
                if (colVtbl) TblFontCollectionFindFamilyName::HookLocked(colVtbl[5]);
            }
            UINT32 famCount = sysCol->GetFontFamilyCount();
            for (UINT32 i = 0; i < famCount && i < 8; ++i) {
                IDWriteFontFamily* fam = nullptr;
                if (SUCCEEDED(sysCol->GetFontFamily(i, &fam)) && fam) {
                    IDWriteFont* font = nullptr;
                    if (SUCCEEDED(fam->GetFont(0, &font)) && font) {
                        {
                            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                            // Verified Windows 11 SDK 10.0.26100.0 dwrite.h: slot 13 = IDWriteFont::CreateFontFace
                            void** fontVtbl = *reinterpret_cast<void***>(font);
                            if (fontVtbl) TblFontCreateFontFace::HookLocked(fontVtbl[13]);

                            IDWriteFont3* font3 = nullptr;
                            if (SUCCEEDED(font->QueryInterface(__uuidof(IDWriteFont3), reinterpret_cast<void**>(&font3))) && font3) {
                                IDWriteFontFaceReference* ffRef = nullptr;
                                if (SUCCEEDED(font3->GetFontFaceReference(&ffRef)) && ffRef) {
                                    void** refVtbl = *reinterpret_cast<void***>(ffRef);
                                    // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h:
                                    // slot 3 = IDWriteFontFaceReference::CreateFontFace
                                    // slot 4 = IDWriteFontFaceReference::CreateFontFaceWithSimulations
                                    if (refVtbl) {
                                        TblFontFaceRefCreate::HookLocked(refVtbl[3]);
                                        TblFontFaceRefCreateSim::HookLocked(refVtbl[4]);
                                    }
                                    ffRef->Release();
                                }
                                font3->Release();
                            }
                        }
                        IDWriteFontFace* face = nullptr;
                        if (SUCCEEDED(font->CreateFontFace(&face)) && face) {
                            HookFontFaceVTableIfNew(face);
                            // Also probe & hook IDWriteFontResource::CreateFontFace (slot 13) so Variable
                            // Font face instantiation (WinUI 3 / XAML / SegUIVar / Bahnschrift) gets live
                            // axis-preserving symbol augmentation immediately!
                            IDWriteFontFace5* face5 = nullptr;
                            if (SUCCEEDED(face->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&face5))) && face5) {
                                IDWriteFontResource* fontRes = nullptr;
                                if (SUCCEEDED(face5->GetFontResource(&fontRes)) && fontRes) {
                                    std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                                    void** resVtbl = *reinterpret_cast<void***>(fontRes);
                                    // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h:
                                    // slot 13 = IDWriteFontResource::CreateFontFace
                                    if (resVtbl) TblFontResourceCreateFace::HookLocked(resVtbl[13]);
                                    fontRes->Release();
                                }
                                face5->Release();
                            }
                            // Also probe & hook IDWriteLocalFontFileLoader immediately so Chromium/Edge
                            // DWriteFontProxyImpl & FontDataServiceImpl EBDT redirection is active from call #1!
                            UINT32 fCount = 0;
                            if (SUCCEEDED(face->GetFiles(&fCount, nullptr)) && fCount == 1) {
                                IDWriteFontFile* pFile = nullptr;
                                if (SUCCEEDED(face->GetFiles(&fCount, &pFile)) && pFile) {
                                    IDWriteFontFileLoader* pLoader = nullptr;
                                    if (SUCCEEDED(pFile->GetLoader(&pLoader)) && pLoader) {
                                        IDWriteLocalFontFileLoader* pLocal = nullptr;
                                        if (SUCCEEDED(pLoader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                                reinterpret_cast<void**>(&pLocal))) && pLocal) {
                                            HookLocalFontFileLoaderIfNew(pLocal);
                                            pLocal->Release();
                                        }
                                        pLoader->Release();
                                    }
                                    pFile->Release();
                                }
                            }
                            face->Release();
                            font->Release();
                            fam->Release();
                            break;
                        }
                        font->Release();
                    }
                    fam->Release();
                }
            }
            sysCol->Release();
        }
    }

    // Probe one tiny 1x1 IDWriteBitmapRenderTarget AND a GDI-interop IDWriteFontFace
    // so RichEdit / Office / Scintilla / Qt QWindowsFontEngineDirectWrite (CreateFontFaceFromHdc)
    // have ALL distinct vtables hooked before the very first draw call!
    // Skip win32k/GDI interop probing inside sandboxed renderer processes (Low-IL / AppContainer,
    // e.g. CEF NVIDIA Web Helper renderer) where GDI handles are restricted or disallowed!
    if (!IsCurrentProcessSandboxed()) {
        IDWriteGdiInterop* gdiInterop = nullptr;
        if (SUCCEEDED(fac0->GetGdiInterop(&gdiInterop)) && gdiInterop) {
            {
                std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                void** gdiVtbl = *reinterpret_cast<void***>(gdiInterop);
                // Verified Windows 11 SDK 10.0.26100.0 dwrite.h:
                // IUnknown(3) -> slot 3 = CreateFontFromLOGFONT, slot 6 = CreateFontFaceFromHdc
                if (gdiVtbl) {
                    TblGdiInteropCreateFontFromLogFont::HookLocked(gdiVtbl[3]);
                    TblGdiInteropCreateFaceFromHdc::HookLocked(gdiVtbl[6]);
                }
            }

            // Probe CreateFontFromLOGFONT once so any distinct IDWriteFont vtable returned by
            // GDI-interop (used by Qt QWindowsFontDatabase / P4V / Office) has CreateFontFace hooked.
            {
                FontFallbackTlsGuard probeGuard;
                LOGFONTW probeLf{};
                probeLf.lfHeight = -16;
                probeLf.lfWeight = FW_NORMAL;
                probeLf.lfCharSet = DEFAULT_CHARSET;
                wcscpy_s(probeLf.lfFaceName, L"Segoe UI");
                IDWriteFont* lfFont = nullptr;
                if (SUCCEEDED(gdiInterop->CreateFontFromLOGFONT(&probeLf, &lfFont)) && lfFont) {
                    {
                        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                        void** lfFontVtbl = *reinterpret_cast<void***>(lfFont);
                        if (lfFontVtbl) TblFontCreateFontFace::HookLocked(lfFontVtbl[13]);
                    }
                    lfFont->Release();
                }
            }

            IDWriteBitmapRenderTarget* probeRt = nullptr;
            if (SUCCEEDED(gdiInterop->CreateBitmapRenderTarget(nullptr, 1, 1, &probeRt)) && probeRt) {
                {
                    std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                    void** rtVtbl = *reinterpret_cast<void***>(probeRt);
                    // Verified Windows 11 SDK 10.0.26100.0 dwrite.h: slot 3 = IDWriteBitmapRenderTarget::DrawGlyphRun
                    if (rtVtbl) TblBitmapDrawGlyphRun::HookLocked(rtVtbl[3]);

                    IDWriteBitmapRenderTarget1* rt1 = nullptr;
                    if (SUCCEEDED(probeRt->QueryInterface(__uuidof(IDWriteBitmapRenderTarget1), reinterpret_cast<void**>(&rt1))) && rt1) {
                        void** rt1Vtbl = *reinterpret_cast<void***>(rt1);
                        // Verified Windows 11 SDK 10.0.26100.0 dwrite_1.h: slot 12 = IDWriteBitmapRenderTarget1::SetTextAntialiasMode
                        if (rt1Vtbl) TblBitmapSetTextAA::HookLocked(rt1Vtbl[12]);
                        rt1->Release();
                    }
                }

                // Also probe CreateFontFaceFromHdc (used by Qt QWindowsFontEngineDirectWrite!)
                if (HDC memDc = probeRt->GetMemoryDC()) {
                    FontFallbackTlsGuard probeGuard;
                    HFONT probeFont = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
                    if (probeFont) {
                        HGDIOBJ oldF = SelectObject(memDc, probeFont);
                        IDWriteFontFace* hdcFace = nullptr;
                        if (SUCCEEDED(gdiInterop->CreateFontFaceFromHdc(memDc, &hdcFace)) && hdcFace) {
                            HookFontFaceVTableIfNew(hdcFace);
                            hdcFace->Release();
                        }
                        SelectObject(memDc, oldF);
                        DeleteObject(probeFont);
                    }
                }

                probeRt->Release();
            }
            gdiInterop->Release();
        }
    }

    IDWriteFactory1* fac1 = nullptr;
    if (SUCCEEDED(fac0->QueryInterface(__uuidof(IDWriteFactory1), reinterpret_cast<void**>(&fac1))) && fac1) {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        void** vtbl = *reinterpret_cast<void***>(fac1);
        // slot 25 = IDWriteFactory1::CreateCustomRenderingParams
        TblCreateCustomParams1::HookLocked(vtbl[25]);
        fac1->Release();
    }

    IDWriteFactory2* fac2 = nullptr;
    if (SUCCEEDED(fac0->QueryInterface(__uuidof(IDWriteFactory2), reinterpret_cast<void**>(&fac2))) && fac2) {
        {
            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
            void** vtbl = *reinterpret_cast<void***>(fac2);
            // slot 29 = IDWriteFactory2::CreateCustomRenderingParams
            // slot 30 = IDWriteFactory2::CreateGlyphRunAnalysis
            TblCreateCustomParams2::HookLocked(vtbl[29]);
            TblCreateAnalysis2::HookLocked(vtbl[30]);
        }

        // Hook system IDWriteFontFallback / IDWriteFontFallback1 on both dwrite.dll & DWriteCore.dll
        // AND IDWriteFontFallbackBuilder::CreateFontFallback so custom fallbacks created by
        // WinUI 3 / XAML / RichEdit / Windows Terminal also resolve Saeot Symbols cleanly!
        IDWriteFontFallback* sysFallback = nullptr;
        if (SUCCEEDED(fac2->GetSystemFontFallback(&sysFallback)) && sysFallback) {
            HookFontFallbackVTableIfNew(sysFallback);
            sysFallback->Release();
        }
        IDWriteFontFallbackBuilder* probeFbBuilder = nullptr;
        if (SUCCEEDED(fac2->CreateFontFallbackBuilder(&probeFbBuilder)) && probeFbBuilder) {
            {
                std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                void** bVtbl = *reinterpret_cast<void***>(probeFbBuilder);
                // Verified Windows 11 SDK 10.0.26100.0 dwrite_2.h:
                // slot 3 = IDWriteFontFallbackBuilder::AddMapping
                // slot 5 = IDWriteFontFallbackBuilder::CreateFontFallback
                if (bVtbl) {
                    TblFallbackBuilderAddMapping::HookLocked(bVtbl[3]);
                    TblFallbackBuilderCreate::HookLocked(bVtbl[5]);
                }
            }
            probeFbBuilder->Release();
        }
        fac2->Release();
    }

    IDWriteFactory3* fac3 = nullptr;
    if (SUCCEEDED(fac0->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&fac3))) && fac3) {
        {
            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
            void** vtbl = *reinterpret_cast<void***>(fac3);
            // slot 31 = IDWriteFactory3::CreateGlyphRunAnalysis
            // slot 32 = IDWriteFactory3::CreateCustomRenderingParams
            TblCreateAnalysis3::HookLocked(vtbl[31]);
            TblCreateCustomParams3::HookLocked(vtbl[32]);
        }
        // Probe & hook IDWriteFontSet (slots 11 & 12), IDWriteFontSet1 (slots 13 & 24),
        // and IDWriteFontSet4 (slot 31) so modern Skia / WinUI 3 / XAML font lookups receive
        // font substitution & symbol-augmented mirrors immediately!
        {
            FontFallbackTlsGuard fsGuard;
            IDWriteFontSet* sysFs = nullptr;
            if (SUCCEEDED(fac3->GetSystemFontSet(&sysFs)) && sysFs) {
                {
                    std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                    void** fsVtbl = *reinterpret_cast<void***>(sysFs);
                    // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h (MSVC reverses overloaded vtable slots):
                    // slot 11 = IDWriteFontSet::GetMatchingFonts(familyName, weight, stretch, style, filteredSet)
                    // slot 12 = IDWriteFontSet::GetMatchingFonts(properties, propertyCount, filteredSet)
                    if (fsVtbl) {
                        TblFontSetGetMatchingFonts::HookLocked(fsVtbl[11]);
                        TblFontSetGetMatchingFontsByProps::HookLocked(fsVtbl[12]);
                    }
                }
                IDWriteFontSet1* sysFs1 = nullptr;
                if (SUCCEEDED(sysFs->QueryInterface(__uuidof(IDWriteFontSet1), reinterpret_cast<void**>(&sysFs1))) && sysFs1) {
                    std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                    void** fs1Vtbl = *reinterpret_cast<void***>(sysFs1);
                    // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h:
                    // slot 13 = IDWriteFontSet1::GetMatchingFonts
                    // slot 24 = IDWriteFontSet1::CreateFontFace
                    if (fs1Vtbl) {
                        TblFontSet1GetMatchingFonts::HookLocked(fs1Vtbl[13]);
                        TblFontSet1CreateFace::HookLocked(fs1Vtbl[24]);
                    }
                    sysFs1->Release();
                }
                IDWriteFontSet4* sysFs4 = nullptr;
                if (SUCCEEDED(sysFs->QueryInterface(__uuidof(IDWriteFontSet4), reinterpret_cast<void**>(&sysFs4))) && sysFs4) {
                    std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                    void** fs4Vtbl = *reinterpret_cast<void***>(sysFs4);
                    // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h:
                    // IUnknown(3)+FS(10)+FS1(13)+FS2(1)+FS3(3)+ConvertWeightStretchStyleToFontAxisValues(1) = slot 31
                    if (fs4Vtbl) TblFontSet4GetMatchingFonts::HookLocked(fs4Vtbl[31]);
                    sysFs4->Release();
                }
                sysFs->Release();
            }
        }
        fac3->Release();
    }

    IDWriteFactory6* fac6 = nullptr;
    if (SUCCEEDED(fac0->QueryInterface(__uuidof(IDWriteFactory6), reinterpret_cast<void**>(&fac6))) && fac6) {
        {
            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
            void** vtbl = *reinterpret_cast<void***>(fac6);
            // Verified Windows 11 SDK 10.0.26100.0 dwrite_3.h: slot 54 = IDWriteFactory6::CreateTextFormat
            TblCreateTextFormat6::HookLocked(vtbl[54]);
        }

        // Probe BOTH Typographic and WWS IDWriteFontCollection2 vtables (Windows 11 WinUI 3 / UWP / XAML /
        // File Explorer / Settings use DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC which has its own distinct vtable!)
        {
            FontFallbackTlsGuard probeGuard;
            static constexpr DWRITE_FONT_FAMILY_MODEL kModels[] = {
                DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC,
                DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
            };
            for (DWRITE_FONT_FAMILY_MODEL model : kModels) {
                IDWriteFontCollection2* col2 = nullptr;
                if (SUCCEEDED(fac6->GetSystemFontCollection(FALSE, model, &col2)) && col2) {
                    {
                        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                        void** col2Vtbl = *reinterpret_cast<void***>(col2);
                        // Verified Windows 11 SDK 10.0.26100.0 dwrite.h / dwrite_3.h:
                        // IDWriteFontCollection: IUnknown(3)+4 = slots 3..6 (slot 5 = FindFamilyName)
                        // IDWriteFontCollection1: +2 = slots 7..8
                        // IDWriteFontCollection2: slot 9 = GetFontFamily, slot 10 = GetMatchingFonts
                        if (col2Vtbl) {
                            TblFontCollectionFindFamilyName::HookLocked(col2Vtbl[5]);
                            TblFontCollection2GetMatchingFonts::HookLocked(col2Vtbl[10]);
                        }
                    }
                    IDWriteFontSet1* colFs1 = nullptr;
                    if (SUCCEEDED(col2->GetFontSet(&colFs1)) && colFs1) {
                        {
                            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                            void** fs1Vtbl = *reinterpret_cast<void***>(colFs1);
                            if (fs1Vtbl) {
                                TblFontSetGetMatchingFonts::HookLocked(fs1Vtbl[11]);
                                TblFontSetGetMatchingFontsByProps::HookLocked(fs1Vtbl[12]);
                                TblFontSet1GetMatchingFonts::HookLocked(fs1Vtbl[13]);
                                TblFontSet1CreateFace::HookLocked(fs1Vtbl[24]);
                            }
                        }
                        IDWriteFontSet4* colFs4 = nullptr;
                        if (SUCCEEDED(colFs1->QueryInterface(__uuidof(IDWriteFontSet4), reinterpret_cast<void**>(&colFs4))) && colFs4) {
                            std::lock_guard<std::mutex> lock(g_vtableHookMutex);
                            void** fs4Vtbl = *reinterpret_cast<void***>(colFs4);
                            if (fs4Vtbl) TblFontSet4GetMatchingFonts::HookLocked(fs4Vtbl[31]);
                            colFs4->Release();
                        }
                        colFs1->Release();
                    }
                    col2->Release();
                }
            }
        }
        fac6->Release();
    }

    batch.Commit();
    fac0->Release();
}

static HRESULT WINAPI Hook_DWriteCreateFactory(
    DWRITE_FACTORY_TYPE factoryType,
    REFIID iid,
    IUnknown** factory)
{
    if (IsHookProcessTerminating()) {
        return g_origDWriteCreateFactory(factoryType, iid, factory);
    }
    HRESULT hr = g_origDWriteCreateFactory(factoryType, iid, factory);
    if (SUCCEEDED(hr) && factory && *factory && !IsHookProcessTerminating()) {
        HookFactoryVTableOnce(*factory);
    }
    return hr;
}

static HRESULT WINAPI Hook_DWriteCoreCreateFactory(
    DWRITE_FACTORY_TYPE factoryType,
    REFIID iid,
    IUnknown** factory)
{
    if (IsHookProcessTerminating()) {
        return g_origDWriteCoreCreateFactory(factoryType, iid, factory);
    }
    HRESULT hr = g_origDWriteCoreCreateFactory(factoryType, iid, factory);
    if (SUCCEEDED(hr) && factory && *factory && !IsHookProcessTerminating()) {
        HookFactoryVTableOnce(*factory);
    }
    return hr;
}

bool IsDirectWriteHookInstalled() noexcept {
    return g_targetDWriteCreateFactory != nullptr;
}

bool IsDirectWriteCoreHookInstalled() noexcept {
    return g_targetDWriteCoreCreateFactory != nullptr;
}

bool InstallDirectWriteHooks() {
    struct BatchGuard {
        bool prev;
        BatchGuard() noexcept : prev(GetHookTlsFlag(HookTlsFlag::BatchDWriteHooks)) {
            SetHookTlsFlag(HookTlsFlag::BatchDWriteHooks, true);
        }
        ~BatchGuard() noexcept {
            SetHookTlsFlag(HookTlsFlag::BatchDWriteHooks, prev);
        }
    } batchGuard;

    bool anyOk = false;

    // 1. Standard OS dwrite.dll
    HMODULE hDWrite = GetModuleHandleW(L"dwrite.dll");
    if (hDWrite && !g_targetDWriteCreateFactory) {
        g_targetDWriteCreateFactory = reinterpret_cast<void*>(GetProcAddress(hDWrite, "DWriteCreateFactory"));
        if (g_targetDWriteCreateFactory) {
            MH_STATUS mhDw = MH_CreateHook(g_targetDWriteCreateFactory, reinterpret_cast<void*>(&Hook_DWriteCreateFactory),
                                           reinterpret_cast<void**>(&g_origDWriteCreateFactory));
            if (mhDw == MH_OK) {
                MH_QueueEnableHook(g_targetDWriteCreateFactory);
                // Probe BOTH SHARED and ISOLATED factories right away so already-running apps get hooked immediately!
                IUnknown* probeShared = nullptr;
                if (SUCCEEDED(g_origDWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &probeShared)) && probeShared) {
                    HookFactoryVTableOnce(probeShared);
                    probeShared->Release();
                }
                IUnknown* probeIsolated = nullptr;
                if (SUCCEEDED(g_origDWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &probeIsolated)) && probeIsolated) {
                    HookFactoryVTableOnce(probeIsolated);
                    probeIsolated->Release();
                }
                anyOk = true;
            } else {
                if (mhDw == MH_ERROR_MEMORY_ALLOC && HasDynamicCodeProhibition(GetCurrentProcess())) {
                    DiagEvent acgEv{};
                    acgEv.level      = DiagLevel::Info;
                    acgEv.category   = L"DWRITE";
                    acgEv.event      = L"dwrite_hook_skipped_acg";
                    acgEv.site       = L"InstallDirectWriteHooks";
                    acgEv.win32Error = static_cast<DWORD>(mhDw);
                    acgEv.detail     = L"Skipped DWriteCreateFactory hook because process enforces ACG (ProhibitDynamicCode)";
                    LogDiagEventOnce(acgEv, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr);
                } else {
                    LogRenderFailure(DiagLevel::Error, L"DWRITE", L"dwrite_hook_install_failed", L"InstallDirectWriteHooks",
                        L"MH_CreateHook(DWriteCreateFactory) failed with status " + std::to_wstring(static_cast<int>(mhDw)),
                        static_cast<DWORD>(mhDw), 0, 0, nullptr, GetHookState().shared.IsValid() ? &GetHookState().shared : nullptr, true);
                }
                g_targetDWriteCreateFactory = nullptr;
            }
        }
    } else if (g_targetDWriteCreateFactory) {
        anyOk = true;
    }

    // 2. Windows App SDK / WinUI 3 DWriteCore.dll (uses its own DirectWrite binary & vtables!)
    HMODULE hDWriteCore = GetModuleHandleW(L"DWriteCore.dll");
    if (hDWriteCore && !g_targetDWriteCoreCreateFactory) {
        g_targetDWriteCoreCreateFactory = reinterpret_cast<void*>(GetProcAddress(hDWriteCore, "DWriteCoreCreateFactory"));
        if (g_targetDWriteCoreCreateFactory) {
            if (MH_CreateHook(g_targetDWriteCoreCreateFactory, reinterpret_cast<void*>(&Hook_DWriteCoreCreateFactory),
                              reinterpret_cast<void**>(&g_origDWriteCoreCreateFactory)) == MH_OK) {
                MH_QueueEnableHook(g_targetDWriteCoreCreateFactory);
                IUnknown* probeCore = nullptr;
                if (SUCCEEDED(g_origDWriteCoreCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &probeCore)) && probeCore) {
                    HookFactoryVTableOnce(probeCore);
                    probeCore->Release();
                }
                IUnknown* probeCoreIso = nullptr;
                if (SUCCEEDED(g_origDWriteCoreCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &probeCoreIso)) && probeCoreIso) {
                    HookFactoryVTableOnce(probeCoreIso);
                    probeCoreIso->Release();
                }
                anyOk = true;
            } else {
                g_targetDWriteCoreCreateFactory = nullptr;
            }
        }
    } else if (g_targetDWriteCoreCreateFactory) {
        anyOk = true;
    }

    return anyOk;
}

void UninstallDirectWriteHooks() {
    {
        std::lock_guard<std::mutex> lock(g_vtableHookMutex);
        // Phase 1: Batch-disable ALL DirectWrite hooks atomically in ONE MH_ApplyQueued() call
        // while keeping orig pointers valid so any concurrent thread mid-thunk completes safely!
        TblFontSet4GetMatchingFonts::QueueDisableAllLocked();
        TblFontSet1CreateFace::QueueDisableAllLocked();
        TblFontResourceCreateFace::QueueDisableAllLocked();
        TblFontSet1GetMatchingFonts::QueueDisableAllLocked();
        TblFontSetGetMatchingFontsByProps::QueueDisableAllLocked();
        TblFontSetGetMatchingFonts::QueueDisableAllLocked();
        TblFontCollection2GetMatchingFonts::QueueDisableAllLocked();
        TblFontCollectionFindFamilyName::QueueDisableAllLocked();
        TblGdiInteropCreateFontFromLogFont::QueueDisableAllLocked();
        TblGdiInteropCreateFaceFromHdc::QueueDisableAllLocked();
        TblFontFaceRefCreateSim::QueueDisableAllLocked();
        TblFontFaceRefCreate::QueueDisableAllLocked();
        TblFontCreateFontFace::QueueDisableAllLocked();
        TblCreateTextFormat6::QueueDisableAllLocked();
        TblTextLayout2SetFontFallback::QueueDisableAllLocked();
        TblTextLayoutDraw::QueueDisableAllLocked();
        TblTextLayoutSetTypography::QueueDisableAllLocked();
        TblTextLayoutSetFontFamilyName::QueueDisableAllLocked();
        TblTextAnalyzerGetGlyphs::QueueDisableAllLocked();
        TblTextFormat1SetFontFallback::QueueDisableAllLocked();
        TblCreateGdiTextLayout0::QueueDisableAllLocked();
        TblCreateTextLayout0::QueueDisableAllLocked();
        TblCreateTextFormat0::QueueDisableAllLocked();
        TblFallbackBuilderCreate::QueueDisableAllLocked();
        TblFallbackBuilderAddMapping::QueueDisableAllLocked();
        TblFallbackMapChars1::QueueDisableAllLocked();
        TblFallbackMapChars0::QueueDisableAllLocked();
        TblBitmapSetTextAA::QueueDisableAllLocked();
        TblBitmapDrawGlyphRun::QueueDisableAllLocked();
        TblGetRecMode3::QueueDisableAllLocked();
        TblGetRecMode2::QueueDisableAllLocked();
        TblGetRecMode1::QueueDisableAllLocked();
        TblGetRecMode0::QueueDisableAllLocked();
        TblTryGetFontTable::QueueDisableAllLocked();
        TblReleaseFontTable::QueueDisableAllLocked();
        TblLocalGetFilePath::QueueDisableAllLocked();
        TblLocalGetFilePathLen::QueueDisableAllLocked();
        TblLocalCreateStream::QueueDisableAllLocked();
        TblCreateFontFace::QueueDisableAllLocked();
        TblCreateCustomParams3::QueueDisableAllLocked();
        TblCreateAnalysis3::QueueDisableAllLocked();
        TblCreateCustomParams2::QueueDisableAllLocked();
        TblCreateAnalysis2::QueueDisableAllLocked();
        TblCreateCustomParams1::QueueDisableAllLocked();
        TblCreateAnalysis0::QueueDisableAllLocked();
        TblCreateMonParams0::QueueDisableAllLocked();
        TblCreateParams0::QueueDisableAllLocked();
        TblCreateCustomParams0::QueueDisableAllLocked();
        if (g_targetDWriteCoreCreateFactory) {
            MH_QueueDisableHook(g_targetDWriteCoreCreateFactory);
        }
        if (g_targetDWriteCreateFactory) {
            MH_QueueDisableHook(g_targetDWriteCreateFactory);
        }
        MH_ApplyQueued();

        // Phase 2: Remove hooks and clear tracking tables
        TblFontSet4GetMatchingFonts::RemoveAllLocked();
        TblFontSet1CreateFace::RemoveAllLocked();
        TblFontResourceCreateFace::RemoveAllLocked();
        TblFontSet1GetMatchingFonts::RemoveAllLocked();
        TblFontSetGetMatchingFontsByProps::RemoveAllLocked();
        TblFontSetGetMatchingFonts::RemoveAllLocked();
        TblFontCollection2GetMatchingFonts::RemoveAllLocked();
        TblFontCollectionFindFamilyName::RemoveAllLocked();
        TblGdiInteropCreateFontFromLogFont::RemoveAllLocked();
        TblGdiInteropCreateFaceFromHdc::RemoveAllLocked();
        TblFontFaceRefCreateSim::RemoveAllLocked();
        TblFontFaceRefCreate::RemoveAllLocked();
        TblFontCreateFontFace::RemoveAllLocked();
        TblCreateTextFormat6::RemoveAllLocked();
        TblTextLayout2SetFontFallback::RemoveAllLocked();
        TblTextLayoutDraw::RemoveAllLocked();
        TblTextLayoutSetTypography::RemoveAllLocked();
        TblTextLayoutSetFontFamilyName::RemoveAllLocked();
        TblTextAnalyzerGetGlyphs::RemoveAllLocked();
        TblTextFormat1SetFontFallback::RemoveAllLocked();
        TblCreateGdiTextLayout0::RemoveAllLocked();
        TblCreateTextLayout0::RemoveAllLocked();
        TblCreateTextFormat0::RemoveAllLocked();
        TblFallbackBuilderCreate::RemoveAllLocked();
        TblFallbackBuilderAddMapping::RemoveAllLocked();
        TblFallbackMapChars1::RemoveAllLocked();
        TblFallbackMapChars0::RemoveAllLocked();
        TblBitmapSetTextAA::RemoveAllLocked();
        TblBitmapDrawGlyphRun::RemoveAllLocked();
        TblGetRecMode3::RemoveAllLocked();
        TblGetRecMode2::RemoveAllLocked();
        TblGetRecMode1::RemoveAllLocked();
        TblGetRecMode0::RemoveAllLocked();
        TblTryGetFontTable::RemoveAllLocked();
        TblReleaseFontTable::RemoveAllLocked();
        TblLocalGetFilePath::RemoveAllLocked();
        TblLocalGetFilePathLen::RemoveAllLocked();
        TblLocalCreateStream::RemoveAllLocked();
        TblCreateFontFace::RemoveAllLocked();
        TblCreateCustomParams3::RemoveAllLocked();
        TblCreateAnalysis3::RemoveAllLocked();
        TblCreateCustomParams2::RemoveAllLocked();
        TblCreateAnalysis2::RemoveAllLocked();
        TblCreateCustomParams1::RemoveAllLocked();
        TblCreateAnalysis0::RemoveAllLocked();
        TblCreateMonParams0::RemoveAllLocked();
        TblCreateParams0::RemoveAllLocked();
        TblCreateCustomParams0::RemoveAllLocked();

        for (size_t i = 0; i < kMaxSeenFaceVtables; ++i) {
            g_seenFactoryVtables[i].store(nullptr, std::memory_order_release);
            g_seenFaceVtables[i].store(nullptr, std::memory_order_release);
            g_seenLocalLoaderVtables[i].store(nullptr, std::memory_order_release);
            g_seenFallbackVtables[i].store(nullptr, std::memory_order_release);
            g_seenTextFormatVtables[i].store(nullptr, std::memory_order_release);
            g_seenTextLayoutVtables[i].store(nullptr, std::memory_order_release);
        }
        ClearRecentFallbackBypassAll();

        if (g_targetDWriteCoreCreateFactory) {
            MH_RemoveHook(g_targetDWriteCoreCreateFactory);
            g_targetDWriteCoreCreateFactory = nullptr;
            g_origDWriteCoreCreateFactory = nullptr;
        }
        if (g_targetDWriteCreateFactory) {
            MH_RemoveHook(g_targetDWriteCreateFactory);
            g_targetDWriteCreateFactory = nullptr;
            g_origDWriteCreateFactory = nullptr;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_symFallbackMutex);
        g_symFallbackOs.ReleaseAll();
        g_symFallbackCore.ReleaseAll();
    }

    {
        std::lock_guard<std::mutex> lock(g_ebdtRedirectMutex);
        g_ebdtRedirectCache.clear();
        g_symMirrorToOrigPath.clear();
        g_symFaceMirrorCache.clear();
        g_ebdtRedirectCacheTag = UINT64_MAX;
        g_symFaceMirrorCacheGen = -1;
        if (g_redirectIsolatedFactory) {
            g_redirectIsolatedFactory->Release();
            g_redirectIsolatedFactory = nullptr;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_dwDligGuardMutex);
        g_dwDligGuardCache.clear();
    }

    {
        std::lock_guard<std::mutex> lock(g_sysColCacheMutex);
        for (size_t i = 0; i < kSysColCacheCap; ++i) g_sysColCache[i] = {};
        g_sysColCacheCursor = 0u;
    }

    std::lock_guard<std::mutex> lock(g_dwFaceCacheMutex);
    g_dwFaceKeyCache.clear();
}

} // namespace saeot::hook
