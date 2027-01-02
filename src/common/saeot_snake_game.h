#pragma once

// ============================================================================
// saeot_snake_game.h
// 1000-Stage Continuous-Flow Saeot Snake Game Engine, Dynamic 4:3 Grid
// Scaling, High Score Persistence & Progressive Subpixel -> Saeot macOS
// Rendering Graphics Engine
// ============================================================================

#include "saeot_theme_palette.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace saeot {

constexpr int kSnakeBaseGridCols  = 20;   // Stage 1 starting grid (exact 4:3)
constexpr int kSnakeBaseGridRows  = 15;
constexpr int kSnakeMaxGridCols   = 48;   // High-stage max grid (exact 4:3, 1,728 cells)
constexpr int kSnakeMaxGridRows   = 36;
constexpr int kSnakeCanvasW       = 720;  // Fixed 4:3 aspect ratio canvas for fair play
constexpr int kSnakeCanvasH       = 540;
constexpr int kSnakeMaxStage      = 1000; // 1,000 continuous stages!
constexpr int kSnakeMaxLives      = 1;    // Strictly single life!
constexpr int kSnakeMaxHighScores = 10;

struct SnakeGridSize {
    int cols = kSnakeBaseGridCols;
    int rows = kSnakeBaseGridRows;

    bool operator==(const SnakeGridSize& o) const noexcept {
        return cols == o.cols && rows == o.rows;
    }
    bool operator!=(const SnakeGridSize& o) const noexcept {
        return !(*this == o);
    }
};

enum class SnakeDir : int {
    Right = 0,
    Down  = 1,
    Left  = 2,
    Up    = 3
};

enum class SnakeGameState : int {
    Ready    = 0,
    Playing  = 1,
    Paused   = 2,
    GameOver = 3,
    Victory  = 4
};

enum class SnakeStepOutcome : int {
    None           = 0,
    AteFood        = 1,
    StageCleared   = 2, // Seamless non-stopping stage clear! Engine stays Playing.
    GameOver       = 3,
    VictoryAll1000 = 4
};

struct SnakeCell {
    int x = 0;
    int y = 0;

    bool operator==(const SnakeCell& o) const noexcept {
        return x == o.x && y == o.y;
    }
};

enum class SnakeScoreSortColumn : int {
    Score = 0,
    Stage = 1,
    Date  = 2
};

struct SnakeHighScoreEntry {
    int32_t      score        = 0;
    int32_t      stageReached = 1;
    bool         clearedAll   = false;
    std::wstring dateIso;          // "YYYY-MM-DD HH:MM"
    int64_t      timestampSec = 0; // Monotonic epoch seconds for exact chronological sorting
};

// Radical progression curves (Stages 1..1000)
SnakeGridSize ComputeSnakeGridSize(int stage) noexcept;        // 20x15 -> 48x36 (always exact 4:3)
int           ComputeSnakeTickMs(int stage) noexcept;          // 145ms -> 32ms (steep escalation)
int           ComputeSnakeStageTargetFood(int stage) noexcept; // 3 -> 10
float         ComputeSnakeSaeotBlend(int stage) noexcept;      // 0.0 (Subpixel) -> 1.0 (Saeot macOS)

// Deterministic fair 1000-stage obstacle generator (guaranteed connected, zero dead-ends, clear spawn runway)
void GenerateSnakeStageObstacles(
    int stage,
    bool outObstacles[kSnakeMaxGridRows][kSnakeMaxGridCols],
    int* outCols = nullptr,
    int* outRows = nullptr) noexcept;

// Connectivity & no-dead-end verification helper (used internally and in automated tests across all 1000 stages)
bool ValidateSnakeStageFairness(
    const bool obstacles[kSnakeMaxGridRows][kSnakeMaxGridCols],
    int cols,
    int rows,
    int* outFreeCells = nullptr) noexcept;

class SnakeGameEngine {
public:
    SnakeGameEngine();

    void StartNewGame();
    void StartOrResume();
    void Pause();
    void TogglePause();
    void QueueDirection(SnakeDir dir);
    SnakeStepOutcome StepTick();

    // Advances non-blocking visual celebration FX & obstacle materialization grace timer while Playing
    void AdvanceEffectsMs(int elapsedMs) noexcept;

    // Deterministic stage setup (cold-starts cleanly at any stage 1..1000)
    void BeginStage(int stage, bool keepScoreAndStartReady = false);

    SnakeGameState state() const noexcept { return m_state; }
    int stage() const noexcept { return m_stage; }
    int gridCols() const noexcept { return m_gridCols; }
    int gridRows() const noexcept { return m_gridRows; }
    int score() const noexcept { return m_score; }
    int lives() const noexcept { return m_lives; }
    int foodEatenInStage() const noexcept { return m_foodEatenInStage; }
    int stageTargetFood() const noexcept { return m_stageTargetFood; }
    int currentTickMs() const noexcept { return ComputeSnakeTickMs(m_stage); }
    float saeotVisualBlend() const noexcept { return ComputeSnakeSaeotBlend(m_stage); }
    SnakeDir heading() const noexcept { return m_dir; }
    SnakeCell food() const noexcept { return m_food; }
    const std::deque<SnakeCell>& body() const noexcept { return m_body; }
    bool hasObstacle(int x, int y) const noexcept {
        return (x >= 0 && x < m_gridCols && y >= 0 && y < m_gridRows) ? m_obstacles[y][x] : true;
    }
    bool scoreRecorded() const noexcept { return m_scoreRecorded; }
    void markScoreRecorded() noexcept { m_scoreRecorded = true; }
    uint32_t animFrame() const noexcept { return m_animFrame; }
    void advanceAnimFrame() noexcept { ++m_animFrame; }

    // Non-blocking seamless stage-clear celebration FX state
    bool isStageClearFxActive() const noexcept { return m_stageClearFxMs > 0; }
    float stageClearFxProgress() const noexcept;     // 0.0 (just cleared) -> 1.0 (finished)
    int lastClearedStage() const noexcept { return m_lastClearedStage; }
    bool lastStageExpandedGrid() const noexcept { return m_lastStageExpandedGrid; }
    float stageClearFxOriginX() const noexcept { return m_stageClearFxOriginX; } // normalized 0..1
    float stageClearFxOriginY() const noexcept { return m_stageClearFxOriginY; } // normalized 0..1

    // Seamless transition obstacle materialization grace (translucent preview before locking solid)
    bool isObstacleWarmingUp() const noexcept { return m_obstacleWarmupMs > 0; }
    float obstacleWarmupProgress() const noexcept;   // 0.0 (just spawned) -> 1.0 (solid)

private:
    void TransitionToNextStageSeamlessly();
    void FinalizeObstacleWarmup() noexcept;
    void PruneDeadEndsAfterCarve() noexcept;
    bool SpawnNextFood();
    uint32_t NextRng() noexcept;

    SnakeGameState        m_state                 = SnakeGameState::Ready;
    int                   m_stage                 = 1;
    int                   m_gridCols              = kSnakeBaseGridCols;
    int                   m_gridRows              = kSnakeBaseGridRows;
    int                   m_score                 = 0;
    int                   m_lives                 = kSnakeMaxLives;
    int                   m_foodEatenInStage      = 0;
    int                   m_stageTargetFood       = 3;
    int                   m_stageClearFxMs        = 0;
    int                   m_lastClearedStage      = 0;
    bool                  m_lastStageExpandedGrid = false;
    float                 m_stageClearFxOriginX   = 0.5f;
    float                 m_stageClearFxOriginY   = 0.5f;
    int                   m_obstacleWarmupMs      = 0;
    SnakeDir              m_dir                   = SnakeDir::Right;
    std::deque<SnakeDir>  m_dirQueue;
    std::deque<SnakeCell> m_body;
    SnakeCell             m_food{ 14, 7 };
    bool                  m_obstacles[kSnakeMaxGridRows][kSnakeMaxGridCols]{};
    uint32_t              m_rngState              = 0x5AE07123u;
    uint32_t              m_animFrame             = 0;
    bool                  m_scoreRecorded         = false;
};

// High-score persistence & sorting (Top 10 max)
std::vector<SnakeHighScoreEntry> LoadSnakeHighScoresFromIni(const std::wstring& iniPath);
bool SaveSnakeHighScoresToIni(const std::wstring& iniPath, const std::vector<SnakeHighScoreEntry>& entries);
std::vector<SnakeHighScoreEntry> LoadSnakeHighScores();
bool RecordSnakeHighScore(
    int32_t score,
    int32_t stageReached,
    bool clearedAll,
    std::vector<SnakeHighScoreEntry>* outUpdatedList = nullptr,
    bool* outMadeTop10 = nullptr);
void SortSnakeHighScores(
    std::vector<SnakeHighScoreEntry>& entries,
    SnakeScoreSortColumn sortBy,
    bool descending) noexcept;

// Pixel-level BGRA premultiplied software renderer:
// Smoothly morphs from Stage 1 Subpixel ClearType LCD style -> Stage 1000 Saeot macOS smooth SDF style,
// supports dynamic 4:3 grids (20x15..48x36), non-blocking stage-clear shockwave FX & obstacle materialization!
void RenderSnakeGameBGRA(
    const SnakeGameEngine& engine,
    ThemeRgb systemAccent,
    bool darkMode,
    std::vector<uint8_t>& outPremulBgra);

} // namespace saeot
