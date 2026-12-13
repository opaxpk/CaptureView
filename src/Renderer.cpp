#include "Renderer.h"
#include <algorithm>

void Renderer::Paint(HWND hwnd, HDC hdc, const std::vector<BYTE>& pixels,
                     UINT32 width, UINT32 height) {
    RECT client{};
    GetClientRect(hwnd, &client);
    FillRect(hdc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    if (pixels.empty() || !width || !height) return;

    const float scale = (std::min)(
        static_cast<float>(client.right) / width,
        static_cast<float>(client.bottom) / height);
    const int drawW = static_cast<int>(width * scale);
    const int drawH = static_cast<int>(height * scale);
    const int x = (client.right - drawW) / 2;
    const int y = (client.bottom - drawH) / 2;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = static_cast<LONG>(width);
    info.bmiHeader.biHeight = -static_cast<LONG>(height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    SetStretchBltMode(hdc, COLORONCOLOR);
    StretchDIBits(hdc, x, y, drawW, drawH, 0, 0, width, height,
                  pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
}
