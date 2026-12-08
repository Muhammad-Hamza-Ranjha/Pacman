#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
LRESULT CALLBACK WindowProcess(HWND hWnd, UINT umasg, WPARAM wParam, LPARAM lparam);
class Window {
public:
    Window();
    Window(const Window&) = delete;
    Window& operator = (const Window&) = delete;
    ~Window();
    bool ProcessMessages();
    void Redraw();
private:
    HINSTANCE m_hInstance;
    HWND m_hWnd;

};
