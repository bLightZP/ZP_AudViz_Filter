#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace zp::effects {
std::filesystem::path SharedEffects();
std::filesystem::path HiddenSample(const std::filesystem::path& root, unsigned id);
bool IsImportFolder(const std::filesystem::path& path);
unsigned ReadEffectId(const std::filesystem::path& source);
std::filesystem::path EffectFile(unsigned id);
// An empty result means success. Library changes take effect independently of property-page Apply.
std::wstring ImportEffect(const std::filesystem::path& source, unsigned& id);
std::wstring RemoveEffect(unsigned id);
enum class LibraryMove { Top, Up, Down, Bottom };
bool ReadEffectOrder(const std::filesystem::path& root, std::vector<unsigned>& ids);
std::wstring MoveEffect(unsigned id, LibraryMove move, bool& changed);
}
