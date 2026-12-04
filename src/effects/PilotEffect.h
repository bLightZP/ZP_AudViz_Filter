#pragma once
#include "effects/NativeEffect.h"
#include "effects/Conditioning.h"
#include "effects/Scripts.h"
namespace zp::effects {
struct PilotFrame {
    std::array<float, 4> viewport{}, grid{}, phase{}, motion{}, levels{}, stereo{}, controls{}, limits{},
        timing{};
    std::array<std::array<float, 4>, 8> bands{};
    std::array<std::array<float, 4>, 128> wave{};
    std::array<float, 4> history{};
    std::array<float, 4> response{}; // body, transient accent, rhythmic drive, color phase
    std::array<float, 4> accents{};  // low attack, mid attack, high attack, spectral centroid
    std::array<std::array<float, 4>, 3> strikes{};
};
class PilotEffect final : public NativeEffect {
  public:
    PilotEffect(Context context, const Request& request, std::shared_ptr<const ScriptProgram> program, const Profile& profile) noexcept;
    HRESULT PrepareStep() noexcept override;
    HRESULT ResizeOutput(unsigned width, unsigned height) noexcept override;
    HRESULT Render(ID3D11RenderTargetView* output, const Input& input) noexcept override;
    std::uint64_t ResourceBytes() const noexcept override { return resources_.Used(); }
    HRESULT ValidateFinite() noexcept override;

  private:
    Context context_;
    Request initial_;
    std::shared_ptr<const ScriptProgram> program_;
    Profile profile_;
    Resources resources_;
    unsigned width_ = 0, height_ = 0, step_ = 0, current_ = 0;
    unsigned detectedAttacks_ = 0;
    float accumulator_ = 0;
    PulseGate pulse_;
    MusicResponse music_;
    std::array<double, 4> phases_{};
    std::array<double, 2> motionPhases_{};
    double colorPhase_ = 0, tunnelTravel_ = 0;
    PilotFrame frame_{};
    Surface state_[2];
    Ptr<ID3D11Buffer> constants_;
    Ptr<ID3D11VertexShader> vs_;
    Ptr<ID3D11PixelShader> composePs_, updatePs_, seedPs_;
    Ptr<ID3D11SamplerState> sampler_;
    Ptr<ID3D11RasterizerState> raster_;
    void Bind() noexcept;
    void Upload() noexcept;
    void Draw(ID3D11RenderTargetView* output, unsigned width, unsigned height, ID3D11PixelShader* shader,
              ID3D11ShaderResourceView* first = nullptr, ID3D11ShaderResourceView* second = nullptr) noexcept;
    void Features(const Input& input) noexcept;
    void ClearBindings() noexcept;
};
} // namespace zp::effects
