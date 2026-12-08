#include "window.h"
#include "Game.hpp"

int main() {
    Window window;
    LARGE_INTEGER freq, last, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);

    while (window.ProcessMessages()) {
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
        last = now;
        if (dt > 0.05f) dt = 0.05f;  // avoid huge jumps (window drag, breakpoints)

        GetGame().Update(dt);
        window.Redraw();
    }
    return 0;
}
