#include "CaptureDevice.h"
#include "Renderer.h"
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <mfapi.h>
#include <algorithm>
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
constexpr UINT kCaptureErrorMessage = WM_APP + 2;
constexpr UINT kExportDiagnosticsCommand = 30000;
constexpr UINT kDeviceCommandBase = 40000;
constexpr UINT kModeCommandBase = 50000;
CaptureDevice g_capture;
Renderer g_renderer;
std::atomic_bool g_running{true};
std::atomic_bool g_frameMessagePending{false};
std::wstring g_deviceName;
std::vector<CaptureDeviceInfo> g_devices;
std::vector<CaptureMode> g_menuModes;
std::thread g_captureThread;
size_t g_selectedDevice = 0;
std::wstring g_settingsPath;
std::wstring g_savedDeviceLink;
UINT32 g_savedWidth = 0;
UINT32 g_savedHeight = 0;
UINT32 g_savedRateNumerator = 0;
UINT32 g_savedRateDenominator = 0;
std::wstring g_savedFormat;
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

bool InitializeSettingsPath() {
    wchar_t appData[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", appData, ARRAYSIZE(appData));
    if (!length || length >= ARRAYSIZE(appData)) return false;
    g_settingsPath.assign(appData, length);
    g_settingsPath += L"\\CaptureView";
    if (!CreateDirectoryW(g_settingsPath.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
    }
    g_settingsPath += L"\\settings.ini";
    return true;
}

void LoadSettings() {
    if (!InitializeSettingsPath()) return;
    wchar_t value[512]{};
    GetPrivateProfileStringW(L"Capture", L"DeviceLink", L"", value,
                             ARRAYSIZE(value), g_settingsPath.c_str());
    g_savedDeviceLink = value;
    GetPrivateProfileStringW(L"Capture", L"Format", L"", value,
                             ARRAYSIZE(value), g_settingsPath.c_str());
    g_savedFormat = value;
    g_savedWidth = GetPrivateProfileIntW(L"Capture", L"Width", 0, g_settingsPath.c_str());
    g_savedHeight = GetPrivateProfileIntW(L"Capture", L"Height", 0, g_settingsPath.c_str());
    g_savedRateNumerator =
        GetPrivateProfileIntW(L"Capture", L"FrameRateNumerator", 0, g_settingsPath.c_str());
    g_savedRateDenominator =
        GetPrivateProfileIntW(L"Capture", L"FrameRateDenominator", 0, g_settingsPath.c_str());
}

bool SaveSettings() {
    if (g_settingsPath.empty() || g_selectedDevice >= g_devices.size()) return false;
    const auto writeValue = [](const wchar_t* key, const std::wstring& value) {
        return WritePrivateProfileStringW(L"Capture", key, value.c_str(),
                                          g_settingsPath.c_str()) != FALSE;
    };
    const bool success =
        writeValue(L"DeviceLink", g_devices[g_selectedDevice].symbolicLink) &&
        writeValue(L"Format", g_capture.GetSelectedFormat()) &&
        writeValue(L"Width", std::to_wstring(g_capture.GetCaptureWidth())) &&
        writeValue(L"Height", std::to_wstring(g_capture.GetCaptureHeight())) &&
        writeValue(L"FrameRateNumerator",
                   std::to_wstring(g_capture.GetFrameRateNumerator())) &&
        writeValue(L"FrameRateDenominator",
                   std::to_wstring(g_capture.GetFrameRateDenominator()));
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, g_settingsPath.c_str());
    return success;
}

bool SaveSettingsWithNotice(HWND hwnd) {
    if (SaveSettings()) return true;
    MessageBoxW(hwnd, L"Could not save CaptureView settings.",
                L"CaptureView", MB_ICONWARNING);
    return false;
}

bool SameMode(const CaptureMode& left, UINT32 width, UINT32 height,
              UINT32 rateNumerator, UINT32 rateDenominator, const GUID& subtype) {
    return left.width == width && left.height == height &&
        left.frameRateNumerator == rateNumerator &&
        left.frameRateDenominator == rateDenominator &&
        IsEqualGUID(left.subtype, subtype);
}

void RebuildCaptureMenu(HWND hwnd) {
    HMENU menu = CreateMenu();
    HMENU fileMenu = CreatePopupMenu();
    HMENU deviceMenu = CreatePopupMenu();
    HMENU modeMenu = CreatePopupMenu();
    if (!menu || !fileMenu || !deviceMenu || !modeMenu) {
        if (menu) DestroyMenu(menu);
        if (fileMenu) DestroyMenu(fileMenu);
        if (deviceMenu) DestroyMenu(deviceMenu);
        if (modeMenu) DestroyMenu(modeMenu);
        return;
    }

    AppendMenuW(fileMenu, MF_STRING, kExportDiagnosticsCommand, L"Exportar diagnóstico...");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fileMenu), L"Ficheiro");
    for (size_t index = 0; index < g_devices.size(); ++index) {
        AppendMenuW(deviceMenu, MF_STRING |
            (index == g_selectedDevice ? MF_CHECKED : MF_UNCHECKED),
            kDeviceCommandBase + static_cast<UINT>(index),
            g_devices[index].name.c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(deviceMenu), L"Dispositivo");

    g_menuModes = g_capture.GetAvailableModes();
    for (size_t index = 0; index < g_menuModes.size(); ++index) {
        const auto& mode = g_menuModes[index];
        std::wostringstream label;
        label << mode.format << L" | " << mode.width << L"x" << mode.height
              << L" | " << mode.frameRateNumerator << L"/"
              << mode.frameRateDenominator << L" FPS";
        const bool selected = SameMode(
            mode, g_capture.GetCaptureWidth(), g_capture.GetCaptureHeight(),
            g_capture.GetFrameRateNumerator(), g_capture.GetFrameRateDenominator(),
            g_capture.GetSelectedSubtype());
        AppendMenuW(modeMenu, MF_STRING |
            (selected ? MF_CHECKED : MF_UNCHECKED),
            kModeCommandBase + static_cast<UINT>(index), label.str().c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(modeMenu), L"Formato / modo");

    HMENU previousMenu = GetMenu(hwnd);
    if (!SetMenu(hwnd, menu)) {
        DestroyMenu(menu);
        MessageBoxW(hwnd, L"Could not update the capture selection menu.",
                    L"CaptureView", MB_ICONERROR);
        return;
    }
    DrawMenuBar(hwnd);
    if (previousMenu) DestroyMenu(previousMenu);
}

std::wstring BuildDiagnosticReport() {
    std::wostringstream report;
    const auto frame = g_capture.GetLatestFrame();
    report << L"CaptureView diagnostics\r\n"
           << L"Device: " << g_deviceName << L"\r\n"
           << L"Connection: " << (g_capture.IsOpen() ? L"open" : L"closed") << L"\r\n";
    if (frame) {
        report << L"Received resolution: " << frame->width << L"x" << frame->height << L"\r\n"
               << L"Measured FPS: " << std::fixed << std::setprecision(2)
               << g_capture.GetFramesPerSecond() << L"\r\n";
    } else {
        report << L"Received resolution: N/D\r\nMeasured FPS: N/D\r\n";
    }
    if (g_capture.GetFrameRateDenominator()) {
        report << L"Negotiated FPS: "
               << static_cast<double>(g_capture.GetFrameRateNumerator()) /
                      g_capture.GetFrameRateDenominator()
               << L" (" << g_capture.GetFrameRateNumerator() << L"/"
               << g_capture.GetFrameRateDenominator() << L")\r\n";
    } else {
        report << L"Negotiated FPS: N/D\r\n";
    }
    report << L"Native format: " << g_capture.GetSelectedFormat() << L"\r\n"
           << L"Output format: RGB32\r\n"
           << L"Color metadata: " << g_capture.GetColorDescription() << L"\r\n"
           << L"Dropped frames: N/D\r\n"
           << L"Average processing time: N/D\r\n"
           << L"Estimated latency: N/D\r\n"
           << L"\r\nAdvertised native modes:\r\n";
    for (const auto& mode : g_capture.GetAvailableModes()) {
        report << L"  " << mode.format << L" " << mode.width << L"x" << mode.height
               << L" @ " << mode.frameRateNumerator << L"/"
               << mode.frameRateDenominator << L" FPS\r\n";
    }
    return report.str();
}

void ExportDiagnosticReport(HWND hwnd) {
    wchar_t fileName[MAX_PATH] = L"CaptureView-diagnostics.txt";
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = hwnd;
    dialog.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = fileName;
    dialog.nMaxFile = ARRAYSIZE(fileName);
    dialog.lpstrDefExt = L"txt";
    dialog.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog)) {
        const DWORD error = CommDlgExtendedError();
        if (error) {
            MessageBoxW(hwnd, L"Could not open the diagnostics save dialog.",
                        L"CaptureView", MB_ICONERROR);
        }
        return;
    }

    const std::wstring report = BuildDiagnosticReport();
    const int byteCount = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, report.data(),
        static_cast<int>(report.size()), nullptr, 0, nullptr, nullptr);
    if (byteCount <= 0) {
        MessageBoxW(hwnd, L"Could not encode the diagnostic report as UTF-8.",
                    L"CaptureView", MB_ICONERROR);
        return;
    }
    std::vector<char> utf8(static_cast<size_t>(byteCount));
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, report.data(),
            static_cast<int>(report.size()), utf8.data(), byteCount, nullptr, nullptr)) {
        MessageBoxW(hwnd, L"Could not encode the diagnostic report as UTF-8.",
                    L"CaptureView", MB_ICONERROR);
        return;
    }

    HANDLE file = CreateFileW(fileName, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        MessageBoxW(hwnd, L"Could not create the diagnostic report file.",
                    L"CaptureView", MB_ICONERROR);
        return;
    }
    DWORD written = 0;
    const BOOL success = WriteFile(file, utf8.data(), byteCount, &written, nullptr);
    const DWORD writeError = success ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!success || written != static_cast<DWORD>(byteCount)) {
        const std::wstring message =
            L"Could not write the complete diagnostic report.\n" +
            DescribeHresult(HRESULT_FROM_WIN32(
                writeError == ERROR_SUCCESS ? ERROR_WRITE_FAULT : writeError));
        MessageBoxW(hwnd, message.c_str(), L"CaptureView", MB_ICONERROR);
        return;
    }
    MessageBoxW(hwnd, L"Diagnostic report exported successfully.",
                L"CaptureView", MB_ICONINFORMATION);
}

void StopCaptureThread() {
    g_running = false;
    if (g_captureThread.joinable()) g_captureThread.join();
}

bool StartCaptureThread(HWND hwnd) {
    IStream* readerStream = nullptr;
    HRESULT hr = g_capture.CreateReaderStream(&readerStream);
    if (FAILED(hr)) {
        const std::wstring message =
            L"Could not prepare the video reader for the capture thread.\n" +
            DescribeHresult(hr);
        MessageBoxW(hwnd, message.c_str(), L"CaptureView", MB_ICONERROR);
        return false;
    }

    g_running = true;
    g_frameMessagePending = false;
    g_captureThread = std::thread([hwnd, readerStream] {
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(comResult)) {
            readerStream->Release();
            PostMessageW(hwnd, kCaptureErrorMessage, 0,
                         static_cast<LPARAM>(static_cast<LONG>(comResult)));
            return;
        }

        IMFSourceReader* workerReader = nullptr;
        HRESULT threadResult = CoGetInterfaceAndReleaseStream(
            readerStream, IID_PPV_ARGS(&workerReader));
        if (FAILED(threadResult)) {
            CoUninitialize();
            PostMessageW(hwnd, kCaptureErrorMessage, 0,
                         static_cast<LPARAM>(static_cast<LONG>(threadResult)));
            return;
        }

        unsigned int consecutiveErrors = 0;
        while (g_running) {
            bool frameUpdated = false;
            const HRESULT readResult = g_capture.ReadFrame(workerReader, frameUpdated);
            if (FAILED(readResult)) {
                if (++consecutiveErrors >= 300) {
                    PostMessageW(hwnd, kCaptureErrorMessage, 0,
                                 static_cast<LPARAM>(static_cast<LONG>(readResult)));
                    break;
                }
                Sleep(10);
                continue;
            }
            if (frameUpdated) consecutiveErrors = 0;
            else Sleep(1);
            if (frameUpdated && g_running &&
                !g_frameMessagePending.exchange(true, std::memory_order_acq_rel)) {
                if (!PostMessageW(hwnd, kFrameAvailableMessage, 0, 0)) {
                    g_frameMessagePending.store(false, std::memory_order_release);
                }
            }
        }
        workerReader->Release();
        CoUninitialize();
    });
    return true;
}

void SelectDevice(HWND hwnd, size_t index) {
    if (index >= g_devices.size() || index == g_selectedDevice) return;
    StopCaptureThread();
    g_capture.Close();

    HRESULT hr = g_capture.Open(g_devices[index].activation);
    if (FAILED(hr)) {
        const std::wstring message =
            L"Could not open the selected video capture device.\n" + DescribeHresult(hr);
        MessageBoxW(hwnd, message.c_str(), L"CaptureView", MB_ICONERROR);
        hr = g_capture.Open(g_devices[g_selectedDevice].activation);
        if (FAILED(hr)) {
            MessageBoxW(hwnd,
                (L"The previous capture device could not be restored.\n" +
                    DescribeHresult(hr)).c_str(),
                L"CaptureView", MB_ICONERROR);
            RebuildCaptureMenu(hwnd);
            return;
        }
    } else {
        g_selectedDevice = index;
        g_deviceName = g_devices[index].name;
    }

    if (!StartCaptureThread(hwnd)) {
        g_capture.Close();
        RebuildCaptureMenu(hwnd);
        return;
    }
    SaveSettingsWithNotice(hwnd);
    RebuildCaptureMenu(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void SelectMode(HWND hwnd, size_t index) {
    if (index >= g_menuModes.size() || g_selectedDevice >= g_devices.size()) return;
    const CaptureMode selectedMode = g_menuModes[index];
    StopCaptureThread();
    g_capture.Close();

    HRESULT hr = g_capture.Open(g_devices[g_selectedDevice].activation, &selectedMode);
    if (FAILED(hr)) {
        const std::wstring message =
            L"The selected format could not be negotiated.\n" + DescribeHresult(hr);
        MessageBoxW(hwnd, message.c_str(), L"CaptureView", MB_ICONERROR);
        hr = g_capture.Open(g_devices[g_selectedDevice].activation);
        if (FAILED(hr)) {
            const std::wstring fallbackMessage =
                L"The default capture mode could not be restored.\n" + DescribeHresult(hr);
            MessageBoxW(hwnd, fallbackMessage.c_str(), L"CaptureView", MB_ICONERROR);
            RebuildCaptureMenu(hwnd);
            return;
        }
    }

    if (!StartCaptureThread(hwnd)) {
        g_capture.Close();
        RebuildCaptureMenu(hwnd);
        return;
    }
    SaveSettingsWithNotice(hwnd);
    RebuildCaptureMenu(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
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
            HMENU menu = GetMenu(hwnd);
            SetMenu(hwnd, nullptr);
            if (menu) DestroyMenu(menu);
            g_fullscreen = true;
        }
    } else {
        SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd, &g_previousPlacement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = false;
        RebuildCaptureMenu(hwnd);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_LBUTTONDBLCLK:
        ToggleFullscreen(hwnd);
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_F11) { ToggleFullscreen(hwnd); return 0; }
        if (wParam == VK_ESCAPE && g_fullscreen) { ToggleFullscreen(hwnd); return 0; }
        break;
    case WM_COMMAND: {
        const UINT command = LOWORD(wParam);
        if (command == kExportDiagnosticsCommand) {
            ExportDiagnosticReport(hwnd);
            return 0;
        }
        if (command >= kDeviceCommandBase &&
            command < kDeviceCommandBase + g_devices.size()) {
            SelectDevice(hwnd, command - kDeviceCommandBase);
            return 0;
        }
        if (command >= kModeCommandBase &&
            command < kModeCommandBase + g_menuModes.size()) {
            SelectMode(hwnd, command - kModeCommandBase);
            return 0;
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        const auto frame = g_capture.GetLatestFrame();
        std::wostringstream diagnostics;
        diagnostics << g_deviceName << L"\n";
        if (frame) {
            diagnostics << frame->width << L"x" << frame->height << L" | "
                        << std::fixed << std::setprecision(1)
                        << g_capture.GetFramesPerSecond() << L" FPS | "
                        << std::setprecision(2)
                        << static_cast<double>(g_capture.GetFrameRateNumerator()) /
                               g_capture.GetFrameRateDenominator()
                        << L" configured";
        } else {
            diagnostics << L"Waiting for video | ";
        }
        diagnostics << L"\n" << g_capture.GetSelectedFormat() << L" -> RGB32 | "
                    << g_capture.GetColorDescription()
                    << L"\n" << g_capture.GetAvailableModes().size()
                    << L" native modes advertised | "
                    << (g_renderer.IsGpuEnabled() ? L"D3D11" : L"GDI fallback");
        if (!g_renderer.IsGpuEnabled() && FAILED(g_renderer.GetGpuError())) {
            diagnostics << L" (" << DescribeHresult(g_renderer.GetGpuError()) << L")";
        }
        g_renderer.Paint(hwnd, hdc, frame.get(), diagnostics.str());
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        if (g_renderer.IsGpuEnabled()) {
            const HRESULT hr = g_renderer.Resize(LOWORD(lParam), HIWORD(lParam));
            if (FAILED(hr)) InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case kFrameAvailableMessage:
        g_frameMessagePending.store(false, std::memory_order_release);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case kCaptureErrorMessage: {
        g_running = false;
        const HRESULT hr = static_cast<HRESULT>(static_cast<LONG>(lParam));
        const std::wstring message =
            L"Video capture stopped.\n" + DescribeHresult(hr);
        MessageBoxW(hwnd, message.c_str(), L"CaptureView", MB_ICONERROR);
        DestroyWindow(hwnd);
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

    LoadSettings();
    HRESULT hr = EnumerateCaptureDevices(g_devices);
    if (FAILED(hr)) {
        const std::wstring message =
            L"Could not enumerate video capture devices.\n" + DescribeHresult(hr);
        MessageBoxW(nullptr, message.c_str(), L"CaptureView", MB_ICONERROR);
        return 1;
    }

    if (g_devices.empty()) {
        MessageBoxW(nullptr,
            L"No video capture device was found. Connect a UVC capture card and restart CaptureView.",
            L"CaptureView", MB_ICONWARNING);
        return 1;
    }

    HRESULT lastError = E_FAIL;
    bool opened = false;
    size_t savedDeviceIndex = g_devices.size();
    for (size_t index = 0; index < g_devices.size(); ++index) {
        if (!g_savedDeviceLink.empty() &&
            g_devices[index].symbolicLink == g_savedDeviceLink) {
            savedDeviceIndex = index;
            break;
        }
    }

    if (savedDeviceIndex < g_devices.size()) {
        hr = g_capture.Open(g_devices[savedDeviceIndex].activation);
        if (SUCCEEDED(hr)) {
            opened = true;
            g_selectedDevice = savedDeviceIndex;
        } else {
            lastError = hr;
        }
    }
    for (size_t index = 0; !opened && index < g_devices.size(); ++index) {
        if (index == savedDeviceIndex) continue;
        hr = g_capture.Open(g_devices[index].activation);
        if (SUCCEEDED(hr)) {
            opened = true;
            g_selectedDevice = index;
            g_deviceName = g_devices[index].name;
            break;
        }
        lastError = hr;
    }

    if (!opened) {
        g_capture.Close();
        const std::wstring message =
            L"Could not open any video capture device.\nLast error: " + DescribeHresult(lastError);
        MessageBoxW(nullptr, message.c_str(), L"CaptureView", MB_ICONERROR);
        return 1;
    }

    g_deviceName = g_devices[g_selectedDevice].name;
    if (g_selectedDevice == savedDeviceIndex && g_savedWidth && g_savedHeight &&
        g_savedRateNumerator && g_savedRateDenominator && !g_savedFormat.empty()) {
        const auto& modes = g_capture.GetAvailableModes();
        const auto savedMode = std::find_if(modes.begin(), modes.end(),
            [](const CaptureMode& mode) {
                return mode.width == g_savedWidth && mode.height == g_savedHeight &&
                    mode.frameRateNumerator == g_savedRateNumerator &&
                    mode.frameRateDenominator == g_savedRateDenominator &&
                    mode.format == g_savedFormat;
            });
        if (savedMode != modes.end()) {
            const CaptureMode requestedMode = *savedMode;
            hr = g_capture.Open(g_devices[g_selectedDevice].activation, &requestedMode);
            if (FAILED(hr)) {
                MessageBoxW(nullptr,
                    L"The saved video mode is no longer available. Using the best available mode.",
                    L"CaptureView", MB_ICONWARNING);
                hr = g_capture.Open(g_devices[g_selectedDevice].activation);
                if (FAILED(hr)) {
                    MessageBoxW(nullptr,
                        (L"Could not restore a usable capture mode.\n" +
                            DescribeHresult(hr)).c_str(),
                        L"CaptureView", MB_ICONERROR);
                    return 1;
                }
            }
        } else {
            MessageBoxW(nullptr,
                L"The saved video mode is not advertised by this device. Using the best available mode.",
                L"CaptureView", MB_ICONWARNING);
        }
    }

    WNDCLASSEX wc{sizeof(wc)};
    wc.hInstance = instance;
    wc.style = CS_DBLCLKS;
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
    hr = g_renderer.Initialize(hwnd);
    if (FAILED(hr)) {
        const std::wstring message =
            L"Direct3D 11 could not be initialized. Using the GDI fallback.\n" +
            DescribeHresult(hr);
        MessageBoxW(hwnd, message.c_str(), L"CaptureView", MB_ICONWARNING);
    }
    RebuildCaptureMenu(hwnd);
    if (!StartCaptureThread(hwnd)) {
        DestroyWindow(hwnd);
        g_capture.Close();
        return 1;
    }
    SaveSettingsWithNotice(hwnd);

    MSG message{};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    StopCaptureThread();
    g_capture.Close();
    return 0;
}
