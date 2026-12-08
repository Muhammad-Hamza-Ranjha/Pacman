#pragma once
// Global constants shared across the project.
constexpr int CELL_SIZE = 16;
constexpr int MAP_WIDTH = 28;   // cells
constexpr int MAP_HEIGHT = 31;  // cells
constexpr int HUD_TOP = 40;     // px reserved above the maze (score)
constexpr int HUD_BOTTOM = 32;  // px reserved below the maze (lives, level)
constexpr int SCREEN_WIDTH = CELL_SIZE * MAP_WIDTH;                          // 448 px
constexpr int SCREEN_HEIGHT = HUD_TOP + CELL_SIZE * MAP_HEIGHT + HUD_BOTTOM; // 568 px
