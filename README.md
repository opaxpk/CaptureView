# CaptureView

**A lightweight Windows HDMI capture viewer.** CaptureView is designed to show a USB UVC capture device with as little overhead and configuration as practical.

> Early development / MVP scaffold. Capture enumeration and preview are the first milestone; audio routing, GPU presentation, reconnect handling, and latency measurements are planned and are not yet implemented.

## Goals

- Native Windows desktop application (C++20).
- Enumerate Media Foundation video capture devices.
- Preview a selected capture device in a simple window.
- Support windowed and fullscreen viewing.
- Keep the capture pipeline separate from the UI.
- Add audio monitoring and GPU presentation in later milestones.

## Current status

| Feature | Status |
|---|---|
| Media Foundation device enumeration | Implemented |
| Basic video preview | Implemented (Direct3D 11; GDI fallback) |
| Fullscreen toggle (F11, Esc, double-click) | Implemented |
| Device selection | Menu lists enumerated Media Foundation devices |
| Native mode selection | Lists advertised modes and verifies the selected native media type |
| Capture diagnostics | Shows device, received resolution, measured FPS, native/output formats, and available color metadata |
| Diagnostics export | TXT report includes advertised native modes; unavailable metrics are marked N/D |
| Capture preferences | Persists selected device and video mode in the user's AppData |
| GPU-accelerated presentation | Implemented (Direct3D 11, WARP/GDI fallback, vsync) |
| Audio monitoring | Planned |
| Automatic reconnect | Planned |
| Dropped-frame diagnostics | N/D; not measured yet |

The renderer uploads validated RGB32 frames to a Direct3D 11 texture and presents with vertical synchronization. If D3D11 initialization or rendering fails, CaptureView reports the fallback and uses the GDI renderer.

## Requirements

- Windows 10 or Windows 11, x64
- Visual Studio 2022 with **Desktop development with C++**
- CMake 3.24+
- A UVC-compatible USB capture card

## Build

Open a Developer PowerShell for VS 2022 in the repository:

```powershell
cmake --preset windows-x64
cmake --build --preset release
```

The executable will be in:

```text
build/Release/CaptureView.exe
```

For a Debug build, use:

```powershell
cmake --build --preset debug
```

Alternatively, open the folder in Visual Studio and let it configure the CMake project.

## Use

1. Connect the HDMI capture device to the PC.
2. Connect the source device to HDMI IN on the capture card.
3. Launch `CaptureView.exe`.
4. Choose the capture device and an advertised video mode from the **Dispositivo** and **Formato / modo** menus. The automatic mode is the highest-resolution advertised mode up to 1920x1080 at 60 FPS; selected modes are checked with Media Foundation before capture.
5. The overlay reports the received resolution, measured frame rate, native-to-output format, and color metadata supplied by the device. Use **Ficheiro → Exportar diagnóstico** to save the available mode list and measured values.
6. Press **F11** or double-click the preview to toggle fullscreen; press **Esc** to leave fullscreen.

Some consoles and apps use HDCP-protected output. CaptureView cannot bypass HDCP; disable protected playback where permitted or use an unprotected source.

## Roadmap

### 0.1 — Capture bring-up
- [x] Media Foundation device discovery
- [x] First-device preview
- [x] Basic window and fullscreen
- [x] Device picker
- [x] Capture status, FPS, format, and color-metadata diagnostics

### 0.2 — Low-latency video
- [x] Direct3D 11 texture presentation
- [x] Selectable advertised capture format and frame rate
- [x] Measured FPS overlay
- [ ] Dropped-frame counters (not measured)
- [ ] Buffering controls

### 0.3 — Audio and reliability
- [ ] Capture audio stream when exposed by the device
- [ ] Audio monitoring with mute/volume
- [ ] Device removal detection and reconnect
- [x] Persist selected video device and mode
- [ ] Persist audio, performance, and appearance settings

## Project layout

```text
src/
  CaptureDevice.h/.cpp   Media Foundation capture reader
  DeviceManager.h/.cpp   Video device enumeration
  Renderer.h/.cpp        Window preview presentation
  main.cpp               Win32 application, menus, settings, diagnostics, and message loop
```

## Contributing

Issues and pull requests are welcome. Please include Windows version, capture card model, input resolution/frame rate, and relevant logs when reporting a problem.

## License

MIT. See [LICENSE](LICENSE).
