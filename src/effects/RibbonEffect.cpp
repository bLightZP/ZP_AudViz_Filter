#include "effects/RibbonEffect.h"
#include "scene_vs.h"
#include "scene_flow.h"
#include "scene_blur.h"
#include "scene_compose.h"
#include <algorithm>
namespace zp::effects {
RibbonEffect::RibbonEffect(Context context, const Request& request) noexcept
    : context_(context), resources_(context, Find(ZP_EFFECT_RIBBON)->profiles[request.quality].gpuBytes),
      initial_(request) {
    ResizeOutput(context.width, context.height);
}
HRESULT RibbonEffect::ResizeOutput(unsigned width, unsigned height) noexcept {
    const auto& p = Find(ZP_EFFECT_RIBBON)->profiles[initial_.quality];
    const auto scale = std::min({0.5, double(width >= height ? p.width : p.height) / width,
                                 double(width >= height ? p.height : p.width) / height});
    const OutputSize size{std::max(1u, unsigned(width * scale)), std::max(1u, unsigned(height * scale))};
    if (flow_[current_].texture) {
        auto hr = resources_.ResizeFeedback({&flow_[current_], &flow_[1 - current_], &bloom_[0], &bloom_[1]},
                                            {width_, height_}, size, sampler_.Get());
        if (FAILED(hr)) return hr;
    }
    context_.width = width;
    context_.height = height;
    width_ = size.width;
    height_ = size.height;
    return S_OK;
}
HRESULT RibbonEffect::PrepareStep() noexcept {
    HRESULT hr = S_OK;
    auto* device = context_.device;
    switch (step_) {
    case 0:
    case 1:
        hr = resources_.Texture(flow_[step_], width_, height_);
        break;
    case 2:
    case 3:
        hr = resources_.Texture(bloom_[step_ - 2], width_, height_);
        break;
    case 4:
        hr = device->CreateVertexShader(scene_vs, sizeof(scene_vs), nullptr, &vs_);
        break;
    case 5:
        hr = device->CreatePixelShader(scene_flow, sizeof(scene_flow), nullptr, &flowPs_);
        break;
    case 6:
        hr = device->CreatePixelShader(scene_blur, sizeof(scene_blur), nullptr, &blurPs_);
        break;
    case 7:
        hr = device->CreatePixelShader(scene_compose, sizeof(scene_compose), nullptr, &composePs_);
        break;
    case 8:
        hr = resources_.Buffer(frameBuffer_, sizeof(SceneFrame), D3D11_BIND_CONSTANT_BUFFER);
        break;
    case 9:
        hr = resources_.Buffer(passBuffer_, 16, D3D11_BIND_CONSTANT_BUFFER);
        break;
    case 10: {
        D3D11_SAMPLER_DESC desc{};
        desc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        desc.MaxAnisotropy = 1;
        desc.MaxLOD = D3D11_FLOAT32_MAX;
        hr = device->CreateSamplerState(&desc, &sampler_);
        break;
    }
    default:
        return S_OK;
    }
    if (FAILED(hr))
        return hr;
    return ++step_ > 10 ? S_OK : S_FALSE;
}
void RibbonEffect::Draw(ID3D11RenderTargetView* output, unsigned width, unsigned height,
                        ID3D11PixelShader* shader, ID3D11ShaderResourceView* first,
                        ID3D11ShaderResourceView* second, float direction) noexcept {
    auto* context = context_.immediate;
    const float pass[4] = {0, 0, direction, 0};
    context->UpdateSubresource(passBuffer_.Get(), 0, nullptr, pass, 0, 0);
    context->OMSetRenderTargets(1, &output, nullptr);
    context->OMSetBlendState(nullptr, nullptr, UINT32_MAX);
    D3D11_VIEWPORT viewport{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    context->RSSetViewports(1, &viewport);
    ID3D11ShaderResourceView* inputs[] = {first, second};
    context->PSSetShaderResources(0, 2, inputs);
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
    ID3D11ShaderResourceView* clear[] = {nullptr, nullptr};
    context->PSSetShaderResources(0, 2, clear);
}
HRESULT RibbonEffect::Render(ID3D11RenderTargetView* output, const Input& input) noexcept {
    if (step_ <= 10 || !output || !input.features || !input.request)
        return E_UNEXPECTED;
    auto* context = context_.immediate;
    if (input.reset) {
        const float black[4]{};
        for (auto& surface : flow_)
            context->ClearRenderTargetView(surface.output.Get(), black);
        current_ = 0;
    }
    auto tuning = input.legacyTuning;
    if (input.request->custom && input.values) {
        const auto& v = *input.values;
        const float palette[] = {0, 0.7f, -0.7f};
        tuning = {v[0],
                  std::clamp(v[1] + palette[std::min(2u, static_cast<unsigned>(input.request->values[2]))],
                             -1.0f, 1.0f)};
    }
    const auto frame = MakeSceneFrame(context_.width, context_.height, width_, height_, input.time,
                                     input.delta, input.request->seed, *input.features, tuning, music_,
                                     input.reset);
    context->UpdateSubresource(frameBuffer_.Get(), 0, nullptr, &frame, 0, 0);
    ID3D11Buffer* buffers[] = {frameBuffer_.Get(), passBuffer_.Get()};
    context->PSSetConstantBuffers(0, 2, buffers);
    auto* sampler = sampler_.Get();
    context->PSSetSamplers(0, 1, &sampler);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->RSSetState(nullptr);
    context->VSSetShader(vs_.Get(), nullptr, 0);
    const auto next = 1 - current_;
    Draw(flow_[next].output.Get(), width_, height_, flowPs_.Get(), flow_[current_].input.Get());
    Draw(bloom_[0].output.Get(), width_, height_, blurPs_.Get(), flow_[next].input.Get());
    Draw(bloom_[1].output.Get(), width_, height_, blurPs_.Get(), bloom_[0].input.Get(), nullptr, 1);
    Draw(output, context_.width, context_.height, composePs_.Get(), flow_[next].input.Get(),
         bloom_[1].input.Get());
    current_ = next;
    return S_OK;
}
} // namespace zp::effects
