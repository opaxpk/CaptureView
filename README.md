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
| Basic video preview | Implemented (CPU bitmap presentation) |
| Fullscreen toggle (F11) | Implemented |
| Device selection | Tries detected cameras in order and selects the best advertised mode up to 1080p60 |
| Capture diagnostics | Shows device name, captured resolution, measured FPS, and native format |
| GPU-accelerated presentation | Planned |
| Audio monitoring | Planned |
| Automatic reconnect | Planned |
| Dropped-frame diagnostics | Planned |

The initial preview uses a straightforward Windows bitmap blit. It is intentionally a bring-up milestone, not yet the final low-latency renderer. The next performance milestone is a Direct3D 11 presentation path.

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

Alternatively, open the folder in Visual Studio and let it configure the CMake project.

## Use

1. Connect the HDMI capture device to the PC.
2. Connect the source device to HDMI IN on the capture card.
3. Launch `CaptureView.exe`.
4. CaptureView tries detected Media Foundation video devices in order, chooses an advertised mode up to 1920x1080 at 60 FPS, and displays the selected format and measured frame rate over the preview.
5. Press **F11** to toggle fullscreen; press **Esc** to leave fullscreen.

Some consoles and apps use HDCP-protected output. CaptureView cannot bypass HDCP; disable protected playback where permitted or use an unprotected source.

## Roadmap

### 0.1 — Capture bring-up
- [x] Media Foundation device discovery
- [x] First-device preview
- [x] Basic window and fullscreen
- [ ] Device picker
- [ ] Robust error/status UI

### 0.2 — Low-latency video
- [ ] Direct3D 11 texture presentation
- [ ] Configurable capture format and frame rate
- [x] Measured FPS overlay
- [ ] Dropped-frame counters
- [ ] Buffering controls

### 0.3 — Audio and reliability
- [ ] Capture audio stream when exposed by the device
- [ ] Audio monitoring with mute/volume
- [ ] Device removal detection and reconnect
- [ ] Settings persistence

## Project layout

```text
src/
  CaptureDevice.h/.cpp   Media Foundation capture reader
  DeviceManager.h/.cpp   Video device enumeration
  Renderer.h/.cpp        Window preview presentation
  main.cpp               Win32 application and message loop
```

## Contributing

Issues and pull requests are welcome. Please include Windows version, capture card model, input resolution/frame rate, and relevant logs when reporting a problem.

## License

MIT. See [LICENSE](LICENSE).
