#pragma once
#include "effects/Catalog.h"
#include <vector>

namespace zp::effects {
enum class ScriptMode { Direct, Feedback, Grid };
struct ScriptProgram {
    ScriptMode mode = ScriptMode::Direct;
    bool tunnelTravel = false;
    std::vector<BYTE> vertex, compose, update, seed;
};
// All published definitions and programs are immutable for the module lifetime.
void ScriptFilterOpened();
void ScriptFilterClosed() noexcept;
bool ScriptWorkerActive() noexcept;
void DiscoverScripts() noexcept;
const Definition* ScriptAt(unsigned index) noexcept;
const Definition* FindScript(unsigned id) noexcept;
unsigned ScriptCount(unsigned* fingerprint = nullptr) noexcept;
const wchar_t* ProjectMPresetPath(unsigned id) noexcept;
HRESULT GetScriptProgram(unsigned id, const ScriptProgram*& program) noexcept;
} // namespace zp::effects
