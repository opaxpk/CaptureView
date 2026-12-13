#pragma once
#include "DeviceManager.h"
#include <mfreadwrite.h>
#include <atomic>
#include <mutex>
#include <vector>

class CaptureDevice {
public:
    CaptureDevice() = default;
    ~CaptureDevice();
    HRESULT Open(IMFActivate* activation);
    HRESULT ReadFrame();
    void Close();
    std::vector<BYTE> CopyLatestFrame(UINT32& width, UINT32& height);
    bool IsOpen() const noexcept { return reader_ != nullptr; }

private:
    IMFMediaSource* source_ = nullptr;
    IMFSourceReader* reader_ = nullptr;
    std::mutex frameMutex_;
    std::vector<BYTE> latestFrame_;
    UINT32 width_ = 0;
    UINT32 height_ = 0;
};
