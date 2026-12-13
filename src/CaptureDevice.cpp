#include "CaptureDevice.h"
#include <mfapi.h>
#include <mferror.h>
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <utility>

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

std::wstring DescribeColorMetadata(IMFMediaType* type) {
    UINT32 matrix = 0, range = 0, primaries = 0, transfer = 0;
    std::wostringstream result;
    if (SUCCEEDED(type->GetUINT32(MF_MT_YUV_MATRIX, &matrix))) {
        switch (matrix) {
        case 1: result << L"Matrix BT.709"; break;
        case 2: result << L"Matrix BT.601"; break;
        case 3: result << L"Matrix SMPTE 240M"; break;
        case 4: result << L"Matrix BT.2020-10"; break;
        case 5: result << L"Matrix BT.2020-12"; break;
        default: result << L"Matrix code " << matrix; break;
        }
    } else {
        result << L"Matrix N/D";
    }
    if (SUCCEEDED(type->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &range))) {
        switch (range) {
        case 1: result << L" | Range Full (0-255)"; break;
        case 2: result << L" | Range Limited (16-235)"; break;
        case 3: result << L" | Range 48-208"; break;
        case 4: result << L" | Range 64-127"; break;
        default: result << L" | Range code " << range; break;
        }
    } else {
        result << L" | Range N/D";
    }
    if (SUCCEEDED(type->GetUINT32(MF_MT_VIDEO_PRIMARIES, &primaries))) {
        result << L" | Primaries " << primaries;
    } else {
        result << L" | Primaries N/D";
    }
    if (SUCCEEDED(type->GetUINT32(MF_MT_TRANSFER_FUNCTION, &transfer))) {
        result << L" | Transfer " << transfer;
    } else {
        result << L" | Transfer N/D";
    }
    return result.str();
}
}

CaptureDevice::~CaptureDevice() { Close(); }

HRESULT CaptureDevice::CreateReaderStream(IStream** stream) {
    if (!stream) return E_POINTER;
    *stream = nullptr;
    if (!reader_) return MF_E_NOT_INITIALIZED;
    return CoMarshalInterThreadInterfaceInStream(
        IID_IMFSourceReader, reader_, stream);
}

HRESULT CaptureDevice::Open(IMFActivate* activation, const CaptureMode* requestedMode) {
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

    GUID bestSubtype{};
    UINT32 bestWidth = 0, bestHeight = 0, bestRateNumerator = 0, bestRateDenominator = 0;
    std::vector<CaptureMode> availableModes;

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
            width > 0 && height > 0 && rateNumerator > 0 && rateDenominator > 0;

        if (valid) {
            availableModes.push_back({
                width, height, rateNumerator, rateDenominator, subtype,
                FormatName(subtype), index});
        }
        if (nativeType) nativeType->Release();
    }

    std::wstring selectedColorDescription = L"Matrix N/D | Range N/D | Primaries N/D | Transfer N/D";
    std::vector<CaptureMode> candidates;
    for (const auto& mode : availableModes) {
        const bool matchesRequested = requestedMode &&
            mode.width == requestedMode->width &&
            mode.height == requestedMode->height &&
            mode.frameRateNumerator == requestedMode->frameRateNumerator &&
            mode.frameRateDenominator == requestedMode->frameRateDenominator &&
            IsEqualGUID(mode.subtype, requestedMode->subtype);
        const bool eligible = requestedMode
            ? matchesRequested
            : mode.width <= 1920 && mode.height <= 1080 &&
                  static_cast<UINT64>(mode.frameRateNumerator) <=
                      static_cast<UINT64>(60) * mode.frameRateDenominator;
        if (eligible) candidates.push_back(mode);
    }

    std::stable_sort(candidates.begin(), candidates.end(),
        [](const CaptureMode& left, const CaptureMode& right) {
            const UINT64 leftPixels = static_cast<UINT64>(left.width) * left.height;
            const UINT64 rightPixels = static_cast<UINT64>(right.width) * right.height;
            if (leftPixels != rightPixels) return leftPixels > rightPixels;
            const UINT64 leftRate =
                static_cast<UINT64>(left.frameRateNumerator) * right.frameRateDenominator;
            const UINT64 rightRate =
                static_cast<UINT64>(right.frameRateNumerator) * left.frameRateDenominator;
            if (leftRate != rightRate) return leftRate > rightRate;
            return FormatQuality(left.subtype) < FormatQuality(right.subtype);
        });

    IMFMediaType* negotiatedNativeType = nullptr;
    HRESULT lastModeError = MF_E_INVALIDMEDIATYPE;
    for (const auto& mode : candidates) {
        IMFMediaType* candidateType = nullptr;
        hr = reader_->GetNativeMediaType(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM, mode.nativeTypeIndex, &candidateType);
        if (SUCCEEDED(hr)) {
            hr = reader_->SetCurrentMediaType(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, candidateType);
        }
        if (candidateType) candidateType->Release();
        if (FAILED(hr)) {
            lastModeError = hr;
            continue;
        }

        hr = reader_->GetCurrentMediaType(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM, &negotiatedNativeType);
        if (SUCCEEDED(hr)) {
            GUID actualSubtype{};
            UINT32 actualWidth = 0, actualHeight = 0;
            UINT32 actualRateNumerator = 0, actualRateDenominator = 0;
            hr = negotiatedNativeType->GetGUID(MF_MT_SUBTYPE, &actualSubtype);
            if (SUCCEEDED(hr)) {
                hr = MFGetAttributeSize(
                    negotiatedNativeType, MF_MT_FRAME_SIZE, &actualWidth, &actualHeight);
            }
            if (SUCCEEDED(hr)) {
                hr = MFGetAttributeRatio(negotiatedNativeType, MF_MT_FRAME_RATE,
                                         &actualRateNumerator, &actualRateDenominator);
            }
            if (SUCCEEDED(hr) &&
                (!IsEqualGUID(actualSubtype, mode.subtype) ||
                 actualWidth != mode.width || actualHeight != mode.height ||
                 static_cast<UINT64>(actualRateNumerator) * mode.frameRateDenominator !=
                     static_cast<UINT64>(mode.frameRateNumerator) * actualRateDenominator)) {
                hr = MF_E_INVALIDMEDIATYPE;
            }
        }
        if (SUCCEEDED(hr)) {
            selectedColorDescription = DescribeColorMetadata(negotiatedNativeType);
            bestSubtype = mode.subtype;
            bestWidth = mode.width;
            bestHeight = mode.height;
            bestRateNumerator = mode.frameRateNumerator;
            bestRateDenominator = mode.frameRateDenominator;
            lastModeError = S_OK;
            break;
        }
        if (negotiatedNativeType) {
            negotiatedNativeType->Release();
            negotiatedNativeType = nullptr;
        }
        lastModeError = hr;
    }
    if (FAILED(lastModeError)) {
        Close();
        return lastModeError;
    }
    if (negotiatedNativeType) negotiatedNativeType->Release();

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
        GUID actualSubtype{};
        hr = actualType->GetGUID(MF_MT_SUBTYPE, &actualSubtype);
        if (SUCCEEDED(hr) && !IsEqualGUID(actualSubtype, MFVideoFormat_RGB32)) {
            hr = MF_E_INVALIDMEDIATYPE;
        }
    }
    if (SUCCEEDED(hr)) {
        hr = MFGetAttributeSize(actualType, MF_MT_FRAME_SIZE, &width_, &height_);
    }
    if (SUCCEEDED(hr)) {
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

        UINT32 actualRateNumerator = 0, actualRateDenominator = 0;
        if (SUCCEEDED(hr)) {
            hr = MFGetAttributeRatio(actualType, MF_MT_FRAME_RATE,
                                     &actualRateNumerator, &actualRateDenominator);
        }
        if (SUCCEEDED(hr) && actualRateDenominator > 0 &&
            (static_cast<UINT64>(actualRateNumerator) * bestRateDenominator !=
             static_cast<UINT64>(bestRateNumerator) * actualRateDenominator)) {
            hr = MF_E_INVALIDMEDIATYPE;
        }

        UINT32 rawStride = 0;
        if (SUCCEEDED(hr)) {
            const HRESULT strideResult =
                actualType->GetUINT32(MF_MT_DEFAULT_STRIDE, &rawStride);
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

    availableModes_ = std::move(availableModes);
    selectedFormat_ = FormatName(bestSubtype);
    colorDescription_ = std::move(selectedColorDescription);
    selectedSubtype_ = bestSubtype;
    frameRateNumerator_ = bestRateNumerator;
    frameRateDenominator_ = bestRateDenominator;
    fpsWindowStart_ = std::chrono::steady_clock::now();
    fpsWindowFrames_ = 0;
    framesPerSecond_.store(0.0, std::memory_order_relaxed);
    return S_OK;
}

HRESULT CaptureDevice::ReadFrame(IMFSourceReader* reader, bool& frameUpdated) {
    frameUpdated = false;
    if (!reader) return MF_E_NOT_INITIALIZED;

    DWORD stream = 0, flags = 0;
    LONGLONG timestamp = 0;
    IMFSample* sample = nullptr;
    HRESULT hr = reader->ReadSample(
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
    colorDescription_.clear();
    selectedSubtype_ = GUID{};
    availableModes_.clear();
    frameRateNumerator_ = 0;
    frameRateDenominator_ = 1;
    framesPerSecond_.store(0.0, std::memory_order_relaxed);
    if (reader_) { reader_->Release(); reader_ = nullptr; }
    if (source_) { source_->Shutdown(); source_->Release(); source_ = nullptr; }
}
