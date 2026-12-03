#pragma once
#include "effects/NativeEffect.h"
namespace zp::effects {
class RibbonEffect final : public NativeEffect {
  public:
    RibbonEffect(Context context, const Request& request) noexcept;
    HRESULT PrepareStep() noexcept override;
    HRESULT ResizeOutput(unsigned width, unsigned height) noexcept override;
    HRESULT Render(ID3D11RenderTargetView* output, const Input& input) noexcept override;
    std::uint64_t ResourceBytes() const noexcept override { return resources_.Used(); }

  private:
    Context context_;
    Resources resources_;
    MusicResponse music_;
    Request initial_;
    unsigned step_ = 0, width_ = 0, height_ = 0, current_ = 0;
    Surface flow_[2], bloom_[2];
    Ptr<ID3D11VertexShader> vs_;
    Ptr<ID3D11PixelShader> flowPs_, blurPs_, composePs_;
    Ptr<ID3D11Buffer> frameBuffer_, passBuffer_;
    Ptr<ID3D11SamplerState> sampler_;
    void Draw(ID3D11RenderTargetView* output, unsigned width, unsigned height, ID3D11PixelShader* shader,
              ID3D11ShaderResourceView* first, ID3D11ShaderResourceView* second = nullptr,
              float direction = 0) noexcept;
};
} // namespace zp::effects
