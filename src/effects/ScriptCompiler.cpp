#include "effects/ScriptCompiler.h"
#include "effects/ProjectMPaths.h"
#include <bcrypt.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <set>

namespace zp::effects {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
namespace {
using Bytes = std::vector<BYTE>;
constexpr unsigned sourceLimit = 1024 * 1024, binaryLimit = 16 * 1024 * 1024;
Bytes Read(const fs::path& path, unsigned limit) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto n = in.tellg();
    if (n <= 0 || n > limit)
        return {};
    Bytes bytes(static_cast<size_t>(n));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), n))
        return {};
    return bytes;
}
void StripBom(Bytes& bytes) {
    if (bytes.size() >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf)
        bytes.erase(bytes.begin(), bytes.begin() + 3);
}
void AddSource(std::string& input, const std::string& name, const Bytes& bytes) {
    input.append(name).push_back('\0');
    const auto size = static_cast<unsigned>(bytes.size());
    input.append(reinterpret_cast<const char*>(&size), sizeof(size));
    input.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}
class Includes final : public ID3DInclude {
    fs::path root_, destination_;
    size_t total_ = 0;
    struct IgnoreCase { bool operator()(const fs::path& a, const fs::path& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; } };
    std::set<fs::path, IgnoreCase> copied_;

  public:
    std::string dependencies;
    explicit Includes(fs::path root, fs::path destination = {}) : root_(std::move(root)), destination_(std::move(destination)) {}
    HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data,
                                   UINT* size) override {
        try {
            fs::path leaf = fs::u8path(name);
            if (leaf != leaf.filename() || leaf.extension() != L".hlsli" || leaf.has_root_name() || leaf.native().find(L':') != std::wstring::npos)
                return E_INVALIDARG;
            auto path = root_ / leaf;
            if (!destination_.empty() && !fs::exists(path)) path = ModuleFolder() / L"VizEffects" / leaf;
            if (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
                return E_ACCESSDENIED;
            auto bytes = Read(path, sourceLimit);
            total_ += bytes.size();
            if (bytes.empty() || total_ > 4 * sourceLimit)
                return E_FAIL;
            if (!destination_.empty() && copied_.insert(leaf).second)
                WriteNewFile(destination_ / leaf, bytes.data(), static_cast<DWORD>(bytes.size()));
            StripBom(bytes);
            if (bytes.empty())
                return E_FAIL;
            AddSource(dependencies, leaf.u8string(), bytes);
            auto owned = std::make_unique<BYTE[]>(bytes.size());
            std::memcpy(owned.get(), bytes.data(), bytes.size());
            *size = static_cast<UINT>(bytes.size());
            *data = owned.release();
            return S_OK;
        } catch (...) {
            return E_FAIL;
        }
    }
    HRESULT STDMETHODCALLTYPE Close(LPCVOID data) override {
        delete[] static_cast<const BYTE*>(data);
        return S_OK;
    }
};
using Digest = std::array<BYTE, 32>;
Digest Hash(const void* data, size_t bytes) {
    Digest result{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<BYTE*>(const_cast<void*>(data)),
                   static_cast<ULONG>(bytes), result.data(), static_cast<ULONG>(result.size())) < 0)
        throw std::runtime_error("SHA-256 unavailable");
    return result;
}
std::wstring Hex(const Digest& digest) {
    constexpr wchar_t digits[] = L"0123456789abcdef";
    std::wstring key;
    for (auto b : digest) {
        key += digits[b >> 4];
        key += digits[b & 15];
    }
    return key;
}
struct Pass {
    const char* entry;
    const char* profile;
    Bytes* bytes;
};
bool Restore(const fs::path& path, const std::vector<Pass>& passes) {
    const auto file = Read(path, binaryLimit);
    if (file.size() <= 32)
        return false;
    const auto hash = Hash(file.data() + 32, file.size() - 32);
    if (std::memcmp(hash.data(), file.data(), 32))
        return false;
    size_t cursor = 32;
    for (auto& pass : passes) {
        unsigned size = 0;
        if (file.size() - cursor < sizeof(size))
            return false;
        std::memcpy(&size, file.data() + cursor, sizeof(size));
        cursor += sizeof(size);
        if (size < 32 || size > file.size() - cursor || std::memcmp(file.data() + cursor, "DXBC", 4))
            return false;
        pass.bytes->assign(file.data() + cursor, file.data() + cursor + size);
        cursor += size;
    }
    return cursor == file.size();
}
void Save(const fs::path& path, const std::vector<Pass>& passes) {
    Bytes data;
    for (auto& pass : passes) {
        unsigned size = static_cast<unsigned>(pass.bytes->size());
        auto* length = reinterpret_cast<BYTE*>(&size);
        data.insert(data.end(), length, length + sizeof(size));
        data.insert(data.end(), pass.bytes->begin(), pass.bytes->end());
    }
    auto digest = Hash(data.data(), data.size());
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetCurrentThreadId()) +
            L".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(digest.data()), digest.size());
    out.write(reinterpret_cast<const char*>(data.data()), data.size());
    out.close();
    if (!out || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        DeleteFileW(temp.c_str());
}
struct CacheLock {
    HANDLE handle;
    bool owned;
    explicit CacheLock(const std::wstring& key)
        : handle(CreateMutexW(nullptr, FALSE, (L"Local\\ZPAudViz-FX-" + key).c_str())), owned(false) {
        if (handle) {
            const auto wait = WaitForSingleObject(handle, 30000);
            owned = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
    }
    ~CacheLock() {
        if (owned)
            ReleaseMutex(handle);
        if (handle)
            CloseHandle(handle);
    }
};
} // namespace
void WriteNewFile(const fs::path& path, const void* bytes, DWORD size) {
    const auto file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create the imported file.");
    DWORD written{};
    const auto ok = WriteFile(file, bytes, size, &written, nullptr);
    if (!CloseHandle(file) || !ok || written != size) throw std::runtime_error("Could not save the complete effect file.");
}
void CopyShaderIncludes(const fs::path& source, const fs::path& destination) {
    auto bytes = Read(destination / source.filename(), sourceLimit);
    StripBom(bytes);
    Includes includes(source.parent_path(), destination);
    ComPtr<ID3DBlob> expanded, errors;
    const auto hr = bytes.empty() ? E_FAIL : D3DPreprocess(bytes.data(), bytes.size(),
        source.filename().u8string().c_str(), nullptr, &includes, &expanded, &errors);
    if (FAILED(hr)) throw std::runtime_error("Cannot preprocess the shader. Check its #include files and preprocessor directives.");
}
fs::path ShaderCache() {
    wchar_t buffer[32768];
    const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, static_cast<DWORD>(std::size(buffer)));
    if (!size || size >= std::size(buffer))
        return {};
    auto path = fs::path(buffer) / L"Inmatrix" / L"ZPAudViz" / L"ShaderCache";
    std::error_code ec;
    fs::create_directories(path, ec);
    return ec ? fs::path{} : path;
}
void ScriptDiagnostic(const fs::path& file, const std::string& reason) noexcept {
    try {
        const auto msg = file.u8string() + ": " + reason + "\n";
        OutputDebugStringA(msg.c_str());
        const auto cache = ShaderCache();
        if (!cache.empty()) {
            std::ofstream log(cache / (file.filename().wstring() + L".log"),
                              std::ios::binary | std::ios::trunc);
            log << msg;
        }
    } catch (...) {
    }
}
HRESULT CompileScript(const fs::path& file, ScriptProgram& program) {
    auto src = Read(file, sourceLimit);
    if (src.empty())
        throw std::runtime_error("Script is empty, unreadable or over 1 MiB.");
    StripBom(src);
    if (src.empty())
        throw std::runtime_error("Empty shader.");
    Includes includes(file.parent_path());
    ComPtr<ID3DBlob> expanded, errors;
    auto name = file.filename().u8string();
    auto hr = D3DPreprocess(src.data(), src.size(), name.c_str(), nullptr, &includes, &expanded, &errors);
    const auto report = [&] {
        ScriptDiagnostic(file, errors ? static_cast<const char*>(errors->GetBufferPointer())
                                      : "HLSL compilation failed.");
        return hr;
    };
    if (FAILED(hr))
        return report();
    std::vector<Pass> passes{{"vs_main", "vs_5_0", &program.vertex}, {"ps_main", "ps_5_0", &program.compose}};
    if (program.mode != ScriptMode::Direct)
        passes.push_back({"update_ps", "ps_5_0", &program.update});
    if (program.mode == ScriptMode::Grid)
        passes.push_back({"seed_ps", "ps_5_0", &program.seed});
    // D3DPreprocess emits absolute #line paths based on the host working directory.
    // Hash the actual input and resolved includes so both engines share one object.
    std::string input = "ZPAudViz-DXBC47-O3-v2/" + std::to_string(static_cast<int>(program.mode)) + "\n";
    AddSource(input, name, src);
    input += includes.dependencies;
    const auto key = Hex(Hash(input.data(), input.size()));
    const auto cache = ShaderCache();
    const auto path = cache / (key + L".bin");
    CacheLock lock(key);
    const auto log = cache / (file.filename().wstring() + L".log");
    if (!cache.empty() && Restore(path, passes)) {
        DeleteFileW(log.c_str());
        return S_OK;
    }
    for (const auto& pass : passes) {
        ComPtr<ID3DBlob> shader;
        errors.Reset();
        hr = D3DCompile(expanded->GetBufferPointer(), expanded->GetBufferSize(), name.c_str(), nullptr,
                        nullptr, pass.entry, pass.profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader,
                        &errors);
        if (FAILED(hr))
            return report();
        auto* bytes = static_cast<BYTE*>(shader->GetBufferPointer());
        pass.bytes->assign(bytes, bytes + shader->GetBufferSize());
    }
    if (!cache.empty()) {
        Save(path, passes);
        DeleteFileW(log.c_str());
    }
    return S_OK;
}
} // namespace zp::effects
