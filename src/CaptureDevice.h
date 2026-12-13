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

struct CaptureMode {
    UINT32 width = 0;
    UINT32 height = 0;
    UINT32 frameRateNumerator = 0;
    UINT32 frameRateDenominator = 1;
    GUID subtype{};
    std::wstring format;
    DWORD nativeTypeIndex = 0;
};

class CaptureDevice {
public:
    CaptureDevice() = default;
    ~CaptureDevice();
    HRESULT Open(IMFActivate* activation, const CaptureMode* requestedMode = nullptr);
    IMFSourceReader* GetReaderForCapture() const noexcept { return reader_; }
    HRESULT ReadFrame(IMFSourceReader* reader, bool& frameUpdated);
    void Close();
    std::shared_ptr<const CaptureFrame> GetLatestFrame() const;
    std::wstring GetSelectedFormat() const { return selectedFormat_; }
    std::wstring GetColorDescription() const { return colorDescription_; }
    GUID GetSelectedSubtype() const noexcept { return selectedSubtype_; }
    UINT32 GetCaptureWidth() const noexcept { return width_; }
    UINT32 GetCaptureHeight() const noexcept { return height_; }
    UINT32 GetFrameRateNumerator() const noexcept { return frameRateNumerator_; }
    UINT32 GetFrameRateDenominator() const noexcept { return frameRateDenominator_; }
    const std::vector<CaptureMode>& GetAvailableModes() const noexcept { return availableModes_; }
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
    std::vector<CaptureMode> availableModes_;
    std::wstring selectedFormat_;
    std::wstring colorDescription_;
    GUID selectedSubtype_{};
    UINT32 frameRateNumerator_ = 0;
    UINT32 frameRateDenominator_ = 1;
    UINT32 width_ = 0;
    UINT32 height_ = 0;
    LONG stride_ = 0;
    UINT32 pixelAspectNumerator_ = 1;
    UINT32 pixelAspectDenominator_ = 1;
    std::atomic<double> framesPerSecond_{0.0};
    std::chrono::steady_clock::time_point fpsWindowStart_{};
    UINT64 fpsWindowFrames_ = 0;
};
