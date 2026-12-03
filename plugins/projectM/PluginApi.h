// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdint.h>
#include <wchar.h>

// Windows C ABI v1. Each instance is owned by one render thread.
// PCM is a chronological, interleaved stereo window ending at pts (100 ns).
// Returned pixels are opaque, top-down BGRA, valid until the next call.
#define ZP_PROJECTM_ABI 1u
#define ZP_PROJECTM_FRAMES 576u
typedef struct ZpProjectMApi {
    int32_t(__cdecl* create)(uint32_t width, uint32_t height, const wchar_t* preset, void** instance);
    int32_t(__cdecl* render)(void* instance, int64_t pts, uint32_t reset, const float* pcm,
                             const uint8_t** pixels, uint32_t* pitch);
    void(__cdecl* destroy)(void* instance);
} ZpProjectMApi;
typedef int32_t(__cdecl* ZpGetProjectMApi)(uint32_t version, uint32_t bytes, ZpProjectMApi* api);
// Optional export "ZpProjectMResize". Changes output pixels on the owning render
// thread while preserving the existing preset instance and playback clock.
typedef int32_t(__cdecl* ZpResizeProjectM)(void* instance, uint32_t width, uint32_t height);
