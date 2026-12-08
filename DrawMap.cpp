#include "DrawMap.hpp"

const MapGrid MAP_TEMPLATE = {{
    "############################",
    "#............##............#",
    "#.####.#####.##.#####.####.#",
    "#o####.#####.##.#####.####o#",
    "#.####.#####.##.#####.####.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "######.##### ## #####.######",
    "######.##### ## #####.######",
    "######.##          ##.######",
    "######.## ###--### ##.######",
    "######.## #      # ##.######",
    "      .   #      #   .      ",
    "######.## #      # ##.######",
    "######.## ######## ##.######",
    "######.##          ##.######",
    "######.## ######## ##.######",
    "######.## ######## ##.######",
    "#............##............#",
    "#.####.#####.##.#####.####.#",
    "#.####.#####.##.#####.####.#",
    "#o..##................##..o#",
    "###.##.##.########.##.##.###",
    "###.##.##.########.##.##.###",
    "#......##....##....##......#",
    "#.##########.##.##########.#",
    "#.##########.##.##########.#",
    "#..........................#",
    "############################",
}};

static bool IsWall(const MapGrid& g, int col, int row) {
    if (col < 0 || col >= MAP_WIDTH || row < 0 || row >= MAP_HEIGHT) return false;
    return g[row][col] == '#';
}

void DrawMap(HDC hdc, const MapGrid& grid, bool wallsWhite, bool powerVisible) {
    HBRUSH wall = CreateSolidBrush(wallsWhite ? RGB(255, 255, 255) : RGB(33, 33, 222));
    HBRUSH pellet = CreateSolidBrush(RGB(255, 184, 174));
    HBRUSH door = CreateSolidBrush(RGB(255, 184, 255));
    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, pellet);

    const int c = CELL_SIZE;

    // ---- walls: neon-blue outlines with a black interior ----
    const int in = 3;      // gap between a wall's edge and the corridor
    const int line = 2;    // outline thickness
    HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    auto cellRect = [&](int col, int row) {
        const int x = col * c, y = row * c;
        RECT r = { x + in, y + in, x + c - in, y + c - in };
        if (IsWall(grid, col - 1, row)) r.left = x;
        if (IsWall(grid, col + 1, row)) r.right = x + c;
        if (IsWall(grid, col, row - 1)) r.top = y;
        if (IsWall(grid, col, row + 1)) r.bottom = y + c;
        return r;
    };
    // pass 1: solid colour
    for (int row = 0; row < MAP_HEIGHT; ++row)
        for (int col = 0; col < MAP_WIDTH; ++col)
            if (grid[row][col] == '#') {
                RECT r = cellRect(col, row);
                FillRect(hdc, &r, wall);
            }
    // pass 2: hollow out the interior, leaving an outline only where the wall meets open space
    for (int row = 0; row < MAP_HEIGHT; ++row)
        for (int col = 0; col < MAP_WIDTH; ++col) {
            if (grid[row][col] != '#') continue;
            RECT r = cellRect(col, row);
            const bool l = !IsWall(grid, col - 1, row), rt = !IsWall(grid, col + 1, row);
            const bool t = !IsWall(grid, col, row - 1), b = !IsWall(grid, col, row + 1);
            // The map edge is a border, so keep it outlined too.
            RECT inner = { r.left + (l ? line : 0), r.top + (t ? line : 0),
                           r.right - (rt ? line : 0), r.bottom - (b ? line : 0) };
            if (inner.right > inner.left && inner.bottom > inner.top) FillRect(hdc, &inner, black);
        }
    // pass 3: close the outline at inside corners (wall on two sides, open diagonal)
    for (int row = 0; row < MAP_HEIGHT; ++row)
        for (int col = 0; col < MAP_WIDTH; ++col) {
            if (grid[row][col] != '#') continue;
            const int x = col * c, y = row * c;
            for (int sx = -1; sx <= 1; sx += 2)
                for (int sy = -1; sy <= 1; sy += 2) {
                    if (!IsWall(grid, col + sx, row) || !IsWall(grid, col, row + sy)) continue;
                    if (col + sx < 0 || col + sx >= MAP_WIDTH || row + sy < 0 || row + sy >= MAP_HEIGHT) continue;
                    if (IsWall(grid, col + sx, row + sy)) continue;
                    const int cxp = sx > 0 ? x + c : x, cyp = sy > 0 ? y + c : y;
                    RECT k = { sx > 0 ? cxp - in : cxp, sy > 0 ? cyp - in : cyp,
                               sx > 0 ? cxp : cxp + in, sy > 0 ? cyp : cyp + in };
                    FillRect(hdc, &k, wall);
                }
        }

    for (int row = 0; row < MAP_HEIGHT; ++row) {
        for (int col = 0; col < MAP_WIDTH; ++col) {
            const int x = col * c, y = row * c;
            switch (grid[row][col]) {
            case '#': break;  // walls are drawn in a separate pass below
            case '-': {
                RECT r = { x, y + c / 2 - 2, x + c, y + c / 2 + 2 };
                FillRect(hdc, &r, door);
                break;
            }
            case '.': {
                const int s = 2;
                Ellipse(hdc, x + c / 2 - s, y + c / 2 - s, x + c / 2 + s + 1, y + c / 2 + s + 1);
                break;
            }
            case 'o': {
                if (!powerVisible) break;
                const int s = 6;
                Ellipse(hdc, x + c / 2 - s, y + c / 2 - s, x + c / 2 + s + 1, y + c / 2 + s + 1);
                break;
            }
            default: break;
            }
        }
    }

    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(wall);
    DeleteObject(pellet);
    DeleteObject(door);
}
