#include "effects/NativeEffect.h"
#include "scene_copy.h"
#include "scene_vs.h"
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
// The first surface holds the last simulation step. Other surfaces are scratch
// targets and the next normal frame completely overwrites them.
HRESULT Resources::ResizeFeedback(std::initializer_list<Surface*> surfaces, OutputSize oldSize,
                                  OutputSize size, ID3D11SamplerState* sampler) noexcept {
    if (size.width == oldSize.width && size.height == oldSize.height) return S_OK;
    std::array<Surface, 4> next{};
    if (surfaces.size() == 0 || surfaces.size() > next.size()) return E_INVALIDARG;
    auto budget = *this;
    budget.used_ -= uint64_t(oldSize.width) * oldSize.height * 8 * surfaces.size();
    for (size_t i = 0; i < surfaces.size(); ++i) {
        const auto hr = budget.Texture(next[i], size.width, size.height);
        if (FAILED(hr)) return hr;
    }
    Ptr<ID3D11VertexShader> vs;
    Ptr<ID3D11PixelShader> ps;
    auto hr = context_.device->CreateVertexShader(scene_vs, sizeof(scene_vs), nullptr, &vs);
    if (SUCCEEDED(hr)) hr = context_.device->CreatePixelShader(scene_copy, sizeof(scene_copy), nullptr, &ps);
    if (FAILED(hr)) return hr;
    auto* c = context_.immediate;
    D3D11_VIEWPORT viewport{0, 0, float(size.width), float(size.height), 0, 1};
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->RSSetState(nullptr);
    c->RSSetViewports(1, &viewport);
    c->VSSetShader(vs.Get(), nullptr, 0);
    c->PSSetShader(ps.Get(), nullptr, 0);
    c->PSSetSamplers(0, 1, &sampler);
    c->OMSetBlendState(nullptr, nullptr, UINT32_MAX);
    c->OMSetRenderTargets(1, next[0].output.GetAddressOf(), nullptr);
    c->PSSetShaderResources(0, 1, (*surfaces.begin())->input.GetAddressOf());
    c->Draw(3, 0);
    ID3D11ShaderResourceView* empty{};
    c->PSSetShaderResources(0, 1, &empty);
    c->OMSetRenderTargets(0, nullptr, nullptr);
    size_t i = 0;
    for (auto* surface : surfaces) *surface = std::move(next[i++]);
    used_ = budget.used_;
    return S_OK;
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
    std::shared_ptr<const ScriptProgram> program;
    const Definition* definition = nullptr;
    if (GetScriptProgram(request.id, program, &definition) == S_OK)
        return std::make_unique<PilotEffect>(context, request, std::move(program), definition->profiles[request.quality]);
    return {};
}
} // namespace zp::effects
