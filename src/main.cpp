#include "CaptureDevice.h"
#include "Renderer.h"
#include <windows.h>
#include <windowsx.h>
#include <mfapi.h>
#include <atomic>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {
constexpr wchar_t kClassName[] = L"CaptureViewWindow";
constexpr UINT kFrameAvailableMessage = WM_APP + 1;
CaptureDevice g_capture;
Renderer g_renderer;
std::atomic_bool g_running{true};
std::atomic_bool g_frameMessagePending{false};
std::wstring g_deviceName;
bool g_fullscreen = false;
WINDOWPLACEMENT g_previousPlacement{sizeof(WINDOWPLACEMENT)};

struct Runtime {
    bool comInitialized = false;
    bool mediaFoundationStarted = false;

    ~Runtime() {
        if (mediaFoundationStarted) MFShutdown();
        if (comInitialized) CoUninitialize();
    }
};

std::wstring DescribeHresult(HRESULT hr) {
    wchar_t systemMessage[512]{};
    const DWORD messageLength = FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(hr), 0, systemMessage,
        ARRAYSIZE(systemMessage), nullptr);

    std::wstring description;
    if (messageLength) {
        description.assign(systemMessage, messageLength);
        while (!description.empty() &&
               (description.back() == L'\r' || description.back() == L'\n' ||
                description.back() == L' ')) {
            description.pop_back();
        }
    }

    std::wostringstream result;
    result << L"HRESULT 0x" << std::uppercase << std::hex << std::setw(8)
           << std::setfill(L'0') << static_cast<unsigned long>(hr);
    if (!description.empty()) result << L" (" << description << L")";
    return result.str();
}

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
        const auto frame = g_capture.GetLatestFrame();
        std::wostringstream diagnostics;
        diagnostics << g_deviceName << L"\n";
        if (frame) {
            diagnostics << frame->width << L"x" << frame->height << L" | "
                        << std::fixed << std::setprecision(1)
                        << g_capture.GetFramesPerSecond() << L" FPS | ";
        } else {
            diagnostics << L"Waiting for video | ";
        }
        diagnostics << g_capture.GetSelectedFormat() << L" -> RGB32";
        g_renderer.Paint(hwnd, hdc, frame.get(), diagnostics.str());
        EndPaint(hwnd, &ps);
        return 0;
    }
    case kFrameAvailableMessage:
        g_frameMessagePending.store(false, std::memory_order_release);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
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
    Runtime runtime;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) {
        const std::wstring message = L"Could not initialize COM.\n" + DescribeHresult(com);
        MessageBoxW(nullptr, message.c_str(), L"CaptureView", MB_ICONERROR);
        return 1;
    }
    runtime.comInitialized = true;

    HRESULT mf = MFStartup(MF_VERSION);
    if (FAILED(mf)) {
        const std::wstring message =
            L"Could not initialize Windows Media Foundation.\n" + DescribeHresult(mf);
        MessageBoxW(nullptr, message.c_str(), L"CaptureView", MB_ICONERROR);
        return 1;
    }
    runtime.mediaFoundationStarted = true;

    std::vector<CaptureDeviceInfo> devices;
    HRESULT hr = EnumerateCaptureDevices(devices);
    if (FAILED(hr)) {
        const std::wstring message =
            L"Could not enumerate video capture devices.\n" + DescribeHresult(hr);
        MessageBoxW(nullptr, message.c_str(), L"CaptureView", MB_ICONERROR);
        return 1;
    }

    if (devices.empty()) {
        MessageBoxW(nullptr,
            L"No video capture device was found. Connect a UVC capture card and restart CaptureView.",
            L"CaptureView", MB_ICONWARNING);
        return 1;
    }

    HRESULT lastError = E_FAIL;
    bool opened = false;
    for (const auto& device : devices) {
        hr = g_capture.Open(device.activation);
        if (SUCCEEDED(hr)) {
            opened = true;
            g_deviceName = device.name;
            break;
        }
        lastError = hr;
    }
    devices.clear();

    if (!opened) {
        g_capture.Close();
        const std::wstring message =
            L"Could not open any video capture device.\nLast error: " + DescribeHresult(lastError);
        MessageBoxW(nullptr, message.c_str(), L"CaptureView", MB_ICONERROR);
        return 1;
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
        g_capture.Close();
        MessageBoxW(nullptr, L"Could not create the CaptureView window.",
                    L"CaptureView", MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, show);

    std::thread captureThread([&] {
        while (g_running && g_capture.IsOpen()) {
            bool frameUpdated = false;
            const HRESULT readResult = g_capture.ReadFrame(frameUpdated);
            if (FAILED(readResult) || !frameUpdated) Sleep(1);
            if (frameUpdated && g_running &&
                !g_frameMessagePending.exchange(true, std::memory_order_acq_rel)) {
                if (!PostMessageW(hwnd, kFrameAvailableMessage, 0, 0)) {
                    g_frameMessagePending.store(false, std::memory_order_release);
                }
            }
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
    return 0;
}
