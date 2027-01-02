#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "saeot_snake_game.h"
#include "saeot_config.h"
#include "saeot_safety.h"
#include "saeot_shared.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace saeot {

namespace {

constexpr int kStageClearFxDurationMs = 1650; // Pure visual celebration duration (game NEVER pauses)
constexpr int kObstacleWarmupMs       = 900;  // New-stage obstacles shimmer translucently before locking solid

inline int SpawnRowForGrid(int rows) noexcept {
    return rows / 2;
}

inline int SpawnHeadColForGrid(int cols) noexcept {
    return std::max(4, cols / 4);
}

inline bool IsInSpawnSafeZone(int x, int y, int cols, int rows) noexcept {
    const int headCol = SpawnHeadColForGrid(cols);
    const int row     = SpawnRowForGrid(rows);
    const int minX    = std::max(1, headCol - 3);
    const int maxX    = std::min(cols - 2, headCol + 6);
    const int minY    = std::max(1, row - 1);
    const int maxY    = std::min(rows - 2, row + 1);
    return x >= minX && x <= maxX && y >= minY && y <= maxY;
}

inline uint32_t HashMix32(uint32_t v) noexcept {
    v ^= v >> 16;
    v *= 0x7FEB352Du;
    v ^= v >> 15;
    v *= 0x846CA68Bu;
    v ^= v >> 16;
    return v;
}

inline bool IsOppositeDir(SnakeDir a, SnakeDir b) noexcept {
    return (a == SnakeDir::Left  && b == SnakeDir::Right) ||
           (a == SnakeDir::Right && b == SnakeDir::Left)  ||
           (a == SnakeDir::Up    && b == SnakeDir::Down)  ||
           (a == SnakeDir::Down  && b == SnakeDir::Up);
}

inline std::wstring GetUserSnakeScoresPath() {
    return GetSaeotUserDataDir() + L"\\snake_scores.ini";
}

inline std::wstring GetSystemSnakeScoresPath() {
    return GetSaeotDataDir() + L"\\snake_scores.ini";
}

inline std::wstring ResolveDefaultSnakeScoresPath() {
    const std::wstring u = GetUserSnakeScoresPath();
    const std::wstring s = GetSystemSnakeScoresPath();
    WIN32_FILE_ATTRIBUTE_DATA ua{}, sa{};
    const bool hasU = (GetFileAttributesExW(u.c_str(), GetFileExInfoStandard, &ua) != FALSE);
    const bool hasS = (GetFileAttributesExW(s.c_str(), GetFileExInfoStandard, &sa) != FALSE);
    if (hasU && hasS) {
        return (CompareFileTime(&sa.ftLastWriteTime, &ua.ftLastWriteTime) > 0) ? s : u;
    }
    if (hasU) return u;
    if (hasS) return s;
    return u;
}

inline void FormatCurrentLocalDateTime(std::wstring& outIso, int64_t& outEpochSec) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[32]{};
    swprintf_s(buf, L"%04u-%02u-%02u %02u:%02u",
               static_cast<unsigned>(st.wYear),
               static_cast<unsigned>(st.wMonth),
               static_cast<unsigned>(st.wDay),
               static_cast<unsigned>(st.wHour),
               static_cast<unsigned>(st.wMinute));
    outIso = buf;

    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli{};
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    constexpr uint64_t kEpochDiffSec = 11644473600ULL;
    const uint64_t totalSec = uli.QuadPart / 10000000ULL;
    outEpochSec = (totalSec > kEpochDiffSec) ? static_cast<int64_t>(totalSec - kEpochDiffSec) : 0;
}

inline double SmoothStep(double edge0, double edge1, double x) noexcept {
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline double LerpD(double a, double b, double t) noexcept {
    return a + (b - a) * t;
}

inline double SdfRoundedBox(double px, double py, double hx, double hy, double r) noexcept {
    const double qx = std::fabs(px) - (hx - r);
    const double qy = std::fabs(py) - (hy - r);
    const double ox = std::max(qx, 0.0);
    const double oy = std::max(qy, 0.0);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - r;
}

inline double SdfCapsule(double px, double py, double ax, double ay, double bx, double by, double r) noexcept {
    const double pax = px - ax, pay = py - ay;
    const double bax = bx - ax, bay = by - ay;
    const double denom = bax * bax + bay * bay;
    const double h = (denom > 1e-6) ? std::clamp((pax * bax + pay * bay) / denom, 0.0, 1.0) : 0.0;
    const double dx = pax - bax * h;
    const double dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy) - r;
}

// Fast O(1) dead-end precheck around newly placed cells before invoking full BFS
inline bool HasLocalDeadEndNear(
    const bool obstacles[kSnakeMaxGridRows][kSnakeMaxGridCols],
    int cols,
    int rows,
    const std::vector<SnakeCell>& placedCells) noexcept
{
    static constexpr int kDx[4] = { 1, -1, 0, 0 };
    static constexpr int kDy[4] = { 0, 0, 1, -1 };
    for (const auto& c : placedCells) {
        for (int d = 0; d < 4; ++d) {
            const int nx = c.x + kDx[d];
            const int ny = c.y + kDy[d];
            if (nx < 0 || nx >= cols || ny < 0 || ny >= rows || obstacles[ny][nx]) continue;
            int deg = 0;
            for (int d2 = 0; d2 < 4; ++d2) {
                const int nnx = nx + kDx[d2];
                const int nny = ny + kDy[d2];
                if (nnx >= 0 && nnx < cols && nny >= 0 && nny < rows && !obstacles[nny][nnx]) {
                    ++deg;
                }
            }
            if (deg < 2) return true;
        }
    }
    return false;
}

} // namespace

// ============================================================================
// Radical 1000-Stage Progression & Dynamic 4:3 Grid Curves
// ============================================================================
SnakeGridSize ComputeSnakeGridSize(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    // All 8 tiers maintain EXACT 4:3 aspect ratio (cols * 3 == rows * 4)
    if (s <= 15)  return { 20, 15 }; // 36.0 px/cell (300 cells)
    if (s <= 50)  return { 24, 18 }; // 30.0 px/cell (432 cells)
    if (s <= 120) return { 28, 21 }; // 25.7 px/cell (588 cells)
    if (s <= 230) return { 32, 24 }; // 22.5 px/cell (768 cells)
    if (s <= 380) return { 36, 27 }; // 20.0 px/cell (972 cells)
    if (s <= 560) return { 40, 30 }; // 18.0 px/cell (1,200 cells)
    if (s <= 760) return { 44, 33 }; // 16.4 px/cell (1,452 cells)
    return { 48, 36 };               // 15.0 px/cell (1,728 cells)
}

int ComputeSnakeTickMs(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    const double p = static_cast<double>(s - 1) / static_cast<double>(kSnakeMaxStage - 1);
    // Steep front-loaded adrenaline ramp (145ms -> 105ms by Stage 20 -> 75ms by Stage 75)
    // combined with sustained high-stage acceleration down to blistering 32ms at Stage 1000!
    const double fastRamp  = 68.0 * std::exp(-static_cast<double>(s - 1) / 22.0);
    const double longRamp  = 45.0 * std::pow(1.0 - p, 1.35);
    const double ms        = 32.0 + fastRamp + longRamp;
    return std::clamp(static_cast<int>(std::lround(ms)), 32, 145);
}

int ComputeSnakeStageTargetFood(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    if (s <= 5)   return 3;
    if (s <= 20)  return 4;
    if (s <= 60)  return 5;
    if (s <= 150) return 6;
    if (s <= 320) return 7;
    if (s <= 550) return 8;
    if (s <= 800) return 9;
    return 10;
}

float ComputeSnakeSaeotBlend(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    if (s <= 1) return 0.0f;
    if (s >= kSnakeMaxStage) return 1.0f;
    const double lin = static_cast<double>(s - 1) / static_cast<double>(kSnakeMaxStage - 1);
    return static_cast<float>(std::clamp(std::pow(lin, 0.80), 0.0, 1.0));
}

bool ValidateSnakeStageFairness(
    const bool obstacles[kSnakeMaxGridRows][kSnakeMaxGridCols],
    int cols,
    int rows,
    int* outFreeCells) noexcept
{
    if (cols < kSnakeBaseGridCols || cols > kSnakeMaxGridCols ||
        rows < kSnakeBaseGridRows || rows > kSnakeMaxGridRows) {
        return false;
    }

    const int headCol = SpawnHeadColForGrid(cols);
    const int row     = SpawnRowForGrid(rows);

    // 1. Spawn safe runway must be 100% obstacle-free
    const int minX = std::max(1, headCol - 3);
    const int maxX = std::min(cols - 2, headCol + 6);
    const int minY = std::max(1, row - 1);
    const int maxY = std::min(rows - 2, row + 1);
    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            if (obstacles[y][x]) return false;
        }
    }

    // 2. Count empty cells & verify ZERO dead-end cells (every empty cell has >= 2 empty neighbors)
    int totalFree = 0;
    static constexpr int kDx[4] = { 1, -1, 0, 0 };
    static constexpr int kDy[4] = { 0, 0, 1, -1 };
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (obstacles[y][x]) continue;
            ++totalFree;
            int deg = 0;
            for (int d = 0; d < 4; ++d) {
                const int nx = x + kDx[d];
                const int ny = y + kDy[d];
                if (nx >= 0 && nx < cols && ny >= 0 && ny < rows && !obstacles[ny][nx]) {
                    ++deg;
                }
            }
            if (deg < 2) return false;
        }
    }
    if (outFreeCells) *outFreeCells = totalFree;

    // Require at least 65% of the current grid to remain open playable space
    const int minFreeCells = (cols * rows * 65) / 100;
    if (totalFree < minFreeCells) return false;

    // 3. BFS flood-fill from spawn confirms 100% single connected component
    bool visited[kSnakeMaxGridRows][kSnakeMaxGridCols]{};
    int qx[kSnakeMaxGridCols * kSnakeMaxGridRows];
    int qy[kSnakeMaxGridCols * kSnakeMaxGridRows];
    int qHead = 0, qTail = 0;
    visited[row][headCol] = true;
    qx[qTail] = headCol;
    qy[qTail] = row;
    ++qTail;

    int reached = 0;
    while (qHead < qTail) {
        const int cx = qx[qHead];
        const int cy = qy[qHead];
        ++qHead;
        ++reached;
        for (int d = 0; d < 4; ++d) {
            const int nx = cx + kDx[d];
            const int ny = cy + kDy[d];
            if (nx >= 0 && nx < cols && ny >= 0 && ny < rows &&
                !obstacles[ny][nx] && !visited[ny][nx]) {
                visited[ny][nx] = true;
                qx[qTail] = nx;
                qy[qTail] = ny;
                ++qTail;
            }
        }
    }

    return reached == totalFree;
}

void GenerateSnakeStageObstacles(
    int stage,
    bool outObstacles[kSnakeMaxGridRows][kSnakeMaxGridCols],
    int* outCols,
    int* outRows) noexcept
{
    std::memset(outObstacles, 0, sizeof(bool) * kSnakeMaxGridRows * kSnakeMaxGridCols);
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    const SnakeGridSize gs = ComputeSnakeGridSize(s);
    const int cols = gs.cols;
    const int rows = gs.rows;
    if (outCols) *outCols = cols;
    if (outRows) *outRows = rows;

    if (s <= 1) {
        // Stage 1: clean opening warm-up; Stage 2 immediately introduces obstacles!
        return;
    }

    // Radical obstacle density escalation: ~1.5% (Stage 2) -> ~12% (Stage 100) -> ~24% (Stage 1000)
    const double p = static_cast<double>(s - 2) / static_cast<double>(kSnakeMaxStage - 2);
    const double density = 0.014 + 0.226 * std::pow(p, 0.56);
    const int maxSafeObstacles = (cols * rows * 26) / 100;
    const int targetCount = std::clamp(
        static_cast<int>(std::lround(static_cast<double>(cols * rows) * density)),
        4, maxSafeObstacles);

    uint32_t rng = HashMix32(0x5AE07923u ^ (static_cast<uint32_t>(s) * 2654435761u));
    auto nextU32 = [&rng]() noexcept -> uint32_t {
        rng = HashMix32(rng + 0x9E3779B9u);
        return rng;
    };

    int placed = 0;
    auto tryPlaceGroup = [&](const std::vector<SnakeCell>& cells) noexcept -> bool {
        std::vector<SnakeCell> applied;
        applied.reserve(cells.size());
        for (const auto& c : cells) {
            if (c.x < 1 || c.x >= cols - 1 || c.y < 1 || c.y >= rows - 1) continue;
            if (IsInSpawnSafeZone(c.x, c.y, cols, rows)) continue;
            if (outObstacles[c.y][c.x]) continue;
            outObstacles[c.y][c.x] = true;
            applied.push_back(c);
        }
        if (applied.empty()) return false;
        if (HasLocalDeadEndNear(outObstacles, cols, rows, applied) ||
            !ValidateSnakeStageFairness(outObstacles, cols, rows)) {
            for (const auto& c : applied) outObstacles[c.y][c.x] = false;
            return false;
        }
        placed += static_cast<int>(applied.size());
        return true;
    };

    auto mirror4 = [cols, rows](int x, int y) {
        return std::vector<SnakeCell>{
            { x, y },
            { cols - 1 - x, y },
            { x, rows - 1 - y },
            { cols - 1 - x, rows - 1 - y }
        };
    };
    auto mirrorH = [cols](int x, int y) {
        return std::vector<SnakeCell>{
            { x, y },
            { cols - 1 - x, y }
        };
    };
    auto mirrorV = [rows](int x, int y) {
        return std::vector<SnakeCell>{
            { x, y },
            { x, rows - 1 - y }
        };
    };

    // 8 dynamic-grid architectural archetypes rotated & scaled to (cols, rows) across Stages 2..1000
    const int archetype = (s - 2) % 8;
    const int variant   = static_cast<int>(nextU32() % 4u);
    const int midX      = cols / 2;
    const int midY      = rows / 2;

    switch (archetype) {
        case 0: { // Symmetric Corner Fortresses
            const int ox = 2 + (variant % 3);
            const int oy = 2 + (variant % 2);
            tryPlaceGroup(mirror4(ox, oy));
            if (targetCount >= 8)  tryPlaceGroup(mirror4(ox + 1, oy));
            if (targetCount >= 14) tryPlaceGroup(mirror4(ox, oy + 2));
            if (targetCount >= 24) tryPlaceGroup(mirror4(ox + 3, oy + 2));
            break;
        }
        case 1: { // Horizontal Split Corridors (scales with grid width)
            const int yTop = 2 + (variant % 3);
            const int xStart = 3 + (variant % 3);
            const int len = std::min(cols / 3, 2 + targetCount / 8);
            for (int i = 0; i < len && placed < targetCount; ++i) {
                tryPlaceGroup(mirrorV(xStart + i, yTop));
                if (rows >= 24 && (i % 2 == 0) && placed < targetCount) {
                    tryPlaceGroup(mirrorV(xStart + i, yTop + 4));
                }
            }
            break;
        }
        case 2: { // Twin Vertical Gates
            const int xGate = std::max(3, cols / 4 + (variant % 3));
            const int yStart = 2 + (variant % 2);
            const int len = std::min(rows / 3, 2 + targetCount / 10);
            for (int i = 0; i < len && placed < targetCount; ++i) {
                tryPlaceGroup(mirror4(xGate, yStart + i));
            }
            break;
        }
        case 3: { // Corner L-Brackets & Inner Bastions
            const int cx = 2 + (variant % 2);
            const int cy = 2 + (variant % 2);
            tryPlaceGroup(mirror4(cx, cy));
            tryPlaceGroup(mirror4(cx + 1, cy));
            if (targetCount >= 12) tryPlaceGroup(mirror4(cx, cy + 1));
            if (targetCount >= 20) tryPlaceGroup(mirror4(midX - 3, midY - 3));
            break;
        }
        case 4: { // Concentric Diamond Pillars
            const int rx = std::max(4, cols / 4 + (variant % 3));
            const int ry = std::max(2, rows / 5 + (variant % 2));
            tryPlaceGroup(mirror4(rx, ry));
            tryPlaceGroup(mirrorH(midX - 1 - (variant % 2), 2));
            tryPlaceGroup(mirrorH(midX - 1 - (variant % 2), rows - 3));
            if (targetCount >= 24) {
                tryPlaceGroup(mirror4(rx + 2, ry + 2));
            }
            break;
        }
        case 5: { // High-Speed Staggered Slalom Chicanes
            const int numBars = std::min(6, 3 + cols / 10);
            const int stepX   = std::max(4, (cols - 6) / numBars);
            for (int k = 0; k < numBars && placed < targetCount; ++k) {
                const int cx = 3 + k * stepX + (variant % 2);
                const int cy = (k % 2 == 0) ? (3 + (variant % 2)) : (rows - 4 - (variant % 2));
                tryPlaceGroup({ { cx, cy }, { cx + 1, cy } });
                if (placed < targetCount) {
                    tryPlaceGroup({ { cx, rows - 1 - cy } });
                }
            }
            break;
        }
        case 6: { // Upper/Lower Chambers + Right Gauntlet
            const int yBar = std::max(3, rows / 4);
            for (int x = midX + 1; x <= cols - 4 && placed < targetCount; ++x) {
                tryPlaceGroup(mirrorV(x, yBar));
            }
            if (targetCount >= 10) {
                const int rx = cols - 5 - (variant % 2);
                tryPlaceGroup({ { rx, midY - 1 }, { rx, midY } });
            }
            break;
        }
        default: { // Checkerboard Precision Islands
            for (int r = 2; r <= midY - 2 && placed < targetCount; r += 3) {
                for (int c = 2 + (variant % 2); c <= midX - 2 && placed < targetCount; c += 3) {
                    tryPlaceGroup(mirror4(c, r));
                }
            }
            break;
        }
    }

    // Fill remaining aggressive difficulty budget with deterministic symmetric blocks (fairness-checked!)
    const int maxAttempts = std::min(160, 48 + targetCount * 2);
    for (int attempt = 0; attempt < maxAttempts && placed < targetCount; ++attempt) {
        const int x = 2 + static_cast<int>(nextU32() % static_cast<uint32_t>(std::max(1, cols - 4)));
        const int y = 2 + static_cast<int>(nextU32() % static_cast<uint32_t>(std::max(1, rows - 4)));
        const int symMode = static_cast<int>(nextU32() % 3u);
        if (symMode == 0 && (targetCount - placed) >= 4) {
            tryPlaceGroup(mirror4(x, y));
        } else if (symMode == 1 && (targetCount - placed) >= 2) {
            tryPlaceGroup(mirrorV(x, y));
        } else if ((targetCount - placed) >= 2) {
            tryPlaceGroup(mirrorH(x, y));
        } else {
            tryPlaceGroup({ { x, y } });
        }
    }
}

// ============================================================================
// Continuous-Flow 1000-Stage SnakeGameEngine
// ============================================================================
SnakeGameEngine::SnakeGameEngine() {
    StartNewGame();
}

uint32_t SnakeGameEngine::NextRng() noexcept {
    m_rngState = HashMix32(m_rngState + 0x9E3779B9u);
    return m_rngState;
}

float SnakeGameEngine::stageClearFxProgress() const noexcept {
    if (m_stageClearFxMs <= 0) return 1.0f;
    return std::clamp(
        1.0f - static_cast<float>(m_stageClearFxMs) / static_cast<float>(kStageClearFxDurationMs),
        0.0f, 1.0f);
}

float SnakeGameEngine::obstacleWarmupProgress() const noexcept {
    if (m_obstacleWarmupMs <= 0) return 1.0f;
    return std::clamp(
        1.0f - static_cast<float>(m_obstacleWarmupMs) / static_cast<float>(kObstacleWarmupMs),
        0.0f, 1.0f);
}

void SnakeGameEngine::StartNewGame() {
    m_score                 = 0;
    m_lives                 = kSnakeMaxLives;
    m_scoreRecorded         = false;
    m_stageClearFxMs        = 0;
    m_lastClearedStage      = 0;
    m_lastStageExpandedGrid = false;
    m_obstacleWarmupMs      = 0;
    m_rngState              = HashMix32(static_cast<uint32_t>(GetTickCount64()) ^ 0x5AE07BEEu);
    BeginStage(1, /*keepScoreAndStartReady=*/true);
}

void SnakeGameEngine::BeginStage(int stage, bool keepScoreAndStartReady) {
    m_stage            = std::clamp(stage, 1, kSnakeMaxStage);
    m_foodEatenInStage = 0;
    m_stageTargetFood  = ComputeSnakeStageTargetFood(m_stage);
    m_obstacleWarmupMs = 0;
    m_dir              = SnakeDir::Right;
    m_dirQueue.clear();
    m_body.clear();

    GenerateSnakeStageObstacles(m_stage, m_obstacles, &m_gridCols, &m_gridRows);

    const int headCol = SpawnHeadColForGrid(m_gridCols);
    const int row     = SpawnRowForGrid(m_gridRows);
    m_body.push_back({ headCol,     row });
    m_body.push_back({ headCol - 1, row });
    m_body.push_back({ headCol - 2, row });

    SpawnNextFood();
    m_state = keepScoreAndStartReady ? SnakeGameState::Ready : SnakeGameState::Playing;
}

void SnakeGameEngine::StartOrResume() {
    if (m_state == SnakeGameState::Ready || m_state == SnakeGameState::Paused) {
        m_state = SnakeGameState::Playing;
    } else if (m_state == SnakeGameState::GameOver || m_state == SnakeGameState::Victory) {
        StartNewGame();
        m_state = SnakeGameState::Playing;
    }
}

void SnakeGameEngine::Pause() {
    if (m_state == SnakeGameState::Playing) {
        m_state = SnakeGameState::Paused;
    }
}

void SnakeGameEngine::TogglePause() {
    if (m_state == SnakeGameState::Playing) {
        m_state = SnakeGameState::Paused;
    } else if (m_state == SnakeGameState::Paused) {
        m_state = SnakeGameState::Playing;
    }
}

void SnakeGameEngine::QueueDirection(SnakeDir dir) {
    if (m_state == SnakeGameState::Ready) {
        if (!IsOppositeDir(m_dir, dir)) {
            m_dir = dir;
        }
        m_state = SnakeGameState::Playing;
        return;
    }
    if (m_state != SnakeGameState::Playing) return;

    const SnakeDir refDir = m_dirQueue.empty() ? m_dir : m_dirQueue.back();
    if (dir == refDir || IsOppositeDir(refDir, dir)) return;
    if (m_dirQueue.size() < 2u) {
        m_dirQueue.push_back(dir);
    } else {
        m_dirQueue.back() = dir;
    }
}

void SnakeGameEngine::PruneDeadEndsAfterCarve() noexcept {
    static constexpr int kDx[4] = { 1, -1, 0, 0 };
    static constexpr int kDy[4] = { 0, 0, 1, -1 };
    // Iteratively clear any obstacle adjacent to a degree-1 pocket so carved maps never trap the snake
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (int y = 0; y < m_gridRows; ++y) {
            for (int x = 0; x < m_gridCols; ++x) {
                if (m_obstacles[y][x]) continue;
                int deg = 0;
                int obsX = -1, obsY = -1;
                for (int d = 0; d < 4; ++d) {
                    const int nx = x + kDx[d];
                    const int ny = y + kDy[d];
                    if (nx >= 0 && nx < m_gridCols && ny >= 0 && ny < m_gridRows) {
                        if (!m_obstacles[ny][nx]) {
                            ++deg;
                        } else if (obsX < 0) {
                            obsX = nx;
                            obsY = ny;
                        }
                    }
                }
                if (deg < 2 && obsX >= 0) {
                    m_obstacles[obsY][obsX] = false;
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }
}

void SnakeGameEngine::FinalizeObstacleWarmup() noexcept {
    if (m_body.empty()) return;
    // Never telefrag the snake if it happens to cross a warming-up ghost obstacle at the exact solidifying tick:
    // dissolve any obstacle touching the snake body or 2 cells directly in front of the head!
    for (const auto& seg : m_body) {
        if (seg.x >= 0 && seg.x < m_gridCols && seg.y >= 0 && seg.y < m_gridRows) {
            m_obstacles[seg.y][seg.x] = false;
        }
    }
    const SnakeCell h = m_body.front();
    int dx = (m_dir == SnakeDir::Right) ? 1 : (m_dir == SnakeDir::Left ? -1 : 0);
    int dy = (m_dir == SnakeDir::Down)  ? 1 : (m_dir == SnakeDir::Up   ? -1 : 0);
    for (int step = 1; step <= 2; ++step) {
        const int fx = h.x + dx * step;
        const int fy = h.y + dy * step;
        if (fx >= 0 && fx < m_gridCols && fy >= 0 && fy < m_gridRows) {
            m_obstacles[fy][fx] = false;
        }
    }
    PruneDeadEndsAfterCarve();
}

void SnakeGameEngine::AdvanceEffectsMs(int elapsedMs) noexcept {
    if (elapsedMs <= 0) return;
    if (m_stageClearFxMs > 0) {
        m_stageClearFxMs = std::max(0, m_stageClearFxMs - elapsedMs);
    }
    if (m_state == SnakeGameState::Playing && m_obstacleWarmupMs > 0) {
        m_obstacleWarmupMs -= elapsedMs;
        if (m_obstacleWarmupMs <= 0) {
            m_obstacleWarmupMs = 0;
            FinalizeObstacleWarmup();
        }
    }
}

void SnakeGameEngine::TransitionToNextStageSeamlessly() {
    const int clearedStage = m_stage;
    const int oldCols      = m_gridCols;
    const int oldRows      = m_gridRows;

    // Record burst origin at the snake's head BEFORE expanding grid
    if (!m_body.empty() && oldCols > 0 && oldRows > 0) {
        m_stageClearFxOriginX = (static_cast<float>(m_body.front().x) + 0.5f) / static_cast<float>(oldCols);
        m_stageClearFxOriginY = (static_cast<float>(m_body.front().y) + 0.5f) / static_cast<float>(oldRows);
    } else {
        m_stageClearFxOriginX = 0.5f;
        m_stageClearFxOriginY = 0.5f;
    }

    // Advance stage immediately WITHOUT stopping or pausing!
    m_stage                 = std::min(kSnakeMaxStage, m_stage + 1);
    m_foodEatenInStage      = 0;
    m_stageTargetFood       = ComputeSnakeStageTargetFood(m_stage);
    m_lastClearedStage      = clearedStage;
    m_stageClearFxMs        = kStageClearFxDurationMs;

    int newCols = oldCols;
    int newRows = oldRows;
    GenerateSnakeStageObstacles(m_stage, m_obstacles, &newCols, &newRows);
    m_gridCols = newCols;
    m_gridRows = newRows;
    m_lastStageExpandedGrid = (newCols > oldCols || newRows > oldRows);

    // If the grid expanded (e.g. 20x15 -> 24x18), shift every live snake segment cleanly by center offset
    // so adjacency is 100% preserved and the arena smoothly opens outward around the moving snake!
    if (m_lastStageExpandedGrid) {
        const int shiftX = (newCols - oldCols) / 2;
        const int shiftY = (newRows - oldRows) / 2;
        for (auto& seg : m_body) {
            seg.x = std::clamp(seg.x + shiftX, 0, newCols - 1);
            seg.y = std::clamp(seg.y + shiftY, 0, newRows - 1);
        }
        if (!m_body.empty()) {
            m_stageClearFxOriginX = (static_cast<float>(m_body.front().x) + 0.5f) / static_cast<float>(newCols);
            m_stageClearFxOriginY = (static_cast<float>(m_body.front().y) + 0.5f) / static_cast<float>(newRows);
        }
    }

    // Cap extreme carry-over length across 1,000 continuous stages so the snake grows impressively huge
    // (18 cells on 20x15 up to 96 cells on 48x36) without soft-locking late stages.
    const size_t maxCarryLen = static_cast<size_t>(std::clamp((newCols * newRows) / 14, 18, 96));
    while (m_body.size() > maxCarryLen) {
        m_body.pop_back();
    }

    // Carve immediate snake footprint + 1-cell head halo + 6-cell forward runway out of new obstacles
    // AND give a 900ms translucent materialization grace window so zero unfair deaths occur!
    if (!m_body.empty()) {
        for (const auto& seg : m_body) {
            if (seg.x >= 0 && seg.x < newCols && seg.y >= 0 && seg.y < newRows) {
                m_obstacles[seg.y][seg.x] = false;
            }
        }
        const SnakeCell h = m_body.front();
        for (int oy = -1; oy <= 1; ++oy) {
            for (int ox = -1; ox <= 1; ++ox) {
                const int cx = h.x + ox;
                const int cy = h.y + oy;
                if (cx >= 0 && cx < newCols && cy >= 0 && cy < newRows) {
                    m_obstacles[cy][cx] = false;
                }
            }
        }
        auto clearRunway = [&](SnakeDir d, int len) {
            const int dx = (d == SnakeDir::Right) ? 1 : (d == SnakeDir::Left ? -1 : 0);
            const int dy = (d == SnakeDir::Down)  ? 1 : (d == SnakeDir::Up   ? -1 : 0);
            for (int step = 1; step <= len; ++step) {
                const int cx = h.x + dx * step;
                const int cy = h.y + dy * step;
                if (cx >= 0 && cx < newCols && cy >= 0 && cy < newRows) {
                    m_obstacles[cy][cx] = false;
                }
            }
        };
        clearRunway(m_dir, 6);
        if (!m_dirQueue.empty()) {
            clearRunway(m_dirQueue.front(), 4);
        }
        PruneDeadEndsAfterCarve();
    }

    m_obstacleWarmupMs = kObstacleWarmupMs;
    SpawnNextFood();
    // Stay strictly in SnakeGameState::Playing — ZERO pause!
    m_state = SnakeGameState::Playing;
}

bool SnakeGameEngine::SpawnNextFood() {
    std::vector<SnakeCell> candidates;
    candidates.reserve(static_cast<size_t>(m_gridCols * m_gridRows));
    for (int y = 0; y < m_gridRows; ++y) {
        for (int x = 0; x < m_gridCols; ++x) {
            if (m_obstacles[y][x]) continue;
            bool onSnake = false;
            for (const auto& seg : m_body) {
                if (seg.x == x && seg.y == y) { onSnake = true; break; }
            }
            if (!onSnake) {
                candidates.push_back({ x, y });
            }
        }
    }
    if (candidates.empty()) return false;
    m_food = candidates[NextRng() % candidates.size()];
    return true;
}

SnakeStepOutcome SnakeGameEngine::StepTick() {
    if (m_state != SnakeGameState::Playing || m_body.empty()) {
        return SnakeStepOutcome::None;
    }

    if (!m_dirQueue.empty()) {
        const SnakeDir nextDir = m_dirQueue.front();
        m_dirQueue.pop_front();
        if (!IsOppositeDir(m_dir, nextDir)) {
            m_dir = nextDir;
        }
    }

    SnakeCell nextHead = m_body.front();
    switch (m_dir) {
        case SnakeDir::Right: nextHead.x += 1; break;
        case SnakeDir::Down:  nextHead.y += 1; break;
        case SnakeDir::Left:  nextHead.x -= 1; break;
        case SnakeDir::Up:    nextHead.y -= 1; break;
    }

    // 1. Wall collision -> immediate Game Over (single life!).
    //    Solid obstacles also cause immediate Game Over; warming-up hologram obstacles remain safe during grace window.
    const bool hitWall = (nextHead.x < 0 || nextHead.x >= m_gridCols ||
                          nextHead.y < 0 || nextHead.y >= m_gridRows);
    const bool hitSolidObstacle = (!hitWall && m_obstacleWarmupMs <= 0 && m_obstacles[nextHead.y][nextHead.x]);
    if (hitWall || hitSolidObstacle) {
        m_lives = 0;
        m_state = SnakeGameState::GameOver;
        return SnakeStepOutcome::GameOver;
    }

    const bool willEat = (nextHead == m_food);
    // 2. Self-collision check (tail vacates its cell on a non-eating step)
    const size_t checkLen = willEat ? m_body.size() : (m_body.size() > 0 ? m_body.size() - 1 : 0);
    for (size_t i = 0; i < checkLen; ++i) {
        if (m_body[i] == nextHead) {
            m_lives = 0;
            m_state = SnakeGameState::GameOver;
            return SnakeStepOutcome::GameOver;
        }
    }

    // Move snake forward
    m_body.push_front(nextHead);
    if (!willEat) {
        m_body.pop_back();
        return SnakeStepOutcome::None;
    }

    // Ate food!
    m_score += (10 + m_stage * 3);
    ++m_foodEatenInStage;

    if (m_foodEatenInStage >= m_stageTargetFood) {
        m_score += (100 + m_stage * 35);
        if (m_stage >= kSnakeMaxStage) {
            m_score += 25000;
            m_state = SnakeGameState::Victory;
            return SnakeStepOutcome::VictoryAll1000;
        }
        TransitionToNextStageSeamlessly();
        return SnakeStepOutcome::StageCleared;
    }

    if (!SpawnNextFood()) {
        m_score += (100 + m_stage * 35);
        if (m_stage >= kSnakeMaxStage) {
            m_score += 25000;
            m_state = SnakeGameState::Victory;
            return SnakeStepOutcome::VictoryAll1000;
        }
        TransitionToNextStageSeamlessly();
        return SnakeStepOutcome::StageCleared;
    }

    return SnakeStepOutcome::AteFood;
}

// ============================================================================
// High Score Persistence & Sorting
// ============================================================================
void SortSnakeHighScores(
    std::vector<SnakeHighScoreEntry>& entries,
    SnakeScoreSortColumn sortBy,
    bool descending) noexcept
{
    std::stable_sort(entries.begin(), entries.end(), [&](const SnakeHighScoreEntry& a, const SnakeHighScoreEntry& b) {
        int cmp = 0;
        switch (sortBy) {
            case SnakeScoreSortColumn::Score:
                if (a.score != b.score) cmp = (a.score < b.score) ? -1 : 1;
                else if (a.stageReached != b.stageReached) cmp = (a.stageReached < b.stageReached) ? -1 : 1;
                else if (a.timestampSec != b.timestampSec) cmp = (a.timestampSec < b.timestampSec) ? -1 : 1;
                else cmp = a.dateIso.compare(b.dateIso);
                break;
            case SnakeScoreSortColumn::Stage:
                if (a.stageReached != b.stageReached) cmp = (a.stageReached < b.stageReached) ? -1 : 1;
                else if (a.score != b.score) cmp = (a.score < b.score) ? -1 : 1;
                else if (a.timestampSec != b.timestampSec) cmp = (a.timestampSec < b.timestampSec) ? -1 : 1;
                else cmp = a.dateIso.compare(b.dateIso);
                break;
            case SnakeScoreSortColumn::Date:
                if (a.timestampSec != b.timestampSec) cmp = (a.timestampSec < b.timestampSec) ? -1 : 1;
                else if (a.dateIso != b.dateIso) cmp = a.dateIso.compare(b.dateIso);
                else if (a.score != b.score) cmp = (a.score < b.score) ? -1 : 1;
                else if (a.stageReached != b.stageReached) cmp = (a.stageReached < b.stageReached) ? -1 : 1;
                break;
        }
        return descending ? (cmp > 0) : (cmp < 0);
    });
}

std::vector<SnakeHighScoreEntry> LoadSnakeHighScoresFromIni(const std::wstring& iniPath) {
    std::vector<SnakeHighScoreEntry> out;
    if (iniPath.empty() || GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return out;
    }

    const int count = std::clamp(
        static_cast<int>(GetPrivateProfileIntW(L"SnakeHighScores", L"Count", 0, iniPath.c_str())),
        0, kSnakeMaxHighScores);
    out.reserve(static_cast<size_t>(count));

    for (int i = 0; i < count; ++i) {
        wchar_t key[64]{};
        swprintf_s(key, L"Score%d", i);
        const int32_t score = static_cast<int32_t>(GetPrivateProfileIntW(L"SnakeHighScores", key, 0, iniPath.c_str()));
        swprintf_s(key, L"Stage%d", i);
        const int32_t stage = std::clamp(
            static_cast<int32_t>(GetPrivateProfileIntW(L"SnakeHighScores", key, 1, iniPath.c_str())),
            1, kSnakeMaxStage);
        swprintf_s(key, L"Cleared%d", i);
        const bool cleared = (GetPrivateProfileIntW(L"SnakeHighScores", key, 0, iniPath.c_str()) != 0);
        swprintf_s(key, L"Date%d", i);
        wchar_t dateBuf[64]{};
        GetPrivateProfileStringW(L"SnakeHighScores", key, L"", dateBuf, 64, iniPath.c_str());
        swprintf_s(key, L"Ts%d", i);
        wchar_t tsBuf[64]{};
        GetPrivateProfileStringW(L"SnakeHighScores", key, L"0", tsBuf, 64, iniPath.c_str());
        const int64_t ts = _wcstoi64(tsBuf, nullptr, 10);

        if (score > 0) {
            SnakeHighScoreEntry e{};
            e.score        = score;
            e.stageReached = stage;
            e.clearedAll   = cleared;
            e.dateIso      = dateBuf;
            e.timestampSec = ts;
            out.push_back(std::move(e));
        }
    }

    SortSnakeHighScores(out, SnakeScoreSortColumn::Score, /*descending=*/true);
    if (out.size() > static_cast<size_t>(kSnakeMaxHighScores)) {
        out.resize(static_cast<size_t>(kSnakeMaxHighScores));
    }
    return out;
}

bool SaveSnakeHighScoresToIni(const std::wstring& iniPath, const std::vector<SnakeHighScoreEntry>& entries) {
    if (iniPath.empty()) return false;
    const size_t slash = iniPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirectoryW(iniPath.substr(0, slash).c_str(), nullptr);
    }

    std::vector<SnakeHighScoreEntry> trimmed = entries;
    SortSnakeHighScores(trimmed, SnakeScoreSortColumn::Score, /*descending=*/true);
    if (trimmed.size() > static_cast<size_t>(kSnakeMaxHighScores)) {
        trimmed.resize(static_cast<size_t>(kSnakeMaxHighScores));
    }

    WritePrivateProfileStringW(L"SnakeHighScores", nullptr, nullptr, iniPath.c_str());
    wchar_t val[64]{};
    swprintf_s(val, L"%zu", trimmed.size());
    bool ok = (WritePrivateProfileStringW(L"SnakeHighScores", L"Count", val, iniPath.c_str()) != FALSE);

    for (size_t i = 0; i < trimmed.size(); ++i) {
        const auto& e = trimmed[i];
        wchar_t key[64]{};
        swprintf_s(key, L"Score%zu", i);
        swprintf_s(val, L"%d", static_cast<int>(e.score));
        ok &= (WritePrivateProfileStringW(L"SnakeHighScores", key, val, iniPath.c_str()) != FALSE);

        swprintf_s(key, L"Stage%zu", i);
        swprintf_s(val, L"%d", static_cast<int>(e.stageReached));
        ok &= (WritePrivateProfileStringW(L"SnakeHighScores", key, val, iniPath.c_str()) != FALSE);

        swprintf_s(key, L"Cleared%zu", i);
        ok &= (WritePrivateProfileStringW(L"SnakeHighScores", key, e.clearedAll ? L"1" : L"0", iniPath.c_str()) != FALSE);

        swprintf_s(key, L"Date%zu", i);
        ok &= (WritePrivateProfileStringW(L"SnakeHighScores", key, e.dateIso.c_str(), iniPath.c_str()) != FALSE);

        swprintf_s(key, L"Ts%zu", i);
        swprintf_s(val, L"%lld", static_cast<long long>(e.timestampSec));
        ok &= (WritePrivateProfileStringW(L"SnakeHighScores", key, val, iniPath.c_str()) != FALSE);
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath.c_str());
    return ok;
}

std::vector<SnakeHighScoreEntry> LoadSnakeHighScores() {
    ScopedNamedMutex lock(kMutexConfigIniName, 5000);
    return LoadSnakeHighScoresFromIni(ResolveDefaultSnakeScoresPath());
}

bool RecordSnakeHighScore(
    int32_t score,
    int32_t stageReached,
    bool clearedAll,
    std::vector<SnakeHighScoreEntry>* outUpdatedList,
    bool* outMadeTop10)
{
    if (outMadeTop10) *outMadeTop10 = false;
    ScopedNamedMutex lock(kMutexConfigIniName, 5000);
    std::vector<SnakeHighScoreEntry> list = LoadSnakeHighScoresFromIni(ResolveDefaultSnakeScoresPath());

    if (score <= 0) {
        if (outUpdatedList) *outUpdatedList = list;
        return false;
    }

    SnakeHighScoreEntry entry{};
    entry.score        = score;
    entry.stageReached = std::clamp(stageReached, 1, kSnakeMaxStage);
    entry.clearedAll   = clearedAll;
    FormatCurrentLocalDateTime(entry.dateIso, entry.timestampSec);

    list.push_back(entry);
    SortSnakeHighScores(list, SnakeScoreSortColumn::Score, /*descending=*/true);

    bool inTop10 = false;
    const size_t limit = std::min<size_t>(list.size(), static_cast<size_t>(kSnakeMaxHighScores));
    for (size_t i = 0; i < limit; ++i) {
        if (list[i].timestampSec == entry.timestampSec &&
            list[i].score == entry.score &&
            list[i].stageReached == entry.stageReached) {
            inTop10 = true;
            break;
        }
    }
    if (list.size() > static_cast<size_t>(kSnakeMaxHighScores)) {
        list.resize(static_cast<size_t>(kSnakeMaxHighScores));
    }

    const bool ok1 = SaveSnakeHighScoresToIni(GetUserSnakeScoresPath(), list);
    const bool ok2 = SaveSnakeHighScoresToIni(GetSystemSnakeScoresPath(), list);
    if (outMadeTop10) *outMadeTop10 = inTop10;
    if (outUpdatedList) *outUpdatedList = list;
    return ok1 || ok2;
}

// ============================================================================
// Progressive Subpixel ClearType LCD -> Saeot macOS SDF Software Renderer
// Supports Dynamic 4:3 Grids (20x15..48x36) + Non-Blocking Stage-Clear FX
// ============================================================================
void RenderSnakeGameBGRA(
    const SnakeGameEngine& engine,
    ThemeRgb systemAccent,
    bool darkMode,
    std::vector<uint8_t>& outPremulBgra)
{
    constexpr int W = kSnakeCanvasW;
    constexpr int H = kSnakeCanvasH;
    const int cols = std::clamp(engine.gridCols(), kSnakeBaseGridCols, kSnakeMaxGridCols);
    const int rows = std::clamp(engine.gridRows(), kSnakeBaseGridRows, kSnakeMaxGridRows);
    const double cellPx = static_cast<double>(W) / static_cast<double>(cols); // exact 4:3 -> cellW == cellH
    const double sc     = cellPx / 30.0; // Proportional scale relative to 30px baseline

    outPremulBgra.assign(static_cast<size_t>(W) * static_cast<size_t>(H) * 4u, 0u);

    const double saeotT = static_cast<double>(engine.saeotVisualBlend()); // 0.0 = Subpixel, 1.0 = Saeot macOS
    const double subpxT = 1.0 - saeotT;
    const SaeotThemePalette pal = ComputeHarmonizedThemePalette(systemAccent, darkMode);

    auto blendPx = [&](int x, int y, double sr, double sg, double sb, double alpha) noexcept {
        if (x < 0 || x >= W || y < 0 || y >= H || alpha <= 0.001) return;
        const double a = std::clamp(alpha, 0.0, 1.0);
        uint8_t* dst = outPremulBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(W) + static_cast<size_t>(x)) * 4u;
        const double inv = 1.0 - a;
        dst[0] = static_cast<uint8_t>(std::clamp(std::lround(dst[0] * inv + sb * a), 0L, 255L));
        dst[1] = static_cast<uint8_t>(std::clamp(std::lround(dst[1] * inv + sg * a), 0L, 255L));
        dst[2] = static_cast<uint8_t>(std::clamp(std::lround(dst[2] * inv + sr * a), 0L, 255L));
        dst[3] = 255u;
    };

    auto addSubpixelFringe = [&](int x, int y, double leftEdge, double rightEdge) noexcept {
        if (subpxT <= 0.01) return;
        if (leftEdge > 0.01) {
            blendPx(x, y, 255.0, 64.0, 42.0, leftEdge * subpxT * 0.58);
        }
        if (rightEdge > 0.01) {
            blendPx(x, y, 36.0, 168.0, 255.0, rightEdge * subpxT * 0.58);
        }
    };

    // Precompute exact 1px grid line lookup tables for crisp moire-free rendering on every dynamic grid size
    uint8_t isVGrid[W]{};
    uint8_t isHGrid[H]{};
    for (int c = 1; c < cols; ++c) {
        const int gx = std::clamp(static_cast<int>(std::lround(c * cellPx)), 0, W - 1);
        isVGrid[gx] = 1;
    }
    for (int r = 1; r < rows; ++r) {
        const int gy = std::clamp(static_cast<int>(std::lround(r * cellPx)), 0, H - 1);
        isHGrid[gy] = 1;
    }

    // 1. Backdrop: morphs from raw LCD subpixel grid (t=0) -> velvety Saeot Windows-accent canvas (t=1)
    const double bgTopR = LerpD(darkMode ? 14.0 : 236.0, darkMode ? pal.surface.tabStripBg.r * 0.72 : pal.surface.cardBg.r * 0.99, saeotT);
    const double bgTopG = LerpD(darkMode ? 16.0 : 238.0, darkMode ? pal.surface.tabStripBg.g * 0.72 : pal.surface.cardBg.g * 0.99, saeotT);
    const double bgTopB = LerpD(darkMode ? 20.0 : 242.0, darkMode ? pal.surface.tabStripBg.b * 0.72 : pal.surface.cardBg.b * 0.99, saeotT);
    const double bgBotR = LerpD(darkMode ? 12.0 : 230.0, darkMode ? pal.active.bg.r * 0.62        : pal.active.bg.r * 0.98,       saeotT);
    const double bgBotG = LerpD(darkMode ? 14.0 : 232.0, darkMode ? pal.active.bg.g * 0.62        : pal.active.bg.g * 0.98,       saeotT);
    const double bgBotB = LerpD(darkMode ? 18.0 : 236.0, darkMode ? pal.active.bg.b * 0.62        : pal.active.bg.b * 0.98,       saeotT);

    const double gridR = LerpD(darkMode ? 44.0 : 196.0, static_cast<double>(pal.surface.cardBorder.r), saeotT);
    const double gridG = LerpD(darkMode ? 48.0 : 200.0, static_cast<double>(pal.surface.cardBorder.g), saeotT);
    const double gridB = LerpD(darkMode ? 56.0 : 206.0, static_cast<double>(pal.surface.cardBorder.b), saeotT);
    const double gridAlpha = LerpD(darkMode ? 0.42 : 0.48, darkMode ? 0.22 : 0.26, saeotT);

    // Non-blocking Stage-Clear FX parameters (shockwave + edge shimmer)
    const bool fxActive = engine.isStageClearFxActive();
    const double fxP    = static_cast<double>(engine.stageClearFxProgress());
    const double fxFade = fxActive ? std::pow(std::max(0.0, 1.0 - fxP), 1.45) : 0.0;
    const double fxOrigX = static_cast<double>(engine.stageClearFxOriginX()) * W;
    const double fxOrigY = static_cast<double>(engine.stageClearFxOriginY()) * H;
    const double ring1R  = fxActive ? (24.0 + fxP * 640.0) : 0.0;
    const double ring2R  = (fxActive && engine.lastStageExpandedGrid()) ? std::max(0.0, (fxP - 0.12) * 580.0) : 0.0;
    const double fxColR  = static_cast<double>(pal.active.dot.r);
    const double fxColG  = static_cast<double>(pal.active.dot.g);
    const double fxColB  = static_cast<double>(pal.active.dot.b);

    for (int y = 0; y < H; ++y) {
        const double vy = static_cast<double>(y) / static_cast<double>(H - 1);
        const double baseR = LerpD(bgTopR, bgBotR, vy);
        const double baseG = LerpD(bgTopG, bgBotG, vy);
        const double baseB = LerpD(bgTopB, bgBotB, vy);
        const bool onHGrid = (isHGrid[y] != 0);
        const int edgeY = std::min(y, H - 1 - y);
        uint8_t* row = outPremulBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(W) * 4u;
        for (int x = 0; x < W; ++x) {
            double r = baseR, g = baseG, b = baseB;
            if (subpxT > 0.02) {
                const double subBoost = (darkMode ? 6.5 : -6.0) * subpxT;
                const int subCol = x % 3;
                if (subCol == 0) r += subBoost;
                else if (subCol == 1) g += subBoost;
                else b += subBoost;
            }
            if (onHGrid || isVGrid[x] != 0) {
                r = LerpD(r, gridR, gridAlpha);
                g = LerpD(g, gridG, gridAlpha);
                b = LerpD(b, gridB, gridAlpha);
            }
            // Subtle celebratory border glow sweep on seamless stage clear
            if (fxActive && fxFade > 0.01) {
                const int edgeDist = std::min(edgeY, std::min(x, W - 1 - x));
                if (edgeDist < 24) {
                    const double edgeA = (1.0 - static_cast<double>(edgeDist) / 24.0) * fxFade * (darkMode ? 0.36 : 0.24);
                    r = LerpD(r, fxColR, edgeA);
                    g = LerpD(g, fxColG, edgeA);
                    b = LerpD(b, fxColB, edgeA);
                }
            }
            row[x * 4 + 0] = static_cast<uint8_t>(std::clamp(std::lround(b), 0L, 255L));
            row[x * 4 + 1] = static_cast<uint8_t>(std::clamp(std::lround(g), 0L, 255L));
            row[x * 4 + 2] = static_cast<uint8_t>(std::clamp(std::lround(r), 0L, 255L));
            row[x * 4 + 3] = 255u;
        }
    }

    // Expanding celebratory shockwave ring(s) directly behind gameplay elements (NEVER stops play!)
    if (fxActive && fxFade > 0.01) {
        auto drawShockRing = [&](double rad, double thickness, double strength) {
            if (rad <= 4.0) return;
            const int x0 = std::max(0, static_cast<int>(std::floor(fxOrigX - rad - thickness - 2.0)));
            const int x1 = std::min(W - 1, static_cast<int>(std::ceil(fxOrigX + rad + thickness + 2.0)));
            const int y0 = std::max(0, static_cast<int>(std::floor(fxOrigY - rad - thickness - 2.0)));
            const int y1 = std::min(H - 1, static_cast<int>(std::ceil(fxOrigY + rad + thickness + 2.0)));
            for (int py = y0; py <= y1; ++py) {
                const double dy = (py + 0.5) - fxOrigY;
                for (int px = x0; px <= x1; ++px) {
                    const double dx = (px + 0.5) - fxOrigX;
                    const double d  = std::fabs(std::sqrt(dx * dx + dy * dy) - rad);
                    if (d < thickness) {
                        const double a = (1.0 - SmoothStep(0.0, thickness, d)) * fxFade * strength;
                        blendPx(px, py, fxColR, fxColG, fxColB, a);
                    }
                }
            }
        };
        drawShockRing(ring1R, 22.0, darkMode ? 0.36 : 0.26);
        if (ring2R > 8.0) {
            drawShockRing(ring2R, 14.0, darkMode ? 0.28 : 0.20);
        }
    }

    // 2. Obstacles: Aliased RGB-fringed pixel bricks -> Rounded SDF frosted Saeot tiles
    //    During seamless stage-up warmup, obstacles shimmer translucently with a bright rim before locking solid!
    const bool warmingUp = engine.isObstacleWarmingUp();
    const double warmP   = static_cast<double>(engine.obstacleWarmupProgress());
    const double warmPulse = warmingUp
        ? (0.24 + 0.42 * warmP) * (0.86 + 0.14 * std::sin(static_cast<double>(engine.animFrame()) * 0.55))
        : 1.0;

    const double obsR = LerpD(darkMode ? 96.0  : 120.0, static_cast<double>(pal.surface.cardBorder.r), saeotT);
    const double obsG = LerpD(darkMode ? 102.0 : 124.0, static_cast<double>(pal.surface.cardBorder.g), saeotT);
    const double obsB = LerpD(darkMode ? 112.0 : 132.0, static_cast<double>(pal.surface.cardBorder.b), saeotT);
    const double obsHiR = LerpD(darkMode ? 148.0 : 168.0, static_cast<double>(pal.warn.border.r), saeotT);
    const double obsHiG = LerpD(darkMode ? 152.0 : 172.0, static_cast<double>(pal.warn.border.g), saeotT);
    const double obsHiB = LerpD(darkMode ? 162.0 : 178.0, static_cast<double>(pal.warn.border.b), saeotT);
    const double obsHalf   = LerpD(13.0, 12.2, saeotT) * sc;
    const double obsRadius = LerpD(0.0, 6.2, saeotT) * sc;
    const double aaWidth   = LerpD(0.08, std::max(0.75, 1.10 * sc), saeotT);
    const double fringeW   = std::max(1.1, 1.6 * sc);

    for (int gy = 0; gy < rows; ++gy) {
        for (int gx = 0; gx < cols; ++gx) {
            if (!engine.hasObstacle(gx, gy)) continue;
            const double cx = (gx + 0.5) * cellPx;
            const double cy = (gy + 0.5) * cellPx;
            const int x0 = std::max(0, static_cast<int>(std::floor(gx * cellPx)) - 2);
            const int x1 = std::min(W - 1, static_cast<int>(std::ceil((gx + 1) * cellPx)) + 2);
            const int y0 = std::max(0, static_cast<int>(std::floor(gy * cellPx)) - 2);
            const int y1 = std::min(H - 1, static_cast<int>(std::ceil((gy + 1) * cellPx)) + 3);
            for (int py = y0; py <= y1; ++py) {
                for (int px = x0; px <= x1; ++px) {
                    const double lx = px + 0.5 - cx;
                    const double ly = py + 0.5 - cy;
                    if (!warmingUp && saeotT > 0.08) {
                        const double sdSh = SdfRoundedBox(lx, ly - 1.6 * sc, obsHalf, obsHalf, obsRadius);
                        if (sdSh < 3.2 * sc) {
                            const double shA = (1.0 - SmoothStep(-0.4, 3.2 * sc, sdSh)) * saeotT * (darkMode ? 0.34 : 0.14);
                            blendPx(px, py, 0.0, 0.0, 0.0, shA);
                        }
                    }
                    const double sd = SdfRoundedBox(lx, ly, obsHalf, obsHalf, obsRadius);
                    if (sd < aaWidth) {
                        const double cov = ((saeotT < 0.05) ? ((sd <= 0.0) ? 1.0 : 0.0)
                                                            : (1.0 - SmoothStep(-aaWidth, aaWidth, sd))) * warmPulse;
                        if (cov > 0.001) {
                            const double bevel = (ly < -obsHalf + 3.6 * sc) ? 0.28 : 0.0;
                            const double hatch = (subpxT > 0.05 && (((px + py) % 4) == 0)) ? (0.14 * subpxT) : 0.0;
                            const bool isWarmRim = warmingUp && (sd > -1.8);
                            const double fr = isWarmRim ? fxColR : LerpD(obsR, obsHiR, std::min(1.0, bevel + hatch));
                            const double fg = isWarmRim ? fxColG : LerpD(obsG, obsHiG, std::min(1.0, bevel + hatch));
                            const double fb = isWarmRim ? fxColB : LerpD(obsB, obsHiB, std::min(1.0, bevel + hatch));
                            blendPx(px, py, fr, fg, fb, isWarmRim ? std::min(1.0, cov * 1.45) : cov);
                        }
                    }
                    if (!warmingUp && subpxT > 0.02 && std::fabs(ly) <= obsHalf) {
                        const double leftDist  = std::fabs(lx + obsHalf);
                        const double rightDist = std::fabs(lx - obsHalf);
                        if (leftDist <= fringeW)  addSubpixelFringe(px, py, 1.0 - leftDist / fringeW, 0.0);
                        if (rightDist <= fringeW) addSubpixelFringe(px, py, 0.0, 1.0 - rightDist / fringeW);
                    }
                }
            }
        }
    }

    // 3. Food (Apple): Blocky ClearType pixel apple -> Smooth SDF macOS glowing apple orb
    {
        const SnakeCell fd = engine.food();
        const double cx = (fd.x + 0.5) * cellPx;
        const double cy = (fd.y + 0.5) * cellPx;
        const double pulse = 1.0 + 0.06 * std::sin(static_cast<double>(engine.animFrame()) * 0.24);
        const double rad = LerpD(9.2, 10.2 * pulse, saeotT) * sc;
        const double glowPad = 8.5 * sc;

        const double fR = LerpD(235.0, static_cast<double>(pal.danger.dot.r), saeotT);
        const double fG = LerpD(68.0,  static_cast<double>(pal.danger.dot.g), saeotT);
        const double fB = LerpD(58.0,  static_cast<double>(pal.danger.dot.b), saeotT);

        const int x0 = std::max(0, static_cast<int>(std::floor(cx - rad - glowPad - 2.0)));
        const int x1 = std::min(W - 1, static_cast<int>(std::ceil(cx + rad + glowPad + 2.0)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - rad - glowPad - 2.0)));
        const int y1 = std::min(H - 1, static_cast<int>(std::ceil(cy + rad + glowPad + 2.0)));
        for (int py = y0; py <= y1; ++py) {
            for (int px = x0; px <= x1; ++px) {
                const double lx = px + 0.5 - cx;
                const double ly = py + 0.5 - cy;

                if (saeotT > 0.05) {
                    const double d = std::sqrt(lx * lx + ly * ly);
                    if (d < rad + glowPad) {
                        const double glow = (1.0 - SmoothStep(rad * 0.5, rad + glowPad, d)) * saeotT * (darkMode ? 0.42 : 0.24);
                        blendPx(px, py, fR, fG, fB, glow);
                    }
                }

                const double qStep = std::max(1.0, LerpD(3.0 * sc, 1.0, saeotT));
                const double sx = (subpxT > 0.35) ? (std::floor(lx / qStep) * qStep + qStep * 0.5) : lx;
                const double sy = (subpxT > 0.35) ? (std::floor(ly / qStep) * qStep + qStep * 0.5) : ly;
                const double dist = std::sqrt(sx * sx + sy * sy) - rad;
                if (dist < aaWidth) {
                    const double cov = (saeotT < 0.08) ? ((dist <= 0.0) ? 1.0 : 0.0)
                                                       : (1.0 - SmoothStep(-aaWidth, aaWidth, dist));
                    if (cov > 0.001) {
                        const double specD = std::sqrt((lx + rad * 0.32) * (lx + rad * 0.32) +
                                                       (ly + rad * 0.34) * (ly + rad * 0.34));
                        const double spec = (1.0 - SmoothStep(0.0, rad * 0.52, specD)) * saeotT * 0.55;
                        blendPx(px, py, LerpD(fR, 255.0, spec), LerpD(fG, 255.0, spec), LerpD(fB, 255.0, spec), cov);
                    }
                }

                if (subpxT > 0.02 && std::fabs(ly) <= rad * 0.85) {
                    const double edgeX = std::sqrt(std::max(0.0, rad * rad - ly * ly));
                    const double dL = std::fabs(lx + edgeX);
                    const double dR = std::fabs(lx - edgeX);
                    if (dL <= fringeW) addSubpixelFringe(px, py, 1.0 - dL / fringeW, 0.0);
                    if (dR <= fringeW) addSubpixelFringe(px, py, 0.0, 1.0 - dR / fringeW);
                }

                if (saeotT > 0.15) {
                    const double leafD = SdfCapsule(lx, ly, 0.4 * sc, -rad + 0.4 * sc, 4.2 * sc, -rad - 3.2 * sc, std::max(1.0, 1.7 * sc));
                    if (leafD < 1.1) {
                        const double lCov = (1.0 - SmoothStep(-0.7, 1.1, leafD)) * saeotT;
                        blendPx(px, py, pal.active.title.r, pal.active.title.g, pal.active.title.b, lCov);
                    }
                }
            }
        }
    }

    // 4. Snake Body & Head (scaled cleanly to dynamic cellPx!)
    const auto& body = engine.body();
    if (!body.empty()) {
        const double headR = LerpD(darkMode ? 72.0  : 22.0,  static_cast<double>(pal.active.dot.r), saeotT);
        const double headG = LerpD(darkMode ? 228.0 : 148.0, static_cast<double>(pal.active.dot.g), saeotT);
        const double headB = LerpD(darkMode ? 112.0 : 54.0,  static_cast<double>(pal.active.dot.b), saeotT);
        const double tailR = LerpD(darkMode ? 44.0  : 14.0,  static_cast<double>(pal.info.dot.r),   saeotT);
        const double tailG = LerpD(darkMode ? 164.0 : 108.0, static_cast<double>(pal.info.dot.g),   saeotT);
        const double tailB = LerpD(darkMode ? 84.0  : 40.0,  static_cast<double>(pal.info.dot.b),   saeotT);

        // Smooth continuous SDF capsule connectors (fade in as Saeot blend increases)
        if (saeotT > 0.12 && body.size() >= 2u) {
            const double connAlpha = SmoothStep(0.12, 0.72, saeotT);
            for (size_t i = 0; i + 1 < body.size(); ++i) {
                const auto& a = body[i];
                const auto& b = body[i + 1];
                const double tSeg = static_cast<double>(i) / static_cast<double>(std::max<size_t>(1, body.size() - 1));
                const double sr = LerpD(headR, tailR, tSeg);
                const double sg = LerpD(headG, tailG, tSeg);
                const double sb = LerpD(headB, tailB, tSeg);
                const double radius = LerpD(11.6, 8.8, tSeg * 0.65) * sc;

                const double ax = (a.x + 0.5) * cellPx;
                const double ay = (a.y + 0.5) * cellPx;
                const double bx = (b.x + 0.5) * cellPx;
                const double by = (b.y + 0.5) * cellPx;
                const int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx) - radius - 3.0)));
                const int x1 = std::min(W - 1, static_cast<int>(std::ceil(std::max(ax, bx) + radius + 3.0)));
                const int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by) - radius - 3.0)));
                const int y1 = std::min(H - 1, static_cast<int>(std::ceil(std::max(ay, by) + radius + 4.0)));
                for (int py = y0; py <= y1; ++py) {
                    for (int px = x0; px <= x1; ++px) {
                        const double dSh = SdfCapsule(px + 0.5, py + 0.5 - 1.6 * sc, ax, ay, bx, by, radius);
                        if (dSh < 2.8 * sc) {
                            const double sh = (1.0 - SmoothStep(-0.4, 2.8 * sc, dSh)) * connAlpha * (darkMode ? 0.24 : 0.11);
                            blendPx(px, py, 0.0, 0.0, 0.0, sh);
                        }
                        const double d = SdfCapsule(px + 0.5, py + 0.5, ax, ay, bx, by, radius);
                        if (d < 1.1) {
                            const double cov = (1.0 - SmoothStep(-0.9, 1.0, d)) * connAlpha;
                            const double sheen = (1.0 - SmoothStep(-radius, -radius * 0.25, d)) * 0.16 * saeotT;
                            blendPx(px, py, LerpD(sr, 255.0, sheen), LerpD(sg, 255.0, sheen), LerpD(sb, 255.0, sheen), cov);
                        }
                    }
                }
            }
        }

        const double segHalfBase   = LerpD(11.5, 11.8, saeotT) * sc;
        const double segRadiusBase = LerpD(0.0, 11.6, saeotT) * sc;
        for (int idx = static_cast<int>(body.size()) - 1; idx >= 0; --idx) {
            const auto& seg = body[static_cast<size_t>(idx)];
            const bool isHead = (idx == 0);
            const double tSeg = static_cast<double>(idx) / static_cast<double>(std::max<size_t>(1, body.size() - 1));
            const double sr = isHead ? LerpD(headR, 255.0, 0.10 * saeotT) : LerpD(headR, tailR, tSeg);
            const double sg = isHead ? LerpD(headG, 255.0, 0.10 * saeotT) : LerpD(headG, tailG, tSeg);
            const double sb = isHead ? LerpD(headB, 255.0, 0.10 * saeotT) : LerpD(headB, tailB, tSeg);

            const double halfSz  = isHead ? (segHalfBase + 0.8 * sc * saeotT) : LerpD(segHalfBase, segHalfBase * 0.78, tSeg * 0.65 * saeotT);
            const double cornerR = std::min(halfSz, segRadiusBase);

            const double cx = (seg.x + 0.5) * cellPx;
            const double cy = (seg.y + 0.5) * cellPx;
            const int x0 = std::max(0, static_cast<int>(std::floor(cx - halfSz - 3.0)));
            const int x1 = std::min(W - 1, static_cast<int>(std::ceil(cx + halfSz + 3.0)));
            const int y0 = std::max(0, static_cast<int>(std::floor(cy - halfSz - 3.0)));
            const int y1 = std::min(H - 1, static_cast<int>(std::ceil(cy + halfSz + 4.0)));

            for (int py = y0; py <= y1; ++py) {
                for (int px = x0; px <= x1; ++px) {
                    const double lx = px + 0.5 - cx;
                    const double ly = py + 0.5 - cy;
                    const double sd = SdfRoundedBox(lx, ly, halfSz, halfSz, cornerR);
                    if (sd < aaWidth) {
                        const double cov = (saeotT < 0.05) ? ((sd <= 0.0) ? 1.0 : 0.0)
                                                           : (1.0 - SmoothStep(-aaWidth, aaWidth, sd));
                        if (cov > 0.001) {
                            double r = sr, g = sg, b = sb;
                            if (subpxT > 0.04) {
                                const int sub = px % 3;
                                const double amp = 22.0 * subpxT;
                                if (sub == 0) r += amp;
                                else if (sub == 1) g += amp;
                                else b += amp;
                            }
                            if (saeotT > 0.05) {
                                const double hDist = std::sqrt((lx + halfSz * 0.25) * (lx + halfSz * 0.25) +
                                                               (ly + halfSz * 0.30) * (ly + halfSz * 0.30));
                                const double sheen = (1.0 - SmoothStep(0.0, halfSz * 0.9, hDist)) * saeotT * (isHead ? 0.34 : 0.18);
                                r = LerpD(r, 255.0, sheen);
                                g = LerpD(g, 255.0, sheen);
                                b = LerpD(b, 255.0, sheen);
                            }
                            blendPx(px, py, r, g, b, cov);
                        }
                    }
                    if (subpxT > 0.02 && std::fabs(ly) <= halfSz) {
                        const double dL = std::fabs(lx + halfSz);
                        const double dR = std::fabs(lx - halfSz);
                        if (dL <= fringeW) addSubpixelFringe(px, py, 1.0 - dL / fringeW, 0.0);
                        if (dR <= fringeW) addSubpixelFringe(px, py, 0.0, 1.0 - dR / fringeW);
                    }
                }
            }

            // Head eyes tracking heading direction (scaled cleanly to dynamic grid size)
            if (isHead) {
                double ex1 = 0, ey1 = 0, ex2 = 0, ey2 = 0;
                switch (engine.heading()) {
                    case SnakeDir::Right: ex1 =  4.5 * sc; ey1 = -4.2 * sc; ex2 =  4.5 * sc; ey2 =  4.2 * sc; break;
                    case SnakeDir::Left:  ex1 = -4.5 * sc; ey1 = -4.2 * sc; ex2 = -4.5 * sc; ey2 =  4.2 * sc; break;
                    case SnakeDir::Up:    ex1 = -4.2 * sc; ey1 = -4.5 * sc; ex2 =  4.2 * sc; ey2 = -4.5 * sc; break;
                    case SnakeDir::Down:  ex1 = -4.2 * sc; ey1 =  4.5 * sc; ex2 =  4.2 * sc; ey2 =  4.5 * sc; break;
                }
                auto drawEye = [&](double ox, double oy) {
                    const double ecx = cx + ox;
                    const double ecy = cy + oy;
                    const double er  = std::max(1.2, LerpD(2.0, 3.0, saeotT) * sc);
                    const double pr  = std::max(0.7, LerpD(1.0, 1.4, saeotT) * sc);
                    const int pad = static_cast<int>(std::ceil(er + 2.0));
                    for (int py = static_cast<int>(ecy) - pad; py <= static_cast<int>(ecy) + pad; ++py) {
                        for (int px = static_cast<int>(ecx) - pad; px <= static_cast<int>(ecx) + pad; ++px) {
                            const double lx = px + 0.5 - ecx;
                            const double ly = py + 0.5 - ecy;
                            const double sdE = SdfRoundedBox(lx, ly, er, er, LerpD(0.0, er, saeotT));
                            if (sdE < aaWidth) {
                                const double cE = (saeotT < 0.08) ? ((sdE <= 0.0) ? 1.0 : 0.0)
                                                                  : (1.0 - SmoothStep(-0.75, 0.75, sdE));
                                blendPx(px, py, 252.0, 252.0, 255.0, cE);
                            }
                            const double sdP = SdfRoundedBox(lx - ox * 0.14, ly - oy * 0.14, pr, pr, LerpD(0.0, pr, saeotT));
                            if (sdP < aaWidth) {
                                const double cP = (saeotT < 0.08) ? ((sdP <= 0.0) ? 1.0 : 0.0)
                                                                  : (1.0 - SmoothStep(-0.65, 0.65, sdP));
                                blendPx(px, py, 16.0, 18.0, 24.0, cP);
                            }
                        }
                    }
                };
                drawEye(ex1, ey1);
                drawEye(ex2, ey2);
            }
        }
    }
}

} // namespace saeot
