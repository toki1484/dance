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
#include "third_party/vendor/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "third_party/vendor/miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "third_party/vendor/stb_vorbis.c"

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
void validateOgg(const std::vector<unsigned char>& bytes) {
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
    bool ended = false;
    for (size_t pos = 0; pos < bytes.size();) {
        const auto* page = bytes.data() + pos;
        size_t remaining = bytes.size() - pos;
        if (remaining < 27 || std::memcmp(page, "OggS", 4) || page[4] || 27u + page[26] > remaining)
            throw std::runtime_error("Invalid Ogg page");
        size_t size = 27u + page[26];
        for (int i = 0; i < page[26]; ++i)
            size += page[27 + i];
        if (size > remaining)
            throw std::runtime_error("Incomplete Ogg page");
        uint32_t crc = 0;
        for (size_t i = 0; i < size; ++i) {
            unsigned byte = (i >= 22 && i < 26) ? 0 : page[i];
            crc = (crc << 8) ^ table[(crc >> 24) ^ byte];
        }
        if (crc != little32(page + 22))
            throw std::runtime_error("Damaged Ogg page");
        ended = (page[5] & 4) != 0;
        pos += size;
    }
    if (!ended)
        throw std::runtime_error("Incomplete Ogg file");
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
        throw std::runtime_error("Unsupported audio format");
    const auto name = path.u8string();
    if (name.find("://") != std::string::npos || name.rfind("//", 0) == 0 || name.rfind("\\\\", 0) == 0)
        throw std::runtime_error("Select a local audio file");
#ifdef _WIN32
    if (GetDriveTypeW(fs::absolute(path).root_path().c_str()) == DRIVE_REMOTE)
        throw std::runtime_error("Select a local audio file");
#endif
    if (!fs::is_regular_file(path))
        throw std::runtime_error("Audio file not found");
    if (format == ma_encoding_format_wav) {
        // dr_wav can silently shorten a truncated RIFF stream to its physical size.
        std::ifstream input(path, std::ios::binary);
        std::array<unsigned char, 12> header{};
        if (!input.read(reinterpret_cast<char*>(header.data()), header.size()))
            throw std::runtime_error("Invalid WAV header");
        if (!std::memcmp(header.data(), "RIFF", 4)) {
            auto size = little32(header.data() + 4);
            if (size != UINT32_MAX && 8ull + size > fs::file_size(path))
                throw std::runtime_error("Incomplete WAV file");
        }
    }
}

struct Decoder {
    ma_decoder handle{};
    std::vector<unsigned char> ogg;
    Decoder(const fs::path& path, ma_encoding_format format) {
        auto config = ma_decoder_config_init(ma_format_s16, 2, outputRate);
        config.encodingFormat = format;
        ma_result status;
        if (format == ma_encoding_format_vorbis) {
            // stb_vorbis has no wide-path file API. Its in-memory reader also
            // provides an exact frame count, unlike the streaming reader.
            auto bytes = fs::file_size(path);
            if (!bytes || bytes > 256 * 1024 * 1024)
                throw std::runtime_error("Empty or oversized Ogg file");
            ogg.resize(size_t(bytes));
            std::ifstream input(path, std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(ogg.data()), ogg.size()))
                throw std::runtime_error("Cannot read Ogg file");
            validateOgg(ogg);
            status = ma_decoder_init_memory(ogg.data(), ogg.size(), &config, &handle);
        } else {
#ifdef _WIN32
            status = ma_decoder_init_file_w(path.c_str(), &config, &handle);
#else
            status = ma_decoder_init_file(path.c_str(), &config, &handle);
#endif
        }
        if (status != MA_SUCCESS)
            throw std::runtime_error("Cannot open audio file");
    }
    ~Decoder() { ma_decoder_uninit(&handle); }
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
};
} // namespace

bool supported(const fs::path& path) {
    return formatOf(path) != ma_encoding_format_unknown;
}

std::vector<int16_t> decode(const fs::path& path) {
    auto format = formatOf(path);
    validateFile(path, format);
    Decoder decoder(path, format);
    ma_uint64 declared = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder.handle, &declared);
    if (declared > maxFrames)
        throw std::runtime_error("Audio exceeds 20 minutes");
    if (!declared && format == ma_encoding_format_vorbis)
        throw std::runtime_error("Incomplete Ogg file");
    std::vector<int16_t> pcm;
    pcm.reserve(size_t(2 * declared + 2));
    std::array<int16_t, 8192> chunk;
    for (;;) {
        ma_uint64 frames = 0;
        auto status = ma_decoder_read_pcm_frames(&decoder.handle, chunk.data(), chunk.size() / 2, &frames);
        if (status != MA_SUCCESS && status != MA_AT_END)
            throw std::runtime_error("Cannot decode audio file");
        if (pcm.size() / 2 + frames > maxFrames)
            throw std::runtime_error("Audio exceeds 20 minutes");
        pcm.insert(pcm.end(), chunk.begin(), chunk.begin() + frames * 2);
        if (!frames || status == MA_AT_END)
            break;
    }
    // Resampling can round the final frame differently from the metadata.
    if (pcm.empty() || pcm.size() / 2 + 1 < declared)
        throw std::runtime_error("Empty or incomplete audio file");
    return pcm;
}
} // namespace localmusic
