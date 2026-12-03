#pragma once
// Test/export utility only. No Media Foundation decoder is linked into the filter.
#include "analysis/Analyzer.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <memory>
#include <stdexcept>

class OfflineAudio {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<IMFSourceReader> reader_;
    std::unique_ptr<zp::analysis::Analyzer> analyzer_ = std::make_unique<zp::analysis::Analyzer>();
    zp::analysis::AudioFormat format_;
    LONGLONG through_ = 0;
    bool end_ = false;
    static void Require(HRESULT hr) {
        if (FAILED(hr))
            throw std::runtime_error("offline MP3 decode failed");
    }

  public:
    OfflineAudio(const wchar_t* path, LONGLONG origin) {
        Require(MFCreateSourceReaderFromURL(path, nullptr, &reader_));
        Require(reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE));
        Require(reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE));
        Ptr<IMFMediaType> type;
        Require(MFCreateMediaType(&type));
        Require(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        Require(type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float));
        Require(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32));
        Require(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2));
        Require(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000));
        Require(reader_->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr,
                                             type.Get()));
        Require(reader_->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &type));
        WAVEFORMATEX* wave = nullptr;
        UINT32 size = 0;
        Require(MFCreateWaveFormatExFromMFMediaType(type.Get(), &wave, &size));
        AM_MEDIA_TYPE media{};
        media.majortype = MEDIATYPE_Audio;
        media.subtype = MEDIASUBTYPE_IEEE_FLOAT;
        media.formattype = FORMAT_WaveFormatEx;
        media.cbFormat = size;
        media.pbFormat = reinterpret_cast<BYTE*>(wave);
        format_ = zp::analysis::ParseAudioFormat(media);
        CoTaskMemFree(wave);
        if (!format_.Supported())
            throw std::runtime_error("offline decode format unsupported");
        PROPVARIANT position{};
        position.vt = VT_I8;
        position.hVal.QuadPart = origin;
        Require(reader_->SetCurrentPosition(GUID_NULL, position));
        through_ = origin;
    }
    zp::analysis::PcmWindow PcmAt(LONGLONG time) {
        At(time);
        return analyzer_->PcmAt(time, 1);
    }
    zp::analysis::Features At(LONGLONG time) {
        // Decode only to the requested presentation boundary. At() additionally
        // rejects future FFT records when the decoder returns a spanning packet.
        unsigned reads = 0;
        while (through_ <= time && !end_) {
            if (++reads > 1024)
                throw std::runtime_error("offline decoder progress guard");
            DWORD flags = 0;
            LONGLONG timestamp = 0;
            Ptr<IMFSample> sample;
            Require(reader_->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr,
                                        &flags, &timestamp, &sample));
            if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))
                throw std::runtime_error("offline decoder format/error flag");
            end_ = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
            if (!sample)
                continue;
            Ptr<IMFMediaBuffer> buffer;
            Require(sample->ConvertToContiguousBuffer(&buffer));
            BYTE* bytes = nullptr;
            DWORD length = 0;
            Require(buffer->Lock(&bytes, nullptr, &length));
            // Short chunks keep this export on the production bounded capture path.
            const auto chunk = format_.blockAlign * 480u;
            for (DWORD offset = 0; offset < length;) {
                const auto count = (std::min)(static_cast<DWORD>(chunk), length - offset);
                const auto start = timestamp + static_cast<LONGLONG>(offset) * 10000000 /
                                                   (format_.rate * format_.blockAlign);
                const auto stop = timestamp + static_cast<LONGLONG>(offset + count) * 10000000 /
                                                  (format_.rate * format_.blockAlign);
                analyzer_->Capture(bytes + offset, count, format_, start, stop, true, 1);
                while (analyzer_->ProcessOne()) {
                }
                offset += count;
                through_ = stop;
            }
            Require(buffer->Unlock());
        }
        if (analyzer_->Dropped())
            throw std::runtime_error("offline analysis dropped data");
        return analyzer_->At(time, 1, 1);
    }
};
