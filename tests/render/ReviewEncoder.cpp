// Offline, video-only review tool. System software H.264, no playback or measurement.
#include <windows.h>
#include <wincodec.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <codecapi.h>
#include <strmif.h>
#include <wrl/client.h>
#include <algorithm>
#include <filesystem>
#include <vector>
#include <cstdio>
#include <stdexcept>
#include <cwctype>
#include <string>
#include <set>
#include <cstdint>
using Microsoft::WRL::ComPtr;
namespace {
void Hr(HRESULT hr) {
    if (FAILED(hr)) {
        char t[80];
        sprintf_s(t, "review encoder HRESULT 0x%08lx", hr);
        throw std::runtime_error(t);
    }
}
void Check(bool b, const char* t) {
    if (!b)
        throw std::runtime_error(t);
}
BYTE Clamp(int x) {
    return BYTE(std::clamp(x, 0, 255));
}
std::vector<BYTE> Read(IWICImagingFactory* factory, const std::filesystem::path& path, UINT& width,
                       UINT& height) {
    ComPtr<IWICBitmapDecoder> decoder;
    Hr(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                          &decoder));
    ComPtr<IWICBitmapFrameDecode> frame;
    Hr(decoder->GetFrame(0, &frame));
    UINT w = 0, h = 0;
    Hr(frame->GetSize(&w, &h));
    Check(w >= 2 && h >= 2 && !(w % 2) && !(h % 2) && w <= 1920 && h <= 1080,
          "bounded even video dimensions");
    if (width)
        Check(w == width && h == height, "consistent source dimensions");
    width = w;
    height = h;
    ComPtr<IWICFormatConverter> convert;
    Hr(factory->CreateFormatConverter(&convert));
    Hr(convert->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                           WICBitmapPaletteTypeCustom));
    std::vector<BYTE> rgb(std::size_t(w) * h * 4);
    Hr(convert->CopyPixels(nullptr, w * 4, UINT(rgb.size()), rgb.data()));
    return rgb;
}
void Encode(const std::filesystem::path& folder, const std::filesystem::path& output, unsigned fps) {
    Check(fps == 15 || fps == 30, "review frame rate 15 or 30");
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(folder)) {
        const auto stem = e.path().stem().wstring();
        if (e.path().extension() == L".png" && !stem.empty() &&
            std::all_of(stem.begin(), stem.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
            files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    Check(!files.empty() && files.size() <= 600, "bounded frame sequence");
    ComPtr<IWICImagingFactory> factory;
    Hr(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
    UINT width = 0, height = 0;
    auto rgb = Read(factory.Get(), files.front(), width, height);
    ComPtr<IMFAttributes> attributes;
    Hr(MFCreateAttributes(&attributes, 2));
    Hr(attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE));
    Hr(attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE));
    ComPtr<IMFSinkWriter> writer;
    Hr(MFCreateSinkWriterFromURL(output.c_str(), nullptr, attributes.Get(), &writer));
    ComPtr<IMFMediaType> out, in;
    Hr(MFCreateMediaType(&out));
    Hr(out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    Hr(out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
    Hr(out->SetUINT32(MF_MT_AVG_BITRATE, 4000000));
    Hr(out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    Hr(MFSetAttributeSize(out.Get(), MF_MT_FRAME_SIZE, width, height));
    Hr(MFSetAttributeRatio(out.Get(), MF_MT_FRAME_RATE, fps, 1));
    Hr(MFSetAttributeRatio(out.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    Hr(out->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709));
    Hr(out->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
    Hr(out->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709));
    Hr(out->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
    DWORD stream = 0;
    Hr(writer->AddStream(out.Get(), &stream));
    Hr(MFCreateMediaType(&in));
    Hr(out->CopyAllItems(in.Get()));
    Hr(in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
    Hr(writer->SetInputMediaType(stream, in.Get(), nullptr));
    ComPtr<ICodecAPI> codec;
    if (SUCCEEDED(writer->GetServiceForStream(stream, GUID_NULL, IID_PPV_ARGS(&codec)))) {
        VARIANT value{};
        value.vt = VT_UI4;
        value.ulVal = 2;
        codec->SetValue(&CODECAPI_AVEncNumWorkerThreads, &value);
        value.ulVal = fps * 2;
        codec->SetValue(&CODECAPI_AVEncMPVGOPSize, &value);
    }
    Hr(writer->BeginWriting());
    const DWORD size = width * height * 3 / 2;
    for (unsigned i = 0; i < files.size(); ++i) {
        if (i)
            rgb = Read(factory.Get(), files[i], width, height);
        ComPtr<IMFMediaBuffer> buffer;
        Hr(MFCreateMemoryBuffer(size, &buffer));
        BYTE* nv = nullptr;
        Hr(buffer->Lock(&nv, nullptr, nullptr));
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x) {
                const auto* p = rgb.data() + (std::size_t(y) * width + x) * 4;
                nv[y * width + x] = Clamp(16 + ((47 * p[2] + 157 * p[1] + 16 * p[0] + 128) >> 8));
            }
        for (unsigned y = 0; y < height; y += 2)
            for (unsigned x = 0; x < width; x += 2) {
                int r = 0, g = 0, b = 0;
                for (unsigned dy = 0; dy < 2; ++dy)
                    for (unsigned dx = 0; dx < 2; ++dx) {
                        const auto* p = rgb.data() + (std::size_t(y + dy) * width + x + dx) * 4;
                        b += p[0];
                        g += p[1];
                        r += p[2];
                    }
                r /= 4;
                g /= 4;
                b /= 4;
                const auto index = std::size_t(width) * height + (y / 2) * width + x;
                nv[index] = Clamp(128 + ((-26 * r - 86 * g + 112 * b + 128) >> 8));
                nv[index + 1] = Clamp(128 + ((112 * r - 102 * g - 10 * b + 128) >> 8));
            }
        Hr(buffer->Unlock());
        Hr(buffer->SetCurrentLength(size));
        ComPtr<IMFSample> sample;
        Hr(MFCreateSample(&sample));
        Hr(sample->AddBuffer(buffer.Get()));
        const auto start = LONGLONG(i) * 10000000 / fps, stop = LONGLONG(i + 1) * 10000000 / fps;
        Hr(sample->SetSampleTime(start));
        Hr(sample->SetSampleDuration(stop - start));
        Hr(writer->WriteSample(stream, sample.Get()));
    }
    Hr(writer->Finalize());
    std::puts("PASS: offline H.264 review video (no audio, playback or performance measurements)");
}
void Verify(const std::filesystem::path& path) {
    ComPtr<IMFAttributes> attributes;
    Hr(MFCreateAttributes(&attributes, 1));
    Hr(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE));
    ComPtr<IMFSourceReader> reader;
    Hr(MFCreateSourceReaderFromURL(path.c_str(), attributes.Get(), &reader));
    ComPtr<IMFMediaType> audio;
    Check(FAILED(reader->GetNativeMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, &audio)),
          "review video must have no audio stream");
    Hr(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE));
    Hr(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE));
    ComPtr<IMFMediaType> type;
    Hr(MFCreateMediaType(&type));
    Hr(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    Hr(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
    Hr(reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.Get()));
    Hr(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &type));
    UINT32 width = 0, height = 0;
    Hr(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height));
    PROPVARIANT duration{};
    Hr(reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &duration));
    Check(duration.vt == VT_UI8, "video duration type");
    const auto duration100ns = duration.uhVal.QuadPart;
    PropVariantClear(&duration);
    unsigned count = 0;
    std::set<std::uint64_t> unique;
    LONGLONG last = 0;
    for (unsigned reads = 0; reads < 650; ++reads) {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> sample;
        Hr(reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &time,
                              &sample));
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
            break;
        if (!sample)
            continue;
        Check(count < 600, "bounded decoded review frames");
        ComPtr<IMFMediaBuffer> buffer;
        Hr(sample->ConvertToContiguousBuffer(&buffer));
        BYTE* bytes = nullptr;
        DWORD length = 0;
        Hr(buffer->Lock(&bytes, nullptr, &length));
        std::uint64_t hash = 1469598103934665603ull;
        for (DWORD i = 0; i + 3 < length; i += 4)
            for (unsigned channel = 0; channel < 3; ++channel) {
                hash ^= bytes[i + channel];
                hash *= 1099511628211ull;
            }
        Hr(buffer->Unlock());
        unique.insert(hash);
        ++count;
        last = time;
    }
    Check(count > 0 && duration100ns > 0, "nonempty decoded video");
    std::printf("{\"frames\":%u,\"width\":%u,\"height\":%u,\"uniqueDecodedFrames\":%zu,\"duration100ns\":%"
                "llu,\"lastTimestamp100ns\":%lld,\"audioStreams\":0}\n",
                count, width, height, unique.size(), duration100ns, last);
}
} // namespace
int wmain(int argc, wchar_t** argv) {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com))
        return 2;
    HRESULT startup = MFStartup(MF_VERSION);
    int result = 0;
    try {
        Hr(startup);
        if (argc == 3 && std::wstring(argv[1]) == L"verify")
            Verify(argv[2]);
        else {
            Check(argc == 4, "review_encoder <PNG folder> <MP4 output> <15|30 fps> | verify <MP4>");
            Encode(argv[1], argv[2], unsigned(std::stoul(argv[3])));
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        result = 1;
    }
    if (SUCCEEDED(startup))
        MFShutdown();
    CoUninitialize();
    return result;
}
