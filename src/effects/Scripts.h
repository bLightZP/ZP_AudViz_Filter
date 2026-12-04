#pragma once
#include "effects/Catalog.h"
#include <vector>
#include <memory>

namespace zp::effects {
enum class ScriptMode { Direct, Feedback, Grid };
struct ScriptProgram {
    ScriptMode mode = ScriptMode::Direct;
    bool tunnelTravel = false;
    std::vector<BYTE> vertex, compose, update, seed;
};
// Definitions remain valid for the module lifetime. Renderers share ownership of compiled bytecode.
void ScriptFilterOpened();
void ScriptFilterClosed() noexcept;
bool ScriptWorkerActive() noexcept;
void DiscoverScripts() noexcept;
const Definition* ScriptAt(unsigned index) noexcept;
const Definition* FindScript(unsigned id) noexcept;
unsigned ScriptCount(unsigned* fingerprint = nullptr) noexcept;
const wchar_t* ProjectMPresetPath(unsigned id) noexcept;
HRESULT GetScriptProgram(unsigned id, std::shared_ptr<const ScriptProgram>& program, const Definition** definition = nullptr) noexcept;
} // namespace zp::effects
