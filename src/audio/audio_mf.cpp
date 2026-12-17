#include "storage/local_path.hpp"
#include "audio_mf.hpp"
#include "audio_timeline.hpp"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <fstream>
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
        throw AudioError("Media Foundation could not decode this audio file");
}

// Keep both DLLs optional, including on Windows N without the Media Feature Pack.
struct Library {
    HMODULE module;
    explicit Library(const wchar_t* name)
        : module(LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if (!module)
            throw AudioError("Media Foundation is unavailable");
    }
    ~Library() { FreeLibrary(module); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    template <class F> F load(const char* name) const {
        auto proc = GetProcAddress(module, name);
        if (!proc)
            throw AudioError("Media Foundation is unavailable");
        F fn;
        static_assert(sizeof(fn) == sizeof(proc));
        std::memcpy(&fn, &proc, sizeof(fn));
        return fn;
    }
};

fs::path localPath(const fs::path& path) {
    auto ext = path.extension().wstring();
    if (_wcsicmp(ext.c_str(), L".m4a") && _wcsicmp(ext.c_str(), L".aac") && _wcsicmp(ext.c_str(), L".wma"))
        throw AudioError("Unsupported audio format");
    if (!storage::isLocal(path))
        throw AudioError("Select an available local audio file");
    return fs::absolute(path).lexically_normal();
}

// Raw ADTS has no duration field. A system reader's bitrate estimate can
// greatly overstate the duration of a VBR recording with quiet passages.
// Count complete ADTS frames instead. Unknown wrappers have no trusted end.
uint64_t adtsDuration(const fs::path& file, const Cancellation& stop) {
    constexpr unsigned hz[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                               22050, 16000, 12000, 11025, 8000,  7350};
    std::ifstream input(file, std::ios::binary);
    auto left = fs::file_size(file);
    uint64_t samples = 0;
    unsigned frequency = 0;
    while (left) {
        stop.check();
        unsigned char h[7];
        if (!input.read(reinterpret_cast<char*>(h), sizeof h))
            throw AudioError("Incomplete AAC frame");
        if (h[0] != 0xff || (h[1] & 0xf6) != 0xf0)
            return 0; // tags or non-ADTS stream
        unsigned index = (h[2] >> 2) & 15;
        if (index >= 13 || (frequency && hz[index] != frequency))
            return 0;
        frequency = hz[index];
        unsigned bytes = ((h[3] & 3) << 11) | (h[4] << 3) | (h[5] >> 5);
        if (bytes < sizeof h || bytes > left || !input.seekg(bytes - sizeof h, std::ios::cur))
            throw AudioError("Incomplete AAC frame");
        left -= bytes;
        samples += 1024 * (1 + (h[6] & 3));
        if (samples > maxSeconds * frequency)
            throw AudioError("Audio exceeds 20 minutes");
    }
    return frequency ? samples * ticksPerSecond / frequency : 0;
}

constexpr DWORD audio = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
// One outstanding read at a time. Callback storage lives with the COM
// object, never on the importer's stack. Flush on cancellation so closing
// the game does not wait for a blocked synchronous ReadSample.
class SampleReader final : public IMFSourceReaderCallback {
    std::atomic<ULONG> refs{1};
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HRESULT status = S_OK;
    ~SampleReader() { CloseHandle(ready); }

  public:
    DWORD flags = 0;
    LONGLONG time = 0;
    ComPtr<IMFSample> sample;
    SampleReader() {
        if (!ready)
            throw AudioError("Cannot create audio reader");
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (!n)
            delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object)
            return E_POINTER;
        *object = nullptr;
        if (id != __uuidof(IMFSourceReaderCallback) && id != __uuidof(IUnknown))
            return E_NOINTERFACE;
        *object = static_cast<IMFSourceReaderCallback*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnEvent(DWORD, IMFMediaEvent*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnFlush(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnReadSample(HRESULT hr, DWORD, DWORD f, LONGLONG t, IMFSample* data) override {
        status = hr;
        flags = f;
        time = t;
        sample = data;
        SetEvent(ready);
        return S_OK;
    }
    void next(IMFSourceReader* reader, const Cancellation& stop) {
        stop.check();
        sample.Reset();
        check(reader->ReadSample(audio, 0, nullptr, nullptr, nullptr, nullptr));
        auto start = GetTickCount64();
        for (;;) {
            auto result = WaitForSingleObject(ready, 20);
            if (result == WAIT_OBJECT_0)
                break;
            if (stop.stopped() || result != WAIT_TIMEOUT || GetTickCount64() - start >= 30000) {
                reader->Flush(audio);
                stop.check();
                throw AudioError("Audio read timed out");
            }
        }
        stop.check();
        check(status);
    }
};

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
        throw AudioError("Unsupported audio output format");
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
                    throw AudioError("Audio exceeds 20 minutes");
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
        throw AudioError("Invalid audio frame");
    if (format.hz != rate || format.count != channels)
        return output.convert(bytes, size / stride, format);
    auto& pcm = output.pcm;
    const auto offset = pcm.size();
    if (offset + size / sizeof(int16_t) > maxSamples)
        throw AudioError("Audio exceeds 20 minutes");
    pcm.resize(offset + size / sizeof(int16_t));
    std::memcpy(pcm.data() + offset, bytes, size);
}
} // namespace

std::vector<int16_t> decodeMediaFoundation(const fs::path& path, const Cancellation& stop) {
    stop.check();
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
    stop.check();
    ComPtr<SampleReader> pending;
    pending.Attach(new SampleReader);
    ComPtr<IMFAttributes> attributes;
    check(platform.load<decltype(&MFCreateAttributes)>("MFCreateAttributes")(&attributes, 1));
    check(attributes->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, pending.Get()));
    ComPtr<IMFSourceReader> reader;
    auto create =
        readWrite.load<decltype(&MFCreateSourceReaderFromByteStream)>("MFCreateSourceReaderFromByteStream");
    check(create(stream.Get(), attributes.Get(), &reader));
    stop.check();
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
    Timeline timeline;
    uint64_t ticks = 0;
    PROPVARIANT duration{};
    if (!_wcsicmp(file.extension().c_str(), L".aac")) {
        ticks = adtsDuration(file, stop);
    } else if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION,
                                                          &duration))) {
        ticks = duration.vt == VT_UI8 ? duration.uhVal.QuadPart : 0ull;
        PropVariantClear(&duration);
    }
    if (ticks) {
        if (ticks > maxSeconds * ticksPerSecond)
            throw AudioError("Audio exceeds 20 minutes");
        auto expected = size_t(ticks * rate * channels / ticksPerSecond);
        output.pcm.reserve((std::min)(maxSamples, expected + rate * channels) + playbackMargin);
    }
    unsigned emptyReads = 0;
    for (;;) {
        pending->next(reader.Get(), stop);
        auto flags = pending->flags;
        if (flags & MF_SOURCE_READERF_ERROR)
            throw AudioError("Invalid audio stream");
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            const auto next = currentFormat(reader.Get());
            if (next.hz != format.hz || next.count != format.count)
                throw AudioError("Audio format changed mid-stream");
        }
        if (pending->sample || (flags & MF_SOURCE_READERF_STREAMTICK))
            timeline.position(output.pcm, pending->time, !pending->sample);
        if (pending->sample) {
            appendSample(pending->sample.Get(), format, output);
            emptyReads = 0;
        } else if (++emptyReads > 1024) {
            throw AudioError("No audio samples received");
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
            break;
    }
    timeline.finish(output.pcm, ticks);
    if (output.pcm.empty())
        throw AudioError("Empty audio file");
    return std::move(output.pcm);
}
} // namespace localmusic
