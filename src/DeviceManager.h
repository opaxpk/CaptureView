#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <string>
#include <vector>

struct CaptureDeviceInfo {
    IMFActivate* activation = nullptr;
    std::wstring name;
    std::wstring symbolicLink;
    CaptureDeviceInfo() = default;
    CaptureDeviceInfo(const CaptureDeviceInfo&) = delete;
    CaptureDeviceInfo& operator=(const CaptureDeviceInfo&) = delete;
    CaptureDeviceInfo(CaptureDeviceInfo&& other) noexcept;
    CaptureDeviceInfo& operator=(CaptureDeviceInfo&& other) noexcept;
    ~CaptureDeviceInfo();
};

HRESULT EnumerateCaptureDevices(std::vector<CaptureDeviceInfo>& devices);
