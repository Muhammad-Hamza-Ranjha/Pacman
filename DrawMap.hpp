#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <array>
#include <string>
#include "Global.hpp"

// Maze grid: '#' wall, '.' pellet, 'o' power pellet, '-' ghost-house door, ' ' empty
using MapGrid = std::array<std::string, MAP_HEIGHT>;
extern const MapGrid MAP_TEMPLATE;

// Draws the maze at the DC's origin. wallsWhite is used for the level-complete flash,
// powerVisible makes the power pellets blink.
void DrawMap(HDC hdc, const MapGrid& grid, bool wallsWhite, bool powerVisible);
