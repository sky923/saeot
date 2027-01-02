#pragma once

// ============================================================================
// saeot_snake_game.h
// 500-Stage Saeot Snake Game Engine, High Score Persistence &
// Progressive Subpixel -> Saeot macOS Rendering Graphics Engine
// ============================================================================

#include "saeot_theme_palette.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace saeot {

constexpr int kSnakeGridCols      = 24;   // Fixed 4:3 fair playfield
constexpr int kSnakeGridRows      = 18;
constexpr int kSnakeCanvasW       = 720;  // 30px per cell -> exact 4:3
constexpr int kSnakeCanvasH       = 540;
constexpr int kSnakeMaxStage      = 500;
constexpr int kSnakeMaxLives      = 1;    // Strictly single life!
constexpr int kSnakeMaxHighScores = 10;

enum class SnakeDir : int {
    Right = 0,
    Down  = 1,
    Left  = 2,
    Up    = 3
};

enum class SnakeGameState : int {
    Ready      = 0,
    Playing    = 1,
    Paused     = 2,
    StageClear = 3,
    GameOver   = 4,
    Victory    = 5
};

enum class SnakeStepOutcome : int {
    None          = 0,
    AteFood       = 1,
    StageCleared  = 2,
    GameOver      = 3,
    VictoryAll500 = 4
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

// Progression curves (Stages 1..500)
int   ComputeSnakeTickMs(int stage) noexcept;
int   ComputeSnakeStageTargetFood(int stage) noexcept;
float ComputeSnakeSaeotBlend(int stage) noexcept; // 0.0 (Subpixel) -> 1.0 (Saeot macOS)

// Deterministic fair 500-stage obstacle generator (guaranteed connected, zero dead-ends, clear spawn runway)
void GenerateSnakeStageObstacles(int stage, bool outObstacles[kSnakeGridRows][kSnakeGridCols]) noexcept;

// Connectivity & no-dead-end verification helper (used internally and in automated tests across all 500 stages)
bool ValidateSnakeStageFairness(const bool obstacles[kSnakeGridRows][kSnakeGridCols], int* outFreeCells = nullptr) noexcept;

class SnakeGameEngine {
public:
    SnakeGameEngine();

    void StartNewGame();
    void StartOrResume();
    void Pause();
    void TogglePause();
    void QueueDirection(SnakeDir dir);
    SnakeStepOutcome StepTick();
    // Advances brief StageClear transition (returns true when transitioning into next stage)
    bool AdvanceStageClearMs(int elapsedMs);

    // Deterministic stage setup (also useful for testing specific stages 1..500)
    void BeginStage(int stage, bool keepScoreAndStartReady = false);

    SnakeGameState state() const noexcept { return m_state; }
    int stage() const noexcept { return m_stage; }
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
        return (x >= 0 && x < kSnakeGridCols && y >= 0 && y < kSnakeGridRows) ? m_obstacles[y][x] : true;
    }
    bool scoreRecorded() const noexcept { return m_scoreRecorded; }
    void markScoreRecorded() noexcept { m_scoreRecorded = true; }
    uint32_t animFrame() const noexcept { return m_animFrame; }
    void advanceAnimFrame() noexcept { ++m_animFrame; }

private:
    bool SpawnNextFood();
    uint32_t NextRng() noexcept;

    SnakeGameState        m_state            = SnakeGameState::Ready;
    int                   m_stage            = 1;
    int                   m_score            = 0;
    int                   m_lives            = kSnakeMaxLives;
    int                   m_foodEatenInStage = 0;
    int                   m_stageTargetFood  = 4;
    int                   m_stageClearRemMs  = 0;
    SnakeDir              m_dir              = SnakeDir::Right;
    std::deque<SnakeDir>  m_dirQueue;
    std::deque<SnakeCell> m_body;
    SnakeCell             m_food{ 16, 9 };
    bool                  m_obstacles[kSnakeGridRows][kSnakeGridCols]{};
    uint32_t              m_rngState         = 0x5AE07123u;
    uint32_t              m_animFrame        = 0;
    bool                  m_scoreRecorded    = false;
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
// Smoothly morphs from Stage 1 Subpixel ClearType LCD style -> Stage 500 Saeot macOS smooth SDF style!
void RenderSnakeGameBGRA(
    const SnakeGameEngine& engine,
    ThemeRgb systemAccent,
    bool darkMode,
    std::vector<uint8_t>& outPremulBgra);

} // namespace saeot
