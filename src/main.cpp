#include "CaptureDevice.h"
#include "Renderer.h"
#include <windows.h>
#include <windowsx.h>
#include <mfapi.h>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace {
constexpr wchar_t kClassName[] = L"CaptureViewWindow";
CaptureDevice g_capture;
Renderer g_renderer;
std::atomic_bool g_running{true};
bool g_fullscreen = false;
WINDOWPLACEMENT g_previousPlacement{sizeof(WINDOWPLACEMENT)};

void ToggleFullscreen(HWND hwnd) {
    const DWORD style = static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_STYLE));
    if (!g_fullscreen) {
        MONITORINFO mi{sizeof(mi)};
        if (GetWindowPlacement(hwnd, &g_previousPlacement) &&
            GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            SetWindowLongPtr(hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_fullscreen = true;
        }
    } else {
        SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd, &g_previousPlacement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = false;
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_KEYDOWN:
        if (wParam == VK_F11) { ToggleFullscreen(hwnd); return 0; }
        if (wParam == VK_ESCAPE && g_fullscreen) { ToggleFullscreen(hwnd); return 0; }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        UINT32 w = 0, h = 0;
        auto frame = g_capture.CopyLatestFrame(w, h);
        g_renderer.Paint(hwnd, hdc, frame, w, h);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_DESTROY:
        g_running = false;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HRESULT mf = MFStartup(MF_VERSION);
    if (FAILED(com) || FAILED(mf)) {
        MessageBox(nullptr, L"Could not initialize Windows Media Foundation.", L"CaptureView", MB_ICONERROR);
        if (SUCCEEDED(com)) CoUninitialize();
        return 1;
    }

    std::vector<CaptureDeviceInfo> devices;
    HRESULT hr = EnumerateCaptureDevices(devices);
    if (FAILED(hr) || devices.empty()) {
        MessageBox(nullptr, L"No video capture device was found. Connect a UVC capture card and restart CaptureView.",
                   L"CaptureView", MB_ICONWARNING);
        MFShutdown(); CoUninitialize(); return 1;
    }

    hr = g_capture.Open(devices.front().activation);
    if (FAILED(hr)) {
        MessageBox(nullptr, L"Could not open the first video capture device.", L"CaptureView", MB_ICONERROR);
        MFShutdown(); CoUninitialize(); return 1;
    }

    WNDCLASSEX wc{sizeof(wc)};
    wc.hInstance = instance;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassEx(&wc);

    HWND hwnd = CreateWindowEx(0, kClassName, L"CaptureView",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700,
        nullptr, nullptr, instance, nullptr);
    if (!hwnd) {
        g_capture.Close(); MFShutdown(); CoUninitialize(); return 1;
    }
    ShowWindow(hwnd, show);

    std::thread captureThread([&] {
        while (g_running && g_capture.IsOpen()) {
            if (FAILED(g_capture.ReadFrame())) Sleep(2);
            if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        }
    });

    MSG message{};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    g_running = false;
    if (captureThread.joinable()) captureThread.join();
    g_capture.Close();
    MFShutdown();
    CoUninitialize();
    return 0;
}
