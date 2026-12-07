#include "effects/State.h"
#include <algorithm>
#include <cmath>
namespace zp::effects {
namespace {
void SetDefaults(Request& value, const Definition& definition) noexcept {
    value.values.fill(0);
    for (unsigned i = 0; i < definition.parameterCount; ++i)
        value.values[i] = definition.parameters[i].initial;
}
} // namespace
bool ValidValue(const Parameter& parameter, float value) noexcept {
    return std::isfinite(value) && value >= parameter.minimum && value <= parameter.maximum &&
           (parameter.type != ZP_EFFECT_INTEGER || value == std::floor(value));
}
State::State(unsigned initialId) noexcept : State(Tuning{initialId}) {}
State::State(const Tuning& tuning) noexcept {
    const auto* definition = Find(tuning.id);
    if (!definition)
        definition = Find(ZP_EFFECT_RIBBON);
    selected_ = definition;
    request_.id = definition->id;
    request_.custom = definition->id != ZP_EFFECT_RIBBON;
    SetDefaults(request_, *definition);
    if (definition->id != tuning.id || tuning.count > MaxParameters) return;
    if (tuning.quality <= ZP_EFFECT_HIGH) request_.quality = tuning.quality;
    request_.custom |= request_.quality != ZP_EFFECT_BALANCED;
    for (unsigned i = 0; i < definition->parameterCount; ++i) {
        const auto& parameter = definition->parameters[i];
        for (unsigned j = 0; j < tuning.count; ++j) {
            const auto& saved = tuning.controls[j];
            if (saved.id == parameter.id && ValidValue(parameter, saved.value)) {
                request_.values[i] = saved.value;
                request_.custom |= saved.value != parameter.initial;
                break;
            }
        }
    }
}
// Called under mutex_. Playback only reads an atomic flag, never the filesystem.
void State::RefreshSelection() const noexcept {
    const auto* available = selected_->available;
    if (!available || available->load()) return;
    selected_ = Find(ZP_EFFECT_RIBBON);
    request_.id = ZP_EFFECT_RIBBON;
    SetDefaults(request_, *selected_);
    resetSerial_ = ++request_.serial;
}
Request State::Snapshot(std::uint64_t seed) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    auto result = request_;
    result.reset = resetSerial_ > completed_;
    if (result.seedPolicy == ZP_EFFECT_SEED_CONFIGURATION)
        result.seed = seed;
    return result;
}
HRESULT State::Commit(Request request, std::uint64_t* serial, const Definition* selected) noexcept {
    if (request_.serial == UINT64_MAX)
        return E_UNEXPECTED;
    request.serial = request_.serial + 1;
    request.custom = true;
    if (request.reset)
        resetSerial_ = request.serial;
    if (selected) selected_ = selected;
    request_ = request;
    *serial = request.serial;
    return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x202);
}
HRESULT State::Select(const ZPEffectSelection* input, std::uint64_t* serial) noexcept {
    if (!input || !serial)
        return E_POINTER;
    if (input->size != sizeof(*input) || input->version != ZP_EFFECTS_VERSION || input->quality > 2 ||
        input->transitionMilliseconds > 3000 || input->seedPolicy > 2 || input->reserved[0] ||
        input->reserved[1])
        return E_INVALIDARG;
    const auto* definition = Find(input->effectId);
    if (!definition)
        return ZP_E_EFFECT_NOT_AVAILABLE;
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    if (input->expectedRevision != ZP_EFFECT_ANY_REVISION && input->expectedRevision != request_.serial)
        return ZP_E_EFFECT_STALE;
    auto candidate = request_;
    candidate.id = input->effectId;
    candidate.quality = input->quality;
    if (input->seedPolicy != ZP_EFFECT_SEED_KEEP) {
        candidate.seedPolicy = input->seedPolicy;
        candidate.seed = input->seed;
    }
    candidate.reset = true;
    SetDefaults(candidate, *definition);
    return Commit(candidate, serial, definition);
}
HRESULT State::Edit(const Request& edits, std::uint64_t expected, std::uint64_t* serial) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    if (request_.serial != expected) return ZP_E_EFFECT_STALE;
    const auto* definition = Find(edits.id);
    if (!definition) return ZP_E_EFFECT_NOT_AVAILABLE;
    if (edits.quality > ZP_EFFECT_HIGH) return E_INVALIDARG;
    auto candidate = request_; // Preserve the host's seed policy.
    candidate.id = edits.id;
    candidate.quality = edits.quality;
    candidate.reset = edits.id != request_.id || edits.quality != request_.quality;
    for (unsigned i = 0; i < definition->parameterCount; ++i) {
        const auto& param = definition->parameters[i];
        if (!ValidValue(param, edits.values[i])) return E_INVALIDARG;
        if ((param.flags & ZP_EFFECT_STRUCTURAL) && edits.values[i] != request_.values[i])
            candidate.reset = true;
    }
    candidate.values = edits.values;
    return Commit(candidate, serial, definition);
}
HRESULT State::Set(const ZPEffectParameterBatch* batch, const ZPEffectParameterValue* values,
                   std::uint64_t* serial) noexcept {
    if (!batch || !serial || (!values && batch->count))
        return E_POINTER;
    if (batch->size != sizeof(*batch) || batch->version != ZP_EFFECTS_VERSION || !batch->count ||
        batch->count > MaxParameters || batch->reserved[0] || batch->reserved[1])
        return E_INVALIDARG;
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    if (batch->effectId != request_.id || batch->expectedRevision != request_.serial)
        return ZP_E_EFFECT_STALE;
    const auto* definition = selected_;
    auto candidate = request_;
    candidate.reset = false;
    unsigned used = 0;
    for (unsigned i = 0; i < batch->count; ++i) {
        const auto& value = values[i];
        if (value.reserved || value.reserved2 || !std::isfinite(value.value))
            return E_INVALIDARG;
        unsigned index = 0;
        while (index < definition->parameterCount && definition->parameters[index].id != value.id)
            ++index;
        if (index == definition->parameterCount || (used & (1u << index)))
            return E_INVALIDARG;
        const auto& parameter = definition->parameters[index];
        if (!ValidValue(parameter, value.value))
            return E_INVALIDARG;
        used |= 1u << index;
        if ((parameter.flags & ZP_EFFECT_STRUCTURAL) && candidate.values[index] != value.value)
            candidate.reset = true;
        candidate.values[index] = value.value;
    }
    return Commit(candidate, serial);
}
HRESULT State::Values(unsigned effect, std::uint64_t* revision, ZPEffectParameterValue* values,
                      unsigned capacity, unsigned* required) const noexcept {
    if (!revision || !required || (capacity && !values))
        return E_POINTER;
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    if (effect != request_.id)
        return ZP_E_EFFECT_STALE;
    const auto* definition = selected_;
    *required = definition->parameterCount;
    if (capacity < definition->parameterCount)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    for (unsigned i = 0; i < definition->parameterCount; ++i)
        values[i] = {definition->parameters[i].id, 0, request_.values[i], 0};
    *revision = request_.serial;
    return S_OK;
}
HRESULT State::Defaults(unsigned effect, std::uint64_t revision, std::uint64_t* serial) noexcept {
    if (!serial)
        return E_POINTER;
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    if (effect != request_.id || revision != request_.serial)
        return ZP_E_EFFECT_STALE;
    auto candidate = request_;
    candidate.reset = true;
    SetDefaults(candidate, *selected_);
    return Commit(candidate, serial);
}
HRESULT State::Status(ZPEffectStatus* out, std::uint64_t seed) const noexcept {
    if (!out)
        return E_POINTER;
    if (out->size != sizeof(*out) || out->version != ZP_EFFECTS_VERSION)
        return E_INVALIDARG;
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    const bool pending = request_.serial > completed_ || render_.preparing;
    *out = {sizeof(*out),
            ZP_EFFECTS_VERSION,
            request_.id,
            render_.activeId,
            pending ? request_.id : 0,
            request_.quality,
            render_.quality,
            render_.transitionMode,
            (pending ? ZP_EFFECT_PENDING : 0) | (render_.cpu ? ZP_EFFECT_CPU_FALLBACK : 0) |
                (!render_.activeId ? ZP_EFFECT_INACTIVE : 0),
            render_.result,
            render_.progress,
            0,
            request_.serial,
            completed_,
            request_.serial,
            request_.seedPolicy == ZP_EFFECT_SEED_CONFIGURATION ? seed : request_.seed,
            render_.appliedTime,
            {}};
    return S_OK;
}
void State::Publish(const RenderStatus& state) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    render_ = state;
    completed_ = std::max(completed_, std::min(request_.serial, state.serial));
}
void State::Inactive() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    render_.activeId = 0;
    render_.cpu = false;
    render_.transitionMode = 0;
    render_.progress = 1;
    render_.preparing = false;
}
bool State::Current(std::uint64_t serial) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    RefreshSelection();
    return request_.serial == serial;
}
} // namespace zp::effects
