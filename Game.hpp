#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <random>
#include <string>
#include "DrawMap.hpp"

enum class Dir { Up, Left, Down, Right, None };

// Position is in tile units: integer values are tile centres (x = column, y = row).
struct Entity {
    float x = 0.f, y = 0.f;
    Dir dir = Dir::None;
};

enum class GhostState { InHouse, Leaving, Normal, Frightened, Eaten };

struct Ghost {
    Entity e;
    int id = 0;  // 0 Blinky, 1 Pinky, 2 Inky, 3 Clyde
    GhostState state = GhostState::InHouse;
};

enum class GameState { Title, Ready, Playing, Dying, LevelComplete, GameOver };

class Game {
public:
    Game();
    void Update(float dt);
    void Draw(HDC hdc);
    void OnKey(WPARAM key);
    void SaveHighScore() const;
    bool WantsQuit() const { return m_quit; }

private:
    // setup
    void NewGame();
    void StartLevel();
    void ResetMap();
    void ResetActors();
    // simulation
    void UpdatePlaying(float dt);
    void UpdateAmbient();
    void Advance(Entity& e, float dist, Ghost* g);
    void DecidePac();
    void DecideGhost(Ghost& g);
    Dir BfsDir(int c, int r, int tc, int tr) const;
    bool Passable(int c, int r, bool door) const;
    float GhostSpeed(const Ghost& g) const;
    float PacSpeed() const;
    int ElroyThreshold() const;
    void GhostTarget(const Ghost& g, int& tx, int& ty) const;
    void EatTile();
    void CheckCollisions();
    void AddScore(int pts);
    void LoseLife();
    // drawing
    void DrawHud(HDC hdc) const;
    void DrawFooter(HDC hdc) const;
    void DrawTitle(HDC hdc) const;
    void DrawPac(HDC hdc, float x, float y, Dir dir, float mouth, int radius) const;
    void DrawGhost(HDC hdc, const Ghost& g) const;
    void DrawFruit(HDC hdc, int cx, int cy, int kind) const;
    void DrawTextAt(HDC hdc, const std::wstring& s, int x, int y, COLORREF col, int h, UINT align) const;

    MapGrid m_map;
    Entity m_pac;
    Dir m_want = Dir::Left;
    Ghost m_ghosts[4];

    GameState m_state = GameState::Ready;
    float m_stateTimer = 0.f;
    float m_clock = 0.f;      // free-running, used for blinking
    float m_pacAnim = 0.f;
    bool m_paused = false;
    bool m_quit = false;

    int m_score = 0, m_high = 0, m_lives = 3, m_level = 1;
    bool m_extraLifeGiven = false;
    int m_pelletsLeft = 0, m_dotsEaten = 0;

    int m_modeIdx = 0;
    float m_modeTimer = 7.f;
    float m_frightTimer = 0.f;
    int m_combo = 0;
    float m_houseClock = 0.f;  // time since the last dot / last release
    int m_houseDots = 0;       // dots eaten since the last life was lost

    float m_fruitTimer = 0.f;  // > 0 while a bonus fruit is on screen

    float m_popupTimer = 0.f;  // freeze + score popup after eating a ghost
    float m_popupX = 0.f, m_popupY = 0.f;
    int m_popupPts = 0;

    std::mt19937 m_rng;
};

Game& GetGame();
