#pragma once
#include <windows.h>
#include <vector>

class Renderer {
public:
    void Paint(HWND hwnd, HDC hdc, const std::vector<BYTE>& pixels, UINT32 width, UINT32 height);
};
