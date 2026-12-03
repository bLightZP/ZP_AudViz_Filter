#include "effects/Scripts.h"
#include "effects/ProjectMPaths.h"
#include "effects/ScriptCompiler.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace zp::effects {
namespace fs = std::filesystem;
namespace {

struct Script {
    Definition definition{};
    ScriptProgram program;
    fs::path path;
    std::string key;
    std::wstring name;
    std::array<std::wstring, 4> names{L"Scale", L"Detail", L"Emission", L"Palette"};
    std::array<std::wstring, 3> palettes{L"Original", L"Alternate", L"Third"};
    std::array<Parameter, 4> controls{};
    unsigned order = UINT_MAX, metadataHash = 2166136261u;
    std::atomic<HRESULT> result{E_PENDING};
};
using Item = std::shared_ptr<Script>;
struct Library {
    std::mutex scan, mutex;
    std::set<fs::path> seen;
    std::vector<Item> ordered, queue;
    unsigned metadataHash = 0;
    unsigned filterInstances = 0;
    bool running = false, suspended = false;
    std::vector<HANDLE> threads;
    ~Library() {
        for (auto handle : threads)
            CloseHandle(handle);
    }
    bool Busy() {
        threads.erase(std::remove_if(threads.begin(), threads.end(),
                                     [](HANDLE h) {
                                         if (WaitForSingleObject(h, 0) != WAIT_OBJECT_0)
                                             return false;
                                         CloseHandle(h);
                                         return true;
                                     }),
                      threads.end());
        return !threads.empty();
    }
};
using Owner = std::shared_ptr<Library>;
Owner& Storage() {
    static Owner store = std::make_shared<Library>();
    return store;
}
void Require(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
std::string Trim(std::string value) {
    auto i = value.find_first_not_of(" \t\r");
    return i == value.npos ? "" : value.substr(i, value.find_last_not_of(" \t\r") - i + 1);
}
std::vector<std::string> Fields(const std::string& line) {
    std::vector<std::string> fields;
    size_t start = 0;
    for (;;) {
        auto end = line.find('|', start);
        fields.push_back(Trim(line.substr(start, end - start)));
        if (end == line.npos)
            return fields;
        start = end + 1;
    }
}
template <class... T> void Numbers(const std::string& value, T&... fields) {
    std::istringstream input(value);
    input.imbue(std::locale::classic());
    Require(bool((input >> ... >> fields)), "Invalid numeric metadata.");
    input >> std::ws;
    Require(input.eof(), "Unexpected trailing metadata.");
}
std::wstring Label(const std::string& s) {
    Require(!s.empty() && s.size() <= 256 && s.find('\0') == s.npos, "Empty or oversized label.");
    auto n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    Require(n > 0, "Labels must be UTF-8.");
    std::wstring label(n, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), label.data(), n);
    return label;
}
Item Parse(const fs::path& path) {
    Require(fs::file_size(path) <= 1024 * 1024, "Script exceeds 1 MiB.");
    std::ifstream in(path, std::ios::binary);
    Require(bool(in), "Cannot read script.");
    auto s = std::make_shared<Script>();
    auto& d = s->definition;
    d.family = 8;
    d.revision = 1;
    d.parameterCount = 4;
    s->path = path;
    for (unsigned i = 0; i < 3; ++i)
        s->controls[i] = {i + 1, 0, 0, 0, .25f, 2, .01f, 1, 0, nullptr};
    s->controls[3] = {4, 1, 0, 0, 0, 2, 1, 0, 3, nullptr};
    unsigned profileCount = 0, controlCount = 0;
    std::string line;
    std::set<std::string> singles;
    while (std::getline(in, line)) {
        if (line.compare(0, 3, "\xef\xbb\xbf") == 0)
            line.erase(0, 3);
        line = Trim(line);
        if (line.empty() || (line.compare(0, 2, "//") == 0 && line.compare(0, 4, "// @") != 0))
            continue;
        if (line.compare(0, 4, "// @") != 0)
            break;
        for (unsigned char c : line)
            s->metadataHash = (s->metadataHash ^ c) * 16777619u;
        auto space = line.find(' ', 4);
        Require(space != line.npos, "Directive requires a value.");
        auto tag = line.substr(4, space - 4);
        auto f = Fields(line.substr(space + 1));
        Require(tag == "control" || tag == "profile" || singles.insert(tag).second, "Duplicate directive.");
        if (tag == "effect") {
            Require(f.size() == 2, "Expected @effect ID | Name.");
            Numbers(f[0], d.id);
            Require(d.id > 1 && d.id < 0x80000000u, "ID must be between 2 and 2147483647.");
            s->name = Label(f[1]);
        } else if (tag == "mode" && f.size() == 1) {
            Require(f[0] == "direct" || f[0] == "feedback" || f[0] == "grid", "Unknown rendering mode.");
            if (f[0] == "feedback")
                s->program.mode = ScriptMode::Feedback;
            if (f[0] == "grid")
                s->program.mode = ScriptMode::Grid;
        } else if (tag == "catalog" && f.size() == 1) {
            Numbers(f[0], s->order, d.family, d.revision);
            Require(d.family >= 1 && d.family <= 8 && d.revision > 0, "Invalid family or revision.");
        } else if (tag == "travel" && f.size() == 1 && f[0] == "tunnel") {
            s->program.tunnelTravel = true;
        } else if (tag == "palettes" && f.size() == 3) {
            for (unsigned i = 0; i < 3; ++i)
                s->palettes[i] = Label(f[i]);
        } else if (tag == "control" && f.size() == 2) {
            Require(controlCount < 4, "Expected four controls.");
            auto& a = s->controls[controlCount];
            Numbers(f[0], a.id, a.type, a.flags, a.unit, a.minimum, a.maximum, a.step, a.initial,
                    a.enumCount);
            Require(a.id && a.type <= 1 && a.flags <= 1 && std::isfinite(a.minimum) &&
                        std::isfinite(a.maximum) && std::isfinite(a.step) && std::isfinite(a.initial) &&
                        a.step > 0 && a.minimum <= a.initial && a.initial <= a.maximum,
                    "Invalid control range.");
            if (a.type)
                Require(a.step == 1 && a.initial == std::floor(a.initial) &&
                            a.minimum == std::floor(a.minimum) && a.maximum == std::floor(a.maximum),
                        "Integer control requires integral values and step 1.");
            for (unsigned i = 0; i < controlCount; ++i)
                Require(s->controls[i].id != a.id, "Duplicate control ID.");
            s->names[controlCount++] = Label(f[1]);
        } else if (tag == "profile" && f.size() == 1) {
            Require(profileCount < 3, "Expected three quality profiles.");
            auto& p = d.profiles[profileCount++];
            Numbers(f[0], p.width, p.height, p.raySteps, p.iterations, p.particles, p.substeps, p.gpuBytes,
                    p.cpuBytes);
            Require(p.width <= 16384 && p.height <= 16384 && bool(p.width) == bool(p.height) &&
                        p.raySteps <= 256 && p.iterations <= 96 && p.particles <= 65536 && p.substeps <= 4 &&
                        p.gpuBytes >= 4096 && p.gpuBytes <= 128ull * 1024 * 1024 &&
                        p.cpuBytes <= 16ull * 1024 * 1024,
                    "Invalid quality profile.");
        } else
            throw std::runtime_error("Unknown or malformed directive: " + tag);
    }
    Require(d.id && (controlCount == 0 || controlCount == 4) && (profileCount == 0 || profileCount == 3),
            "A script needs @effect; custom controls/profiles must be complete.");
    auto& palette = s->controls.back();
    Require(palette.type == 1 && palette.minimum == 0 && palette.maximum == 2 && palette.enumCount == 3,
            "The fourth control must be a three-value palette.");
    if (!profileCount) {
        for (unsigned i = 0; i < 3; ++i)
            d.profiles[i] = {640u << i, 360u << i, 32, 12, 0, 4, 96ull << 20, 1ull << 20};
    }
    d.flags = ZP_EFFECT_READY | (s->program.mode == ScriptMode::Direct ? 0u : ZP_EFFECT_STATEFUL);
    s->key = "N" + std::to_string(d.id);
    d.key = s->key.c_str();
    d.name = s->name.c_str();
    d.parameters = s->controls.data();
    d.paletteParameter = palette.id;
    for (unsigned i = 0; i < 4; ++i)
        s->controls[i].name = s->names[i].c_str();
    for (unsigned i = 0; i < 3; ++i)
        d.palettes[i] = s->palettes[i].c_str();
    return s;
}
struct Job {
    Owner owner;
    HMODULE module;
};
HMODULE CompileQueue(void* context) {
    std::unique_ptr<Job> job(static_cast<Job*>(context));
    const auto thread = GetCurrentThread();
    SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        Item item;
        {
            std::lock_guard lock(job->owner->mutex);
            auto& queue = job->owner->queue;
            if (queue.empty() || job->owner->suspended) {
                job->owner->running = false;
                break;
            }
            item = queue.front();
            queue.erase(queue.begin());
        }
        HRESULT result = E_FAIL;
        try {
            result = CompileScript(item->path, item->program);
        } catch (const std::exception& e) {
            ScriptDiagnostic(item->path, e.what());
        } catch (...) {
            ScriptDiagnostic(item->path, "Unexpected compiler failure.");
        }
        item->result.store(result, std::memory_order_release);
    }
    return job->module;
}
DWORD WINAPI Work(void* context) {
    // Destroy all C++ locals before the final release. A host may already have dropped its reference.
    FreeLibraryAndExitThread(CompileQueue(context), 0);
}
// Keep the thread handle until actual exit, including the module-reference release.
void Start(const Owner& store) {
    if (store->running || store->suspended || store->queue.empty())
        return;
    auto job = std::make_unique<Job>(Job{store, nullptr});
    store->Busy();
    store->threads.reserve(store->threads.size() + 1);
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&__ImageBase),
                           &job->module)) {
        auto thread = CreateThread(nullptr, 0, Work, job.get(), 0, nullptr);
        if (thread) {
            job.release();
            store->threads.push_back(thread);
            store->running = true;
            return;
        }
        FreeLibrary(job->module);
    }
    for (auto& item : store->queue)
        item->result.store(E_FAIL);
    store->queue.clear();
}
void Scan() {
    auto store = Storage();
    std::lock_guard scanning(store->scan);
    wchar_t buf[32768];
    const auto length =
        GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), buf, DWORD(std::size(buf)));
    if (!length || length >= std::size(buf))
        return;
    auto root = fs::path(buf).parent_path() / L"VizEffects";
    std::error_code ec;
    std::vector<fs::path> paths;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& path = it->path();
        if (_wcsicmp(path.extension().c_str(), L".hlsl") || store->seen.count(path))
            continue;
        auto attrs = GetFileAttributesW(path.c_str());
        if (!(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            paths.push_back(path);
    }
    std::sort(paths.begin(), paths.end());
    std::vector<Item> batch;
    for (auto& path : paths) {
        store->seen.insert(path);
        try {
            batch.push_back(Parse(path));
        } catch (const std::exception& e) {
            ScriptDiagnostic(path, e.what());
        }
    }
    std::stable_sort(batch.begin(), batch.end(), [](auto& a, auto& b) { return a->order < b->order; });
    const auto pack = ProjectMPaths::Locate();
    if (fs::is_regular_file(pack.dll, ec)) {
        std::vector<fs::path> presets;
        for (fs::directory_iterator it(pack.presets, ec), end; !ec && it != end; it.increment(ec)) {
            const auto& path = it->path();
            if (_wcsicmp(path.extension().c_str(), L".milk") || store->seen.count(path)) continue;
            auto attrs = GetFileAttributesW(path.c_str());
            if (!(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) presets.push_back(path);
        }
        std::sort(presets.begin(), presets.end());
        for (const auto& path : presets) {
            const auto filename = path.filename().wstring();
            unsigned id = ProjectMId;
            if (_wcsicmp(filename.c_str(), L"Resonant Tide.milk")) {
                // HLSL IDs occupy the lower 31 bits. Use the filename, not the
                // installation path or scan order, to remember a user's preset.
                std::wstring folded(filename.size(), L' ');
                if (!LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, filename.data(), int(filename.size()),
                                   folded.data(), int(folded.size()), nullptr, nullptr, 0)) continue;
                unsigned hash = 2166136261u;
                for (auto ch : folded) hash = (hash ^ unsigned(ch)) * 16777619u;
                id = 0x80000000u | (hash & 0x3fffffffu);
            }
            auto item = std::make_shared<Script>();
            item->path = path;
            item->name = path.stem().wstring() + L" (projectM)";
            item->key = "M" + std::to_string(id);
            item->controls[0] = {1, ZP_EFFECT_FLOAT, 0, 0, .25f, 2, .01f, 1, 0, L"Audio gain"};
            item->definition = {id, 9, 1, ZP_EFFECT_READY | ZP_EFFECT_STATEFUL, item->key.c_str(),
                                item->name.c_str(), item->controls.data(), 1, 0, {}, {}};
            item->metadataHash = id;
            batch.push_back(item);
            store->seen.insert(path);
        }
    }
    std::vector<Item> duplicates;
    {
        std::lock_guard lock(store->mutex);
        for (auto& item : batch) {
            if (std::any_of(store->ordered.begin(), store->ordered.end(),
                            [&](auto& old) { return old->definition.id == item->definition.id; })) {
                duplicates.push_back(item);
                continue;
            }
            store->ordered.push_back(item);
            if (!IsProjectM(item->definition.id)) store->queue.push_back(item);
            store->metadataHash = (store->metadataHash ^ item->metadataHash) * 16777619u;
        }
        Start(store);
    }
    for (auto& item : duplicates)
        ScriptDiagnostic(item->path, "Duplicate effect ID.");
}
Library& Current() {
    static const bool initialized = [] {
        DiscoverScripts();
        return true;
    }();
    (void)initialized;
    return *Storage();
}
} // namespace
void ScriptFilterOpened() {
    auto store = Storage();
    std::lock_guard lock(store->mutex);
    store->suspended = false;
    Start(store);
    ++store->filterInstances;
}
void ScriptFilterClosed() noexcept {
    auto& store = *Storage();
    std::lock_guard lock(store.mutex);
    // Finish the current shader, leaving queued work for a later graph if the host keeps the DLL loaded.
    if (--store.filterInstances == 0) store.suspended = true;
}
bool ScriptWorkerActive() noexcept {
    try {
        auto& s = *Storage();
        std::lock_guard lock(s.mutex);
        return s.Busy();
    } catch (...) {
        return true;
    }
}
void DiscoverScripts() noexcept {
    try {
        Scan();
    } catch (...) {
    }
}
const Definition* ScriptAt(unsigned i) noexcept {
    auto& s = Current();
    std::lock_guard lock(s.mutex);
    return i < s.ordered.size() ? &s.ordered[i]->definition : nullptr;
}
const Definition* FindScript(unsigned id) noexcept {
    auto& s = Current();
    std::lock_guard lock(s.mutex);
    for (auto& item : s.ordered)
        if (item->definition.id == id)
            return &item->definition;
    return nullptr;
}
unsigned ScriptCount(unsigned* fingerprint) noexcept {
    auto& s = Current();
    std::lock_guard lock(s.mutex);
    if (fingerprint)
        *fingerprint = s.metadataHash;
    return static_cast<unsigned>(s.ordered.size());
}
const wchar_t* ProjectMPresetPath(unsigned id) noexcept {
    auto& s = Current();
    std::lock_guard lock(s.mutex);
    for (auto& item : s.ordered)
        if (item->definition.id == id && IsProjectM(id)) return item->path.c_str();
    return nullptr;
}
HRESULT GetScriptProgram(unsigned id, const ScriptProgram*& program) noexcept {
    program = nullptr;
    if (IsProjectM(id)) return ZP_E_EFFECT_NOT_AVAILABLE;
    auto& s = Current();
    std::lock_guard lock(s.mutex);
    for (auto& item : s.ordered)
        if (item->definition.id == id) {
            const auto hr = item->result.load(std::memory_order_acquire);
            if (hr == S_OK)
                program = &item->program;
            if (hr == E_PENDING) {
                auto pos = std::find(s.queue.begin(), s.queue.end(), item);
                if (pos != s.queue.end())
                    std::rotate(s.queue.begin(), pos, pos + 1);
            }
            return hr;
        }
    return ZP_E_EFFECT_NOT_AVAILABLE;
}
} // namespace zp::effects
