#include "analysis/AudioFormat.h"
#include <mmreg.h>
#include <algorithm>
#include <cmath>
#include <cstring>
namespace zp::analysis {
bool AudioFormat::operator==(const AudioFormat& b) const noexcept {
    return encoding == b.encoding && rate == b.rate && channels == b.channels &&
           bytesPerSample == b.bytesPerSample && validBits == b.validBits && blockAlign == b.blockAlign &&
           channelMask == b.channelMask;
}
AudioFormat ParseAudioFormat(const AM_MEDIA_TYPE& type) noexcept {
    AudioFormat result;
    if (type.majortype != MEDIATYPE_Audio || type.formattype != FORMAT_WaveFormatEx || !type.pbFormat ||
        type.cbFormat < 16)
        return result;
    WAVEFORMATEX wave{};
    std::memcpy(&wave, type.pbFormat, std::min<std::size_t>(sizeof(wave), type.cbFormat));
    if (!wave.nChannels || wave.nChannels > 8 || wave.nSamplesPerSec < 8000 || wave.nSamplesPerSec > 384000 ||
        !wave.wBitsPerSample || wave.wBitsPerSample % 8 || wave.wBitsPerSample > 64 ||
        wave.nBlockAlign != wave.nChannels * (wave.wBitsPerSample / 8) ||
        wave.nAvgBytesPerSec != wave.nSamplesPerSec * wave.nBlockAlign)
        return result;
    if (type.cbFormat >= sizeof(WAVEFORMATEX) && wave.cbSize > type.cbFormat - sizeof(WAVEFORMATEX))
        return result;
    unsigned bits = wave.wBitsPerSample, valid = bits;
    auto tag = wave.wFormatTag;
    std::uint32_t mask = 0;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (type.cbFormat < sizeof(WAVEFORMATEXTENSIBLE) || wave.cbSize < 22)
            return result;
        WAVEFORMATEXTENSIBLE extended{};
        std::memcpy(&extended, type.pbFormat, sizeof(extended));
        valid = extended.Samples.wValidBitsPerSample;
        mask = extended.dwChannelMask;
        if (extended.SubFormat == MEDIASUBTYPE_PCM)
            tag = WAVE_FORMAT_PCM;
        else if (extended.SubFormat == MEDIASUBTYPE_IEEE_FLOAT)
            tag = WAVE_FORMAT_IEEE_FLOAT;
        else
            return result;
    } else if (wave.nChannels > 2 || (tag != WAVE_FORMAT_PCM && tag != WAVE_FORMAT_IEEE_FLOAT))
        return result;
    if (!valid || valid > bits)
        return result;
    if (tag == WAVE_FORMAT_PCM) {
        if (type.subtype != MEDIASUBTYPE_PCM || (bits != 8 && bits != 16 && bits != 24 && bits != 32))
            return result;
        result.encoding = bits == 8 ? Encoding::UnsignedPcm : Encoding::SignedPcm;
    } else {
        if (type.subtype != MEDIASUBTYPE_IEEE_FLOAT || (bits != 32 && bits != 64) || valid != bits)
            return result;
        result.encoding = Encoding::Float;
    }
    if (!mask && wave.nChannels <= 2)
        mask = wave.nChannels == 1 ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    unsigned count = 0;
    for (auto value = mask; value; value &= value - 1)
        ++count;
    if (count != wave.nChannels || (mask & ~0x7ffu))
        return {};
    result.rate = wave.nSamplesPerSec;
    result.channels = wave.nChannels;
    result.bytesPerSample = bits / 8;
    result.validBits = valid;
    result.blockAlign = wave.nBlockAlign;
    result.channelMask = mask;
    unsigned channel = 0;
    for (unsigned bit = 1; bit <= SPEAKER_SIDE_RIGHT; bit <<= 1) {
        if (!(mask & bit))
            continue;
        float left = 0, right = 0;
        switch (bit) {
        case SPEAKER_FRONT_LEFT:
            left = 1;
            break;
        case SPEAKER_FRONT_RIGHT:
            right = 1;
            break;
        case SPEAKER_FRONT_CENTER:
            left = right = 0.70710678f;
            break;
        case SPEAKER_LOW_FREQUENCY:
            result.lfeChannel = static_cast<int>(channel);
            break;
        case SPEAKER_BACK_LEFT:
        case SPEAKER_SIDE_LEFT:
        case SPEAKER_FRONT_LEFT_OF_CENTER:
            left = 0.5f;
            break;
        case SPEAKER_BACK_RIGHT:
        case SPEAKER_SIDE_RIGHT:
        case SPEAKER_FRONT_RIGHT_OF_CENTER:
            right = 0.5f;
            break;
        case SPEAKER_BACK_CENTER:
            left = right = 0.35355339f;
            break;
        }
        result.left[channel] = left;
        result.right[channel] = right;
        ++channel;
    }
    float totalLeft = 0, totalRight = 0;
    for (unsigned i = 0; i < result.channels; ++i) {
        totalLeft += result.left[i];
        totalRight += result.right[i];
    }
    if (totalLeft == 0 && totalRight == 0)
        return {};
    // Normalize each side for headroom; mono remains dual-mono. LFE is separate.
    for (unsigned i = 0; i < result.channels; ++i) {
        result.left[i] /= std::max(totalLeft, 0.0001f);
        result.right[i] /= std::max(totalRight, 0.0001f);
    }
    return result;
}
namespace {
float Read(const AudioFormat& f, const BYTE* data) noexcept {
    if (f.encoding == Encoding::Float) {
        double value = 0;
        if (f.bytesPerSample == 4) {
            float narrowValue = 0;
            std::memcpy(&narrowValue, data, 4);
            value = narrowValue;
        } else
            std::memcpy(&value, data, 8);
        return std::isfinite(value) ? static_cast<float>(std::clamp(value, -1.0, 1.0)) : 0;
    }
    std::uint32_t raw = 0;
    for (unsigned i = 0; i < f.bytesPerSample; ++i)
        raw |= static_cast<std::uint32_t>(data[i]) << (8 * i);
    raw >>= f.bytesPerSample * 8 - f.validBits;
    const std::int64_t midpoint = 1ll << (f.validBits - 1);
    const auto value = f.encoding == Encoding::UnsignedPcm ? static_cast<std::int64_t>(raw) - midpoint
                       : (raw & midpoint) ? static_cast<std::int64_t>(raw) - (1ll << f.validBits)
                                          : raw;
    return static_cast<float>(static_cast<double>(value) / midpoint);
}
} // namespace
StereoSample DecodeFrame(const AudioFormat& f, const BYTE* bytes) noexcept {
    StereoSample result;
    if (!bytes || !f.Supported())
        return result;
    for (unsigned channel = 0; channel < f.channels; ++channel) {
        const auto value = Read(f, bytes + channel * f.bytesPerSample);
        result.left += value * f.left[channel];
        result.right += value * f.right[channel];
        if (static_cast<int>(channel) == f.lfeChannel)
            result.lfe = value;
    }
    return result;
}
} // namespace zp::analysis
