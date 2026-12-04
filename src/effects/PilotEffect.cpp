#include "effects/PilotEffect.h"

#include <algorithm>
#include <cmath>
#include <cstring>
namespace zp::effects {
namespace {
HRESULT Step(HRESULT hr) noexcept {
    return SUCCEEDED(hr) ? S_FALSE : hr;
}
float Safe(float value, float low = 0, float high = 1) noexcept {
    return std::isfinite(value) ? std::clamp(value, low, high) : 0;
}
} // namespace
PilotEffect::PilotEffect(Context context, const Request& request, std::shared_ptr<const ScriptProgram> program, const Profile& profile) noexcept
    : context_(context), initial_(request), program_(std::move(program)),
      profile_(profile), resources_(context, profile_.gpuBytes) {
    ResizeOutput(context.width, context.height);
    std::copy_n(request.values.begin(), 4, frame_.controls.begin());
    frame_.limits = {float(profile_.raySteps), float(profile_.iterations), float(profile_.particles),
                     float(profile_.substeps)};
    frame_.timing = {1.0f / 60, 0, 100, float((request.seed ^ (request.seed >> 32)) % 104729) / 104729};
}
HRESULT PilotEffect::ResizeOutput(unsigned width, unsigned height) noexcept {
    auto scale = 1.0;
    if (profile_.width && profile_.height)
        scale =
            std::min({1.0,
                      (width >= height ? double(profile_.width) : double(profile_.height)) /
                          width,
                      (width >= height ? double(profile_.height) : double(profile_.width)) /
                          height});
    const OutputSize size{std::max(1u, unsigned(width * scale)), std::max(1u, unsigned(height * scale))};
    if (state_[current_].texture) {
        auto hr = resources_.ResizeFeedback({&state_[current_], &state_[1 - current_]}, {width_, height_},
                                            size, sampler_.Get());
        if (FAILED(hr)) return hr;
    }
    context_.width = width;
    context_.height = height;
    width_ = size.width;
    height_ = size.height;
    frame_.viewport = {float(width), float(height), float(width) / height, frame_.viewport[3]};
    frame_.grid = {float(width_), float(height_), 1.0f / width_, 1.0f / height_};
    return S_OK;
}
HRESULT PilotEffect::PrepareStep() noexcept {
    auto* device = context_.device;
    // Create one device resource per submission; bytecode was produced by the compiler worker.
    switch (step_++) {
    case 0:
        return Step(resources_.Buffer(constants_, sizeof(PilotFrame), D3D11_BIND_CONSTANT_BUFFER));
    case 1:
        return Step(
            device->CreateVertexShader(program_->vertex.data(), program_->vertex.size(), nullptr, &vs_));
    case 2:
        return Step(device->CreatePixelShader(program_->compose.data(), program_->compose.size(), nullptr,
                                              &composePs_));
    case 3: {
        D3D11_SAMPLER_DESC d{};
        d.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        d.AddressU = d.AddressV = d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        d.ComparisonFunc = D3D11_COMPARISON_NEVER;
        d.MaxAnisotropy = 1;
        d.MaxLOD = D3D11_FLOAT32_MAX;
        return Step(device->CreateSamplerState(&d, &sampler_));
    }
    case 4: {
        D3D11_RASTERIZER_DESC d{};
        d.FillMode = D3D11_FILL_SOLID;
        d.CullMode = D3D11_CULL_NONE;
        d.DepthClipEnable = TRUE;
        return Step(device->CreateRasterizerState(&d, &raster_));
    }
    case 5:
        if (program_->mode == ScriptMode::Direct)
            return S_OK;
        return Step(
            device->CreatePixelShader(program_->update.data(), program_->update.size(), nullptr, &updatePs_));
    case 6:
    case 7:
        return Step(resources_.Texture(state_[step_ - 7], width_, height_));
    case 8:
        if (program_->mode == ScriptMode::Grid)
            return Step(
                device->CreatePixelShader(program_->seed.data(), program_->seed.size(), nullptr, &seedPs_));
    }
    return S_OK;
}
void PilotEffect::ClearBindings() noexcept {
    ID3D11ShaderResourceView* empty[4]{};
    ID3D11UnorderedAccessView* uav = nullptr;
    context_.immediate->VSSetShaderResources(0, 4, empty);
    context_.immediate->PSSetShaderResources(0, 4, empty);
    context_.immediate->CSSetShaderResources(0, 4, empty);
    context_.immediate->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
    context_.immediate->OMSetRenderTargets(0, nullptr, nullptr);
}
void PilotEffect::Bind() noexcept {
    ClearBindings();
    auto* c = context_.immediate;
    auto* buffer = constants_.Get();
    auto* sampler = sampler_.Get();
    c->VSSetConstantBuffers(0, 1, &buffer);
    c->PSSetConstantBuffers(0, 1, &buffer);
    c->CSSetConstantBuffers(0, 1, &buffer);
    c->PSSetSamplers(0, 1, &sampler);
    c->VSSetSamplers(0, 1, &sampler);
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->RSSetState(raster_.Get());
    c->OMSetDepthStencilState(nullptr, 0);
    c->HSSetShader(nullptr, nullptr, 0);
    c->DSSetShader(nullptr, nullptr, 0);
    c->GSSetShader(nullptr, nullptr, 0);
}
void PilotEffect::Upload() noexcept {
    context_.immediate->UpdateSubresource(constants_.Get(), 0, nullptr, &frame_, 0, 0);
}
HRESULT PilotEffect::ValidateFinite() noexcept {
    auto* c = context_.immediate;
    ClearBindings();
    for (const auto* surface : {&state_[0], &state_[1]}) {
        if (!surface->texture)
            continue;
        D3D11_TEXTURE2D_DESC d{};
        surface->texture->GetDesc(&d);
        const unsigned channels = d.Format == DXGI_FORMAT_R16G16_FLOAT ? 2 : 4;
        const bool wide = d.Format == DXGI_FORMAT_R32G32B32A32_FLOAT;
        if (std::uint64_t(d.Width) * d.Height * channels * (wide ? 4 : 2) > 1024 * 1024)
            return E_INVALIDARG;
        d.BindFlags = d.MiscFlags = 0;
        d.Usage = D3D11_USAGE_STAGING;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Ptr<ID3D11Texture2D> staging;
        auto hr = context_.device->CreateTexture2D(&d, nullptr, &staging);
        if (FAILED(hr))
            return hr;
        c->CopyResource(staging.Get(), surface->texture.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        hr = c->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map);
        if (FAILED(hr))
            return hr;
        bool finite = true;
        for (unsigned y = 0; y < d.Height; ++y) {
            const auto* row = reinterpret_cast<const std::uint16_t*>(static_cast<const BYTE*>(map.pData) +
                                                                     std::size_t(y) * map.RowPitch);
            for (unsigned x = 0; x < d.Width * channels; ++x)
                finite &= wide ? std::isfinite(reinterpret_cast<const float*>(row)[x])
                               : ((row[x] & 0x7c00) != 0x7c00);
        }
        c->Unmap(staging.Get(), 0);
        if (!finite)
            return E_FAIL;
    }
    return S_OK;
}
void PilotEffect::Draw(ID3D11RenderTargetView* output, unsigned width, unsigned height,
                       ID3D11PixelShader* shader, ID3D11ShaderResourceView* first,
                       ID3D11ShaderResourceView* second) noexcept {
    auto* c = context_.immediate;
    c->OMSetRenderTargets(1, &output, nullptr);
    c->OMSetBlendState(nullptr, nullptr, UINT32_MAX);
    D3D11_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
    c->RSSetViewports(1, &vp);
    c->VSSetShader(vs_.Get(), nullptr, 0);
    c->PSSetShader(shader, nullptr, 0);
    ID3D11ShaderResourceView* inputs[] = {first, second};
    c->PSSetShaderResources(0, 2, inputs);
    c->Draw(3, 0);
    ID3D11ShaderResourceView* empty[2]{};
    c->PSSetShaderResources(0, 2, empty);
    c->OMSetRenderTargets(0, nullptr, nullptr);
}
void PilotEffect::Features(const Input& input) noexcept {
    const auto& f = *input.features;
    const float dt = Safe(input.delta, 0, .1f);
    music_.Update(f, dt, input.reset);
    if (input.reset || dt > 0)
        pulse_.Update(music_.onset, dt, input.reset);
    if (program_->mode == ScriptMode::Feedback) {
        // Move the light rig to a new pose every four detected attacks. Keep two
        // circular coordinates so the blend across the last pose is continuous.
        if (input.reset) {
            detectedAttacks_ = 0;
            frame_.history = {1, 0, 0, 0};
        } else if (dt > 0) {
            if (pulse_.Age() == 0)
                detectedAttacks_ = (detectedAttacks_ + 1) % 32;
            const float angle = float(detectedAttacks_ / 4) * 2.35619449f;
            const float blend = 1 - std::exp(-dt * 2.6f);
            frame_.history[0] += (std::cos(angle) - frame_.history[0]) * blend;
            frame_.history[1] += (std::sin(angle) - frame_.history[1]) * blend;
        }
    }
    frame_.viewport[3] = dt;
    // Range-reduce only at a reset. These values are also shader coordinates
    // and fractional-frequency inputs, so wrapping at 2*pi during playback
    // caused visible jumps even though an ordinary sin(phase) stayed smooth.
    const double t = std::remainder(double(input.time) / 10000000.0, 3600.0);
    const double seed = double((initial_.seed ^ (initial_.seed >> 32)) % 104729) / 104729 * 6.283185307179586;
    const double rates[] = {.17, .31, .57, 1.1};
    // Integrate speed. Multiplying absolute time by instantaneous energy would
    // teleport the animation on every kick. Sustained tones stay slow.
    const double speed = .065 + music_.energy * .22 + music_.drive * 2.4;
    for (unsigned i = 0; i < 4; ++i) {
        phases_[i] = input.reset ? t * rates[i] + seed : phases_[i] + dt * rates[i] * speed;
        frame_.phase[i] = float(phases_[i]);
    }
    for (unsigned i = 0; i < 2; ++i)
        motionPhases_[i] = input.reset ? t * (i ? .11 : .07) + seed
                                       : motionPhases_[i] + dt * (i ? .11 : .07) * (.12 + music_.drive * 1.2);
    colorPhase_ =
        input.reset ? t * .035 + seed : colorPhase_ + dt * (.018 + music_.energy * .06 + music_.drive * .65);
    const double travelRate = program_->tunnelTravel ? (*input.values)[2] * .8 : .1;
    const double travelDirection = program_->tunnelTravel ? 1.0 - music_.accents[0] * 1.8 : 1.0;
    const double travelPeriod = program_->tunnelTravel ? 64.0 : 1.0;
    tunnelTravel_ =
        std::fmod(input.reset ? t * travelRate : tunnelTravel_ + dt * travelRate * speed * travelDirection,
                  travelPeriod);
    if (tunnelTravel_ < 0)
        tunnelTravel_ += travelPeriod;
    frame_.motion = {float(motionPhases_[0]), float(motionPhases_[1]), float(tunnelTravel_), 0};
    frame_.response = {music_.energy, music_.punch, music_.drive, float(colorPhase_)};
    frame_.strikes = music_.strikes;
    frame_.accents = {music_.accents[0], music_.accents[1], music_.accents[2], music_.centroid};
    for (unsigned i = 0; i < 4; ++i) {
        frame_.levels[i] = music_.levels[i];
        frame_.controls[i] = (*input.values)[i];
    }
    frame_.stereo = {Safe(f.rmsLeft), Safe(f.rmsRight), Safe(f.spread, -1, 1), Safe(f.peak, 0, 2)};
    frame_.timing[1] = pulse_.Value();
    frame_.timing[2] = pulse_.Age();
    for (unsigned i = 0; i < 32; ++i)
        frame_.bands[i / 4][i % 4] = music_.bands[i];
    for (unsigned i = 0; i < 128; ++i)
        frame_.wave[i] = {Safe(f.left[i], -1, 1), Safe(f.right[i], -1, 1), 0, 0};
}
HRESULT PilotEffect::Render(ID3D11RenderTargetView* output, const Input& input) noexcept {
    if (!output || !input.features || !input.values)
        return E_INVALIDARG;
    Bind();
    Features(input);
    Upload();
    if (program_->mode != ScriptMode::Direct) {
        if (input.reset) {
            accumulator_ = 0;
            current_ = 0;
            const float black[4]{};
            for (auto& surface : state_)
                context_.immediate->ClearRenderTargetView(surface.output.Get(), black);
            if (seedPs_)
                Draw(state_[0].output.Get(), width_, height_, seedPs_.Get());
        }
        unsigned steps = frame_.viewport[3] > 0 ? 1 : 0;
        if (program_->mode == ScriptMode::Grid) {
            constexpr float step = 1.0f / 60;
            const auto cap = std::clamp(profile_.substeps, 1u, 4u);
            accumulator_ = std::min(step * cap, accumulator_ + frame_.viewport[3]);
            steps = std::min(cap, unsigned(accumulator_ / step));
            accumulator_ = std::max(0.0f, accumulator_ - steps * step);
            frame_.timing[0] = step;
            Upload();
        }
        for (unsigned i = 0; i < steps; ++i) {
            Draw(state_[1 - current_].output.Get(), width_, height_, updatePs_.Get(),
                 state_[current_].input.Get());
            current_ = 1 - current_;
        }
    }
    Draw(output, context_.width, context_.height, composePs_.Get(), state_[current_].input.Get());
    ClearBindings();
    return S_OK;
}
} // namespace zp::effects
