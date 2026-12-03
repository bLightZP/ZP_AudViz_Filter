// SPDX-License-Identifier: LGPL-2.1-or-later
#include "PluginApi.h"
#include <windows.h>
#include <GL/glew.h>
#include <projectM-4/projectM.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <utility>

namespace {
thread_local double mediaSeconds;
thread_local GLuint destination;
std::mutex glewMutex;
bool glewReady = false;

struct RestoreContext {
    HDC dc = wglGetCurrentDC();
    HGLRC rc = wglGetCurrentContext();
    ~RestoreContext() { wglMakeCurrent(dc, rc); }
};

struct Instance {
    HWND window{};
    HDC dc{};
    HGLRC rc{};
    GLuint texture{}, fbo{}, topTexture{}, topFbo{};
    projectm_handle engine{};
    unsigned width{}, height{};
    int64_t origin{}, previous{};
    bool rendered{}, presetFailed{}, resized{};
    std::string preset;
    std::vector<uint8_t> pixels;

    ~Instance() {
        RestoreContext restore;
        if (rc && wglMakeCurrent(dc, rc)) {
            if (engine)
                projectm_destroy(engine);
            if (fbo)
                glDeleteFramebuffers(1, &fbo);
            if (topFbo)
                glDeleteFramebuffers(1, &topFbo);
            if (texture)
                glDeleteTextures(1, &texture);
            if (topTexture)
                glDeleteTextures(1, &topTexture);
            wglMakeCurrent(nullptr, nullptr);
        }
        if (rc)
            wglDeleteContext(rc);
        if (dc)
            ReleaseDC(window, dc);
        if (window)
            DestroyWindow(window);
    }
    HRESULT LoadEngine() {
        if (engine)
            projectm_destroy(std::exchange(engine, nullptr));
        mediaSeconds = 0;
        destination = fbo;
        engine = projectm_create();
        if (!engine)
            return E_FAIL;
        presetFailed = false;
        projectm_set_preset_switch_failed_event_callback(
            engine,
            [](const char*, const char*, void* self) { static_cast<Instance*>(self)->presetFailed = true; },
            this);
        projectm_set_preset_locked(engine, true);
        projectm_set_window_size(engine, width, height);
        projectm_load_preset_data(engine, preset.c_str(), false);
        return presetFailed ? HRESULT_FROM_WIN32(ERROR_INVALID_DATA) : S_OK;
    }
    bool MakeTarget(GLuint& targetTexture, GLuint& targetFbo, unsigned w, unsigned h, bool opaque = false) {
        glGenTextures(1, &targetTexture);
        glBindTexture(GL_TEXTURE_2D, targetTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, opaque ? GL_RGB8 : GL_RGBA8, w, h, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &targetFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, targetTexture, 0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    HRESULT Open(const wchar_t* path) {
        std::ifstream stream(std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!stream)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        const auto bytes = stream.tellg();
        if (bytes <= 0 || bytes > 1024 * 1024)
            return E_INVALIDARG;
        preset.resize(static_cast<size_t>(bytes));
        if (!stream.seekg(0).read(preset.data(), bytes) || preset.find("[preset00]") == std::string::npos)
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        pixels.resize(size_t(width) * height * 4);
        RestoreContext restore;
        // A 1x1 invisible drawable owns the WGL context. All rendering goes to textures.
        window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1,
                                 nullptr, nullptr, nullptr, nullptr);
        if (!window || !(dc = GetDC(window)))
            return E_FAIL;
        PIXELFORMATDESCRIPTOR desc{};
        desc.nSize = sizeof(desc);
        desc.nVersion = 1;
        desc.dwFlags = PFD_SUPPORT_OPENGL | PFD_DRAW_TO_WINDOW | PFD_DOUBLEBUFFER;
        desc.iPixelType = PFD_TYPE_RGBA;
        desc.cColorBits = 32;
        const int format = ChoosePixelFormat(dc, &desc);
        if (!format || !SetPixelFormat(dc, format, &desc) || !(rc = wglCreateContext(dc)) ||
            !wglMakeCurrent(dc, rc))
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (major < 3 || (major == 3 && minor < 3))
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        {
            std::lock_guard lock(glewMutex);
            if (!glewReady) {
                glewExperimental = GL_TRUE;
                glewReady = glewInit() == GLEW_OK && GLEW_VERSION_3_3;
            }
            if (!glewReady)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!MakeTarget(texture, fbo, width, height) || !MakeTarget(topTexture, topFbo, width, height, true))
            return E_FAIL;
        return LoadEngine();
    }
};
int32_t __cdecl Create(uint32_t w, uint32_t h, const wchar_t* path, void** out) {
    if (!out || !path)
        return E_POINTER;
    *out = nullptr;
    if (!w || !h || w > 8192 || h > 8192)
        return E_INVALIDARG;
    try {
        auto self = std::make_unique<Instance>();
        self->width = w;
        self->height = h;
        auto hr = self->Open(path);
        if (SUCCEEDED(hr))
            *out = self.release();
        return hr;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_FAIL;
    }
}
int32_t __cdecl Render(void* handle, int64_t pts, uint32_t reset, const float* pcm, const uint8_t** pixels,
                       uint32_t* pitch) {
    if (!handle || !pcm || !pixels || !pitch)
        return E_POINTER;
    auto& s = *static_cast<Instance*>(handle);
    try {
        if (!s.rendered || pts != s.previous || reset || s.resized) {
            RestoreContext restore;
            if (!wglMakeCurrent(s.dc, s.rc))
                return E_FAIL;
            if (s.rendered && (reset || pts < s.previous)) {
                const auto hr = s.LoadEngine();
                if (FAILED(hr))
                    return hr;
                s.rendered = false;
            }
            if (!s.rendered)
                s.origin = pts;
            mediaSeconds = (double(pts) - s.origin) / 10000000.0;
            destination = s.fbo;
            if (!s.rendered || pts != s.previous)
                projectm_pcm_add_float(s.engine, pcm, ZP_PROJECTM_FRAMES, PROJECTM_STEREO);
            projectm_opengl_render_frame(s.engine);
            if (s.presetFailed)
                return E_FAIL;
            // Convert GL's bottom-up origin to the host's top-down BGRA on the GPU.
            // Isolate transfer errors from optional upstream preset features.
            for (unsigned i = 0; i < 8 && glGetError() != GL_NO_ERROR; ++i) {
            }
            glDisable(GL_SCISSOR_TEST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, s.fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s.topFbo);
            glBlitFramebuffer(0, 0, s.width, s.height, 0, s.height, s.width, 0, GL_COLOR_BUFFER_BIT,
                              GL_NEAREST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, s.topFbo);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glReadPixels(0, 0, s.width, s.height, GL_BGRA, GL_UNSIGNED_BYTE, s.pixels.data());
            if (glGetError() != GL_NO_ERROR)
                return E_FAIL;
            s.resized = false;
            s.previous = pts;
            s.rendered = true;
        }
        *pixels = s.pixels.data();
        *pitch = s.width * 4;
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_FAIL;
    }
}
void __cdecl Destroy(void* handle) {
    delete static_cast<Instance*>(handle);
}
} // namespace

double ZpProjectMFrameSeconds() noexcept {
    return mediaSeconds;
}
unsigned ZpProjectMOutputFbo() noexcept {
    return destination;
}
extern "C" __declspec(dllexport) int32_t __cdecl ZpProjectMGetApi(uint32_t version, uint32_t bytes,
                                                                  ZpProjectMApi* api) {
    if (!api)
        return E_POINTER;
    if (version != ZP_PROJECTM_ABI || bytes != sizeof(*api))
        return E_INVALIDARG;
    *api = {Create, Render, Destroy};
    return S_OK;
}

// Optional extension. Preserve the preset, its feedback and the media-clock origin.
extern "C" __declspec(dllexport) int32_t __cdecl ZpProjectMResize(void* handle, uint32_t w, uint32_t h) {
    if (!handle || !w || !h || w > 8192 || h > 8192) return E_INVALIDARG;
    auto& s = *static_cast<Instance*>(handle);
    if (s.width == w && s.height == h) return S_OK;
    try {
        std::vector<uint8_t> pixels(size_t(w) * h * 4);
        RestoreContext restore;
        if (!wglMakeCurrent(s.dc, s.rc)) return E_FAIL;
        GLuint textures[2]{}, fbos[2]{};
        const bool ready = s.MakeTarget(textures[0], fbos[0], w, h) &&
                           s.MakeTarget(textures[1], fbos[1], w, h, true);
        if (ready) {
            std::swap(s.texture, textures[0]);
            std::swap(s.topTexture, textures[1]);
            std::swap(s.fbo, fbos[0]);
            std::swap(s.topFbo, fbos[1]);
            destination = s.fbo;
            projectm_set_window_size(s.engine, w, h);
            s.pixels.swap(pixels);
            s.width = w;
            s.height = h;
            s.resized = true;
        }
        glDeleteFramebuffers(2, fbos);
        glDeleteTextures(2, textures);
        return ready ? S_OK : E_FAIL;
    } catch (...) {
        return E_OUTOFMEMORY;
    }
}
