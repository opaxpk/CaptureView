#pragma once
#include "CaptureDevice.h"
#include <d2d1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <string>

class Renderer {
public:
    HRESULT Initialize(HWND hwnd);
    HRESULT Resize(UINT width, UINT height);
    void Paint(HWND hwnd, HDC hdc, const CaptureFrame* frame,
               const std::wstring& diagnostics);
    bool IsGpuEnabled() const noexcept { return gpuEnabled_; }
    HRESULT GetGpuError() const noexcept { return gpuError_; }

private:
    HRESULT CreateBackBufferResources();
    HRESULT CreateVideoTexture(UINT32 width, UINT32 height);
    HRESULT PaintWithD3D(const CaptureFrame* frame,
                         const std::wstring& diagnostics);
    void PaintWithGdi(HWND hwnd, HDC hdc, const CaptureFrame* frame,
                      const std::wstring& diagnostics);

    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTarget_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> videoTexture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> videoView_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> d2dTarget_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> panelBrush_;
    Microsoft::WRL::ComPtr<IDWriteFactory> writeFactory_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat_;
    UINT32 videoWidth_ = 0;
    UINT32 videoHeight_ = 0;
    bool gpuEnabled_ = false;
    HRESULT gpuError_ = E_NOTIMPL;
};
