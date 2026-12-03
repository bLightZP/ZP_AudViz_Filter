#include "effects/NativeEffect.h"
#include "effects/Scripts.h"
#include "effects/ProjectMPaths.h"
#include "../../plugins/projectM/PluginApi.h"
#include <algorithm>
#include <cmath>

namespace zp::effects {
namespace {
class ProjectMEffect final : public NativeEffect {
  public:
    ProjectMEffect(Context context, unsigned id) : context_(context), id_(id) {}
    ~ProjectMEffect() override {
        if (instance_)
            api_.destroy(instance_);
        if (module_)
            FreeLibrary(module_);
    }
    HRESULT PrepareStep() noexcept override {
        try {
            auto paths = ProjectMPaths::Locate();
            const auto* preset = ProjectMPresetPath(id_);
            if (!preset || paths.dll.empty())
                return E_FAIL;
            module_ = LoadLibraryExW(paths.dll.c_str(), nullptr,
                                     LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!module_)
                return HRESULT_FROM_WIN32(GetLastError());
            auto getApi = reinterpret_cast<ZpGetProjectMApi>(GetProcAddress(module_, "ZpProjectMGetApi"));
            if (!getApi)
                return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
            auto hr = getApi(ZP_PROJECTM_ABI, sizeof(api_), &api_);
            if (FAILED(hr) || !api_.create || !api_.render || !api_.destroy)
                return E_NOINTERFACE;
            return api_.create(context_.width, context_.height, preset, &instance_);
        } catch (...) {
            return E_OUTOFMEMORY;
        }
    }
    HRESULT ResizeOutput(unsigned width, unsigned height) noexcept override {
        auto resize = reinterpret_cast<ZpResizeProjectM>(GetProcAddress(module_, "ZpProjectMResize"));
        if (!resize) return E_NOINTERFACE;
        const auto hr = resize(instance_, width, height);
        if (SUCCEEDED(hr)) {
            context_.width = width;
            context_.height = height;
        }
        return hr;
    }
    HRESULT Render(ID3D11RenderTargetView* output, const Input& input) noexcept override {
        static_assert(analysis::PcmWindow::Frames == ZP_PROJECTM_FRAMES);
        std::array<float, ZP_PROJECTM_FRAMES * 2> pcm;
        const float gain = (*input.values)[0];
        if (input.pcm && input.pcm->real) {
            std::transform(input.pcm->samples.begin(), input.pcm->samples.end(), pcm.begin(),
                           [gain](float x) { return std::clamp(x * gain, -1.0f, 1.0f); });
        } else {
            // Unsupported or missing audio has its own quiet, timestamp-driven orbit.
            const double t = input.time * 1e-7;
            for (unsigned i = 0; i < ZP_PROJECTM_FRAMES; ++i) {
                const double at = t + (int(i) + 1 - int(ZP_PROJECTM_FRAMES)) / 48000.0;
                pcm[i * 2] = float(.08 * std::sin(690.0 * at) * (.7 + .3 * std::cos(at)));
                pcm[i * 2 + 1] = float(.08 * std::sin(1035.0 * at));
            }
        }
        const uint8_t* pixels = nullptr;
        uint32_t pitch = 0;
        auto hr = api_.render(instance_, input.time, input.reset, pcm.data(), &pixels, &pitch);
        if (FAILED(hr))
            return hr;
        if (!pixels || pitch < context_.width * 4)
            return E_UNEXPECTED;
        Ptr<ID3D11Resource> resource;
        output->GetResource(&resource);
        context_.immediate->OMSetRenderTargets(0, nullptr, nullptr);
        context_.immediate->UpdateSubresource(resource.Get(), 0, nullptr, pixels, pitch, 0);
        return S_OK;
    }
    std::uint64_t ResourceBytes() const noexcept override {
        return uint64_t(context_.width) * context_.height * 12; // adapter textures and pixel buffer
    }

  private:
    Context context_;
    unsigned id_;
    HMODULE module_{};
    ZpProjectMApi api_{};
    void* instance_{};
};
} // namespace
std::unique_ptr<NativeEffect> CreateProjectM(Context context, unsigned id) {
    return std::make_unique<ProjectMEffect>(context, id);
}
} // namespace zp::effects
