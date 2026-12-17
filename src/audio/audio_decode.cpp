#include "storage/local_path.hpp"
#include "audio_decode.hpp"
#include <array>
#include <cstring>
#include <fstream>
#include <stdexcept>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#define MA_NO_THREADING
#define MA_NO_RUNTIME_LINKING
#define STB_VORBIS_HEADER_ONLY
#include "vendor/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "vendor/miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "vendor/stb_vorbis.c"

namespace localmusic {
namespace {
namespace fs = std::filesystem;
constexpr ma_uint32 outputRate = 44100;
constexpr ma_uint64 maxFrames = 20 * 60 * outputRate;

uint32_t little32(const unsigned char* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// stb_vorbis can play through a damaged page and return success. Check each
// page's lacing values and Ogg CRC before accepting it as a complete song.
uint64_t validateOgg(std::ifstream& input, size_t length, const Cancellation& stop) {
    static const auto table = [] {
        std::array<uint32_t, 256> entries{};
        for (uint32_t i = 0; i < entries.size(); ++i) {
            uint32_t c = i << 24;
            for (int bit = 0; bit < 8; ++bit)
                c = (c << 1) ^ ((c >> 31) ? 0x04c11db7u : 0u);
            entries[i] = c;
        }
        return entries;
    }();
    // One page at a time. The largest legal Ogg page has 255 segments.
    std::vector<unsigned char> storage(27 + 255 + 255 * 255);
    auto* page = storage.data();
    auto read = [&](size_t offset, size_t count) {
        if (count > length || !input.read(reinterpret_cast<char*>(page + offset), count))
            throw AudioError("Incomplete Ogg page");
        length -= count;
    };
    while (length) {
        stop.check();
        read(0, 27);
        if (std::memcmp(page, "OggS", 4) || page[4])
            throw AudioError("Invalid Ogg page");
        read(27, page[26]);
        size_t header = 27u + page[26];
        size_t size = header;
        for (int i = 0; i < page[26]; ++i)
            size += page[27 + i];
        read(header, size - header);
        uint32_t crc = 0;
        for (size_t i = 0; i < size; ++i) {
            unsigned byte = (i >= 22 && i < 26) ? 0 : page[i];
            crc = (crc << 8) ^ table[(crc >> 24) ^ byte];
        }
        if (crc != little32(page + 22))
            throw AudioError("Damaged Ogg page");
        if (page[5] & 4) {
            if (length)
                throw AudioError("Multiple Ogg streams are unsupported");
            return uint64_t(little32(page + 6)) | (uint64_t(little32(page + 10)) << 32);
        }
    }
    throw AudioError("Incomplete Ogg file");
}

ma_encoding_format formatOf(const fs::path& path) {
    auto ext = path.extension().u8string();
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    if (ext == ".mp3")
        return ma_encoding_format_mp3;
    if (ext == ".wav")
        return ma_encoding_format_wav;
    if (ext == ".flac")
        return ma_encoding_format_flac;
    if (ext == ".ogg")
        return ma_encoding_format_vorbis;
    return ma_encoding_format_unknown;
}

void validateFile(const fs::path& path, ma_encoding_format format) {
    if (format == ma_encoding_format_unknown)
        throw AudioError("Unsupported audio format");
    if (!storage::isLocal(path))
        throw AudioError("Select an available local audio file");
    if (format == ma_encoding_format_wav) {
        // dr_wav can silently shorten a truncated RIFF stream to its physical size.
        std::ifstream input(path, std::ios::binary);
        std::array<unsigned char, 12> header{};
        if (!input.read(reinterpret_cast<char*>(header.data()), header.size()))
            throw AudioError("Invalid WAV header");
        if (!std::memcmp(header.data(), "RIFF", 4)) {
            auto size = little32(header.data() + 4);
            if (size != UINT32_MAX && 8ull + size > fs::file_size(path))
                throw AudioError("Incomplete WAV file");
        }
    }
}

struct Decoder {
    ma_decoder handle{};
    std::ifstream input;
    const Cancellation& stop;
    ma_uint64 oggFrames = 0;

    // All formats use the same local stream so cancellation also interrupts
    // the decoder's initial scan of a long recording, including VBR MP3.
    static ma_result read(ma_decoder* handle, void* buffer, size_t n, size_t* done) {
        auto& self = *static_cast<Decoder*>(handle->pUserData);
        *done = 0;
        if (self.stop.stopped())
            return MA_AT_END;
        self.input.read(static_cast<char*>(buffer), n);
        *done = size_t(self.input.gcount());
        if (self.input.bad())
            return MA_IO_ERROR;
        return *done ? MA_SUCCESS : MA_AT_END;
    }
    static ma_result seek(ma_decoder* handle, ma_int64 offset, ma_seek_origin origin) {
        auto& self = *static_cast<Decoder*>(handle->pUserData);
        if (self.stop.stopped())
            return MA_AT_END;
        self.input.clear();
        auto way = origin == ma_seek_origin_start     ? std::ios::beg
                   : origin == ma_seek_origin_current ? std::ios::cur
                                                      : std::ios::end;
        return self.input.seekg(offset, way) ? MA_SUCCESS : MA_BAD_SEEK;
    }
    Decoder(const fs::path& path, ma_encoding_format format, const Cancellation& cancel)
        : input(path, std::ios::binary), stop(cancel) {
        if (!input)
            throw AudioError("Cannot read audio file");
        auto config = ma_decoder_config_init(ma_format_s16, 2, outputRate);
        config.encodingFormat = format;
        if (format == ma_encoding_format_vorbis) {
            auto bytes = fs::file_size(path);
            if (!bytes || bytes > 256 * 1024 * 1024)
                throw AudioError("Empty or oversized Ogg file");
            oggFrames = validateOgg(input, size_t(bytes), stop);
            input.seekg(0);
        }
        if (ma_decoder_init(read, seek, this, &config, &handle) != MA_SUCCESS) {
            stop.check();
            throw AudioError("Cannot open audio file");
        }
    }
    ~Decoder() { ma_decoder_uninit(&handle); }
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
};
} // namespace

bool supported(const fs::path& path) {
    return formatOf(path) != ma_encoding_format_unknown;
}

std::vector<int16_t> decode(const fs::path& path, const Cancellation& stop) {
    stop.check();
    auto format = formatOf(path);
    validateFile(path, format);
    Decoder decoder(path, format, stop);
    ma_uint64 declared = 0;
    if (format == ma_encoding_format_vorbis) {
        ma_uint32 hz = 0;
        if (ma_data_source_get_data_format(decoder.handle.pBackend, nullptr, nullptr, &hz, nullptr, 0) !=
                MA_SUCCESS ||
            !hz || decoder.oggFrames > uint64_t(hz) * 1200)
            throw AudioError("Invalid or oversized Ogg duration");
        declared = (decoder.oggFrames * outputRate + hz - 1) / hz;
    } else {
        ma_decoder_get_length_in_pcm_frames(&decoder.handle, &declared);
    }
    stop.check();
    if (declared > maxFrames)
        throw AudioError("Audio exceeds 20 minutes");
    if (!declared && format == ma_encoding_format_vorbis)
        throw AudioError("Incomplete Ogg file");
    std::vector<int16_t> pcm;
    pcm.reserve(size_t(2 * declared + playbackMargin));
    std::array<int16_t, 8192> chunk;
    for (;;) {
        ma_uint64 frames = 0;
        auto status = ma_decoder_read_pcm_frames(&decoder.handle, chunk.data(), chunk.size() / 2, &frames);
        stop.check();
        if (status != MA_SUCCESS && status != MA_AT_END)
            throw AudioError("Cannot decode audio file");
        if (pcm.size() / 2 + frames > maxFrames)
            throw AudioError("Audio exceeds 20 minutes");
        pcm.insert(pcm.end(), chunk.begin(), chunk.begin() + frames * 2);
        if (!frames || status == MA_AT_END)
            break;
    }
    // Resampling can round the final frame differently from the metadata.
    if (pcm.empty() || pcm.size() / 2 + 1 < declared)
        throw AudioError("Empty or incomplete audio file");
    return pcm;
}
} // namespace localmusic
