#pragma once
#include "DeviceManager.h"
#include <mfreadwrite.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct CaptureFrame {
    std::vector<BYTE> pixels;
    UINT32 width = 0;
    UINT32 height = 0;
    UINT32 pixelAspectNumerator = 1;
    UINT32 pixelAspectDenominator = 1;
};

class CaptureDevice {
public:
    CaptureDevice() = default;
    ~CaptureDevice();
    HRESULT Open(IMFActivate* activation);
    HRESULT ReadFrame(bool& frameUpdated);
    void Close();
    std::shared_ptr<const CaptureFrame> GetLatestFrame() const;
    std::wstring GetSelectedFormat() const { return selectedFormat_; }
    double GetFramesPerSecond() const noexcept {
        return framesPerSecond_.load(std::memory_order_relaxed);
    }
    bool IsOpen() const noexcept { return reader_ != nullptr; }

private:
    void UpdateFrameRate();

    IMFMediaSource* source_ = nullptr;
    IMFSourceReader* reader_ = nullptr;
    mutable std::mutex frameMutex_;
    std::shared_ptr<const CaptureFrame> latestFrame_;
    std::wstring selectedFormat_;
    UINT32 width_ = 0;
    UINT32 height_ = 0;
    LONG stride_ = 0;
    UINT32 pixelAspectNumerator_ = 1;
    UINT32 pixelAspectDenominator_ = 1;
    std::atomic<double> framesPerSecond_{0.0};
    std::chrono::steady_clock::time_point fpsWindowStart_{};
    UINT64 fpsWindowFrames_ = 0;
};
