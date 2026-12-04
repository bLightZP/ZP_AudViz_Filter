#pragma once
#include "effects/Scripts.h"
#include <filesystem>
#include <string>
namespace zp::effects {
std::filesystem::path ShaderCache();
void WriteNewFile(const std::filesystem::path& path, const void* bytes, DWORD size);
void CopyShaderIncludes(const std::filesystem::path& source, const std::filesystem::path& destination);
void ScriptDiagnostic(const std::filesystem::path& file, const std::string& reason) noexcept;
HRESULT CompileScript(const std::filesystem::path& file, ScriptProgram& program);
} // namespace zp::effects
