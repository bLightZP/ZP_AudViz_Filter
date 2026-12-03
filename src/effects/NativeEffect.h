#pragma once
#include "effects/State.h"
#include "analysis/PcmHistory.h"
#include "render/Scene.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <initializer_list>
#include "render/OutputSize.h"
namespace zp::effects {
template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
struct Context {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* immediate = nullptr;
    unsigned width = 0, height = 0;
};
struct Surface {
    Ptr<ID3D11Texture2D> texture;
    Ptr<ID3D11RenderTargetView> output;
    Ptr<ID3D11ShaderResourceView> input;
};
class Resources {
  public:
    Resources(Context context, std::uint64_t limit) noexcept : context_(context), limit_(limit) {}
    HRESULT Texture(Surface& surface, unsigned width, unsigned height,
                    DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT, unsigned samples = 1) noexcept;
    HRESULT Buffer(Ptr<ID3D11Buffer>& buffer, unsigned bytes, unsigned bind,
                   unsigned structureStride = 0) noexcept;
    HRESULT Depth(Ptr<ID3D11Texture2D>& texture, Ptr<ID3D11DepthStencilView>& view, unsigned width,
                  unsigned height, unsigned samples = 1) noexcept;
    HRESULT ResizeFeedback(std::initializer_list<Surface*> surfaces, OutputSize oldSize, OutputSize size,
                           ID3D11SamplerState* sampler) noexcept;
    std::uint64_t Used() const noexcept { return used_; }

  private:
    Context context_;
    std::uint64_t limit_ = 0, used_ = 0;
    bool Reserve(std::uint64_t bytes) noexcept;
};
struct Input {
    std::int64_t time = 0;
    float delta = 0;
    std::uint64_t generation = 0;
    const analysis::Features* features = nullptr;
    const Request* request = nullptr;
    const std::array<float, MaxParameters>* values = nullptr;
    SceneTuning legacyTuning{};
    bool reset = false;
    const analysis::PcmWindow* pcm = nullptr;
};
class NativeEffect {
  public:
    virtual ~NativeEffect() = default;
    // At most one bounded creation group/simulation slice per call.
    // S_FALSE means more preparation remains; no host/audio thread calls this.
    virtual HRESULT PrepareStep() noexcept = 0;
    virtual HRESULT ResizeOutput(unsigned width, unsigned height) noexcept = 0;
    virtual HRESULT Render(ID3D11RenderTargetView* output, const Input& input) noexcept = 0;
    virtual std::uint64_t ResourceBytes() const noexcept = 0;
    // Bounded, test-only readback; never called by the filter render path.
    virtual HRESULT ValidateFinite() noexcept { return S_OK; }
};
std::unique_ptr<NativeEffect> CreateProjectM(Context context, unsigned id);
std::unique_ptr<NativeEffect> Create(Context context, const Request& request);
} // namespace zp::effects
