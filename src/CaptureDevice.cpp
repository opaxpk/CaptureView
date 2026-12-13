#include "CaptureDevice.h"
#include <mfapi.h>
#include <mferror.h>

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

    if (FAILED(hr)) { Close(); return hr; }

    IMFMediaType* type = nullptr;
    hr = MFCreateMediaType(&type);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (SUCCEEDED(hr)) hr = reader_->SetCurrentMediaType(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type);
    if (type) type->Release();

    if (FAILED(hr)) { Close(); return hr; }

    IMFMediaType* actual = nullptr;
    hr = reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &actual);
    if (SUCCEEDED(hr)) {
        UINT32 w = 0, h = 0;
        hr = MFGetAttributeSize(actual, MF_MT_FRAME_SIZE, &w, &h);
        if (SUCCEEDED(hr)) { width_ = w; height_ = h; }
    }
    if (actual) actual->Release();
    if (FAILED(hr)) Close();
    return hr;
}

HRESULT CaptureDevice::ReadFrame() {
    if (!reader_) return MF_E_NOT_INITIALIZED;

    DWORD stream = 0, flags = 0;
    LONGLONG timestamp = 0;
    IMFSample* sample = nullptr;
    HRESULT hr = reader_->ReadSample(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &timestamp, &sample);

    if (SUCCEEDED(hr) && sample) {
        IMFMediaBuffer* buffer = nullptr;
        hr = sample->ConvertToContiguousBuffer(&buffer);
        if (SUCCEEDED(hr)) {
            BYTE* data = nullptr;
            DWORD maxLength = 0, currentLength = 0;
            hr = buffer->Lock(&data, &maxLength, &currentLength);
            if (SUCCEEDED(hr)) {
                std::lock_guard lock(frameMutex_);
                latestFrame_.assign(data, data + currentLength);
                buffer->Unlock();
            }
            buffer->Release();
        }
        sample->Release();
    }
    return hr;
}

std::vector<BYTE> CaptureDevice::CopyLatestFrame(UINT32& width, UINT32& height) {
    std::lock_guard lock(frameMutex_);
    width = width_;
    height = height_;
    return latestFrame_;
}

void CaptureDevice::Close() {
    {
        std::lock_guard lock(frameMutex_);
        latestFrame_.clear();
    }
    width_ = height_ = 0;
    if (reader_) { reader_->Release(); reader_ = nullptr; }
    if (source_) { source_->Shutdown(); source_->Release(); source_ = nullptr; }
}
