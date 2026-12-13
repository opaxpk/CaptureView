#pragma once
#include "CaptureDevice.h"
#include <windows.h>
#include <string>

class Renderer {
public:
    void Paint(HWND hwnd, HDC hdc, const CaptureFrame* frame,
               const std::wstring& diagnostics);
};
