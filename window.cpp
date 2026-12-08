#include "window.h"
#include <algorithm>
#include "Game.hpp"
#include "Audio.hpp"
#include "Global.hpp"
LRESULT CALLBACK WindowProcess(HWND hWnd, UINT umsg, WPARAM wParam, LPARAM lparam) {
    switch (umsg)
    {
    case WM_CLOSE:
        DestroyWindow(hWnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        // Double-buffer to avoid flicker.
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, SCREEN_WIDTH, SCREEN_HEIGHT);
        HGDIOBJ old = SelectObject(mem, bmp);
        GetGame().Draw(mem);

        // Scale the game to fit the window, keeping the aspect ratio (black bars at the sides).
        RECT rc;
        GetClientRect(hWnd, &rc);
        const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
        const float scale = std::min(static_cast<float>(cw) / SCREEN_WIDTH, static_cast<float>(ch) / SCREEN_HEIGHT);
        const int dw = static_cast<int>(SCREEN_WIDTH * scale), dh = static_cast<int>(SCREEN_HEIGHT * scale);
        const int dx = (cw - dw) / 2, dy = (ch - dh) / 2;
        FillRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        if (dw > 0 && dh > 0) {
            SetStretchBltMode(hdc, COLORONCOLOR);  // crisp, no blur
            StretchBlt(hdc, dx, dy, dw, dh, mem, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SRCCOPY);
        }
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = reinterpret_cast<MINMAXINFO*>(lparam);
        mm->ptMinTrackSize.x = 300;
        mm->ptMinTrackSize.y = 380;
        return 0;
    }
    case WM_KEYDOWN:
        GetGame().OnKey(wParam);
        if (GetGame().WantsQuit()) PostMessageW(hWnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_DESTROY:
        GetGame().SaveHighScore();
        Audio::Shutdown();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, umsg, wParam, lparam);
}
Window::Window() : m_hInstance(GetModuleHandle(nullptr)) {
    const  wchar_t* CLASS_NAME = L"Pacman window";
    WNDCLASSW wndClass = {};
    wndClass.lpszClassName = CLASS_NAME;
    wndClass.hInstance = m_hInstance;
    wndClass.hIcon = LoadIconW(NULL, reinterpret_cast<LPCWSTR>(IDI_WINLOGO));
    wndClass.hCursor = LoadCursorW(NULL, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wndClass.lpfnWndProc = WindowProcess;

    RegisterClassW(&wndClass);
    SetProcessDPIAware();  // sharp rendering on high-DPI displays
    // Pick the largest window that fits the screen (up to 2x).
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const float fit = static_cast<float>(work.bottom - work.top - 90) / SCREEN_HEIGHT;
    const float scale = std::max(1.f, std::min(2.f, fit));
    int width = static_cast<int>(SCREEN_WIDTH * scale);
    int height = static_cast<int>(SCREEN_HEIGHT * scale);

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rect;
    rect.left = 0;
    rect.top = 0;
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    AdjustWindowRect(&rect, style, false);
    m_hWnd = CreateWindowExW(
        0,
        CLASS_NAME,
        L"Pacman",
        style,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rect.right - rect.left,
        rect.bottom - rect.top,
        NULL,
        NULL,
        m_hInstance,
        NULL
    );
    ShowWindow(m_hWnd, SW_SHOW);


}
Window::~Window() {
    const wchar_t* CLASS_NAME = L"Pacman window";
    UnregisterClassW(CLASS_NAME, m_hInstance);
}
void Window::Redraw() {
    InvalidateRect(m_hWnd, nullptr, FALSE);
    UpdateWindow(m_hWnd);
}
bool Window::ProcessMessages() {
    MSG msg = {};
    while (PeekMessageW(&msg, nullptr, 0u, 0u, PM_REMOVE))
    {
        if (msg.message == WM_QUIT)
        {
            return false;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    Sleep(1);
    return true;
}