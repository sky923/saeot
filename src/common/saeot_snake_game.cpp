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
#include <queue>

namespace saeot {

namespace {

constexpr int kSpawnRow        = 9;
constexpr int kSpawnHeadCol    = 6;
constexpr int kSpawnSafeMinX   = 3;
constexpr int kSpawnSafeMaxX   = 13;
constexpr int kSpawnSafeMinY   = 8;
constexpr int kSpawnSafeMaxY   = 10;
constexpr int kStageClearWaitMs = 650;

inline bool IsInSpawnSafeZone(int x, int y) noexcept {
    return x >= kSpawnSafeMinX && x <= kSpawnSafeMaxX &&
           y >= kSpawnSafeMinY && y <= kSpawnSafeMaxY;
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
    // Windows epoch (1601) -> Unix epoch (1970) in seconds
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

} // namespace

int ComputeSnakeTickMs(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    const double p = static_cast<double>(s - 1) / static_cast<double>(kSnakeMaxStage - 1);
    const double ms = 155.0 - 103.0 * std::pow(p, 0.72);
    return std::clamp(static_cast<int>(std::lround(ms)), 52, 155);
}

int ComputeSnakeStageTargetFood(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    if (s <= 10)  return 4;
    if (s <= 50)  return 5;
    if (s <= 150) return 6;
    if (s <= 300) return 7;
    if (s <= 420) return 8;
    if (s <= 499) return 9;
    return 10;
}

float ComputeSnakeSaeotBlend(int stage) noexcept {
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    if (s <= 1) return 0.0f;
    if (s >= kSnakeMaxStage) return 1.0f;
    const double lin = static_cast<double>(s - 1) / static_cast<double>(kSnakeMaxStage - 1);
    return static_cast<float>(std::clamp(std::pow(lin, 0.85), 0.0, 1.0));
}

bool ValidateSnakeStageFairness(const bool obstacles[kSnakeGridRows][kSnakeGridCols], int* outFreeCells) noexcept {
    // 1. Spawn safe runway must be 100% obstacle-free
    for (int y = kSpawnSafeMinY; y <= kSpawnSafeMaxY; ++y) {
        for (int x = kSpawnSafeMinX; x <= kSpawnSafeMaxX; ++x) {
            if (obstacles[y][x]) return false;
        }
    }

    // 2. Count empty cells & verify ZERO dead-end cells (every empty cell must have >= 2 empty neighbors)
    int totalFree = 0;
    static constexpr int kDx[4] = { 1, -1, 0, 0 };
    static constexpr int kDy[4] = { 0, 0, 1, -1 };
    for (int y = 0; y < kSnakeGridRows; ++y) {
        for (int x = 0; x < kSnakeGridCols; ++x) {
            if (obstacles[y][x]) continue;
            ++totalFree;
            int deg = 0;
            for (int d = 0; d < 4; ++d) {
                const int nx = x + kDx[d];
                const int ny = y + kDy[d];
                if (nx >= 0 && nx < kSnakeGridCols && ny >= 0 && ny < kSnakeGridRows && !obstacles[ny][nx]) {
                    ++deg;
                }
            }
            if (deg < 2) return false;
        }
    }
    if (outFreeCells) *outFreeCells = totalFree;

    // Require at least 65% of the 432-cell board to remain playable
    constexpr int kMinFreeCells = (kSnakeGridCols * kSnakeGridRows * 65) / 100;
    if (totalFree < kMinFreeCells) return false;

    // 3. BFS flood-fill from snake head spawn confirms 100% single connected component
    bool visited[kSnakeGridRows][kSnakeGridCols]{};
    int qx[kSnakeGridCols * kSnakeGridRows];
    int qy[kSnakeGridCols * kSnakeGridRows];
    int qHead = 0, qTail = 0;
    visited[kSpawnRow][kSpawnHeadCol] = true;
    qx[qTail] = kSpawnHeadCol;
    qy[qTail] = kSpawnRow;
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
            if (nx >= 0 && nx < kSnakeGridCols && ny >= 0 && ny < kSnakeGridRows &&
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

void GenerateSnakeStageObstacles(int stage, bool outObstacles[kSnakeGridRows][kSnakeGridCols]) noexcept {
    std::memset(outObstacles, 0, sizeof(bool) * kSnakeGridRows * kSnakeGridCols);
    const int s = std::clamp(stage, 1, kSnakeMaxStage);
    if (s <= 5) {
        // Stages 1..5: pure classic open-arena warm-up
        return;
    }

    // Progressive target obstacle count: 2 (stage 6) -> 44 (stage 500)
    const double progress = static_cast<double>(s - 6) / static_cast<double>(kSnakeMaxStage - 6);
    const int targetCount = std::clamp(2 + static_cast<int>(std::lround(42.0 * std::pow(progress, 0.88))), 2, 44);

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
            if (c.x < 1 || c.x >= kSnakeGridCols - 1 || c.y < 1 || c.y >= kSnakeGridRows - 1) continue;
            if (IsInSpawnSafeZone(c.x, c.y)) continue;
            if (outObstacles[c.y][c.x]) continue;
            outObstacles[c.y][c.x] = true;
            applied.push_back(c);
        }
        if (applied.empty()) return false;
        if (!ValidateSnakeStageFairness(outObstacles)) {
            for (const auto& c : applied) outObstacles[c.y][c.x] = false;
            return false;
        }
        placed += static_cast<int>(applied.size());
        return true;
    };

    // 8 structured architectural archetypes rotated & varied deterministically across stages 6..500
    const int archetype = (s - 6) % 8;
    const int variant   = static_cast<int>(nextU32() % 4u);

    auto mirror4 = [](int x, int y) {
        return std::vector<SnakeCell>{
            { x, y },
            { kSnakeGridCols - 1 - x, y },
            { x, kSnakeGridRows - 1 - y },
            { kSnakeGridCols - 1 - x, kSnakeGridRows - 1 - y }
        };
    };
    auto mirrorH = [](int x, int y) {
        return std::vector<SnakeCell>{
            { x, y },
            { kSnakeGridCols - 1 - x, y }
        };
    };
    auto mirrorV = [](int x, int y) {
        return std::vector<SnakeCell>{
            { x, y },
            { x, kSnakeGridRows - 1 - y }
        };
    };

    // Seed primary structural motif for the stage's archetype
    switch (archetype) {
        case 0: { // Symmetric Corner Pillars
            const int ox = 3 + variant;
            const int oy = 2 + (variant % 3);
            tryPlaceGroup(mirror4(ox, oy));
            if (targetCount >= 8) tryPlaceGroup(mirror4(ox + 1, oy));
            if (targetCount >= 16) tryPlaceGroup(mirror4(ox, oy + 2));
            break;
        }
        case 1: { // Horizontal Split Corridors
            const int yTop = 3 + (variant % 2);
            const int xStart = 4 + (variant % 3);
            const int len = std::min(6, 2 + targetCount / 6);
            for (int i = 0; i < len && placed < targetCount; ++i) {
                tryPlaceGroup(mirrorV(xStart + i, yTop));
            }
            break;
        }
        case 2: { // Twin Vertical Gates
            const int xGate = 5 + (variant % 4);
            const int yStart = 2 + (variant % 2);
            const int len = std::min(4, 2 + targetCount / 8);
            for (int i = 0; i < len && placed < targetCount; ++i) {
                tryPlaceGroup(mirror4(xGate, yStart + i));
            }
            break;
        }
        case 3: { // Corner Brackets
            const int cx = 3 + (variant % 2);
            const int cy = 2 + (variant % 2);
            tryPlaceGroup(mirror4(cx, cy));
            tryPlaceGroup(mirror4(cx + 1, cy));
            if (targetCount >= 12) tryPlaceGroup(mirror4(cx, cy + 1));
            break;
        }
        case 4: { // Diamond Ring Pillars
            const int rx = 6 + (variant % 3);
            const int ry = 3 + (variant % 2);
            tryPlaceGroup(mirror4(rx, ry));
            tryPlaceGroup(mirrorH(11 - variant, 2));
            tryPlaceGroup(mirrorH(11 - variant, kSnakeGridRows - 3));
            break;
        }
        case 5: { // Staggered Chicane Bars
            for (int k = 0; k < 3 && placed < targetCount; ++k) {
                const int cx = 4 + k * 6 + (variant % 2);
                const int cy = (k % 2 == 0) ? 4 : (kSnakeGridRows - 5);
                tryPlaceGroup({ { cx, cy }, { cx + 1, cy } });
                tryPlaceGroup({ { cx, kSnakeGridRows - 1 - cy } });
            }
            break;
        }
        case 6: { // Upper/Lower Chambers with Right-Side Pillar
            const int yBar = 4 + (variant % 2);
            for (int x = 14; x <= 19 && placed < targetCount; ++x) {
                tryPlaceGroup(mirrorV(x, yBar));
            }
            if (targetCount >= 10) {
                tryPlaceGroup({ { 17 + (variant % 2), 8 }, { 17 + (variant % 2), 9 } });
            }
            break;
        }
        default: { // Checkerboard Islands
            for (int row = 2; row <= 5 && placed < targetCount; row += 3) {
                for (int col = 3 + (variant % 2); col <= 10 && placed < targetCount; col += 3) {
                    tryPlaceGroup(mirror4(col, row));
                }
            }
            break;
        }
    }

    // Fill remaining difficulty budget with deterministic symmetry-preserving accents (never breaking fairness!)
    for (int attempt = 0; attempt < 120 && placed < targetCount; ++attempt) {
        const int x = 2 + static_cast<int>(nextU32() % static_cast<uint32_t>(kSnakeGridCols - 4));
        const int y = 2 + static_cast<int>(nextU32() % static_cast<uint32_t>(kSnakeGridRows - 4));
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

SnakeGameEngine::SnakeGameEngine() {
    StartNewGame();
}

uint32_t SnakeGameEngine::NextRng() noexcept {
    m_rngState = HashMix32(m_rngState + 0x9E3779B9u);
    return m_rngState;
}

void SnakeGameEngine::StartNewGame() {
    m_score = 0;
    m_lives = kSnakeMaxLives;
    m_scoreRecorded = false;
    m_rngState = HashMix32(static_cast<uint32_t>(GetTickCount64()) ^ 0x5AE07BEEu);
    BeginStage(1, /*keepScoreAndStartReady=*/true);
}

void SnakeGameEngine::BeginStage(int stage, bool keepScoreAndStartReady) {
    m_stage            = std::clamp(stage, 1, kSnakeMaxStage);
    m_foodEatenInStage = 0;
    m_stageTargetFood  = ComputeSnakeStageTargetFood(m_stage);
    m_stageClearRemMs  = 0;
    m_dir              = SnakeDir::Right;
    m_dirQueue.clear();
    m_body.clear();
    // Initial 3-segment snake heading right along the guaranteed clear spawn runway
    m_body.push_back({ kSpawnHeadCol,     kSpawnRow });
    m_body.push_back({ kSpawnHeadCol - 1, kSpawnRow });
    m_body.push_back({ kSpawnHeadCol - 2, kSpawnRow });

    GenerateSnakeStageObstacles(m_stage, m_obstacles);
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

bool SnakeGameEngine::SpawnNextFood() {
    std::vector<SnakeCell> candidates;
    candidates.reserve(kSnakeGridCols * kSnakeGridRows);
    for (int y = 0; y < kSnakeGridRows; ++y) {
        for (int x = 0; x < kSnakeGridCols; ++x) {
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

bool SnakeGameEngine::AdvanceStageClearMs(int elapsedMs) {
    if (m_state != SnakeGameState::StageClear) return false;
    m_stageClearRemMs -= std::max(0, elapsedMs);
    if (m_stageClearRemMs <= 0) {
        BeginStage(m_stage + 1, /*keepScoreAndStartReady=*/false);
        return true;
    }
    return false;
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

    // 1. Wall or obstacle collision -> immediate Game Over (single life!)
    if (nextHead.x < 0 || nextHead.x >= kSnakeGridCols ||
        nextHead.y < 0 || nextHead.y >= kSnakeGridRows ||
        m_obstacles[nextHead.y][nextHead.x]) {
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
    m_score += (10 + m_stage * 2);
    ++m_foodEatenInStage;

    if (m_foodEatenInStage >= m_stageTargetFood) {
        m_score += (m_stage * 50);
        if (m_stage >= kSnakeMaxStage) {
            m_score += 10000;
            m_state = SnakeGameState::Victory;
            return SnakeStepOutcome::VictoryAll500;
        }
        m_state = SnakeGameState::StageClear;
        m_stageClearRemMs = kStageClearWaitMs;
        return SnakeStepOutcome::StageCleared;
    }

    if (!SpawnNextFood()) {
        // Board completely filled -> stage clear!
        m_score += (m_stage * 50);
        if (m_stage >= kSnakeMaxStage) {
            m_score += 10000;
            m_state = SnakeGameState::Victory;
            return SnakeStepOutcome::VictoryAll500;
        }
        m_state = SnakeGameState::StageClear;
        m_stageClearRemMs = kStageClearWaitMs;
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
// ============================================================================
void RenderSnakeGameBGRA(
    const SnakeGameEngine& engine,
    ThemeRgb systemAccent,
    bool darkMode,
    std::vector<uint8_t>& outPremulBgra)
{
    constexpr int W = kSnakeCanvasW;
    constexpr int H = kSnakeCanvasH;
    constexpr int kCellPx = W / kSnakeGridCols; // 30px
    static_assert(kCellPx * kSnakeGridCols == W && kCellPx * kSnakeGridRows == H, "Exact 4:3 square cells");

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

    // Subpixel RGB fringe helper: adds authentic ClearType left-red / right-blue chromatic fringe
    // scaled by subpxT (strong in early stages, 0.0 at Stage 500!).
    auto addSubpixelFringe = [&](int x, int y, double leftEdge, double rightEdge) noexcept {
        if (subpxT <= 0.01) return;
        if (leftEdge > 0.01) {
            // Left ClearType warm red-amber fringe
            blendPx(x, y, 255.0, 64.0, 42.0, leftEdge * subpxT * 0.58);
        }
        if (rightEdge > 0.01) {
            // Right ClearType cool cyan-blue fringe
            blendPx(x, y, 36.0, 168.0, 255.0, rightEdge * subpxT * 0.58);
        }
    };

    // 1. Backdrop: morphs from raw CRT/LCD subpixel grid (t=0) -> velvety Saeot Windows-accent canvas (t=1)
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

    for (int y = 0; y < H; ++y) {
        const double vy = static_cast<double>(y) / static_cast<double>(H - 1);
        const double baseR = LerpD(bgTopR, bgBotR, vy);
        const double baseG = LerpD(bgTopG, bgBotG, vy);
        const double baseB = LerpD(bgTopB, bgBotB, vy);
        const bool onHGrid = (y % kCellPx == 0);
        uint8_t* row = outPremulBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(W) * 4u;
        for (int x = 0; x < W; ++x) {
            double r = baseR, g = baseG, b = baseB;
            // Subtle LCD vertical RGB phosphor subpixel texture (fades completely to 0 as Saeot approaches 100%)
            if (subpxT > 0.02) {
                const double subBoost = (darkMode ? 6.5 : -6.0) * subpxT;
                const int subCol = x % 3;
                if (subCol == 0) r += subBoost;
                else if (subCol == 1) g += subBoost;
                else b += subBoost;
            }
            if (onHGrid || (x % kCellPx == 0)) {
                r = LerpD(r, gridR, gridAlpha);
                g = LerpD(g, gridG, gridAlpha);
                b = LerpD(b, gridB, gridAlpha);
            }
            row[x * 4 + 0] = static_cast<uint8_t>(std::clamp(std::lround(b), 0L, 255L));
            row[x * 4 + 1] = static_cast<uint8_t>(std::clamp(std::lround(g), 0L, 255L));
            row[x * 4 + 2] = static_cast<uint8_t>(std::clamp(std::lround(r), 0L, 255L));
            row[x * 4 + 3] = 255u;
        }
    }

    // 2. Obstacles: Aliased RGB-fringed pixel bricks -> Rounded SDF frosted glass Saeot tiles
    const double obsR = LerpD(darkMode ? 96.0  : 120.0, static_cast<double>(pal.surface.cardBorder.r), saeotT);
    const double obsG = LerpD(darkMode ? 102.0 : 124.0, static_cast<double>(pal.surface.cardBorder.g), saeotT);
    const double obsB = LerpD(darkMode ? 112.0 : 132.0, static_cast<double>(pal.surface.cardBorder.b), saeotT);
    const double obsHiR = LerpD(darkMode ? 148.0 : 168.0, static_cast<double>(pal.warn.border.r), saeotT);
    const double obsHiG = LerpD(darkMode ? 152.0 : 172.0, static_cast<double>(pal.warn.border.g), saeotT);
    const double obsHiB = LerpD(darkMode ? 162.0 : 178.0, static_cast<double>(pal.warn.border.b), saeotT);
    const double obsHalf   = LerpD(13.0, 12.2, saeotT);
    const double obsRadius = LerpD(0.0, 6.5, saeotT);
    const double aaWidth   = LerpD(0.08, 1.15, saeotT); // Hard aliased edge at t=0 -> smooth SDF AA at t=1

    for (int gy = 0; gy < kSnakeGridRows; ++gy) {
        for (int gx = 0; gx < kSnakeGridCols; ++gx) {
            if (!engine.hasObstacle(gx, gy)) continue;
            const double cx = gx * kCellPx + kCellPx * 0.5;
            const double cy = gy * kCellPx + kCellPx * 0.5;
            const int x0 = std::max(0, gx * kCellPx - 2);
            const int x1 = std::min(W - 1, (gx + 1) * kCellPx + 2);
            const int y0 = std::max(0, gy * kCellPx - 2);
            const int y1 = std::min(H - 1, (gy + 1) * kCellPx + 3);
            for (int py = y0; py <= y1; ++py) {
                for (int px = x0; px <= x1; ++px) {
                    const double lx = px + 0.5 - cx;
                    const double ly = py + 0.5 - cy;
                    // Soft ambient drop shadow in Saeot mode
                    if (saeotT > 0.08) {
                        const double sdSh = SdfRoundedBox(lx, ly - 1.8, obsHalf, obsHalf, obsRadius);
                        if (sdSh < 3.5) {
                            const double shA = (1.0 - SmoothStep(-0.5, 3.5, sdSh)) * saeotT * (darkMode ? 0.34 : 0.14);
                            blendPx(px, py, 0.0, 0.0, 0.0, shA);
                        }
                    }
                    const double sd = SdfRoundedBox(lx, ly, obsHalf, obsHalf, obsRadius);
                    if (sd < aaWidth) {
                        const double cov = (saeotT < 0.05) ? ((sd <= 0.0) ? 1.0 : 0.0)
                                                           : (1.0 - SmoothStep(-aaWidth, aaWidth, sd));
                        if (cov > 0.001) {
                            // Top bevel highlight
                            const double bevel = (ly < -obsHalf + 4.0) ? 0.28 : 0.0;
                            // Pixel hatch texture when in Subpixel phase
                            const double hatch = (subpxT > 0.05 && (((px + py) % 4) == 0)) ? (0.14 * subpxT) : 0.0;
                            const double fr = LerpD(obsR, obsHiR, std::min(1.0, bevel + hatch));
                            const double fg = LerpD(obsG, obsHiG, std::min(1.0, bevel + hatch));
                            const double fb = LerpD(obsB, obsHiB, std::min(1.0, bevel + hatch));
                            blendPx(px, py, fr, fg, fb, cov);
                        }
                    }
                    // Authentic ClearType RGB edge fringe on left/right obstacle edges
                    if (subpxT > 0.02 && std::fabs(ly) <= obsHalf) {
                        const double leftDist  = std::fabs(lx + obsHalf);
                        const double rightDist = std::fabs(lx - obsHalf);
                        if (leftDist <= 1.6)  addSubpixelFringe(px, py, 1.0 - leftDist / 1.6, 0.0);
                        if (rightDist <= 1.6) addSubpixelFringe(px, py, 0.0, 1.0 - rightDist / 1.6);
                    }
                }
            }
        }
    }

    // 3. Food (Apple): Blocky stair-stepped ClearType pixel apple -> Smooth SDF macOS glowing apple orb
    {
        const SnakeCell fd = engine.food();
        const double cx = fd.x * kCellPx + kCellPx * 0.5;
        const double cy = fd.y * kCellPx + kCellPx * 0.5;
        const double pulse = 1.0 + 0.06 * std::sin(static_cast<double>(engine.animFrame()) * 0.22);
        const double rad = LerpD(9.2, 10.2 * pulse, saeotT);

        // Color morphs from vivid retro LCD red-orange -> luminous Saeot highlight accent
        const double fR = LerpD(235.0, static_cast<double>(pal.danger.dot.r), saeotT);
        const double fG = LerpD(68.0,  static_cast<double>(pal.danger.dot.g), saeotT);
        const double fB = LerpD(58.0,  static_cast<double>(pal.danger.dot.b), saeotT);

        const int x0 = std::max(0, fd.x * kCellPx - 8);
        const int x1 = std::min(W - 1, (fd.x + 1) * kCellPx + 8);
        const int y0 = std::max(0, fd.y * kCellPx - 8);
        const int y1 = std::min(H - 1, (fd.y + 1) * kCellPx + 8);
        for (int py = y0; py <= y1; ++py) {
            for (int px = x0; px <= x1; ++px) {
                const double lx = px + 0.5 - cx;
                const double ly = py + 0.5 - cy;

                // Soft luminous macOS aura glow in Saeot mode
                if (saeotT > 0.05) {
                    const double d = std::sqrt(lx * lx + ly * ly);
                    if (d < rad + 9.0) {
                        const double glow = (1.0 - SmoothStep(rad * 0.5, rad + 9.0, d)) * saeotT * (darkMode ? 0.42 : 0.24);
                        blendPx(px, py, fR, fG, fB, glow);
                    }
                }

                // Quantize sampling coordinates into 3x3 pixel blocks at subpxT = 1.0 for authentic blocky apple!
                const double qStep = LerpD(3.0, 1.0, saeotT);
                const double sx = (subpxT > 0.35) ? (std::floor(lx / qStep) * qStep + qStep * 0.5) : lx;
                const double sy = (subpxT > 0.35) ? (std::floor(ly / qStep) * qStep + qStep * 0.5) : ly;
                const double dist = std::sqrt(sx * sx + sy * sy) - rad;
                if (dist < aaWidth) {
                    const double cov = (saeotT < 0.08) ? ((dist <= 0.0) ? 1.0 : 0.0)
                                                       : (1.0 - SmoothStep(-aaWidth, aaWidth, dist));
                    if (cov > 0.001) {
                        // Glossy top-left specular crescent in Saeot mode
                        const double specD = std::sqrt((lx + rad * 0.32) * (lx + rad * 0.32) +
                                                       (ly + rad * 0.34) * (ly + rad * 0.34));
                        const double spec = (1.0 - SmoothStep(0.0, rad * 0.52, specD)) * saeotT * 0.55;
                        blendPx(px, py, LerpD(fR, 255.0, spec), LerpD(fG, 255.0, spec), LerpD(fB, 255.0, spec), cov);
                    }
                }

                // ClearType subpixel fringe on left/right edges of pixel apple
                if (subpxT > 0.02 && std::fabs(ly) <= rad * 0.85) {
                    const double edgeX = std::sqrt(std::max(0.0, rad * rad - ly * ly));
                    const double dL = std::fabs(lx + edgeX);
                    const double dR = std::fabs(lx - edgeX);
                    if (dL <= 1.7) addSubpixelFringe(px, py, 1.0 - dL / 1.7, 0.0);
                    if (dR <= 1.7) addSubpixelFringe(px, py, 0.0, 1.0 - dR / 1.7);
                }

                // Tiny smooth stem/leaf atop the apple in Saeot mode
                if (saeotT > 0.15) {
                    const double leafD = SdfCapsule(lx, ly, 0.5, -rad + 0.5, 4.5, -rad - 3.5, 1.8);
                    if (leafD < 1.2) {
                        const double lCov = (1.0 - SmoothStep(-0.8, 1.2, leafD)) * saeotT;
                        blendPx(px, py, pal.active.title.r, pal.active.title.g, pal.active.title.b, lCov);
                    }
                }
            }
        }
    }

    // 4. Snake Body & Head:
    //    Stage 1 (Subpixel): sharp detached 24x24 pixel blocks + ClearType R/G/B fringes + 2x2 square pixel eyes
    //    Stage 500 (Saeot):  silky continuous SDF capsule ribbon in Windows/Saeot accent + optical rim + rounded eyes
    const auto& body = engine.body();
    if (!body.empty()) {
        // Color transitions from raw retro LCD green -> harmonized Windows/Saeot accent highlight
        const double headR = LerpD(darkMode ? 72.0  : 22.0,  static_cast<double>(pal.active.dot.r),   saeotT);
        const double headG = LerpD(darkMode ? 228.0 : 148.0, static_cast<double>(pal.active.dot.g),   saeotT);
        const double headB = LerpD(darkMode ? 112.0 : 54.0,  static_cast<double>(pal.active.dot.b),   saeotT);
        const double tailR = LerpD(darkMode ? 44.0  : 14.0,  static_cast<double>(pal.info.dot.r),     saeotT);
        const double tailG = LerpD(darkMode ? 164.0 : 108.0, static_cast<double>(pal.info.dot.g),     saeotT);
        const double tailB = LerpD(darkMode ? 84.0  : 40.0,  static_cast<double>(pal.info.dot.b),     saeotT);

        // First pass: smooth continuous SDF connectors between adjacent segments (fades IN as saeotT grows!)
        if (saeotT > 0.12 && body.size() >= 2u) {
            const double connAlpha = SmoothStep(0.12, 0.72, saeotT);
            for (size_t i = 0; i + 1 < body.size(); ++i) {
                const auto& a = body[i];
                const auto& b = body[i + 1];
                const double tSeg = static_cast<double>(i) / static_cast<double>(std::max<size_t>(1, body.size() - 1));
                const double sr = LerpD(headR, tailR, tSeg);
                const double sg = LerpD(headG, tailG, tSeg);
                const double sb = LerpD(headB, tailB, tSeg);
                const double radius = LerpD(11.6, 8.8, tSeg * 0.65);

                const double ax = a.x * kCellPx + kCellPx * 0.5;
                const double ay = a.y * kCellPx + kCellPx * 0.5;
                const double bx = b.x * kCellPx + kCellPx * 0.5;
                const double by = b.y * kCellPx + kCellPx * 0.5;
                const int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx) - radius - 3.0)));
                const int x1 = std::min(W - 1, static_cast<int>(std::ceil(std::max(ax, bx) + radius + 3.0)));
                const int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by) - radius - 3.0)));
                const int y1 = std::min(H - 1, static_cast<int>(std::ceil(std::max(ay, by) + radius + 4.0)));
                for (int py = y0; py <= y1; ++py) {
                    for (int px = x0; px <= x1; ++px) {
                        const double dSh = SdfCapsule(px + 0.5, py + 0.5 - 1.8, ax, ay, bx, by, radius);
                        if (dSh < 3.0) {
                            const double sh = (1.0 - SmoothStep(-0.5, 3.0, dSh)) * connAlpha * (darkMode ? 0.24 : 0.11);
                            blendPx(px, py, 0.0, 0.0, 0.0, sh);
                        }
                        const double d = SdfCapsule(px + 0.5, py + 0.5, ax, ay, bx, by, radius);
                        if (d < 1.2) {
                            const double cov = (1.0 - SmoothStep(-1.0, 1.1, d)) * connAlpha;
                            const double sheen = (1.0 - SmoothStep(-radius, -radius * 0.25, d)) * 0.16 * saeotT;
                            blendPx(px, py, LerpD(sr, 255.0, sheen), LerpD(sg, 255.0, sheen), LerpD(sb, 255.0, sheen), cov);
                        }
                    }
                }
            }
        }

        // Second pass: per-segment boxes/capsules (tail -> head so head renders crisply on top)
        const double segHalfBase   = LerpD(11.5, 11.8, saeotT);
        const double segRadiusBase = LerpD(0.0, 11.6, saeotT);
        for (int idx = static_cast<int>(body.size()) - 1; idx >= 0; --idx) {
            const auto& seg = body[static_cast<size_t>(idx)];
            const bool isHead = (idx == 0);
            const double tSeg = static_cast<double>(idx) / static_cast<double>(std::max<size_t>(1, body.size() - 1));
            const double sr = isHead ? LerpD(headR, 255.0, 0.10 * saeotT) : LerpD(headR, tailR, tSeg);
            const double sg = isHead ? LerpD(headG, 255.0, 0.10 * saeotT) : LerpD(headG, tailG, tSeg);
            const double sb = isHead ? LerpD(headB, 255.0, 0.10 * saeotT) : LerpD(headB, tailB, tSeg);

            const double halfSz = isHead ? (segHalfBase + 0.8 * saeotT) : LerpD(segHalfBase, segHalfBase * 0.78, tSeg * 0.65 * saeotT);
            const double cornerR = std::min(halfSz, segRadiusBase);

            const double cx = seg.x * kCellPx + kCellPx * 0.5;
            const double cy = seg.y * kCellPx + kCellPx * 0.5;
            const int x0 = std::max(0, seg.x * kCellPx - 3);
            const int x1 = std::min(W - 1, (seg.x + 1) * kCellPx + 3);
            const int y0 = std::max(0, seg.y * kCellPx - 3);
            const int y1 = std::min(H - 1, (seg.y + 1) * kCellPx + 4);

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
                            // Subpixel mode internal vertical R/G/B stripe signature
                            if (subpxT > 0.04) {
                                const int sub = px % 3;
                                const double amp = 22.0 * subpxT;
                                if (sub == 0) r += amp;
                                else if (sub == 1) g += amp;
                                else b += amp;
                            }
                            // Saeot mode optical top-left highlight sheen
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
                    // ClearType R/B left-right subpixel fringes on every snake block in early stages
                    if (subpxT > 0.02 && std::fabs(ly) <= halfSz) {
                        const double dL = std::fabs(lx + halfSz);
                        const double dR = std::fabs(lx - halfSz);
                        if (dL <= 1.7) addSubpixelFringe(px, py, 1.0 - dL / 1.7, 0.0);
                        if (dR <= 1.7) addSubpixelFringe(px, py, 0.0, 1.0 - dR / 1.7);
                    }
                }
            }

            // Head eyes tracking heading direction (pixel squares at t=0 -> smooth rounded glossy eyes at t=1)
            if (isHead) {
                double ex1 = 0, ey1 = 0, ex2 = 0, ey2 = 0;
                switch (engine.heading()) {
                    case SnakeDir::Right: ex1 =  4.5; ey1 = -4.2; ex2 =  4.5; ey2 =  4.2; break;
                    case SnakeDir::Left:  ex1 = -4.5; ey1 = -4.2; ex2 = -4.5; ey2 =  4.2; break;
                    case SnakeDir::Up:    ex1 = -4.2; ey1 = -4.5; ex2 =  4.2; ey2 = -4.5; break;
                    case SnakeDir::Down:  ex1 = -4.2; ey1 =  4.5; ex2 =  4.2; ey2 =  4.5; break;
                }
                auto drawEye = [&](double ox, double oy) {
                    const double ecx = cx + ox;
                    const double ecy = cy + oy;
                    const double er  = LerpD(2.0, 3.0, saeotT);
                    const double pr  = LerpD(1.0, 1.4, saeotT);
                    for (int py = static_cast<int>(ecy - 5); py <= static_cast<int>(ecy + 5); ++py) {
                        for (int px = static_cast<int>(ecx - 5); px <= static_cast<int>(ecx + 5); ++px) {
                            const double lx = px + 0.5 - ecx;
                            const double ly = py + 0.5 - ecy;
                            const double sdE = SdfRoundedBox(lx, ly, er, er, LerpD(0.0, er, saeotT));
                            if (sdE < aaWidth) {
                                const double cE = (saeotT < 0.08) ? ((sdE <= 0.0) ? 1.0 : 0.0)
                                                                  : (1.0 - SmoothStep(-0.8, 0.8, sdE));
                                blendPx(px, py, 252.0, 252.0, 255.0, cE);
                            }
                            const double sdP = SdfRoundedBox(lx - ox * 0.14, ly - oy * 0.14, pr, pr, LerpD(0.0, pr, saeotT));
                            if (sdP < aaWidth) {
                                const double cP = (saeotT < 0.08) ? ((sdP <= 0.0) ? 1.0 : 0.0)
                                                                  : (1.0 - SmoothStep(-0.7, 0.7, sdP));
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
