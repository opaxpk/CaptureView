#include "Renderer.h"
#include <algorithm>

void Renderer::Paint(HWND hwnd, HDC hdc, const CaptureFrame* frame,
                     const std::wstring& diagnostics) {
    RECT client{};
    GetClientRect(hwnd, &client);

    if (!frame || frame->pixels.empty() || !frame->width || !frame->height ||
        client.right <= client.left || client.bottom <= client.top) {
        FillRect(hdc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    } else {
        const double pixelAspect =
            frame->pixelAspectNumerator && frame->pixelAspectDenominator
                ? static_cast<double>(frame->pixelAspectNumerator) /
                      frame->pixelAspectDenominator
                : 1.0;
        const double displayWidth = frame->width * pixelAspect;
        const double displayHeight = frame->height;
        const double scale = (std::min)(
            static_cast<double>(client.right - client.left) / displayWidth,
            static_cast<double>(client.bottom - client.top) / displayHeight);
        const int drawW = (std::max)(1, static_cast<int>(displayWidth * scale));
        const int drawH = (std::max)(1, static_cast<int>(displayHeight * scale));
        const int x = client.left + ((client.right - client.left) - drawW) / 2;
        const int y = client.top + ((client.bottom - client.top) - drawH) / 2;

        RECT top{client.left, client.top, client.right, y};
        RECT bottom{client.left, y + drawH, client.right, client.bottom};
        RECT left{client.left, y, x, y + drawH};
        RECT right{x + drawW, y, client.right, y + drawH};
        HBRUSH blackBrush = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        FillRect(hdc, &top, blackBrush);
        FillRect(hdc, &bottom, blackBrush);
        FillRect(hdc, &left, blackBrush);
        FillRect(hdc, &right, blackBrush);

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = static_cast<LONG>(frame->width);
        info.bmiHeader.biHeight = -static_cast<LONG>(frame->height);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        SetStretchBltMode(hdc, HALFTONE);
        SetBrushOrgEx(hdc, 0, 0, nullptr);
        StretchDIBits(hdc, x, y, drawW, drawH, 0, 0, frame->width, frame->height,
                      frame->pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    }

    if (!diagnostics.empty() && client.right - client.left > 24 &&
        client.bottom - client.top > 20) {
        RECT textRect{client.left + 12, client.top + 10, client.right - 12, client.bottom - 10};
        DrawTextW(hdc, diagnostics.c_str(), -1, &textRect,
                  DT_LEFT | DT_TOP | DT_NOPREFIX | DT_CALCRECT | DT_WORDBREAK);
        InflateRect(&textRect, 8, 6);
        textRect.right = (std::min)(textRect.right, client.right - 4);
        textRect.bottom = (std::min)(textRect.bottom, client.bottom - 4);
        FillRect(hdc, &textRect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        InflateRect(&textRect, -8, -6);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, diagnostics.c_str(), -1, &textRect,
                  DT_LEFT | DT_TOP | DT_NOPREFIX | DT_WORDBREAK);
    }
}
