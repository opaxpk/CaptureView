#include "Renderer.h"
#include <d2d1helper.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cstdint>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace {
HRESULT CompileShader(const char* source, const char* entry, const char* target,
                      ID3DBlob** bytecode) {
    ComPtr<ID3DBlob> errors;
    return D3DCompile(source, strlen(source), nullptr, nullptr, nullptr, entry, target,
                      D3DCOMPILE_ENABLE_STRICTNESS, 0, bytecode, errors.GetAddressOf());
}
}

HRESULT Renderer::Initialize(HWND hwnd) {
    RECT client{};
    if (!GetClientRect(hwnd, &client)) return HRESULT_FROM_WIN32(GetLastError());
    const UINT width = static_cast<UINT>((std::max)(1L, client.right - client.left));
    const UINT height = static_cast<UINT>((std::max)(1L, client.bottom - client.top));

    DXGI_SWAP_CHAIN_DESC swapDesc{};
    swapDesc.BufferDesc.Width = width;
    swapDesc.BufferDesc.Height = height;
    swapDesc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    swapDesc.SampleDesc.Count = 1;
    swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapDesc.BufferCount = 2;
    swapDesc.OutputWindow = hwnd;
    swapDesc.Windowed = TRUE;
    swapDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    const D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL selectedLevel{};
    const D3D_DRIVER_TYPE driverTypes[] = {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP};
    HRESULT hr = E_FAIL;
    for (D3D_DRIVER_TYPE driverType : driverTypes) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, driverType, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            featureLevels, ARRAYSIZE(featureLevels), D3D11_SDK_VERSION,
            &swapDesc, swapChain_.GetAddressOf(), device_.GetAddressOf(),
            &selectedLevel, context_.GetAddressOf());
        if (hr == E_INVALIDARG) {
            hr = D3D11CreateDeviceAndSwapChain(
                nullptr, driverType, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                featureLevels + 1, ARRAYSIZE(featureLevels) - 1, D3D11_SDK_VERSION,
                &swapDesc, swapChain_.GetAddressOf(), device_.GetAddressOf(),
                &selectedLevel, context_.GetAddressOf());
        }
        if (SUCCEEDED(hr)) break;
        swapChain_.Reset();
        device_.Reset();
        context_.Reset();
    }

    if (FAILED(hr)) {
        swapDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        swapDesc.BufferCount = 1;
        for (D3D_DRIVER_TYPE driverType : driverTypes) {
            hr = D3D11CreateDeviceAndSwapChain(
                nullptr, driverType, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                featureLevels + 1, ARRAYSIZE(featureLevels) - 1, D3D11_SDK_VERSION,
                &swapDesc, swapChain_.GetAddressOf(), device_.GetAddressOf(),
                &selectedLevel, context_.GetAddressOf());
            if (SUCCEEDED(hr)) break;
            swapChain_.Reset();
            device_.Reset();
            context_.Reset();
        }
    }
    if (FAILED(hr)) {
        gpuError_ = hr;
        return hr;
    }

    static constexpr char shader[] =
        "struct V { float4 p : SV_POSITION; float2 uv : TEXCOORD0; };"
        "V VS(uint id : SV_VertexID) {"
        "float2 p[3] = { float2(-1,-1), float2(-1,3), float2(3,-1) };"
        "float2 t[3] = { float2(0,1), float2(0,-1), float2(2,1) };"
        "V o; o.p=float4(p[id],0,1); o.uv=t[id]; return o; }"
        "Texture2D image : register(t0);"
        "SamplerState linearSampler : register(s0);"
        "float4 PS(V i) : SV_TARGET { return image.Sample(linearSampler,i.uv); }";
    ComPtr<ID3DBlob> vertexCode;
    ComPtr<ID3DBlob> pixelCode;
    hr = CompileShader(shader, "VS", "vs_4_0", vertexCode.GetAddressOf());
    if (SUCCEEDED(hr)) hr = CompileShader(shader, "PS", "ps_4_0", pixelCode.GetAddressOf());
    if (SUCCEEDED(hr)) {
        hr = device_->CreateVertexShader(vertexCode->GetBufferPointer(),
            vertexCode->GetBufferSize(), nullptr, vertexShader_.GetAddressOf());
    }
    if (SUCCEEDED(hr)) {
        hr = device_->CreatePixelShader(pixelCode->GetBufferPointer(),
            pixelCode->GetBufferSize(), nullptr, pixelShader_.GetAddressOf());
    }
    if (SUCCEEDED(hr)) {
        D3D11_SAMPLER_DESC samplerDesc{};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        hr = device_->CreateSamplerState(&samplerDesc, sampler_.GetAddressOf());
    }
    if (SUCCEEDED(hr)) {
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory), nullptr,
            reinterpret_cast<void**>(d2dFactory_.GetAddressOf()));
    }
    if (SUCCEEDED(hr)) {
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(writeFactory_.GetAddressOf()));
    }
    if (SUCCEEDED(hr)) {
        hr = writeFactory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 15.0f, L"en-us", textFormat_.GetAddressOf());
    }
    if (SUCCEEDED(hr)) hr = CreateBackBufferResources();
    if (FAILED(hr)) {
        gpuError_ = hr;
        swapChain_.Reset();
        device_.Reset();
        context_.Reset();
        return hr;
    }

    gpuEnabled_ = true;
    gpuError_ = S_OK;
    return S_OK;
}

HRESULT Renderer::CreateBackBufferResources() {
    d2dTarget_.Reset();
    textBrush_.Reset();
    panelBrush_.Reset();
    renderTarget_.Reset();
    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (SUCCEEDED(hr)) {
        hr = device_->CreateRenderTargetView(
            backBuffer.Get(), nullptr, renderTarget_.GetAddressOf());
    }
    ComPtr<IDXGISurface> surface;
    if (SUCCEEDED(hr)) {
        hr = backBuffer.As(&surface);
    }
    if (SUCCEEDED(hr)) {
        D2D1_RENDER_TARGET_PROPERTIES properties{};
        properties.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
        properties.pixelFormat = D2D1::PixelFormat(
            DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE);
        properties.dpiX = 96.0f;
        properties.dpiY = 96.0f;
        properties.usage = D2D1_RENDER_TARGET_USAGE_NONE;
        properties.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;
        hr = d2dFactory_->CreateDxgiSurfaceRenderTarget(
            surface.Get(), &properties, d2dTarget_.GetAddressOf());
    }
    if (SUCCEEDED(hr)) {
        hr = d2dTarget_->CreateSolidColorBrush(
            D2D1::ColorF(D2D1::ColorF::White), textBrush_.GetAddressOf());
    }
    if (SUCCEEDED(hr)) {
        hr = d2dTarget_->CreateSolidColorBrush(
            D2D1::ColorF(0.02f, 0.025f, 0.035f, 0.82f), panelBrush_.GetAddressOf());
    }
    return hr;
}

HRESULT Renderer::Resize(UINT width, UINT height) {
    if (!gpuEnabled_ || !swapChain_ || !width || !height) return S_OK;
    d2dTarget_.Reset();
    renderTarget_.Reset();
    HRESULT hr = swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (SUCCEEDED(hr)) hr = CreateBackBufferResources();
    if (FAILED(hr)) {
        gpuError_ = hr;
        gpuEnabled_ = false;
    }
    return hr;
}

HRESULT Renderer::CreateVideoTexture(UINT32 width, UINT32 height) {
    if (videoTexture_ && videoWidth_ == width && videoHeight_ == height) return S_OK;
    videoView_.Reset();
    videoTexture_.Reset();

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    HRESULT hr = device_->CreateTexture2D(
        &desc, nullptr, videoTexture_.GetAddressOf());
    if (SUCCEEDED(hr)) {
        hr = device_->CreateShaderResourceView(
            videoTexture_.Get(), nullptr, videoView_.GetAddressOf());
    }
    if (FAILED(hr)) {
        videoTexture_.Reset();
        return hr;
    }
    videoWidth_ = width;
    videoHeight_ = height;
    return S_OK;
}

HRESULT Renderer::PaintWithD3D(const CaptureFrame* frame,
                               const std::wstring& diagnostics) {
    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr)) return hr;

    D3D11_TEXTURE2D_DESC targetDesc{};
    backBuffer->GetDesc(&targetDesc);
    const float clearColor[] = {0.015f, 0.02f, 0.03f, 1.0f};
    context_->OMSetRenderTargets(1, renderTarget_.GetAddressOf(), nullptr);
    context_->ClearRenderTargetView(renderTarget_.Get(), clearColor);

    if (frame && frame->width && frame->height &&
        frame->pixels.size() >= static_cast<size_t>(frame->width) * frame->height * 4) {
        hr = CreateVideoTexture(frame->width, frame->height);
        if (FAILED(hr)) return hr;

        context_->UpdateSubresource(videoTexture_.Get(), 0, nullptr,
            frame->pixels.data(), frame->width * 4, 0);
        const double pixelAspect =
            frame->pixelAspectNumerator && frame->pixelAspectDenominator
                ? static_cast<double>(frame->pixelAspectNumerator) /
                      frame->pixelAspectDenominator
                : 1.0;
        const double displayWidth = frame->width * pixelAspect;
        const double displayHeight = frame->height;
        const double scale = (std::min)(
            static_cast<double>(targetDesc.Width) / displayWidth,
            static_cast<double>(targetDesc.Height) / displayHeight);
        const UINT viewportWidth = (std::max)(1u,
            static_cast<UINT>(displayWidth * scale));
        const UINT viewportHeight = (std::max)(1u,
            static_cast<UINT>(displayHeight * scale));
        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX = static_cast<float>((targetDesc.Width - viewportWidth) / 2);
        viewport.TopLeftY = static_cast<float>((targetDesc.Height - viewportHeight) / 2);
        viewport.Width = static_cast<float>(viewportWidth);
        viewport.Height = static_cast<float>(viewportHeight);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &viewport);
        context_->IASetInputLayout(nullptr);
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context_->VSSetShader(vertexShader_.Get(), nullptr, 0);
        context_->PSSetShader(pixelShader_.Get(), nullptr, 0);
        ID3D11ShaderResourceView* view = videoView_.Get();
        context_->PSSetShaderResources(0, 1, &view);
        ID3D11SamplerState* sampler = sampler_.Get();
        context_->PSSetSamplers(0, 1, &sampler);
        context_->Draw(3, 0);
        ID3D11ShaderResourceView* noView = nullptr;
        context_->PSSetShaderResources(0, 1, &noView);
    }

    context_->OMSetRenderTargets(0, nullptr, nullptr);
    context_->Flush();
    d2dTarget_->BeginDraw();
    if (!diagnostics.empty()) {
        const float panelWidth = (std::min)(560.0f,
            static_cast<float>(targetDesc.Width > 36 ? targetDesc.Width - 36 : 0));
        D2D1_RECT_F panel{14.0f, 12.0f, 14.0f + panelWidth, 126.0f};
        d2dTarget_->FillRoundedRectangle(D2D1::RoundedRect(panel, 6.0f, 6.0f),
                                         panelBrush_.Get());
        D2D1_RECT_F text{24.0f, 20.0f, panel.right - 10.0f, panel.bottom - 8.0f};
        d2dTarget_->DrawText(diagnostics.c_str(),
            static_cast<UINT32>(diagnostics.size()), textFormat_.Get(), text,
            textBrush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP,
            DWRITE_MEASURING_MODE_NATURAL);
    }
    hr = d2dTarget_->EndDraw();
    if (FAILED(hr)) return hr;
    return swapChain_->Present(1, 0);
}

void Renderer::PaintWithGdi(HWND hwnd, HDC hdc, const CaptureFrame* frame,
                            const std::wstring& diagnostics) {
    RECT client{};
    GetClientRect(hwnd, &client);
    if (!frame || frame->pixels.empty() || !frame->width || !frame->height ||
        client.right <= client.left || client.bottom <= client.top) {
        FillRect(hdc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    } else {
        const double pixelAspect =
            frame->pixelAspectNumerator && frame->pixelAspectDenominator
                ? static_cast<double>(frame->pixelAspectNumerator) /
                      frame->pixelAspectDenominator
                : 1.0;
        const double displayWidth = frame->width * pixelAspect;
        const double displayHeight = frame->height;
        const double scale = (std::min)(
            static_cast<double>(client.right - client.left) / displayWidth,
            static_cast<double>(client.bottom - client.top) / displayHeight);
        const int drawW = (std::max)(1, static_cast<int>(displayWidth * scale));
        const int drawH = (std::max)(1, static_cast<int>(displayHeight * scale));
        const int x = client.left + ((client.right - client.left) - drawW) / 2;
        const int y = client.top + ((client.bottom - client.top) - drawH) / 2;

        RECT top{client.left, client.top, client.right, y};
        RECT bottom{client.left, y + drawH, client.right, client.bottom};
        RECT left{client.left, y, x, y + drawH};
        RECT right{x + drawW, y, client.right, y + drawH};
        HBRUSH blackBrush = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        FillRect(hdc, &top, blackBrush);
        FillRect(hdc, &bottom, blackBrush);
        FillRect(hdc, &left, blackBrush);
        FillRect(hdc, &right, blackBrush);

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = static_cast<LONG>(frame->width);
        info.bmiHeader.biHeight = -static_cast<LONG>(frame->height);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(hdc, HALFTONE);
        SetBrushOrgEx(hdc, 0, 0, nullptr);
        StretchDIBits(hdc, x, y, drawW, drawH, 0, 0, frame->width, frame->height,
                      frame->pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    }

    if (!diagnostics.empty() && client.right - client.left > 24 &&
        client.bottom - client.top > 20) {
        RECT textRect{client.left + 12, client.top + 10, client.right - 12, client.bottom - 10};
        DrawTextW(hdc, diagnostics.c_str(), -1, &textRect,
                  DT_LEFT | DT_TOP | DT_NOPREFIX | DT_CALCRECT | DT_WORDBREAK);
        InflateRect(&textRect, 8, 6);
        textRect.right = (std::min)(textRect.right, client.right - 4);
        textRect.bottom = (std::min)(textRect.bottom, client.bottom - 4);
        FillRect(hdc, &textRect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        InflateRect(&textRect, -8, -6);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextW(hdc, diagnostics.c_str(), -1, &textRect,
                  DT_LEFT | DT_TOP | DT_NOPREFIX | DT_WORDBREAK);
    }
}

void Renderer::Paint(HWND hwnd, HDC hdc, const CaptureFrame* frame,
                     const std::wstring& diagnostics) {
    if (gpuEnabled_) {
        gpuError_ = PaintWithD3D(frame, diagnostics);
        if (SUCCEEDED(gpuError_)) return;
        gpuEnabled_ = false;
    }
    PaintWithGdi(hwnd, hdc, frame, diagnostics);
}
