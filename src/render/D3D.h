#pragma once

#include <QImage>
#include <QString>

#include <d3d11_4.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

namespace fw {

using Microsoft::WRL::ComPtr;

/// Creates a multithread-protected D3D11 device able to share textures with the video decoder. Falls back to the WARP
/// software rasterizer when there is no usable GPU.
struct D3DDevice {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    QString adapterName;
    bool software = false;

    [[nodiscard]] static D3DDevice create(QString* error);
    [[nodiscard]] explicit operator bool() const { return device != nullptr; }
};

[[nodiscard]] QString hresultString(HRESULT hr);

/// A texture that can be rendered to and sampled from.
struct RenderTarget {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    int width = 0;
    int height = 0;

    [[nodiscard]] static RenderTarget create(ID3D11Device* device, int width, int height, DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM,
                                             bool mipmaps = false);
    [[nodiscard]] explicit operator bool() const { return rtv != nullptr; }
    /// Slow GPU to CPU copy (BGRA targets), for tests and stills.
    [[nodiscard]] QImage toImage(ID3D11DeviceContext* context) const;
};

} // namespace fw
