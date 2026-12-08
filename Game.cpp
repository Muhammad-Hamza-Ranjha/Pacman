#include "Game.hpp"
#include "Global.hpp"
#include "Audio.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <queue>
#include <vector>

namespace {

constexpr float PI = 3.14159265f;
constexpr const char* HIGH_SCORE_FILE = "pacman_highscore.txt";

// scatter/chase schedule (seconds); the last entry is permanent chase
constexpr float MODE_TIMES[8] = { 7.f, 20.f, 7.f, 20.f, 5.f, 20.f, 5.f, 1e9f };
// dots Pacman must eat before Pinky / Inky / Clyde leave (per level 1, 2, 3+)
constexpr int DOT_LIMITS[3][3] = { { 0, 30, 60 }, { 0, 0, 50 }, { 0, 0, 0 } };
constexpr int FRUIT_POINTS[8] = { 100, 300, 500, 700, 1000, 2000, 3000, 5000 };

constexpr int HOUSE_X = 13, HOUSE_Y = 14;  // where eaten ghosts return to
constexpr int EXIT_X = 13, EXIT_Y = 11;    // tile just outside the ghost house door
constexpr float FRUIT_X = 13.5f, FRUIT_Y = 17.f;

const int SCATTER_X[4] = { 25, 2, 27, 0 };
const int SCATTER_Y[4] = { -3, -3, 31, 31 };

const Dir ALL_DIRS[4] = { Dir::Up, Dir::Left, Dir::Down, Dir::Right };

int DX(Dir d) { return d == Dir::Left ? -1 : d == Dir::Right ? 1 : 0; }
int DY(Dir d) { return d == Dir::Up ? -1 : d == Dir::Down ? 1 : 0; }

Dir Opposite(Dir d) {
    switch (d) {
    case Dir::Up: return Dir::Down;
    case Dir::Down: return Dir::Up;
    case Dir::Left: return Dir::Right;
    case Dir::Right: return Dir::Left;
    default: return Dir::None;
    }
}

float MinF(float a, float b) { return a < b ? a : b; }
float MaxF(float a, float b) { return a > b ? a : b; }

int Px(float tile) { return static_cast<int>(std::lround((tile + 0.5f) * CELL_SIZE)); }

// Small RAII wrapper so GDI brushes never leak.
struct Brush {
    HBRUSH h;
    explicit Brush(COLORREF c) : h(CreateSolidBrush(c)) {}
    ~Brush() { DeleteObject(h); }
    Brush(const Brush&) = delete;
    Brush& operator=(const Brush&) = delete;
};

}  // namespace

Game& GetGame() {
    static Game game;
    return game;
}

// ---------------------------------------------------------------- setup

Game::Game() : m_rng(std::random_device{}()) {
    std::ifstream in(HIGH_SCORE_FILE);
    if (in) in >> m_high;
    if (m_high < 0) m_high = 0;
    m_lives = 3;
    m_level = 1;
    StartLevel();
    m_state = GameState::Title;
}

void Game::SaveHighScore() const {
    std::ofstream out(HIGH_SCORE_FILE, std::ios::trunc);
    if (out) out << m_high;
}

void Game::NewGame() {
    m_score = 0;
    m_lives = 3;
    m_level = 1;
    m_extraLifeGiven = false;
    m_paused = false;
    StartLevel();
    Audio::Play(Sfx::Start);
}

void Game::StartLevel() {
    ResetMap();
    ResetActors();
    m_state = GameState::Ready;
    m_stateTimer = 2.5f;
}

void Game::ResetMap() {
    m_map = MAP_TEMPLATE;
    m_pelletsLeft = 0;
    for (const auto& row : m_map)
        for (char ch : row)
            if (ch == '.' || ch == 'o') ++m_pelletsLeft;
    m_dotsEaten = 0;
    m_fruitTimer = 0.f;
}

void Game::ResetActors() {
    m_pac = { 13.f, 23.f, Dir::Left };
    m_want = Dir::Left;
    m_pacAnim = 0.f;

    const float sx[4] = { 13.f, 13.f, 11.f, 15.f };
    const float sy[4] = { 11.f, 14.f, 14.f, 14.f };
    for (int i = 0; i < 4; ++i) {
        m_ghosts[i].id = i;
        m_ghosts[i].e = { sx[i], sy[i], i == 0 ? Dir::Left : Dir::None };
        m_ghosts[i].state = i == 0 ? GhostState::Normal : GhostState::InHouse;
    }
    m_modeIdx = 0;
    m_modeTimer = MODE_TIMES[0];
    m_frightTimer = 0.f;
    m_combo = 0;
    m_houseClock = 0.f;
    m_houseDots = 0;
    m_popupTimer = 0.f;
}

// ---------------------------------------------------------------- input

void Game::OnKey(WPARAM key) {
    switch (key) {
    case VK_ESCAPE: m_quit = true; return;
    case 'M': Audio::ToggleMute(); return;
    case 'P':
        if (m_state == GameState::Ready || m_state == GameState::Playing) m_paused = !m_paused;
        return;
    case VK_RETURN:
        if (m_state == GameState::GameOver || m_state == GameState::Title) NewGame();
        return;
    default: break;
    }

    Dir d = Dir::None;
    switch (key) {
    case VK_UP: case 'W': d = Dir::Up; break;
    case VK_DOWN: case 'S': d = Dir::Down; break;
    case VK_LEFT: case 'A': d = Dir::Left; break;
    case VK_RIGHT: case 'D': d = Dir::Right; break;
    default: return;
    }
    m_want = d;
    // Reversing is allowed anywhere, not just at tile centres.
    if (m_state == GameState::Playing && m_pac.dir != Dir::None && d == Opposite(m_pac.dir))
        m_pac.dir = d;
}

// ---------------------------------------------------------------- simulation

bool Game::Passable(int c, int r, bool door) const {
    if (c < 0 || c >= MAP_WIDTH) return r == 14;  // side tunnel
    if (r < 0 || r >= MAP_HEIGHT) return false;
    const char ch = m_map[r][c];
    if (ch == '#') return false;
    if (ch == '-') return door;
    return true;
}

void Game::Advance(Entity& e, float dist, Ghost* g) {
    for (int guard = 0; dist > 1e-5f && guard < 16; ++guard) {
        const float rx = std::round(e.x), ry = std::round(e.y);
        const bool atCenter = std::fabs(e.x - rx) < 1e-4f && std::fabs(e.y - ry) < 1e-4f;
        float step;
        if (atCenter) {
            e.x = rx;
            e.y = ry;
            if (g) DecideGhost(*g); else DecidePac();
            if (e.dir == Dir::None) return;
            step = MinF(dist, 1.f);
        } else {
            float d = 1.f;
            switch (e.dir) {
            case Dir::Right: d = std::ceil(e.x) - e.x; break;
            case Dir::Left:  d = e.x - std::floor(e.x); break;
            case Dir::Down:  d = std::ceil(e.y) - e.y; break;
            case Dir::Up:    d = e.y - std::floor(e.y); break;
            default: return;
            }
            step = MinF(dist, d);
        }
        e.x += DX(e.dir) * step;
        e.y += DY(e.dir) * step;
        dist -= step;

        if (std::fabs(e.x - std::round(e.x)) < 1e-4f) e.x = std::round(e.x);
        if (std::fabs(e.y - std::round(e.y)) < 1e-4f) e.y = std::round(e.y);

        // tunnel wrap
        if (e.x < -0.999f) e.x += MAP_WIDTH;
        else if (e.x > MAP_WIDTH - 0.001f) e.x -= MAP_WIDTH;
    }
}

void Game::DecidePac() {
    const int c = static_cast<int>(std::lround(m_pac.x));
    const int r = static_cast<int>(std::lround(m_pac.y));
    if (m_want != Dir::None && Passable(c + DX(m_want), r + DY(m_want), false))
        m_pac.dir = m_want;
    else if (m_pac.dir != Dir::None && !Passable(c + DX(m_pac.dir), r + DY(m_pac.dir), false))
        m_pac.dir = Dir::None;
}

// Shortest-path first step from (c,r) to (tc,tr); doors are open (house entry/exit).
Dir Game::BfsDir(int c, int r, int tc, int tr) const {
    if (c == tc && r == tr) return Dir::None;
    std::vector<int> dist(MAP_WIDTH * MAP_HEIGHT, -1);
    std::queue<std::pair<int, int>> q;
    dist[tr * MAP_WIDTH + tc] = 0;
    q.push({ tc, tr });
    while (!q.empty()) {
        auto [x, y] = q.front();
        q.pop();
        for (Dir d : ALL_DIRS) {
            const int nx = x + DX(d), ny = y + DY(d);
            if (nx < 0 || nx >= MAP_WIDTH || ny < 0 || ny >= MAP_HEIGHT) continue;
            if (m_map[ny][nx] == '#' || dist[ny * MAP_WIDTH + nx] >= 0) continue;
            dist[ny * MAP_WIDTH + nx] = dist[y * MAP_WIDTH + x] + 1;
            q.push({ nx, ny });
        }
    }
    Dir best = Dir::None;
    int bestDist = 1 << 30;
    for (Dir d : ALL_DIRS) {
        const int nx = c + DX(d), ny = r + DY(d);
        if (nx < 0 || nx >= MAP_WIDTH || ny < 0 || ny >= MAP_HEIGHT) continue;
        const int dd = dist[ny * MAP_WIDTH + nx];
        if (dd >= 0 && dd < bestDist) { bestDist = dd; best = d; }
    }
    return best;
}

void Game::GhostTarget(const Ghost& g, int& tx, int& ty) const {
    const int pc = static_cast<int>(std::lround(m_pac.x));
    const int pr = static_cast<int>(std::lround(m_pac.y));
    const bool elroy = (g.id == 0 && m_pelletsLeft <= ElroyThreshold());
    const bool scatter = (m_modeIdx % 2 == 0) && !elroy;
    tx = SCATTER_X[g.id];
    ty = SCATTER_Y[g.id];
    if (scatter) return;

    switch (g.id) {
    case 0:  // Blinky: straight at Pacman
        tx = pc; ty = pr;
        break;
    case 1:  // Pinky: four tiles ahead (with the classic "up" overflow quirk)
        tx = pc + 4 * DX(m_pac.dir);
        ty = pr + 4 * DY(m_pac.dir);
        if (m_pac.dir == Dir::Up) tx -= 4;
        break;
    case 2: {  // Inky: mirror Blinky around the tile two ahead of Pacman
        int px = pc + 2 * DX(m_pac.dir);
        const int py = pr + 2 * DY(m_pac.dir);
        if (m_pac.dir == Dir::Up) px -= 2;  // same overflow quirk as Pinky
        const int bx = static_cast<int>(std::lround(m_ghosts[0].e.x));
        const int by = static_cast<int>(std::lround(m_ghosts[0].e.y));
        tx = 2 * px - bx;
        ty = 2 * py - by;
        break;
    }
    default: {  // Clyde: chase when far, scatter when close
        const float dx = g.e.x - m_pac.x, dy = g.e.y - m_pac.y;
        if (dx * dx + dy * dy > 64.f) { tx = pc; ty = pr; }
        break;
    }
    }
}

void Game::DecideGhost(Ghost& g) {
    Entity& e = g.e;
    const int c = static_cast<int>(std::lround(e.x));
    const int r = static_cast<int>(std::lround(e.y));

    if (g.state == GhostState::Eaten) {
        if (c == HOUSE_X && r == HOUSE_Y) g.state = GhostState::Leaving;
        else { e.dir = BfsDir(c, r, HOUSE_X, HOUSE_Y); return; }
    }
    if (g.state == GhostState::Leaving) {
        if (c == EXIT_X && r == EXIT_Y) {
            g.state = m_frightTimer > 0.f ? GhostState::Frightened : GhostState::Normal;
            e.dir = Dir::Left;
            return;
        }
        e.dir = BfsDir(c, r, EXIT_X, EXIT_Y);
        return;
    }

    // Normal / Frightened: pick among non-reversing, passable directions at each junction.
    std::vector<Dir> options;
    for (Dir d : ALL_DIRS) {
        if (d == Opposite(e.dir)) continue;
        if (!Passable(c + DX(d), r + DY(d), false)) continue;
        // Classic rule: in normal modes ghosts may not turn upward at these four junctions.
        if (d == Dir::Up && g.state == GhostState::Normal && (c == 12 || c == 15) && (r == 11 || r == 23)) continue;
        options.push_back(d);
    }
    if (options.empty()) {
        const Dir back = Opposite(e.dir);
        e.dir = (back != Dir::None && Passable(c + DX(back), r + DY(back), false)) ? back : Dir::None;
        return;
    }
    if (g.state == GhostState::Frightened) {
        std::uniform_int_distribution<size_t> pick(0, options.size() - 1);
        e.dir = options[pick(m_rng)];
        return;
    }
    int tx, ty;
    GhostTarget(g, tx, ty);
    Dir best = options[0];
    int bestD = 1 << 30;
    for (Dir d : options) {
        const int nx = c + DX(d) - tx, ny = r + DY(d) - ty;
        const int dd = nx * nx + ny * ny;
        if (dd < bestD) { bestD = dd; best = d; }
    }
    e.dir = best;
}

int Game::ElroyThreshold() const { return 20 + 10 * std::min(m_level - 1, 3); }

float Game::PacSpeed() const {
    const float base = 7.5f + 0.2f * static_cast<float>(std::min(m_level - 1, 5));
    return m_frightTimer > 0.f ? base * 1.1f : base;
}

float Game::GhostSpeed(const Ghost& g) const {
    switch (g.state) {
    case GhostState::Eaten: return 16.f;
    case GhostState::Leaving: return 5.f;
    case GhostState::Frightened: return 4.2f;
    default: break;
    }
    float s = 7.0f + 0.25f * static_cast<float>(std::min(m_level - 1, 5));
    const int row = static_cast<int>(std::lround(g.e.y));
    if (row == 14 && (g.e.x < 5.5f || g.e.x > 22.5f)) s *= 0.55f;  // slow in the tunnel
    else if (g.id == 0 && m_pelletsLeft <= ElroyThreshold()) s *= m_pelletsLeft <= ElroyThreshold() / 2 ? 1.1f : 1.05f;  // "Cruise Elroy"
    return s;
}

void Game::AddScore(int pts) {
    m_score += pts;
    if (m_score > m_high) m_high = m_score;
    if (!m_extraLifeGiven && m_score >= 10000) {
        m_extraLifeGiven = true;
        ++m_lives;
        Audio::Play(Sfx::ExtraLife);
    }
}

void Game::EatTile() {
    const int c = static_cast<int>(std::lround(m_pac.x));
    const int r = static_cast<int>(std::lround(m_pac.y));
    if (c < 0 || c >= MAP_WIDTH || r < 0 || r >= MAP_HEIGHT) return;
    char& ch = m_map[r][c];
    if (ch != '.' && ch != 'o') return;

    const bool power = (ch == 'o');
    ch = ' ';
    --m_pelletsLeft;
    ++m_dotsEaten;
    ++m_houseDots;
    m_houseClock = 0.f;
    AddScore(power ? 50 : 10);
    Audio::Play(m_dotsEaten % 2 ? Sfx::ChompA : Sfx::ChompB);

    if (power) {
        m_frightTimer = MaxF(1.f, 6.5f - 0.6f * static_cast<float>(m_level - 1));
        m_combo = 0;
        for (auto& g : m_ghosts) {
            if (g.state == GhostState::Normal) {
                g.state = GhostState::Frightened;
                g.e.dir = Opposite(g.e.dir);
            }
        }
    }
    if (m_dotsEaten == 70 || m_dotsEaten == 170) m_fruitTimer = 9.5f;
}

void Game::LoseLife() {
    m_state = GameState::Dying;
    m_stateTimer = 1.6f;
    Audio::Play(Sfx::Death);
}

void Game::CheckCollisions() {
    for (auto& g : m_ghosts) {
        if (g.state == GhostState::InHouse || g.state == GhostState::Eaten) continue;
        const float dx = g.e.x - m_pac.x, dy = g.e.y - m_pac.y;
        if (dx * dx + dy * dy >= 0.36f) continue;

        if (g.state == GhostState::Frightened) {
            g.state = GhostState::Eaten;
            const int pts = 200 << std::min(m_combo, 3);
            ++m_combo;
            AddScore(pts);
            m_popupPts = pts;
            m_popupX = g.e.x;
            m_popupY = g.e.y;
            m_popupTimer = 0.6f;
            Audio::Play(Sfx::EatGhost);
        } else {
            LoseLife();
            return;
        }
    }
}

void Game::UpdatePlaying(float dt) {
    // frightened / scatter-chase timers
    if (m_frightTimer > 0.f) {
        m_frightTimer -= dt;
        if (m_frightTimer <= 0.f) {
            m_frightTimer = 0.f;
            for (auto& g : m_ghosts)
                if (g.state == GhostState::Frightened) g.state = GhostState::Normal;
        }
    } else if (m_modeIdx < 7) {
        m_modeTimer -= dt;
        if (m_modeTimer <= 0.f) {
            ++m_modeIdx;
            m_modeTimer = MODE_TIMES[m_modeIdx];
            for (auto& g : m_ghosts)
                if (g.state == GhostState::Normal) g.e.dir = Opposite(g.e.dir);
        }
    }

    // ghost house release
    // Ghost house release: personal dot counters, with an idle timer as a fallback
    // (if Pacman stops eating, the next ghost is forced out after 4 seconds).
    m_houseClock += dt;
    for (int i = 1; i < 4; ++i) {
        if (m_ghosts[i].state != GhostState::InHouse) continue;
        const int limit = DOT_LIMITS[std::min(m_level - 1, 2)][i - 1];
        if (m_houseDots >= limit || m_houseClock >= 4.f) {
            m_ghosts[i].state = GhostState::Leaving;
            m_houseClock = 0.f;
        }
        break;  // only the first waiting ghost is considered, in order
    }

    // Pacman
    Advance(m_pac, PacSpeed() * dt, nullptr);
    if (m_pac.dir != Dir::None) m_pacAnim += dt;
    EatTile();

    // bonus fruit
    if (m_fruitTimer > 0.f) {
        m_fruitTimer -= dt;
        const float dx = m_pac.x - FRUIT_X, dy = m_pac.y - FRUIT_Y;
        if (dx * dx + dy * dy < 0.64f) {
            AddScore(FRUIT_POINTS[std::min(m_level - 1, 7)]);
            m_fruitTimer = 0.f;
            Audio::Play(Sfx::EatFruit);
        }
    }

    // ghosts
    CheckCollisions();
    if (m_state != GameState::Playing) return;
    for (auto& g : m_ghosts) {
        if (g.state == GhostState::InHouse) continue;
        Advance(g.e, GhostSpeed(g) * dt, &g);
    }
    CheckCollisions();
    if (m_state != GameState::Playing) return;

    if (m_pelletsLeft <= 0) {
        m_state = GameState::LevelComplete;
        m_stateTimer = 2.f;
    }
}

void Game::UpdateAmbient() {
    Sfx want = Sfx::Count;  // silence by default (ready screen, dying, paused, game over)
    if (m_state == GameState::Playing && !m_paused && m_popupTimer <= 0.f) {
        bool eyes = false;
        for (const auto& gh : m_ghosts) eyes = eyes || gh.state == GhostState::Eaten;
        if (eyes) want = Sfx::Eyes;
        else if (m_frightTimer > 0.f) want = Sfx::Frightened;
        else if (m_pelletsLeft > 150) want = Sfx::Siren1;
        else if (m_pelletsLeft > 80) want = Sfx::Siren2;
        else if (m_pelletsLeft > 30) want = Sfx::Siren3;
        else want = Sfx::Siren4;
    }
    Audio::SetAmbient(want);
}

void Game::Update(float dt) {
    UpdateAmbient();
    m_clock += dt;
    if (m_paused) return;

    if (m_popupTimer > 0.f) {  // brief freeze after eating a ghost
        m_popupTimer -= dt;
        return;
    }

    switch (m_state) {
    case GameState::Ready:
        m_stateTimer -= dt;
        if (m_stateTimer <= 0.f) m_state = GameState::Playing;
        break;
    case GameState::Playing:
        UpdatePlaying(dt);
        break;
    case GameState::Dying:
        m_stateTimer -= dt;
        if (m_stateTimer <= 0.f) {
            --m_lives;
            if (m_lives <= 0) {
                m_state = GameState::GameOver;
                SaveHighScore();
            } else {
                ResetActors();
                m_state = GameState::Ready;
                m_stateTimer = 2.f;
            }
        }
        break;
    case GameState::LevelComplete:
        m_stateTimer -= dt;
        if (m_stateTimer <= 0.f) {
            ++m_level;
            StartLevel();
        }
        break;
    case GameState::GameOver:
    case GameState::Title:
        break;
    }
}

// ---------------------------------------------------------------- drawing

void Game::DrawTextAt(HDC hdc, const std::wstring& s, int x, int y, COLORREF col, int h, UINT align) const {
    HFONT font = CreateFontW(h, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             FIXED_PITCH | FF_MODERN, L"Consolas");
    HGDIOBJ old = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    SetTextAlign(hdc, align | TA_TOP);
    TextOutW(hdc, x, y, s.c_str(), static_cast<int>(s.size()));
    SelectObject(hdc, old);
    DeleteObject(font);
}

void Game::DrawHud(HDC hdc) const {
    const COLORREF white = RGB(255, 255, 255);
    const bool blink = static_cast<int>(m_clock / 0.4f) % 2 == 0;
    if (blink || m_state == GameState::GameOver)
        DrawTextAt(hdc, L"1UP", 40, 2, white, 16, TA_LEFT);
    DrawTextAt(hdc, L"HIGH SCORE", SCREEN_WIDTH / 2, 2, white, 16, TA_CENTER);
    DrawTextAt(hdc, std::to_wstring(m_score), 64, 20, white, 16, TA_RIGHT);
    DrawTextAt(hdc, std::to_wstring(m_high), SCREEN_WIDTH / 2 + 40, 20, white, 16, TA_RIGHT);
}

void Game::DrawPac(HDC hdc, float x, float y, Dir dir, float mouth, int R) const {
    const int cx = Px(x), cy = Px(y);
    Brush yellow(RGB(255, 255, 0));
    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, yellow.h);

    if (mouth < 0.04f) {
        Ellipse(hdc, cx - R, cy - R, cx + R + 1, cy + R + 1);
    } else if (mouth < PI - 0.02f) {
        const int dxv = (dir == Dir::None) ? -1 : DX(dir);
        const int dyv = (dir == Dir::None) ? 0 : DY(dir);
        const double phi = std::atan2(static_cast<double>(-dyv), static_cast<double>(dxv));
        const double a1 = phi + mouth, a2 = phi - mouth;
        const int xs = cx + static_cast<int>(std::lround(R * 2 * std::cos(a1)));
        const int ys = cy - static_cast<int>(std::lround(R * 2 * std::sin(a1)));
        const int xe = cx + static_cast<int>(std::lround(R * 2 * std::cos(a2)));
        const int ye = cy - static_cast<int>(std::lround(R * 2 * std::sin(a2)));
        Pie(hdc, cx - R, cy - R, cx + R + 1, cy + R + 1, xs, ys, xe, ye);
    }
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
}

void Game::DrawGhost(HDC hdc, const Ghost& g) const {
    const int cx = Px(g.e.x);
    int cy = Px(g.e.y);
    if (g.state == GhostState::InHouse)  // ghosts bob up and down while waiting
        cy += static_cast<int>(std::lround(std::sin(m_clock * 9.f + g.id * 1.7f) * 2.f));
    const int R = 7;
    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(WHITE_BRUSH));

    const bool frightened = g.state == GhostState::Frightened;
    const bool eaten = g.state == GhostState::Eaten;
    const bool flashWhite = frightened && m_frightTimer > 0.f && m_frightTimer < 2.f && static_cast<int>(m_frightTimer * 5.f) % 2 == 0;

    if (!eaten) {
        static const COLORREF colors[4] = { RGB(255, 0, 0), RGB(255, 184, 255), RGB(0, 255, 255), RGB(255, 184, 82) };
        COLORREF body = colors[g.id % 4];
        if (frightened) body = flashWhite ? RGB(255, 255, 255) : RGB(33, 33, 255);
        Brush bb(body);
        SelectObject(hdc, bb.h);
        Ellipse(hdc, cx - R, cy - R, cx + R + 1, cy + R + 1);
        RECT r = { cx - R, cy, cx + R + 1, cy + R - 2 };
        FillRect(hdc, &r, bb.h);
        // wiggling skirt: the zig-zag swaps phase a few times per second
        const int phase = static_cast<int>(m_clock * 8.f) % 2;
        POINT pts[10];
        int n = 0;
        pts[n++] = { cx - R, cy };
        const float w = (2.f * R + 1.f) / 6.f;
        for (int k = 0; k <= 6; ++k)
            pts[n++] = { cx - R + static_cast<int>(std::lround(w * k)), ((k + phase) % 2 == 0) ? cy + R : cy + R - 3 };
        pts[n++] = { cx + R + 1, cy };
        Polygon(hdc, pts, n);
        SelectObject(hdc, GetStockObject(WHITE_BRUSH));
    }

    if (frightened) {
        Brush face(flashWhite ? RGB(255, 0, 0) : RGB(255, 184, 174));
        SelectObject(hdc, face.h);
        Ellipse(hdc, cx - 3, cy - 3, cx - 1, cy - 1);
        Ellipse(hdc, cx + 2, cy - 3, cx + 4, cy - 1);
        for (int i = 0; i < 4; ++i)
            Rectangle(hdc, cx - 5 + i * 3, cy + 2 + (i % 2), cx - 3 + i * 3, cy + 4 + (i % 2));
    } else {
        // eyes look in the direction of travel
        const int ox = DX(g.e.dir) * 2, oy = DY(g.e.dir) * 2;
        Brush pupil(RGB(33, 33, 255));
        for (int side = -1; side <= 1; side += 2) {
            const int ex = cx + side * 3, ey = cy - 2;
            SelectObject(hdc, GetStockObject(WHITE_BRUSH));
            Ellipse(hdc, ex - 2, ey - 3, ex + 3, ey + 3);
            SelectObject(hdc, pupil.h);
            Ellipse(hdc, ex + ox - 1, ey + oy - 1, ex + ox + 1, ey + oy + 1);
        }
    }
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
}

void Game::DrawFruit(HDC hdc, int cx, int cy, int kind) const {
    static const COLORREF colors[8] = {
        RGB(255, 0, 0), RGB(255, 60, 120), RGB(255, 140, 0), RGB(255, 40, 40),
        RGB(120, 220, 40), RGB(255, 255, 0), RGB(0, 220, 220), RGB(200, 200, 255) };
    Brush b(colors[kind % 8]);
    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, b.h);
    Ellipse(hdc, cx - 5, cy - 3, cx + 6, cy + 8);
    Brush leaf(RGB(0, 200, 0));
    SelectObject(hdc, leaf.h);
    Rectangle(hdc, cx - 1, cy - 7, cx + 2, cy - 2);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
}

void Game::DrawFooter(HDC hdc) const {
    // remaining lives (the one in play is not shown)
    for (int i = 0; i < m_lives - 1 && i < 6; ++i)
        DrawPac(hdc, 1.5f + i * 2.f, 0.f, Dir::Left, 0.45f, 7);
    // current level's fruit and level number
    DrawTextAt(hdc, L"LV " + std::to_wstring(m_level), SCREEN_WIDTH - 40, 8, RGB(255, 255, 255), 16, TA_RIGHT);
    DrawFruit(hdc, SCREEN_WIDTH - 24, 16, std::min(m_level - 1, 7));
}

void Game::DrawTitle(HDC hdc) const {
    const int cx = SCREEN_WIDTH / 2;
    DrawTextAt(hdc, L"PACMAN", cx, 3 * CELL_SIZE, RGB(255, 255, 0), 56, TA_CENTER);

    static const wchar_t* names[4] = { L"BLINKY - SHADOW", L"PINKY  - SPEEDY", L"INKY   - BASHFUL", L"CLYDE  - POKEY" };
    static const COLORREF cols[4] = { RGB(255, 0, 0), RGB(255, 184, 255), RGB(0, 255, 255), RGB(255, 184, 82) };
    for (int i = 0; i < 4; ++i) {
        Ghost gh;
        gh.id = i;
        gh.state = GhostState::Normal;
        gh.e = { 6.5f, 8.f + i * 2.f - 0.5f, Dir::Right };
        DrawGhost(hdc, gh);
        DrawTextAt(hdc, names[i], 8 * CELL_SIZE, (8 + i * 2) * CELL_SIZE - 6, cols[i], 16, TA_LEFT);
    }

    // Pacman and the ghosts chase each other across the screen, then the roles swap.
    const float ph = std::fmod(m_clock, 14.f);
    const bool chase = ph < 7.f;
    const float t = (chase ? ph : ph - 7.f) / 7.f;
    const float px = chase ? 31.f - t * 36.f : -5.f + t * 36.f;
    const float py = 17.f;
    for (int i = 0; i < 4; ++i) {
        Ghost gh;
        gh.id = i;
        gh.state = chase ? GhostState::Normal : GhostState::Frightened;
        gh.e = { chase ? px + 2.5f + i * 2.f : px + 3.f + i * 2.f, py, chase ? Dir::Left : Dir::Right };
        DrawGhost(hdc, gh);
    }
    DrawPac(hdc, px, py, chase ? Dir::Left : Dir::Right, 0.05f + 0.6f * std::fabs(std::sin(m_clock * 14.f)), chase ? 7 : 11);

    if (static_cast<int>(m_clock / 0.5f) % 2 == 0)
        DrawTextAt(hdc, L"PRESS ENTER TO START", cx, 20 * CELL_SIZE, RGB(255, 255, 255), 18, TA_CENTER);
    const COLORREF grey = RGB(170, 170, 170);
    DrawTextAt(hdc, L"ARROWS / WASD  MOVE", cx, 23 * CELL_SIZE, grey, 14, TA_CENTER);
    DrawTextAt(hdc, L"P PAUSE   M MUTE   ESC QUIT", cx, 24 * CELL_SIZE + 6, grey, 14, TA_CENTER);
    DrawTextAt(hdc, L"EAT ALL PELLETS - AVOID THE GHOSTS", cx, 26 * CELL_SIZE + 4, RGB(255, 184, 174), 12, TA_CENTER);
}

void Game::Draw(HDC hdc) {
    RECT all = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
    HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    FillRect(hdc, &all, black);
    DrawHud(hdc);
    if (m_state == GameState::Title) {
        SetViewportOrgEx(hdc, 0, HUD_TOP, nullptr);
        DrawTitle(hdc);
        SetViewportOrgEx(hdc, 0, 0, nullptr);
        return;
    }

    // footer
    SetViewportOrgEx(hdc, 0, HUD_TOP + CELL_SIZE * MAP_HEIGHT + 4, nullptr);
    DrawFooter(hdc);

    // maze area
    SetViewportOrgEx(hdc, 0, HUD_TOP, nullptr);
    const bool flash = m_state == GameState::LevelComplete && static_cast<int>(m_stateTimer / 0.25f) % 2 == 0;
    const bool powerVisible = m_state != GameState::Playing || static_cast<int>(m_clock / 0.2f) % 2 == 0;
    DrawMap(hdc, m_map, flash, powerVisible);

    if (m_fruitTimer > 0.f)
        DrawFruit(hdc, Px(FRUIT_X) , Px(FRUIT_Y), std::min(m_level - 1, 7));

    const bool showGhosts = m_state == GameState::Ready || m_state == GameState::Playing ||
                            (m_state == GameState::Dying && m_stateTimer > 1.4f);
    if (showGhosts) {
        for (const auto& g : m_ghosts) {
            if (m_popupTimer > 0.f && g.state == GhostState::Eaten &&
                std::fabs(g.e.x - m_popupX) < 0.01f && std::fabs(g.e.y - m_popupY) < 0.01f)
                continue;  // replaced by the score popup
            DrawGhost(hdc, g);
        }
    }

    // Pacman
    if (m_state == GameState::Dying) {
        const float t = 1.f - m_stateTimer / 1.6f;  // 0..1
        const float mouth = 0.25f + (PI - 0.25f) * t;
        DrawPac(hdc, m_pac.x, m_pac.y, Dir::Up, mouth, 7);
    } else {
        const bool moving = m_pac.dir != Dir::None;
        const float mouth = moving ? 0.05f + 0.6f * std::fabs(std::sin(m_pacAnim * 14.f)) : 0.45f;
        const bool hidden = (m_popupTimer > 0.f);
        if (!hidden) DrawPac(hdc, m_pac.x, m_pac.y, m_pac.dir == Dir::None ? m_want : m_pac.dir, mouth, 7);
    }

    if (m_popupTimer > 0.f)
        DrawTextAt(hdc, std::to_wstring(m_popupPts), Px(m_popupX), Px(m_popupY) - 7, RGB(0, 255, 255), 14, TA_CENTER);

    const int textY = 17 * CELL_SIZE + 1;
    if (m_state == GameState::Ready)
        DrawTextAt(hdc, L"READY!", SCREEN_WIDTH / 2, textY, RGB(255, 255, 0), 16, TA_CENTER);
    else if (m_state == GameState::GameOver) {
        DrawTextAt(hdc, L"GAME  OVER", SCREEN_WIDTH / 2, textY, RGB(255, 0, 0), 16, TA_CENTER);
        DrawTextAt(hdc, L"PRESS ENTER", SCREEN_WIDTH / 2, textY + 22, RGB(255, 255, 255), 14, TA_CENTER);
    }
    if (m_paused)
        DrawTextAt(hdc, L"PAUSED", SCREEN_WIDTH / 2, textY, RGB(255, 255, 255), 16, TA_CENTER);

    SetViewportOrgEx(hdc, 0, 0, nullptr);
}
