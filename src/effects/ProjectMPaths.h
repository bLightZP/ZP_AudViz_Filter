#pragma once
#include <windows.h>
#include <filesystem>

extern "C" IMAGE_DOS_HEADER __ImageBase;
namespace zp::effects {
inline constexpr unsigned ProjectMId = 0xD04D0001u;
inline constexpr bool IsProjectM(unsigned id) noexcept {
    return (id & 0x80000000u) != 0;
}
inline std::filesystem::path ModuleFolder() {
    wchar_t path[32768];
    const auto n =
        GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, DWORD(std::size(path)));
    if (!n || n == std::size(path))
        return {};
    return std::filesystem::path(path).parent_path();
}
struct ProjectMPaths {
    std::filesystem::path dll, presets;
    static ProjectMPaths Locate() {
        auto base = ModuleFolder();
        if (base.empty()) return {};
        base /= L"Plugins/projectM";
        return {base / (sizeof(void*) == 8 ? L"x64" : L"x86") / L"ZPAudVizProjectM.dll", base / L"presets"};
    }
};
} // namespace zp::effects
