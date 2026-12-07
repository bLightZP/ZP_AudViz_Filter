#include "effects/EffectLibrary.h"
#include "effects/ProjectMPaths.h"
#include "effects/ScriptCompiler.h"
#include <objbase.h>
#include <sddl.h>
#include <algorithm>
#include <fstream>
#include <set>
#include <stdexcept>

namespace zp::effects {
namespace fs = std::filesystem;
namespace {
constexpr DWORD maxOrderBytes = 4 * 1024 * 1024;
constexpr wchar_t orderFile[] = L"effect-order.bin";
bool Directory(const fs::path& path) {
    const auto attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES &&
           (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
}
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
// Open the directory itself, without following a junction, and pin its name during I/O.
bool PinDirectory(const fs::path& path, Handle& guard) {
    guard.value = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    return guard.value != INVALID_HANDLE_VALUE && GetFileInformationByHandle(guard.value, &info) &&
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
}
void EnsureSharedFolder(const fs::path& root) {
    if (Directory(root)) return;
    // Same ACL as NSIS. Users may create entries here and modify descendants.
    // Only administrators and SYSTEM may change or remove the library root.
    PSECURITY_DESCRIPTOR sd{};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1200af;;;BU)(A;OICIIO;0x1301bf;;;BU)",
        SDDL_REVISION_1, &sd, nullptr)) throw std::runtime_error("Cannot set shared library permissions.");
    SECURITY_ATTRIBUTES sa{sizeof(sa), sd, FALSE};
    const BOOL created = CreateDirectoryW(root.c_str(), &sa);
    const DWORD error = created ? ERROR_SUCCESS : GetLastError();
    LocalFree(sd);
    if (error != ERROR_SUCCESS && error != ERROR_ALREADY_EXISTS)
        throw std::runtime_error("Cannot create the system effects folder. Run the filter installer to set up the shared library.");
}
// File locking covers both filter architectures, including hosts in separate Windows sessions.
// Closing the handle releases the lock if a host terminates during an import.
struct LibraryLock {
    Handle directory, file;
    explicit LibraryLock(const fs::path& root) {
        if (root.empty()) throw std::runtime_error("Windows did not provide the system application data folder.");
        EnsureSharedFolder(root);
        if (!PinDirectory(root, directory)) throw std::runtime_error("The shared effects folder is unavailable.");
        file.value = CreateFileW((root / L"library.lock").c_str(), GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        OVERLAPPED offset{};
        if (file.value == INVALID_HANDLE_VALUE || !LockFileEx(file.value, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &offset))
            throw std::runtime_error("Cannot write to your shared effects folder.");
    }
};
std::wstring NewKey() {
    GUID guid{};
    wchar_t buf[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, buf, _countof(buf)))
        throw std::runtime_error("Windows could not create an import folder name.");
    return buf;
}
// Managed imports contain flat files only. Never descend into an unexpected directory.
struct Staging {
    fs::path path;
    ~Staging() {
        if (path.empty()) return;
        {
            Handle pin;
            if (!PinDirectory(path, pin)) return;
            std::error_code ec;
            for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
                DeleteFileW(it->path().c_str());
        }
        RemoveDirectoryW(path.c_str());
    }
};
std::wstring ErrorText(const std::exception& e) {
    if (const auto* error = dynamic_cast<const fs::filesystem_error*>(&e)) {
        wchar_t message[512]{};
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error->code().value(),
                       0, message, _countof(message), nullptr);
        return std::wstring(L"Could not update the effect library. ") + message;
    }
    const std::string text(e.what());
    return {text.begin(), text.end()};
}
}
fs::path SharedEffects() {
    wchar_t buf[32768];
    const auto n = GetEnvironmentVariableW(L"ProgramData", buf, _countof(buf));
    if (!n || n >= _countof(buf) || !fs::path(buf).is_absolute()) return {};
    return fs::path(buf) / L"ZP AudViz Effects";
}
fs::path HiddenSample(const fs::path& root, unsigned id) {
    return root / (L"hidden-" + std::to_wstring(id) + L".off");
}
bool IsImportFolder(const fs::path& path) {
    const auto name = path.filename().wstring();
    return name.size() == 38 && name.front() == L'{' && name.back() == L'}' && Directory(path);
}
bool ReadEffectOrder(const fs::path& root, std::vector<unsigned>& ids) {
    ids.clear();
    static_assert(sizeof(unsigned) == 4);
    Handle file{CreateFileW((root / orderFile).c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.value, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) return false;
    // An invalid file falls back to discovery order and can be replaced by the next move.
    if (info.nFileSizeHigh || info.nFileSizeLow > maxOrderBytes || info.nFileSizeLow % sizeof(unsigned))
        return true;
    std::vector<unsigned> saved(info.nFileSizeLow / sizeof(unsigned));
    DWORD bytes{};
    if (!saved.empty() && (!ReadFile(file.value, saved.data(), info.nFileSizeLow, &bytes, nullptr) ||
                           bytes != info.nFileSizeLow)) return false;
    ids.swap(saved);
    return true;
}
std::wstring MoveEffect(unsigned id, LibraryMove move, bool& changed) {
    changed = false;
    try {
        const auto root = SharedEffects();
        LibraryLock lock(root);
        DiscoverScripts();
        std::vector<unsigned> visible;
        const auto count = Count();
        for (unsigned i = 0; i < count; ++i) {
            const auto* entry = At(i);
            if (!entry) return L"The library changed. Try moving the effect again.";
            visible.push_back(entry->id);
        }
        const auto row = std::find(visible.begin(), visible.end(), id);
        if (row == visible.end()) return L"This effect is no longer in the shared library.";
        const bool earlier = move == LibraryMove::Top || move == LibraryMove::Up;
        if (earlier ? row == visible.begin() : row + 1 == visible.end()) return {};

        // Retain slots for effects unavailable to this host, including an optional projectM installation.
        std::vector<unsigned> saved;
        if (!ReadEffectOrder(root, saved)) return L"Could not read the shared effect order.";
        std::set<unsigned> seen;
        std::vector<unsigned> order;
        for (const auto& list : {&saved, &visible})
            for (unsigned entry : *list)
                if (entry && seen.insert(entry).second) order.push_back(entry);
        const auto from = std::find(order.begin(), order.end(), id);
        if (earlier) {
            const auto to = move == LibraryMove::Top ? order.begin() : std::find(order.begin(), from, *(row - 1));
            if (to == from) return L"The library changed. Try moving the effect again.";
            std::rotate(to, from, from + 1);
        } else {
            const auto to = move == LibraryMove::Bottom ? order.end() - 1 : std::find(from + 1, order.end(), *(row + 1));
            if (to == order.end()) return L"The library changed. Try moving the effect again.";
            std::rotate(from, from + 1, to + 1);
        }
        if (order.size() > maxOrderBytes / sizeof(unsigned)) return L"The effect order is too large to save.";
        const auto temp = root / (L"order-" + NewKey() + L".tmp");
        try {
            WriteNewFile(temp, order.data(), static_cast<DWORD>(order.size() * sizeof(unsigned)));
            if (!MoveFileExW(temp.c_str(), (root / orderFile).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("Could not save the shared effect order.");
        } catch (...) {
            DeleteFileW(temp.c_str());
            throw;
        }
        changed = true;
        DiscoverScripts();
        return {};
    } catch (const std::exception& e) { return ErrorText(e); }
}
std::wstring ImportEffect(const fs::path& source, unsigned& id) {
    try {
        const auto root = SharedEffects();
        LibraryLock lock(root);
        const auto key = NewKey();
        const auto temp = root / (L"import-" + key);
        if (!fs::create_directory(temp)) return L"Could not create an import folder.";
        Staging stage{temp};
        // Publish only a complete copy. Discovery ignores staging folders, even in another host.
        const auto file = temp / source.filename();
        if (!fs::is_regular_file(source) || fs::file_size(source) > 1024 * 1024)
            return L"Choose an effect script no larger than 1 MiB.";
        unsigned candidate;
        {
            Handle pin;
            if (!PinDirectory(temp, pin)) return L"Could not open the import folder.";
            std::ifstream in(source, std::ios::binary | std::ios::ate);
            const auto n = in.tellg();
            if (n <= 0 || n > 1024 * 1024) return L"Cannot read the effect file.";
            std::vector<char> bytes(static_cast<size_t>(n));
            if (!in.seekg(0).read(bytes.data(), n)) return L"Cannot read the effect file.";
            WriteNewFile(file, bytes.data(), static_cast<DWORD>(bytes.size()));
            candidate = ReadEffectId(file);
            DiscoverScripts();
            if (!EffectFile(candidate).empty())
                return L"An effect with this ID or MilkDrop filename is already in the shared library.";
            // Adding a previously hidden factory file restores the installed copy, so subsequent
            // installer updates still reach it. A different source with the same ID is imported.
            const auto shared = IsProjectM(candidate) ? ProjectMPaths::Locate().presets : ModuleFolder() / L"VizEffects";
            const auto marker = HiddenSample(root, candidate);
            std::error_code ec;
            if (fs::exists(marker) && fs::equivalent(source, shared / source.filename(), ec)) {
                fs::remove(marker);
                DiscoverScripts();
                id = candidate;
                return {};
            }
            if (!IsProjectM(candidate)) CopyShaderIncludes(source, temp);
        }
        fs::rename(temp, root / key);
        stage.path.clear();
        DiscoverScripts();
        id = candidate;
        return {};
    } catch (const std::exception& e) { return ErrorText(e); }
}
std::wstring RemoveEffect(unsigned id) {
    if (id == ZP_EFFECT_RIBBON) return L"The built-in effect is always available.";
    try {
        const auto root = SharedEffects();
        LibraryLock lock(root);
        DiscoverScripts();
        const auto file = EffectFile(id);
        if (file.empty()) return L"This effect is no longer in the shared library.";
        const auto folder = file.parent_path();
        if (folder.parent_path() == root && IsImportFolder(folder)) {
            const auto trash = root / (L"removed-" + NewKey());
            fs::rename(folder, trash);
            Staging discard{trash};
        } else {
            const auto marker = HiddenSample(root, id);
            Handle hidden{CreateFileW(marker.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, nullptr)};
            if (hidden.value == INVALID_HANDLE_VALUE) return L"Could not save your choice to hide this installed effect.";
        }
        DiscoverScripts();
        return {};
    } catch (const std::exception& e) { return ErrorText(e); }
}
}
