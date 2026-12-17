// Optional integration test. Pass the original XYNA archive as argv[1].
// No fixture is distributed and no files are extracted.
#include "avatar/avatar_source.hpp"
#include <iostream>

static void expect(bool condition) {
    if (!condition)
        throw std::runtime_error("Unexpected XYNA import result");
}

template <class F> static void expectError(F operation) {
    try {
        operation();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Accepted invalid XYNA data");
}

int main(int argc, char** argv) {
    expect(isXynaName("avatars/1-XYNA-avatar_v1.0.0.zip"));
    expect(isXynaName("1-XYNA-avatar_v1.0.0.VRM"));
    expect(isXynaName("avatars/XYNA-avatar_v1.0.0.vrm"));
    expect(isXynaName("XYNA-avatar_v1.0.0.ZIP"));
    expect(!isXynaName("XYNA-avatar_v1.0.0.zip.bak"));
    expect(!isXynaName("XYNA-avatar_v1.0.1.zip"));
    expect(!isXynaName("default.vrm"));
    expectError([] { xyna::inflate({}); });
    if (argc < 2)
        return 0;

    expect(xyna::identify(argv[1]) == xyna::Format::Archive);
    auto vrm = readAvatarSource(argv[1]);
    expect(vrm.size() == 37288032 && xyna::crc32(vrm) == 0x0028891d);
    expect(std::string_view(reinterpret_cast<const char*>(vrm.data()), 4) == "glTF");
    vrm[vrm.size() / 2] ^= 1;
    expectError([&] { xyna::verifyVrm(vrm); });

    auto zip = readFile(argv[1]);
    for (size_t pos : {size_t(30), zip.size() / 2, zip.size() - 12}) {
        zip[pos] ^= 1;
        expectError([&] { xyna::inflate(zip); });
        zip[pos] ^= 1;
    }
    zip.pop_back();
    expectError([&] { xyna::inflate(zip); });
    std::cout << "Original XYNA loaded; changed name, data, count, CRC and length rejected.\n";
}
