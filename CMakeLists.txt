cmake_minimum_required(VERSION 3.24)
project(CaptureView VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_WIN32_EXECUTABLE TRUE)

add_executable(CaptureView WIN32
    src/main.cpp
    src/CaptureDevice.cpp
    src/CaptureDevice.h
    src/DeviceManager.cpp
    src/DeviceManager.h
    src/Renderer.cpp
    src/Renderer.h
    src/resource.h
)

target_compile_definitions(CaptureView PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(CaptureView PRIVATE
    mf mfplat mfreadwrite mfuuid ole32 oleaut32 shlwapi
    d3d11 dxgi d3dcompiler d2d1 dwrite
    comctl32 comdlg32
)
