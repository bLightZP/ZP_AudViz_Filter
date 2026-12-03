#include "effects/NativeEffect.h"
#include "effects/ProjectMPaths.h"
#include "effects/RibbonEffect.h"
#include "effects/PilotEffect.h"
namespace zp::effects {
bool Resources::Reserve(std::uint64_t bytes) noexcept {
    if (bytes > limit_ - used_)
        return false;
    used_ += bytes;
    return true;
}
HRESULT Resources::Texture(Surface& surface, unsigned width, unsigned height, DXGI_FORMAT format,
                           unsigned samples) noexcept {
    if (!width || !height || width > 16384 || height > 16384)
        return E_INVALIDARG;
    unsigned pixelBytes = 0;
    switch (format) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        pixelBytes = 8;
        break;
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
        pixelBytes = 16;
        break;
    case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        pixelBytes = 4;
        break;
    default:
        return E_INVALIDARG;
    }
    if (!samples || samples > 4)
        return E_INVALIDARG;
    if (!Reserve(static_cast<std::uint64_t>(width) * height * pixelBytes * samples))
        return E_OUTOFMEMORY;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = samples;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | (samples == 1 ? D3D11_BIND_SHADER_RESOURCE : 0);
    auto hr = context_.device->CreateTexture2D(&desc, nullptr, &surface.texture);
    if (SUCCEEDED(hr))
        hr = context_.device->CreateRenderTargetView(surface.texture.Get(), nullptr, &surface.output);
    if (SUCCEEDED(hr) && samples == 1)
        hr = context_.device->CreateShaderResourceView(surface.texture.Get(), nullptr, &surface.input);
    return hr;
}
HRESULT Resources::Buffer(Ptr<ID3D11Buffer>& buffer, unsigned bytes, unsigned bind,
                          unsigned stride) noexcept {
    if (!bytes || (bind == D3D11_BIND_CONSTANT_BUFFER && bytes % 16))
        return E_INVALIDARG;
    if (!Reserve(bytes))
        return E_OUTOFMEMORY;
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = bytes;
    desc.BindFlags = bind;
    desc.Usage = D3D11_USAGE_DEFAULT;
    if (stride) {
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = stride;
    }
    return context_.device->CreateBuffer(&desc, nullptr, &buffer);
}
HRESULT Resources::Depth(Ptr<ID3D11Texture2D>& texture, Ptr<ID3D11DepthStencilView>& view, unsigned width,
                         unsigned height, unsigned samples) noexcept {
    if (!width || !height || width > 16384 || height > 16384)
        return E_INVALIDARG;
    if (!samples || samples > 4)
        return E_INVALIDARG;
    if (!Reserve(std::uint64_t(width) * height * 4 * samples))
        return E_OUTOFMEMORY;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = width;
    d.Height = height;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = samples;
    d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    auto hr = context_.device->CreateTexture2D(&d, nullptr, &texture);
    return SUCCEEDED(hr) ? context_.device->CreateDepthStencilView(texture.Get(), nullptr, &view) : hr;
}
std::unique_ptr<NativeEffect> Create(Context context, const Request& request) {
    if (IsProjectM(request.id)) return CreateProjectM(context, request.id);
    if (request.id == ZP_EFFECT_RIBBON)
        return std::make_unique<RibbonEffect>(context, request);
    const ScriptProgram* program = nullptr;
    if (GetScriptProgram(request.id, program) == S_OK)
        return std::make_unique<PilotEffect>(context, request, *program);
    return {};
}
} // namespace zp::effects
