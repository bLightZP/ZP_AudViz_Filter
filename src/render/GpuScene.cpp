#include "render/GpuScene.h"
#include "effects/ProjectMPaths.h"
#include "effects/Scripts.h"
#include <algorithm>
#include <cmath>
#include <d3d11sdklayers.h>
#include <vector>
#include <cstdio>
namespace zp {
// A small immutable bitmap keeps pending frames cheap and independent of the script compiler.
HRESULT GpuScene::DrawCompiling() noexcept {
    // Five columns per glyph, low bit at the top. Extra columns supply word/letter spacing.
    constexpr BYTE glyphs[][5] = {
        {0x3e,0x41,0x41,0x41,0x22}, {0x38,0x44,0x44,0x44,0x38}, // Co
        {0x7c,0x04,0x18,0x04,0x78}, {0xfc,0x24,0x24,0x24,0x18}, // mp
        {0,0x44,0x7d,0x40,0}, {0,0x41,0x7f,0x40,0},             // il
        {0,0x44,0x7d,0x40,0}, {0x7c,0x08,0x04,0x04,0x78},       // in
        {0x18,0xa4,0xa4,0xa4,0x7c},                               // g
        {0,0,0,0,0}, {0,0,0x60,0,0}, {0,0,0,0,0},
        {0,0,0x60,0,0}, {0,0,0,0,0}, {0,0,0x60,0,0}
    };
    constexpr unsigned columns = 6 * unsigned(std::size(glyphs)) - 3;
    const unsigned scale = std::max(1u,std::min({height_/200, width_/columns, height_/8}));
    const unsigned w = std::min(width_,columns * scale), h = std::min(height_,8 * scale);
    if (!compilingText_) {
        try {
            std::vector<unsigned> pixels(size_t(w)*h,0xff000000);
            for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                unsigned col=x/scale, bit=y/scale;
                if (col%6 < 5 && (glyphs[col/6][col%6] & (1u<<bit))) pixels[size_t(y)*w+x]=0xffeeeeee;
            }
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width=w; desc.Height=h; desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
            desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM; desc.Usage=D3D11_USAGE_IMMUTABLE;
            desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{pixels.data(), w*4, 0};
            auto hr=device_->CreateTexture2D(&desc,&data,&compilingText_);
            if (FAILED(hr)) return hr;
        } catch (...) { return E_OUTOFMEMORY; }
    }
    const float black[4]{0,0,0,1};
    context_->ClearRenderTargetView(view_.Get(),black);
    context_->CopySubresourceRegion(target_.Get(),0,(width_-w)/2,(height_-h)/2,0,compilingText_.Get(),0,nullptr);
    return S_OK;
}
std::string GpuScene::AdapterName() const {
    Ptr<IDXGIDevice> dxgi;
    Ptr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC description{};
    if (!device_ || FAILED(device_.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
        FAILED(adapter->GetDesc(&description))) return "unknown";
    char name[256]{};
    WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, name, sizeof(name), nullptr, nullptr);
    return name;
}
HRESULT GpuScene::Initialize(std::uint32_t width, std::uint32_t height, std::uint64_t seed,
                             SceneTuning tuning, bool debugValidation) noexcept {
    *this = GpuScene{};
    if (!width || !height || width > 16384 || height > 16384 ||
        std::uint64_t(width) * height * 4 > 40ull * 1024 * 1024)
        return E_INVALIDARG;
    width_ = width;
    height_ = height;
    tuning_ = tuning;
    const D3D_FEATURE_LEVEL requested = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL actual{};
    auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                D3D11_CREATE_DEVICE_BGRA_SUPPORT |
                                    (debugValidation ? D3D11_CREATE_DEVICE_DEBUG : 0),
                                &requested, 1, D3D11_SDK_VERSION, &device_, &actual, &context_);
    if (FAILED(hr))
        return hr;
    hr = Resize(width, height);
    if (FAILED(hr)) return hr;
    effects::State defaults;
    activeRequest_ = defaults.Snapshot(seed);
    activeDefinition_ = effects::Find(activeRequest_.id);
    desired_ = activeRequest_;
    smoothed_ = activeRequest_.values;
    try {
        active_ = effects::Create(EffectContext(), activeRequest_);
        if (!active_)
            return E_UNEXPECTED;
        hr = S_FALSE;
        for (unsigned i = 0; i < 32 && hr == S_FALSE; ++i)
            hr = active_->PrepareStep();
    } catch (...) {
        return E_OUTOFMEMORY;
    }
    if (hr != S_OK)
        return FAILED(hr) ? hr : E_UNEXPECTED;
    status_.activeId = ZP_EFFECT_RIBBON;
    ready_ = true;
    return S_OK;
}
HRESULT GpuScene::Resize(unsigned width, unsigned height) noexcept {
    if (target_ && width_ == width && height_ == height) return S_OK;
    if (HasPending()) return E_PENDING;
    if (!width || !height || uint64_t(width) * height * 4 > 40ull * 1024 * 1024) return E_INVALIDARG;
    Ptr<ID3D11Texture2D> target;
    Ptr<ID3D11RenderTargetView> view;
    decltype(slots_) slots{};
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    auto hr = device_->CreateTexture2D(&desc, nullptr, &target);
    if (SUCCEEDED(hr))
        hr = device_->CreateRenderTargetView(target.Get(), nullptr, &view);
    if (FAILED(hr))
        return hr;
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    for (auto& slot : slots) {
        hr = device_->CreateTexture2D(&desc, nullptr, &slot.staging);
        if (FAILED(hr))
            return hr;
    }
    if (active_) {
        hr = active_->ResizeOutput(width, height);
        if (FAILED(hr)) return hr;
    }
    // The simulation stays alive. Only the final drawing surface and its readback buffers change.
    preparing_.reset();
    compilingText_.Reset();
    pausedPlaceholder_ = false;
    width_ = width;
    height_ = height;
    target_ = std::move(target);
    view_ = std::move(view);
    slots_ = std::move(slots);
    return S_OK;
}
HRESULT GpuScene::ValidateDeviceMessages() const noexcept {
    Ptr<ID3D11InfoQueue> queue;
    if (!device_ || FAILED(device_.As(&queue)))
        return E_NOINTERFACE;
    try {
        const auto count = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
        for (UINT64 i = 0; i < count; ++i) {
            SIZE_T bytes = 0;
            auto hr = queue->GetMessage(i, nullptr, &bytes);
            if (FAILED(hr))
                return hr;
            if (bytes > 1024 * 1024)
                return E_UNEXPECTED;
            std::vector<BYTE> storage(bytes);
            auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
            hr = queue->GetMessage(i, message, &bytes);
            if (FAILED(hr))
                return hr;
            if (message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
                std::fprintf(stderr, "D3D validation %u: %s\n", unsigned(message->ID), message->pDescription);
                return E_FAIL;
            }
        }
        queue->ClearStoredMessages();
        return S_OK;
    } catch (...) {
        return E_OUTOFMEMORY;
    }
}
HRESULT GpuScene::RequestEffect(const effects::Request& request, const effects::State* latest) noexcept {
    const auto* definition = effects::Find(request.id);
    if (!definition || request.quality > 2)
        return E_INVALIDARG;
    desired_ = request;
    latest_ = latest;
    return S_OK;
}
void GpuScene::Apply(std::int64_t time) noexcept {
    if (desired_.serial == activeRequest_.serial && desired_.id == activeRequest_.id &&
        desired_.seed == activeRequest_.seed && desired_.quality == activeRequest_.quality)
        return;
    if (desired_.serial == failedSerial_)
        return;
    const auto fail = [&](HRESULT hr) {
        preparing_.reset();
        failedSerial_ = desired_.serial;
        status_.serial = desired_.serial;
        status_.result = hr;
        status_.preparing = false;
    };
    bool structural = desired_.reset || desired_.id != activeRequest_.id ||
                      desired_.quality != activeRequest_.quality || desired_.seed != activeRequest_.seed;
    const auto* definition = effects::Find(desired_.id);
    if (!definition) { fail(ZP_E_EFFECT_NOT_AVAILABLE); return; }
    if (!structural)
        for (unsigned i = 0; i < definition->parameterCount; ++i)
            structural |= (definition->parameters[i].flags & ZP_EFFECT_STRUCTURAL) &&
                          desired_.values[i] != activeRequest_.values[i];
    if (!structural) {
        preparing_.reset();
        activeDefinition_ = definition;
        activeRequest_ = desired_;
        status_.serial = desired_.serial;
        status_.result = S_OK;
        status_.appliedTime = time;
        status_.preparing = false;
        return;
    }
    try {
        status_.preparing = true;
        if (failPreparation_ && !failureCountdown_) {
            failPreparation_ = false;
            fail(E_OUTOFMEMORY);
            return;
        }
        if (desired_.id != ZP_EFFECT_RIBBON && !effects::IsProjectM(desired_.id) && (!preparing_ || preparingRequest_.serial != desired_.serial)) {
            std::shared_ptr<const effects::ScriptProgram> program;
            const auto ready = effects::GetScriptProgram(desired_.id, program);
            if (ready == E_PENDING) {
                preparing_.reset();
                compilingId_ = desired_.id;
                return;
            }
            if (FAILED(ready)) { fail(ready); return; }
        }
        if (!preparing_ || preparingRequest_.serial != desired_.serial) {
            preparing_.reset();
            preparing_ = effects::Create(EffectContext(), desired_);
            preparingRequest_ = desired_;
            if (!preparing_) {
                fail(ZP_E_EFFECT_NOT_AVAILABLE);
                return;
            }
        }
        auto hr = preparing_->PrepareStep();
        if (failPreparation_ && failureCountdown_)
            --failureCountdown_;
        if (FAILED(hr)) {
            fail(hr);
            return;
        }
        if (hr == S_FALSE)
            return;
        if (latest_ && !latest_->Current(desired_.serial)) {
            preparing_.reset();
            return;
        }
        active_ = std::move(preparing_);
        activeDefinition_ = definition;
        activeRequest_ = desired_;
        smoothed_ = desired_.values;
        resetEffect_ = true;
        status_ = {desired_.id, desired_.quality, 0, 1, S_OK, desired_.serial, time, false};
    } catch (...) {
        fail(E_OUTOFMEMORY);
    }
}
HRESULT GpuScene::Submit(std::int64_t start, std::int64_t stop, std::uint64_t generation, bool force,
                         const analysis::Features& features, std::int64_t animationTime, bool paused,
                         const analysis::PcmWindow* pcm) noexcept {
    Slot* available = nullptr;
    for (auto& slot : slots_)
        if (!slot.pending) {
            available = &slot;
            break;
        }
    if (!available)
        return S_FALSE;
    if (!ready_ || stop <= start)
        return E_INVALIDARG;
    const auto time = animationTime == INT64_MIN ? start : animationTime;
    const auto delta = (double(time) - previousTime_) / 10000000;
    const bool newTimeline = !initializedFrame_ || generation != generation_ || delta < 0;
    const bool reset = newTimeline || delta > 0.25;
    if (reset) {
        status_.transitionMode = 0;
        status_.progress = 1;
        // Preparation may span submissions before the first displayed frame.
        // Retain it on the same generation; a real boundary still cancels it.
        if (initializedFrame_ || generation != generation_)
            preparing_.reset();
    }
    const auto dt = float(reset ? std::min(0.1, (double(stop) - start) / 10000000) : delta);
    Apply(time);
    const bool placeholder = status_.preparing && compilingId_ == desired_.id;
    if (!placeholder) compilingId_ = 0;
    if (placeholder && paused && pausedPlaceholder_ && generation == generation_) return S_FALSE;
    pausedPlaceholder_ = paused && placeholder;
    if (!placeholder && status_.preparing && (!hasFrame_ || paused)) {
        // A fresh worker is also created for seeks/reconnections. Do not expose
        // its bootstrap ribbon.
        generation_ = generation;
        status_.activeId = hasFrame_ ? activeRequest_.id : 0;
        return S_FALSE;
    }
    if (placeholder) {
        status_.activeId = 0;
        auto hr = DrawCompiling();
        if (FAILED(hr)) return hr;
    } else {
        status_.activeId = activeRequest_.id;
        const auto* definition = activeDefinition_;
        const auto blend = reset ? 1.0f : 1 - std::exp(-dt / 0.12f);
        for (unsigned i = 0; i < definition->parameterCount; ++i)
            smoothed_[i] = definition->parameters[i].type == ZP_EFFECT_INTEGER
                               ? activeRequest_.values[i]
                               : smoothed_[i] + (activeRequest_.values[i] - smoothed_[i]) * blend;
        // projectM reads the media clock directly. A skipped video interval
        // advances its equations while a real seek starts fresh feedback.
        const bool resetHistory = resetEffect_ || (effects::IsProjectM(activeRequest_.id) ? newTimeline : reset);
        effects::Input input{time,       dt,      generation,           &features, &activeRequest_,
                             &smoothed_, tuning_, resetHistory, pcm};
        const auto hr = active_->Render(view_.Get(), input);
        if (FAILED(hr))
            return hr;
        resetEffect_ = false;
    }
    previousTime_ = time;
    generation_ = generation;
    initializedFrame_ = true;
    if (!placeholder) hasFrame_ = true;
    context_->CopyResource(available->staging.Get(), target_.Get());
    available->start = start;
    available->stop = stop;
    available->generation = generation;
    available->submitted = Nanoseconds();
    available->pending = true;
    if (force || (++submissions_ % 2) == 0)
        context_->Flush();
    return S_OK;
}
bool GpuScene::HasPending() const noexcept {
    for (const auto& slot : slots_)
        if (slot.pending)
            return true;
    return false;
}
HRESULT GpuScene::TryRead(ReadyFrame& frame, D3D11_MAPPED_SUBRESOURCE& mapped) noexcept {
    if (!ready_)
        return E_UNEXPECTED;
    unsigned selected = 3;
    for (unsigned i = 0; i < 3; ++i)
        if (slots_[i].pending && (selected == 3 || slots_[i].submitted < slots_[selected].submitted))
            selected = i;
    if (selected == 3)
        return S_FALSE;
    auto& slot = slots_[selected];
    const auto hr = context_->Map(slot.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
        return S_FALSE;
    if (FAILED(hr))
        return hr;
    frame = {selected, slot.start, slot.stop, slot.generation, Nanoseconds() - slot.submitted};
    return S_OK;
}
void GpuScene::Unmap(std::uint32_t slot, bool consumed) noexcept {
    context_->Unmap(slots_[slot].staging.Get(), 0);
    slots_[slot].pending = !consumed;
}
} // namespace zp
