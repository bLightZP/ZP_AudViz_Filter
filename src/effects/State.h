#pragma once
#include "effects/Catalog.h"
#include <mutex>
namespace zp::effects {
bool ValidValue(const Parameter& parameter, float value) noexcept;
struct Request {
    unsigned id = ZP_EFFECT_RIBBON, quality = ZP_EFFECT_BALANCED;
    unsigned seedPolicy = ZP_EFFECT_SEED_CONFIGURATION;
    std::uint64_t seed = 1, serial = 0;
    std::array<float, MaxParameters> values{};
    bool reset = false, custom = false;
};
struct RenderStatus {
    unsigned activeId = 0, quality = ZP_EFFECT_BALANCED, transitionMode = 0;
    float progress = 1;
    HRESULT result = S_OK;
    std::uint64_t serial = 0;
    std::int64_t appliedTime = 0;
    bool cpu = false, preparing = false;
};
// Registry representation shared by both builds. Controls are identified by ID
// because an external script can reorder or revise its parameter declarations.
struct Tuning {
    unsigned id = ZP_EFFECT_RIBBON, quality = ZP_EFFECT_BALANCED, count = 0;
    struct Control { unsigned id; float value; };
    std::array<Control, MaxParameters> controls{};
};
static_assert(sizeof(Tuning) == 12 + 8 * MaxParameters);
class State {
  public:
    explicit State(unsigned initialId = ZP_EFFECT_RIBBON) noexcept;
    explicit State(const Tuning& tuning) noexcept;
    Request Snapshot(std::uint64_t configurationSeed) const noexcept;
    HRESULT Select(const ZPEffectSelection* input, std::uint64_t* serial) noexcept;
    HRESULT Edit(const Request& edits, std::uint64_t expected, std::uint64_t* serial) noexcept;
    HRESULT Set(const ZPEffectParameterBatch* batch, const ZPEffectParameterValue* values,
                std::uint64_t* serial) noexcept;
    HRESULT Values(unsigned effect, std::uint64_t* revision, ZPEffectParameterValue* values,
                   unsigned capacity, unsigned* required) const noexcept;
    HRESULT Defaults(unsigned effect, std::uint64_t revision, std::uint64_t* serial) noexcept;
    HRESULT Status(ZPEffectStatus* output, std::uint64_t configurationSeed) const noexcept;
    void Publish(const RenderStatus& state) noexcept;
    void Inactive() noexcept;
    bool Current(std::uint64_t serial) const noexcept;

  private:
    mutable std::mutex mutex_;
    mutable Request request_;
    mutable const Definition* selected_ = nullptr;
    void RefreshSelection() const noexcept;
    RenderStatus render_;
    std::uint64_t completed_ = 0;
    mutable std::uint64_t resetSerial_ = 0;
    HRESULT Commit(Request request, std::uint64_t* serial, const Definition* selected = nullptr) noexcept;
};
} // namespace zp::effects
