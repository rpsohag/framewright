#include "render/D3D.h"

#include "core/Log.h"

#include <cstring>

namespace fw {

QString hresultString(HRESULT hr) { return QStringLiteral("0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0')); }

D3DDevice D3DDevice::create(QString* error)
{
    D3DDevice d;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = E_FAIL;
    for (const auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        // WARP has no video support; without that flag decoding simply stays on the CPU.
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | (type == D3D_DRIVER_TYPE_HARDWARE ? D3D11_CREATE_DEVICE_VIDEO_SUPPORT : 0u);
        hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, &d.device, nullptr, &d.context);
        if (FAILED(hr) && type == D3D_DRIVER_TYPE_HARDWARE)
            hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, UINT(std::size(levels)), D3D11_SDK_VERSION,
                                   &d.device, nullptr, &d.context);
        if (SUCCEEDED(hr)) {
            d.software = type == D3D_DRIVER_TYPE_WARP;
            break;
        }
        qCWarning(lcRender) << "D3D11CreateDevice failed" << hresultString(hr) << "driver type" << int(type);
    }
    if (FAILED(hr)) {
        if (error) *error = QStringLiteral("Direct3D 11 could not be started (%1). Updating the graphics driver usually fixes this.").arg(hresultString(hr));
        return {};
    }
    // FFmpeg decodes on other threads against the same device.
    ComPtr<ID3D11Multithread> mt;
    if (SUCCEEDED(d.context.As(&mt))) mt->SetMultithreadProtected(TRUE);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc{};
    if (SUCCEEDED(d.device.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&desc)))
        d.adapterName = QString::fromWCharArray(desc.Description);
    return d;
}

RenderTarget RenderTarget::create(ID3D11Device* device, int width, int height, DXGI_FORMAT format, bool mipmaps)
{
    RenderTarget r;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = UINT(width);
    td.Height = UINT(height);
    td.MipLevels = mipmaps ? 0 : 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = mipmaps ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    HRESULT hr = device->CreateTexture2D(&td, nullptr, &r.texture);
    if (SUCCEEDED(hr)) hr = device->CreateRenderTargetView(r.texture.Get(), nullptr, &r.rtv);
    if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(r.texture.Get(), nullptr, &r.srv);
    if (FAILED(hr)) {
        qCWarning(lcRender) << "Render target" << width << "x" << height << "failed:" << hresultString(hr);
        return {};
    }
    r.width = width;
    r.height = height;
    return r;
}

QImage RenderTarget::toImage(ID3D11DeviceContext* context) const
{
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    D3D11_TEXTURE2D_DESC td{};
    texture->GetDesc(&td);
    td.MipLevels = 1;
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.MiscFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &staging))) return {};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), 0, nullptr);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return {};
    QImage img(width, height, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < height; ++y) std::memcpy(img.scanLine(y), static_cast<const char*>(m.pData) + std::size_t(y) * m.RowPitch, std::size_t(width) * 4);
    context->Unmap(staging.Get(), 0);
    return img;
}

} // namespace fw
