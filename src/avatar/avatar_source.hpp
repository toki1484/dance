#pragma once
#include "avatar.hpp"
#include "storage/local_path.hpp"
#include <stb_image.h>
#include <string_view>

// Only the original, single-file XYNA distribution uses this path. No ZIP
// member name becomes a filesystem path, even temporarily.
namespace xyna {
inline constexpr std::string_view member = "XYNA-avatar_v1.0.0.vrm";
inline constexpr size_t vrmSize = 37288032, archiveSize = 9275347;
inline constexpr uint32_t vrmCrc = 0x0028891d, archiveCrc = 0x4cdca2ce;

inline uint32_t crc32(const std::vector<uint8_t>& bytes) {
    static const auto table = [] {
        std::array<uint32_t, 256> entries{};
        for (uint32_t i = 0; i < entries.size(); ++i) {
            uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit)
                c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0u);
            entries[i] = c;
        }
        return entries;
    }();
    uint32_t crc = 0xffffffffu;
    for (uint8_t byte : bytes)
        crc = table[(crc ^ byte) & 255] ^ (crc >> 8);
    return ~crc;
}

inline void require(bool valid) {
    if (!valid)
        throw std::runtime_error("Expected the original XYNA-avatar_v1.0.0 ZIP or VRM");
}

inline void verifyVrm(const std::vector<uint8_t>& bytes) {
    require(bytes.size() == vrmSize && crc32(bytes) == vrmCrc);
}

inline std::vector<uint8_t> inflate(const std::vector<uint8_t>& bytes) {
    // Fixed offsets and bounds for the vendor's exact v1.0.0 archive. It
    // stores sizes and CRC in a data descriptor after the DEFLATE stream.
    constexpr size_t payload = 30 + member.size() + 32;
    constexpr size_t compressed = 9275133;
    constexpr size_t descriptor = payload + compressed;
    constexpr size_t directory = descriptor + 16;
    constexpr size_t end = directory + 46 + member.size() + 24;
    static_assert(end + 22 == archiveSize);
    require(bytes.size() == archiveSize && crc32(bytes) == archiveCrc);
    auto word = [&](size_t i) { return uint32_t(bytes[i]) | (uint32_t(bytes[i + 1]) << 8); };
    auto dword = [&](size_t i) { return word(i) | (word(i + 2) << 16); };
    auto named = [&](size_t i) { return std::equal(member.begin(), member.end(), bytes.begin() + i); };
    auto sizes = [&](size_t i) {
        return dword(i) == vrmCrc && dword(i + 4) == compressed && dword(i + 8) == vrmSize;
    };
    require(dword(0) == 0x04034b50 && word(6) == 8 && word(8) == 8 && word(26) == member.size() &&
            word(28) == 32 && named(30));
    require(dword(descriptor) == 0x08074b50 && sizes(descriptor + 4));
    require(dword(directory) == 0x02014b50 && word(directory + 8) == 8 && word(directory + 10) == 8 &&
            sizes(directory + 16) && word(directory + 28) == member.size() && word(directory + 30) == 24 &&
            word(directory + 32) == 0 && word(directory + 34) == 0 && dword(directory + 42) == 0 &&
            named(directory + 46));
    require(dword(end) == 0x06054b50 && dword(end + 4) == 0 && word(end + 8) == 1 && word(end + 10) == 1 &&
            dword(end + 12) == end - directory && dword(end + 16) == directory && word(end + 20) == 0);

    std::vector<uint8_t> vrm(vrmSize);
    int length = stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(vrm.data()), int(vrmSize),
                                                  reinterpret_cast<const char*>(bytes.data() + payload),
                                                  int(compressed));
    require(length == int(vrmSize));
    verifyVrm(vrm);
    return vrm;
}
enum class Format { Other, Archive, Vrm };
inline Format identify(const std::filesystem::path& path) {
    auto name = path.filename().u8string();
    for (auto& c : name)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    if (name.rfind("1-", 0) == 0)
        name.erase(0, 2);
    if (name == "xyna-avatar_v1.0.0.zip")
        return Format::Archive;
    if (name == "xyna-avatar_v1.0.0.vrm")
        return Format::Vrm;
    return Format::Other;
}
} // namespace xyna

inline bool isXynaName(const std::filesystem::path& path) {
    return xyna::identify(path) != xyna::Format::Other;
}

inline std::vector<uint8_t> readAvatarSource(const std::filesystem::path& path) {
    // Recheck at the point of use. The drive or file may have changed since
    // startup, including when cycling models with V.
    if (!storage::isLocal(path))
        throw std::runtime_error("Select a local VRM or XYNA archive");
    auto format = xyna::identify(path);
    if (format == xyna::Format::Other)
        return readFile(path);
    const bool zip = format == xyna::Format::Archive;
    xyna::require(std::filesystem::file_size(path) == (zip ? xyna::archiveSize : xyna::vrmSize));
    auto bytes = readFile(path);
    if (zip)
        return xyna::inflate(bytes);
    xyna::verifyVrm(bytes);
    return bytes;
}
