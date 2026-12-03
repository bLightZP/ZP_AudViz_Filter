#pragma once
#include <windows.h>
#include <dshow.h>
#include <array>
#include <cstddef>
#include <cstdint>

namespace zp::analysis {
enum class Encoding : std::uint32_t { Unsupported, UnsignedPcm, SignedPcm, Float };
struct AudioFormat {
    Encoding encoding = Encoding::Unsupported;
    std::uint32_t rate = 0, channels = 0, bytesPerSample = 0, validBits = 0, blockAlign = 0, channelMask = 0;
    std::array<float, 8> left{}, right{};
    int lfeChannel = -1;
    bool Supported() const noexcept { return encoding != Encoding::Unsupported; }
    bool operator==(const AudioFormat& other) const noexcept;
    bool operator!=(const AudioFormat& other) const noexcept { return !(*this == other); }
};
struct StereoSample {
    float left = 0, right = 0, lfe = 0;
};
// Analysis only. Failure never changes the transport media type or payload.
AudioFormat ParseAudioFormat(const AM_MEDIA_TYPE& type) noexcept;
StereoSample DecodeFrame(const AudioFormat& format, const BYTE* bytes) noexcept;
} // namespace zp::analysis
