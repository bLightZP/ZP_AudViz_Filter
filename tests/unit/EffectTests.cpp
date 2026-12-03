#include "effects/ProjectMPaths.h"
#include "effects/Scripts.h"
#include "effects/State.h"
#include "effects/Conditioning.h"
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
using namespace zp::effects;
namespace {
void Check(bool ok, const char* text) {
    if (!ok)
        throw std::runtime_error(text);
}
} // namespace
int main() {
    ScriptFilterOpened();
    int result = 0;
    try {
        const auto& ribbon = *Find(ZP_EFFECT_RIBBON);
        Tuning stored{ribbon.id, ZP_EFFECT_HIGH, 4};
        stored.controls[0] = {ribbon.parameters[2].id, 2.0f};
        stored.controls[1] = {0xffffffffu, 1.0f}; // Retired script control.
        stored.controls[2] = {ribbon.parameters[0].id, 1.5f};
        stored.controls[3] = {ribbon.parameters[1].id, std::numeric_limits<float>::quiet_NaN()};
        const auto restored = State(stored).Snapshot(17);
        Check(restored.values[0] == 1.5f && restored.values[1] == ribbon.parameters[1].initial &&
              restored.values[2] == 2.0f && restored.quality == ZP_EFFECT_HIGH && restored.custom &&
              restored.serial == 0 && restored.seed == 17, "recover valid controls by ID across schema changes");
        MusicResponse replay;
        zp::analysis::Features hit{};
        hit.rmsLeft = hit.rmsRight = .45f;
        hit.bass = .45f;
        replay.Update({}, .033f, true);
        replay.Update(hit, .033f, false);
        const auto firstMark = replay.strikes[0];
        Check(firstMark[0] == 0 && firstMark[1] > .16f && replay.strikes[2][1] == 0,
              "bass attack creates a bass mark on its own frame");
        replay.Update({}, 0, false);
        Check(replay.strikes[0] == firstMark, "pause preserves event positions");
        for (unsigned i = 0; i < 10; ++i)
            replay.Update({}, .033f, false);
        replay.Update(hit, .033f, false);
        Check(replay.strikes[0][0] == 0 && replay.strikes[0][2] > .3f && replay.strikes[0][3] == firstMark[1],
              "a second hit retains the travelling mark from the previous hit");
        replay.Update({}, .033f, true);
        Check(replay.strikes[0][1] == 0 && replay.strikes[0][3] == 0, "seek clears both marks");
        MusicResponse quiet, loud, sustained, mellow;
        zp::analysis::Features soft{}, strong{}, held{}, gentle{};
        soft.rmsLeft = soft.rmsRight = .008f;
        soft.bass = .004f; soft.mid = .003f; soft.treble = .0005f;
        strong.rmsLeft = strong.rmsRight = .22f;
        strong.bass = .15f; strong.mid = .08f; strong.treble = .024f;
        for(unsigned i=0;i<32;++i) strong.bands[i]=i<10 ? strong.bass/std::sqrt(10.0f) :
            i<24 ? strong.mid/std::sqrt(14.0f) : strong.treble/std::sqrt(8.0f);
        held = strong;
        held.onset = .18f; // A persistent flux floor is not a sequence of attacks.
        gentle.rmsLeft = gentle.rmsRight = .10f;
        gentle.bass = .02f; gentle.mid = .11f; gentle.treble = .00008f;
        float loudDrive = 0, gentleDrive = 0;
        for (unsigned i = 0; i < 240; ++i) {
            strong.onset = i % 30 < 3 ? .25f : .015f;
            gentle.onset = strong.onset;
            quiet.Update(soft, 1.0f / 60, i == 0);
            loud.Update(strong, 1.0f / 60, i == 0);
            sustained.Update(held, 1.0f / 60, i == 0);
            mellow.Update(gentle, 1.0f / 60, i == 0);
            loudDrive += loud.drive;
            gentleDrive += mellow.drive;
        }
        Check(gentleDrive < loudDrive * .65f, "gentle note attacks retain calmer motion than dense percussion");
        Check(loud.levels[0] > .65f && loud.levels[2] > .5f && loud.energy > .65f,
              "realistic music amplitudes fill useful visual ranges");
        Check(quiet.energy < .02f && quiet.drive < .02f && quiet.levels[2] < .01f,
              "quiet music is not normalized into energetic motion");
        Check(sustained.punch < .08f && sustained.drive < .16f,
              "loud sustained notes do not manufacture rhythmic accents");
        strong.onset = .4f;
        loud.Update(strong, .033f, false);
        Check(loud.punch > .3f && loud.drive > sustained.drive,
              "musical transient produces a structural motion accent");
        const auto pausedLevels = loud.levels;
        const float pausedDrive = loud.drive;
        loud.Update({}, 0, false);
        Check(loud.levels == pausedLevels && loud.drive == pausedDrive, "paused response freezes");
        for (unsigned i = 0; i < 240; ++i) loud.Update({}, 1.0f/60, false);
        Check(loud.levels[0] < .001f && loud.drive < .001f, "silence settles without AGC pumping");
        strong.bass = strong.treble = strong.onset = NAN;
        strong.rmsLeft = INFINITY;
        loud.Update(strong, INFINITY, true);
        Check(std::isfinite(loud.energy) && std::isfinite(loud.punch) && std::isfinite(loud.drive),
              "nonfinite response input remains bounded");
        MusicResponse steady, transient, lowLevel;
        zp::analysis::Features base{};
        base.rmsLeft=base.rmsRight=.05f; base.bands.fill(.008f);
        for(unsigned i=0;i<120;++i) {
            steady.Update(base,1.0f/60,i==0); transient.Update(base,1.0f/60,i==0);
            auto quietBase=base;quietBase.rmsLeft=quietBase.rmsRight=.005f;
            for(auto& b:quietBase.bands)b*=.1f;
            lowLevel.Update(quietBase,1.0f/60,i==0);
        }
        auto strike=base;strike.rmsLeft=strike.rmsRight=.16f;
        for(unsigned i=0;i<10;++i)strike.bands[i]*=5;
        transient.Update(strike,1.0f/60,false);
        Check(transient.accents[0]>.4f && transient.accents[1]<.08f && transient.accents[2]<.08f,
              "bass attack has a strong independent articulation");
        auto quietStrike=strike;quietStrike.rmsLeft=quietStrike.rmsRight=.008f;
        for(auto& b:quietStrike.bands)b*=.05f;
        lowLevel.Update(quietStrike,1.0f/60,false);
        Check(lowLevel.accents[0]<.04f,"quiet attacks cannot normalize into large movement");
        const auto frozen=transient.accents;
        transient.Update({},0,false);
        Check(transient.accents==frozen,"pause freezes articulation");
        transient.Update(strike,1.0f/60,true);
        Check(transient.accents==std::array<float,3>{},"seek clears transient memory without a false beat");
        Check(steady.accents[0]<.01f && steady.accents[1]<.01f && steady.accents[2]<.01f,
              "sustained spectrum does not invent percussion");
        PulseGate gate;
        gate.Update(.31f, 0, true);
        Check(gate.Age() == 0, "onset rising threshold");
        for (unsigned i = 0; i < 120; ++i)
            gate.Update(i % 2 ? .31f : .29f, 1.0f / 60, false);
        Check(gate.Age() > 1.9f, "onset hysteresis rejects threshold jitter");
        gate.Update(.1f, .01f, false);
        gate.Update(.4f, .01f, false);
        Check(gate.Age() == 0, "onset rearms below lower threshold");
        gate.Update(.1f, 0, false);
        gate.Update(.5f, 0, false);
        Check(gate.Age() == 0, "paused onset cannot consume minimum interval");
        for (unsigned i = 0; i < 10; ++i)
            gate.Update(.5f, .01f, false);
        Check(gate.Age() > .09f && gate.Age() < .11f, "onset refractory interval");
        gate.Update(std::numeric_limits<float>::quiet_NaN(), INFINITY, false);
        Check(std::isfinite(gate.Value()), "nonfinite onset conditioning");
        unsigned pluginCount = 0;
        for (unsigned index = 1; index < Count(); ++index) {
            const auto* d = At(index);
            if (d && IsProjectM(d->id)) {
                ++pluginCount;
                Check(d->family == 9 && d->parameterCount == 1 && !d->paletteParameter, "projectM catalog metadata");
                continue;
            }
            Check(d && Find(d->id) == d && d->parameterCount == 4 && d->family >= 1 && d->family <= 8,
                  "planned metadata");
            for (const auto& p : d->profiles)
                Check(p.gpuBytes <= 128ull * 1024 * 1024 && p.cpuBytes <= 16ull * 1024 * 1024,
                      "declared budgets");
        }
        Check(PlannedCount() == 15 + pluginCount && Count() == 16 + pluginCount && At(0)->id == ZP_EFFECT_RIBBON, "15 native identities plus ribbon");
        for (unsigned id : {1001u, 1002u, 1003u, 1004u, 1008u, 1010u, 1011u, 1012u, 1018u, 1019u, 1020u, 1021u, 1022u, 1025u, 1027u, 1028u, 1030u, 1031u, 1052u, 1061u, 1093u})
            Check(!Find(id, true), "retired shader is absent from catalog");
        WCHAR text[32];
        unsigned required = 0;
        std::fill(std::begin(text), std::end(text), WCHAR(0x5555));
        Check(CopyName(L"Ribbon", text, 2, &required) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) &&
                  required == 7 && text[0] == 0x5555,
              "bounded UTF16 ownership");
        State state;
        const auto initial = state.Snapshot(456);
        Check(initial.seed == 456 && initial.id == 1 && !initial.custom, "legacy startup state");
        std::uint64_t serial = 99;
        ZPEffectSelection selection{sizeof(selection), 1, 1, 1, 1500, ZP_EFFECT_SEED_EXPLICIT, {}, 123, 0};
        Check(SUCCEEDED(state.Select(&selection, &serial)) && serial == 1, "queued selection");
        ZPEffectParameterBatch batch{sizeof(batch), 1, 1, 2, 1, {}};
        ZPEffectParameterValue values[] = {{1, 0, .7f, 0}, {2, 0, .4f, 0}};
        Check(SUCCEEDED(state.Set(&batch, values, &serial)) && serial == 2, "atomic parameter batch");
        Check(state.Snapshot(1).reset, "pending reset survives coalesced parameter updates");
        const auto good = state.Snapshot(1);
        values[1].value = std::numeric_limits<float>::quiet_NaN();
        batch.expectedRevision = 2;
        Check(state.Set(&batch, values, &serial) == E_INVALIDARG && state.Snapshot(1).serial == 2 &&
                  state.Snapshot(1).values == good.values,
              "invalid batch has no partial updates");
        values[1].value = .3f;
        batch.expectedRevision = 1;
        Check(state.Set(&batch, values, &serial) == ZP_E_EFFECT_STALE, "stale batch");
        batch.expectedRevision = 2;
        values[1].id = 1;
        Check(state.Set(&batch, values, &serial) == E_INVALIDARG, "duplicate parameter rejected");
        selection.effectId = UINT32_MAX;
        selection.expectedRevision = ZP_EFFECT_ANY_REVISION;
        Check(state.Select(&selection, &serial) == ZP_E_EFFECT_NOT_AVAILABLE && state.Snapshot(1).serial == 2,
              "unknown effect retains valid state");
        state.Publish({1, 1, 0, 1, S_OK, 2, 123, false});
        Check(!state.Snapshot(1).reset, "completed reset does not repeat");
        state.Publish({1, 1, 0, 1, S_OK, 2, 123, false, true});
        ZPEffectStatus preparing{};
        preparing.size = sizeof(preparing);
        preparing.version = 1;
        state.Status(&preparing, 1);
        Check((preparing.flags & ZP_EFFECT_PENDING) && preparing.pendingId == 1,
              "fresh-session preparation remains visible after an earlier completion");
        state.Publish({1, 1, 0, 1, S_OK, 2, 123, false});
        batch.count = 1;
        values[0].value = .9f;
        Check(SUCCEEDED(state.Set(&batch, values, &serial)) && serial == 3 && !state.Snapshot(1).reset,
              "continuous update keeps history");
        std::uint64_t revision = 100;
        ZPEffectParameterValue output[8]{};
        Check(state.Values(1, &revision, output, 0, &required) ==
                      HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) &&
                  revision == 100 && required == 3,
              "parameter query leaves caller values unchanged");
        Check(state.Values(1, &revision, output, 8, &required) == S_OK && revision == 3 &&
                  output[0].value == .9f,
              "requested parameter snapshot");
        Check(state.Defaults(1, 2, &serial) == ZP_E_EFFECT_STALE, "stale defaults rejected");
        Check(SUCCEEDED(state.Defaults(1, 3, &serial)) && state.Snapshot(1).values[0] == 1,
              "defaults queued atomically");
        ZPEffectStatus status{};
        status.size = sizeof(status);
        status.version = 1;
        state.Status(&status, 77);
        Check(status.requestedSerial == 4 && status.completedSerial == 2 && status.pendingId == 1 &&
                  status.seed == 123,
              "pending/completed distinction");
        state.Inactive();
        state.Status(&status, 77);
        Check(status.activeId == 0 && (status.flags & ZP_EFFECT_INACTIVE),
              "inactive status does not pretend GPU rendering");
        std::puts(
            "PASS: effect schema, identity, bounded metadata, atomic revisions and latest-request state");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        result = 1;
    }
    // Match the production DLL unload contract before the test EXE tears down its CRT.
    ScriptFilterClosed();
    const auto deadline = GetTickCount64() + 30000;
    while (ScriptWorkerActive() && GetTickCount64() < deadline) Sleep(1);
    if (ScriptWorkerActive()) {
        std::fputs("FAIL: shader worker did not exit\n", stderr);
        return 1;
    }
    return result;
}
