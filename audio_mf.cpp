#include "audio_mf.hpp"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace localmusic {
namespace {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
constexpr UINT32 rate = 44100, channels = 2, frameBytes = channels * sizeof(int16_t);
constexpr size_t maxSeconds = 20 * 60, maxSamples = maxSeconds * rate * channels;
constexpr uint64_t ticksPerSecond = 10000000;

void check(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("Media Foundation could not decode this audio file");
}

// Keep both DLLs optional, including on Windows N without the Media Feature Pack.
struct Library {
    HMODULE module;
    explicit Library(const wchar_t* name)
        : module(LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if (!module)
            throw std::runtime_error("Media Foundation is unavailable");
    }
    ~Library() { FreeLibrary(module); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    template <class F> F load(const char* name) const {
        auto proc = GetProcAddress(module, name);
        if (!proc)
            throw std::runtime_error("Media Foundation is unavailable");
        F fn;
        static_assert(sizeof(fn) == sizeof(proc));
        std::memcpy(&fn, &proc, sizeof(fn));
        return fn;
    }
};

fs::path localPath(const fs::path& path) {
    if (path.native().find(L'\0') != std::wstring::npos)
        throw std::runtime_error("Select a local audio file");
    auto ext = path.extension().wstring();
    if (_wcsicmp(ext.c_str(), L".m4a") && _wcsicmp(ext.c_str(), L".aac") && _wcsicmp(ext.c_str(), L".wma"))
        throw std::runtime_error("Unsupported audio format");
    const auto file = fs::absolute(path);
    const auto& name = file.native();
    if (name.size() < 3 || name[1] != L':' || name.find(L':', 2) != std::wstring::npos ||
        GetDriveTypeW(file.root_path().c_str()) == DRIVE_REMOTE || !fs::is_regular_file(file))
        throw std::runtime_error("Select a local audio file");
    return file;
}

constexpr DWORD audio = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
struct Format {
    UINT32 hz, count;
};
Format currentFormat(IMFSourceReader* reader) {
    ComPtr<IMFMediaType> type;
    check(reader->GetCurrentMediaType(audio, &type));
    GUID subtype;
    UINT32 hz, count, bits;
    check(type->GetGUID(MF_MT_SUBTYPE, &subtype));
    check(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz));
    check(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &count));
    check(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits));
    if (subtype != MFAudioFormat_PCM || hz < 8000 || hz > 384000 || !count || count > channels || bits != 16)
        throw std::runtime_error("Unsupported audio output format");
    return {hz, count};
}

struct Output {
    std::vector<int16_t> pcm;
    UINT32 phase = 0;
    int16_t previous[2]{};

    // Only used when the system has a decoder but lacks an audio resampler.
    // Carry the interpolation position across packets to avoid accumulating drift.
    void convert(const BYTE* bytes, size_t frames, Format format) {
        for (size_t i = 0; i < frames; ++i) {
            int16_t frame[2]{};
            std::memcpy(frame, bytes, format.count * sizeof(int16_t));
            bytes += format.count * sizeof(int16_t);
            if (format.count == 1)
                frame[1] = frame[0];
            if (!phase) {
                std::memcpy(previous, frame, sizeof(frame));
                phase = format.hz;
            }
            while (phase <= rate) {
                if (pcm.size() >= maxSamples)
                    throw std::runtime_error("Audio exceeds 20 minutes");
                for (size_t c = 0; c < channels; ++c) {
                    auto value = int64_t(previous[c]) * (rate - phase) + int64_t(frame[c]) * phase;
                    pcm.push_back(int16_t(value / rate));
                }
                phase += format.hz;
            }
            phase -= rate;
            std::memcpy(previous, frame, sizeof(frame));
        }
    }
};

void appendSample(IMFSample* sample, Format format, Output& output) {
    ComPtr<IMFMediaBuffer> buffer;
    check(sample->ConvertToContiguousBuffer(&buffer));
    BYTE* bytes;
    DWORD size;
    check(buffer->Lock(&bytes, nullptr, &size));
    struct Unlock {
        IMFMediaBuffer* buffer;
        ~Unlock() { buffer->Unlock(); }
    } unlock{buffer.Get()};
    const size_t stride = format.count * sizeof(int16_t);
    if (!size || size % stride)
        throw std::runtime_error("Invalid audio frame");
    if (format.hz != rate || format.count != channels)
        return output.convert(bytes, size / stride, format);
    auto& pcm = output.pcm;
    const auto offset = pcm.size();
    if (offset + size / sizeof(int16_t) > maxSamples)
        throw std::runtime_error("Audio exceeds 20 minutes");
    pcm.resize(offset + size / sizeof(int16_t));
    std::memcpy(pcm.data() + offset, bytes, size);
}
} // namespace

std::vector<int16_t> decodeMediaFoundation(const fs::path& path) {
    const auto file = localPath(path);
    const Library platform(L"mfplat.dll"), readWrite(L"mfreadwrite.dll");
    const auto shutdown = platform.load<decltype(&MFShutdown)>("MFShutdown");
    check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    struct ComScope {
        ~ComScope() { CoUninitialize(); }
    } com;
    check(platform.load<decltype(&MFStartup)>("MFStartup")(MF_VERSION, MFSTARTUP_NOSOCKET));
    struct MfScope {
        decltype(&MFShutdown) stop;
        ~MfScope() { stop(); }
    } mf{shutdown};

    // Pass a local file stream, never a URL, to the source reader.
    ComPtr<IMFByteStream> stream;
    auto open = platform.load<decltype(&MFCreateFile)>("MFCreateFile");
    check(open(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, file.c_str(), &stream));
    ComPtr<IMFSourceReader> reader;
    auto create =
        readWrite.load<decltype(&MFCreateSourceReaderFromByteStream)>("MFCreateSourceReaderFromByteStream");
    check(create(stream.Get(), nullptr, &reader));
    check(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE));
    check(reader->SetStreamSelection(audio, TRUE));

    ComPtr<IMFMediaType> type;
    check(platform.load<decltype(&MFCreateMediaType)>("MFCreateMediaType")(&type));
    check(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    check(type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM));
    check(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels));
    check(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate));
    check(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
    check(type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, frameBytes));
    check(type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * frameBytes));
    if (FAILED(reader->SetCurrentMediaType(audio, nullptr, type.Get()))) {
        check(type->DeleteItem(MF_MT_AUDIO_NUM_CHANNELS));
        check(type->DeleteItem(MF_MT_AUDIO_SAMPLES_PER_SECOND));
        check(type->DeleteItem(MF_MT_AUDIO_BLOCK_ALIGNMENT));
        check(type->DeleteItem(MF_MT_AUDIO_AVG_BYTES_PER_SECOND));
        check(reader->SetCurrentMediaType(audio, nullptr, type.Get()));
    }
    const auto format = currentFormat(reader.Get());

    Output output;
    PROPVARIANT duration{};
    if (SUCCEEDED(
            reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration))) {
        auto ticks = duration.vt == VT_UI8 ? duration.uhVal.QuadPart : 0ull;
        PropVariantClear(&duration);
        if (ticks > maxSeconds * ticksPerSecond)
            throw std::runtime_error("Audio exceeds 20 minutes");
        auto expected = size_t(ticks * rate * channels / ticksPerSecond);
        output.pcm.reserve((std::min)(maxSamples, expected + rate * channels));
    }
    unsigned emptyReads = 0;
    for (;;) {
        ComPtr<IMFSample> sample;
        DWORD flags;
        check(reader->ReadSample(audio, 0, nullptr, &flags, nullptr, &sample));
        if (flags & MF_SOURCE_READERF_ERROR)
            throw std::runtime_error("Invalid audio stream");
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            const auto next = currentFormat(reader.Get());
            if (next.hz != format.hz || next.count != format.count)
                throw std::runtime_error("Audio format changed mid-stream");
        }
        if (sample) {
            appendSample(sample.Get(), format, output);
            emptyReads = 0;
        } else if (++emptyReads > 1024) {
            throw std::runtime_error("No audio samples received");
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
            break;
    }
    if (output.pcm.empty())
        throw std::runtime_error("Empty audio file");
    return std::move(output.pcm);
}
} // namespace localmusic
