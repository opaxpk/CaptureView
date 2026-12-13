#include "DeviceManager.h"
#include <propvarutil.h>
#include <utility>

CaptureDeviceInfo::CaptureDeviceInfo(CaptureDeviceInfo&& other) noexcept
    : activation(std::exchange(other.activation, nullptr)),
      name(std::move(other.name)),
      symbolicLink(std::move(other.symbolicLink)) {}

CaptureDeviceInfo& CaptureDeviceInfo::operator=(CaptureDeviceInfo&& other) noexcept {
    if (this != &other) {
        if (activation) activation->Release();
        activation = std::exchange(other.activation, nullptr);
        name = std::move(other.name);
        symbolicLink = std::move(other.symbolicLink);
    }
    return *this;
}

CaptureDeviceInfo::~CaptureDeviceInfo() {
    if (activation) activation->Release();
}

HRESULT EnumerateCaptureDevices(std::vector<CaptureDeviceInfo>& devices) {
    IMFAttributes* attributes = nullptr;
    IMFActivate** activations = nullptr;
    UINT32 count = 0;

    HRESULT hr = MFCreateAttributes(&attributes, 1);
    if (SUCCEEDED(hr)) hr = attributes->SetGUID(
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);

    if (SUCCEEDED(hr)) hr = MFEnumDeviceSources(attributes, &activations, &count);

    if (SUCCEEDED(hr)) {
        for (UINT32 i = 0; i < count; ++i) {
            WCHAR* friendlyName = nullptr;
            UINT32 length = 0;
            std::wstring name = L"Video capture device";

            if (SUCCEEDED(activations[i]->GetAllocatedString(
                    MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &friendlyName, &length))) {
                name.assign(friendlyName, length);
                CoTaskMemFree(friendlyName);
            }

            CaptureDeviceInfo item;
            item.activation = activations[i];
            item.activation->AddRef();
            item.name = std::move(name);
            WCHAR* symbolicLink = nullptr;
            UINT32 symbolicLinkLength = 0;
            if (SUCCEEDED(activations[i]->GetAllocatedString(
                    MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                    &symbolicLink, &symbolicLinkLength))) {
                item.symbolicLink.assign(symbolicLink, symbolicLinkLength);
                CoTaskMemFree(symbolicLink);
            }
            devices.push_back(std::move(item));
            activations[i]->Release();
        }
    }

    if (activations) CoTaskMemFree(activations);
    if (attributes) attributes->Release();
    return hr;
}
