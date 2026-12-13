#include "CaptureDevice.h"
#include <mfapi.h>
#include <mferror.h>
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace {
int FormatQuality(const GUID& subtype) {
    if (IsEqualGUID(subtype, MFVideoFormat_RGB32) ||
        IsEqualGUID(subtype, MFVideoFormat_ARGB32) ||
        IsEqualGUID(subtype, MFVideoFormat_RGB24)) return 0;
    if (IsEqualGUID(subtype, MFVideoFormat_YUY2) ||
        IsEqualGUID(subtype, MFVideoFormat_UYVY) ||
        IsEqualGUID(subtype, MFVideoFormat_YVYU)) return 1;
    if (IsEqualGUID(subtype, MFVideoFormat_NV12) ||
        IsEqualGUID(subtype, MFVideoFormat_I420) ||
        IsEqualGUID(subtype, MFVideoFormat_IYUV) ||
        IsEqualGUID(subtype, MFVideoFormat_YV12)) return 2;
    if (IsEqualGUID(subtype, MFVideoFormat_MJPG)) return 3;
    if (IsEqualGUID(subtype, MFVideoFormat_H264)) return 4;
    return 5;
}

std::wstring FormatName(const GUID& subtype) {
    if (IsEqualGUID(subtype, MFVideoFormat_RGB32)) return L"RGB32";
    if (IsEqualGUID(subtype, MFVideoFormat_ARGB32)) return L"ARGB32";
    if (IsEqualGUID(subtype, MFVideoFormat_RGB24)) return L"RGB24";
    if (IsEqualGUID(subtype, MFVideoFormat_YUY2)) return L"YUY2";
    if (IsEqualGUID(subtype, MFVideoFormat_UYVY)) return L"UYVY";
    if (IsEqualGUID(subtype, MFVideoFormat_YVYU)) return L"YVYU";
    if (IsEqualGUID(subtype, MFVideoFormat_NV12)) return L"NV12";
    if (IsEqualGUID(subtype, MFVideoFormat_I420)) return L"I420";
    if (IsEqualGUID(subtype, MFVideoFormat_IYUV)) return L"IYUV";
    if (IsEqualGUID(subtype, MFVideoFormat_YV12)) return L"YV12";
    if (IsEqualGUID(subtype, MFVideoFormat_MJPG)) return L"MJPG";
    if (IsEqualGUID(subtype, MFVideoFormat_H264)) return L"H264";

    std::wstring fourcc;
    for (unsigned int shift = 0; shift < 32; shift += 8) {
        const wchar_t value = static_cast<wchar_t>((subtype.Data1 >> shift) & 0xff);
        if (value < 0x20 || value > 0x7e) {
            std::wostringstream result;
            result << L"Subtype 0x" << std::uppercase << std::hex
                   << std::setw(8) << std::setfill(L'0') << subtype.Data1;
            return result.str();
        }
        fourcc.push_back(value);
    }
    return fourcc;
}
}

CaptureDevice::~CaptureDevice() { Close(); }

HRESULT CaptureDevice::Open(IMFActivate* activation) {
    Close();
    if (!activation) return E_INVALIDARG;

    HRESULT hr = activation->ActivateObject(IID_PPV_ARGS(&source_));
    IMFAttributes* attributes = nullptr;
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attributes, 2);
    if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, FALSE);
    if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromMediaSource(source_, attributes, &reader_);
    if (attributes) attributes->Release();
    if (FAILED(hr)) {
        Close();
        return hr;
    }

    IMFMediaType* bestType = nullptr;
    GUID bestSubtype{};
    UINT32 bestWidth = 0, bestHeight = 0, bestRateNumerator = 0, bestRateDenominator = 0;
    UINT64 bestPixels = 0;
    int bestQuality = 0;

    for (DWORD index = 0;; ++index) {
        IMFMediaType* nativeType = nullptr;
        hr = reader_->GetNativeMediaType(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM, index, &nativeType);
        if (hr == MF_E_NO_MORE_TYPES) {
            hr = S_OK;
            break;
        }
        if (FAILED(hr)) {
            if (nativeType) nativeType->Release();
            if (bestType) bestType->Release();
            Close();
            return hr;
        }

        GUID majorType{};
        GUID subtype{};
        UINT32 width = 0, height = 0, rateNumerator = 0, rateDenominator = 0;
        const bool valid =
            SUCCEEDED(nativeType->GetGUID(MF_MT_MAJOR_TYPE, &majorType)) &&
            IsEqualGUID(majorType, MFMediaType_Video) &&
            SUCCEEDED(nativeType->GetGUID(MF_MT_SUBTYPE, &subtype)) &&
            SUCCEEDED(MFGetAttributeSize(nativeType, MF_MT_FRAME_SIZE, &width, &height)) &&
            SUCCEEDED(MFGetAttributeRatio(nativeType, MF_MT_FRAME_RATE,
                                          &rateNumerator, &rateDenominator)) &&
            width > 0 && height > 0 && rateNumerator > 0 && rateDenominator > 0 &&
            width <= 1920 && height <= 1080 &&
            static_cast<UINT64>(rateNumerator) <=
                static_cast<UINT64>(60) * rateDenominator;

        if (valid) {
            const UINT64 pixels = static_cast<UINT64>(width) * height;
            const int quality = FormatQuality(subtype);
            const UINT64 comparedRate =
                static_cast<UINT64>(rateNumerator) * bestRateDenominator;
            const UINT64 currentBestRate =
                static_cast<UINT64>(bestRateNumerator) * rateDenominator;
            const bool better = !bestType || pixels > bestPixels ||
                (pixels == bestPixels && (comparedRate > currentBestRate ||
                 (comparedRate == currentBestRate && quality < bestQuality)));

            if (better) {
                if (bestType) bestType->Release();
                bestType = nativeType;
                nativeType = nullptr;
                bestSubtype = subtype;
                bestWidth = width;
                bestHeight = height;
                bestRateNumerator = rateNumerator;
                bestRateDenominator = rateDenominator;
                bestPixels = pixels;
                bestQuality = quality;
            }
        }
        if (nativeType) nativeType->Release();
    }

    if (!bestType) {
        Close();
        return MF_E_INVALIDMEDIATYPE;
    }

    hr = reader_->SetCurrentMediaType(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, bestType);
    bestType->Release();
    if (FAILED(hr)) {
        Close();
        return hr;
    }

    IMFMediaType* outputType = nullptr;
    hr = MFCreateMediaType(&outputType);
    if (SUCCEEDED(hr)) hr = outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (SUCCEEDED(hr)) hr = MFSetAttributeSize(
        outputType, MF_MT_FRAME_SIZE, bestWidth, bestHeight);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(
        outputType, MF_MT_FRAME_RATE, bestRateNumerator, bestRateDenominator);

    UINT32 aspectNumerator = 1, aspectDenominator = 1;
    if (SUCCEEDED(hr)) {
        IMFMediaType* selectedNativeType = nullptr;
        hr = reader_->GetCurrentMediaType(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM, &selectedNativeType);
        if (SUCCEEDED(hr)) {
            UINT32 nativeAspectNumerator = 0, nativeAspectDenominator = 0;
            if (SUCCEEDED(MFGetAttributeRatio(
                    selectedNativeType, MF_MT_PIXEL_ASPECT_RATIO,
                    &nativeAspectNumerator, &nativeAspectDenominator)) &&
                nativeAspectNumerator > 0 && nativeAspectDenominator > 0) {
                aspectNumerator = nativeAspectNumerator;
                aspectDenominator = nativeAspectDenominator;
            }
            UINT32 interlaceMode = 0;
            if (SUCCEEDED(selectedNativeType->GetUINT32(MF_MT_INTERLACE_MODE,
                                                        &interlaceMode))) {
                hr = outputType->SetUINT32(MF_MT_INTERLACE_MODE, interlaceMode);
            }
            selectedNativeType->Release();
        }
    }
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(
        outputType, MF_MT_PIXEL_ASPECT_RATIO, aspectNumerator, aspectDenominator);
    if (SUCCEEDED(hr)) hr = reader_->SetCurrentMediaType(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outputType);
    if (outputType) outputType->Release();
    if (FAILED(hr)) {
        Close();
        return hr;
    }

    IMFMediaType* actualType = nullptr;
    hr = reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &actualType);
    if (SUCCEEDED(hr)) {
        hr = MFGetAttributeSize(actualType, MF_MT_FRAME_SIZE, &width_, &height_);
        UINT32 actualAspectNumerator = 1, actualAspectDenominator = 1;
        if (SUCCEEDED(hr) && SUCCEEDED(MFGetAttributeRatio(
                actualType, MF_MT_PIXEL_ASPECT_RATIO,
                &actualAspectNumerator, &actualAspectDenominator)) &&
            actualAspectNumerator > 0 && actualAspectDenominator > 0) {
            pixelAspectNumerator_ = actualAspectNumerator;
            pixelAspectDenominator_ = actualAspectDenominator;
        }
        if (SUCCEEDED(hr) && (width_ != bestWidth || height_ != bestHeight)) {
            hr = MF_E_INVALIDMEDIATYPE;
        }

        UINT32 rawStride = 0;
        if (SUCCEEDED(hr)) {
            const HRESULT strideResult =
                MFGetAttributeUINT32(actualType, MF_MT_DEFAULT_STRIDE, &rawStride);
            if (SUCCEEDED(strideResult)) {
                stride_ = static_cast<LONG>(rawStride);
            } else if (strideResult == MF_E_ATTRIBUTENOTFOUND) {
                stride_ = static_cast<LONG>(width_ * 4);
            } else {
                hr = strideResult;
            }
        }
    }
    if (actualType) actualType->Release();
    if (FAILED(hr)) {
        Close();
        return hr;
    }

    selectedFormat_ = FormatName(bestSubtype);
    fpsWindowStart_ = std::chrono::steady_clock::now();
    fpsWindowFrames_ = 0;
    framesPerSecond_.store(0.0, std::memory_order_relaxed);
    return S_OK;
}

HRESULT CaptureDevice::ReadFrame(bool& frameUpdated) {
    frameUpdated = false;
    if (!reader_) return MF_E_NOT_INITIALIZED;

    DWORD stream = 0, flags = 0;
    LONGLONG timestamp = 0;
    IMFSample* sample = nullptr;
    HRESULT hr = reader_->ReadSample(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &timestamp, &sample);
    if (FAILED(hr) || !sample) {
        if (sample) sample->Release();
        return hr;
    }

    IMFMediaBuffer* buffer = nullptr;
    hr = sample->ConvertToContiguousBuffer(&buffer);
    if (FAILED(hr)) {
        sample->Release();
        return hr;
    }

    BYTE* data = nullptr;
    DWORD maxLength = 0, currentLength = 0;
    hr = buffer->Lock(&data, &maxLength, &currentLength);
    if (FAILED(hr)) {
        buffer->Release();
        sample->Release();
        return hr;
    }

    const UINT64 rowBytes = static_cast<UINT64>(width_) * 4;
    const UINT64 absoluteStride = stride_ < 0
        ? static_cast<UINT64>(-static_cast<INT64>(stride_))
        : static_cast<UINT64>(stride_);
    const UINT64 requiredLength = absoluteStride * height_;
    if (!data || absoluteStride < rowBytes || currentLength > maxLength ||
        requiredLength > currentLength) {
        hr = MF_E_BUFFERTOOSMALL;
    } else {
        auto frame = std::make_shared<CaptureFrame>();
        frame->width = width_;
        frame->height = height_;
        frame->pixelAspectNumerator = pixelAspectNumerator_;
        frame->pixelAspectDenominator = pixelAspectDenominator_;
        frame->pixels.resize(static_cast<size_t>(rowBytes * height_));

        for (UINT32 row = 0; row < height_; ++row) {
            const UINT32 sourceRow = stride_ < 0 ? height_ - 1 - row : row;
            std::memcpy(frame->pixels.data() + static_cast<size_t>(row) * rowBytes,
                        data + static_cast<size_t>(sourceRow) * absoluteStride,
                        static_cast<size_t>(rowBytes));
        }

        {
            std::lock_guard lock(frameMutex_);
            latestFrame_ = std::move(frame);
        }
        frameUpdated = true;
    }

    const HRESULT unlockResult = buffer->Unlock();
    buffer->Release();
    sample->Release();
    if (FAILED(hr)) return hr;
    if (FAILED(unlockResult)) return unlockResult;
    if (frameUpdated) UpdateFrameRate();
    return S_OK;
}

void CaptureDevice::UpdateFrameRate() {
    ++fpsWindowFrames_;
    const auto now = std::chrono::steady_clock::now();
    const std::chrono::duration<double> elapsed = now - fpsWindowStart_;
    if (elapsed.count() >= 1.0) {
        framesPerSecond_.store(
            static_cast<double>(fpsWindowFrames_) / elapsed.count(),
            std::memory_order_relaxed);
        fpsWindowFrames_ = 0;
        fpsWindowStart_ = now;
    }
}

std::shared_ptr<const CaptureFrame> CaptureDevice::GetLatestFrame() const {
    std::lock_guard lock(frameMutex_);
    return latestFrame_;
}

void CaptureDevice::Close() {
    {
        std::lock_guard lock(frameMutex_);
        latestFrame_.reset();
    }
    width_ = height_ = 0;
    stride_ = 0;
    pixelAspectNumerator_ = pixelAspectDenominator_ = 1;
    selectedFormat_.clear();
    framesPerSecond_.store(0.0, std::memory_order_relaxed);
    if (reader_) { reader_->Release(); reader_ = nullptr; }
    if (source_) { source_->Shutdown(); source_->Release(); source_ = nullptr; }
}
