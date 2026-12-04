#pragma once
#include "effects/NativeEffect.h"
#include <string>
namespace zp {
// Owns the single device, output and readback ring. Effect state is independent
// of DirectShow, with at most one active and one preparing native scene.
class GpuScene {
  public:
    struct ReadyFrame {
        std::uint32_t slot;
        std::int64_t start, stop;
        std::uint64_t generation, elapsedNs;
    };
    HRESULT Initialize(std::uint32_t width, std::uint32_t height, std::uint64_t seed = 1,
                       SceneTuning tuning = {}, bool debugValidation = false) noexcept;
    HRESULT Resize(unsigned width, unsigned height) noexcept;
    HRESULT ValidateDeviceMessages() const noexcept;
    std::string AdapterName() const;
    HRESULT ValidateEffectState() noexcept { return active_ ? active_->ValidateFinite() : E_UNEXPECTED; }
    HRESULT RequestEffect(const effects::Request& request, const effects::State* latest = nullptr) noexcept;
    void FailNextPreparation(unsigned afterSteps = 0) noexcept {
        failPreparation_ = true;
        failureCountdown_ = afterSteps;
    }
    HRESULT Submit(std::int64_t start, std::int64_t stop, std::uint64_t generation, bool forceSubmit,
                   const analysis::Features& features, std::int64_t animationTime = INT64_MIN, bool paused = false,
                   const analysis::PcmWindow* pcm = nullptr) noexcept;
    HRESULT TryRead(ReadyFrame& frame, D3D11_MAPPED_SUBRESOURCE& mapped) noexcept;
    void Unmap(std::uint32_t slot, bool consumed = true) noexcept;
    bool HasPending() const noexcept;
    void Flush() noexcept {
        if (context_)
            context_->Flush();
    }
    const effects::RenderStatus& EffectStatus() const noexcept { return status_; }
    unsigned LiveEffects() const noexcept { return unsigned(bool(active_)) + unsigned(bool(preparing_)); }
    std::uint64_t EffectBytes() const noexcept {
        return (active_ ? active_->ResourceBytes() : 0) + (preparing_ ? preparing_->ResourceBytes() : 0);
    }

  private:
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> device_;
    Ptr<ID3D11DeviceContext> context_;
    Ptr<ID3D11Texture2D> target_, compilingText_;
    unsigned compilingId_ = 0;
    bool pausedPlaceholder_ = false;
    HRESULT DrawCompiling() noexcept;
    Ptr<ID3D11RenderTargetView> view_;
    struct Slot {
        Ptr<ID3D11Texture2D> staging;
        bool pending = false;
        std::int64_t start = 0, stop = 0;
        std::uint64_t generation = 0, submitted = 0;
    };
    std::array<Slot, 3> slots_;
    std::unique_ptr<effects::NativeEffect> active_, preparing_;
    const effects::Definition* activeDefinition_{};
    effects::Request activeRequest_, desired_, preparingRequest_;
    const effects::State* latest_ = nullptr;
    effects::RenderStatus status_;
    std::array<float, effects::MaxParameters> smoothed_{};
    unsigned width_ = 0, height_ = 0, submissions_ = 0, failureCountdown_ = 0;
    std::uint64_t generation_ = 0, failedSerial_ = UINT64_MAX;
    std::int64_t previousTime_ = 0;
    bool initializedFrame_ = false, ready_ = false, hasFrame_ = false, resetEffect_ = true,
         failPreparation_ = false;
    SceneTuning tuning_{};
    effects::Context EffectContext() const noexcept {
        return {device_.Get(), context_.Get(), width_, height_};
    }
    void Apply(std::int64_t time) noexcept;
};
} // namespace zp
