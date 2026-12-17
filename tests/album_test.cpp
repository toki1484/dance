#ifdef NDEBUG
#undef NDEBUG
#endif
#include "storage/album.hpp"
#include <cassert>

namespace fs = std::filesystem;

static std::string bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), {}};
}

static bool archived(const fs::path& file, const std::string& original) {
    auto prefix = file.filename().string() + ".corrupt-";
    for (const auto& item : fs::directory_iterator(file.parent_path()))
        if (item.path().filename().string().rfind(prefix, 0) == 0 && bytes(item.path()) == original)
            return true;
    return false;
}

int main() {
    auto folder =
        fs::temp_directory_path() /
        ("orbit-album-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(folder));
    auto file = folder / "album.txt", backup = folder / "album.txt.bak";

    Album a;
    assert(!a.save() && a.load(file) && a.sound && !a.recovered() && !fs::exists(file));
    for (int i : {-1, 10, 100000})
        assert(a.earn(i, {}, loveMedal) == 0 && a.medals(i) == 0);
    for (unsigned bits : {0u, 8u, 9u, ~0u})
        assert(a.earn(0, {}, bits) == 0 && a.earn(0, 0, bits) == 0);
    assert(a.total() == 0);
    assert(a.earn(9, {}, loveMedal) == loveMedal);
    assert(a.earn(9, {}, loveMedal | beatMedal) == beatMedal);
    assert(a.earn(9, {}, beatMedal) == 0);
    assert(a.earn(0, 0, beatMedal) == beatMedal);
    assert(a.earn(9, 0, starMedal) == starMedal);
    assert(a.earn(-1, UINT64_MAX, loveMedal) == loveMedal);
    assert(a.total() == 2 && a.medals(0) == 0 && a.medals(9, 0) == 6);
    a.sound = false;
    assert(a.save() && bytes(file) == bytes(backup));
    Album b;
    assert(b.load(file) && !b.recovered() && !b.sound);
    assert(b.total() == 2 && b.medals(9) == 3 && b.medals(-1, 0) == 6 && b.medals(0, UINT64_MAX) == 1);
    assert(b.earn(9, {}, 7) == starMedal && b.earn(9, {}, 7) == 0);
    for (int i = 0; i < 10; ++i)
        b.earn(i, {}, 7);
    assert(b.total() == 30);

    // Keep new medals and preferences while restoring rows lost to truncation.
    std::string partial = "ALBUM_V1 1\nSONG 0 4\nLOCAL 0 1\n";
    std::ofstream(file, std::ios::binary) << partial;
    assert(b.load(file) && b.recovered() && b.sound && b.total() == 3);
    assert(b.medals(0) == 4 && b.medals(9) == 3 && b.medals(0, 0) == 7 && b.medals(0, UINT64_MAX) == 1);
    assert(bytes(file) == partial && b.save() && archived(file, partial));
    assert(a.load(file) && !a.recovered() && a.sound && a.total() == 3);

    std::string fewer = "ALBUM_V1 0\nSONG 9 1\nEND 1\n";
    std::ofstream(file, std::ios::binary) << fewer;
    assert(a.load(file) && a.recovered() && !a.sound && a.total() == 3);
    assert(a.medals(0, 0) == 7 && a.save() && archived(file, fewer));
    std::ofstream(file) << "ALBUM_V1";
    assert(a.load(file) && a.recovered() && !a.sound && a.total() == 3 && a.save());

#ifdef _WIN32
    // A sharing violation must leave both copies intact.
    auto previous = bytes(file);
    HANDLE reader =
        CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(reader != INVALID_HANDLE_VALUE);
    a.sound = true;
    assert(!a.save());
    CloseHandle(reader);
    assert(bytes(file) == previous && bytes(backup) == previous && a.save());
#endif

    // A missing primary must recover the sound preference even without any medals.
    fs::remove(file);
    std::ofstream(backup) << "ALBUM_V1 0\nEND 0\n";
    assert(a.load(file) && a.recovered() && !a.sound && a.total() == 0);
    std::string broken = "ALBUM_V1 9\nSONG -1 1\nSONG 10 2\nSONG 1 0\nSONG 2 9\nSONG 3 1 extra\n"
                         "LOCAL -1 1\nLOCAL 18446744073709551616 4\nUNKNOWN 5 1\nLOCAL 0 2\n"
                         "SONG 4 1\nSONG 4 2\nEND 12\n";
    std::ofstream(backup, std::ios::binary) << broken;
    assert(a.load(file) && a.recovered() && a.sound && a.total() == 2);
    assert(a.medals(4) == 3 && a.medals(0, 0) == 2 && a.medals(0, UINT64_MAX) == 0);
    assert(a.save() && archived(backup, broken));

    // A temporary read error must never allow the on-disk medals to be overwritten.
    fs::remove(backup);
    fs::remove(file);
    assert(fs::create_directory(file));
    assert(!a.load(file) && !a.save() && fs::is_directory(file));
    a.earn(1, {}, starMedal);
    fs::remove(file);
    std::ofstream(file) << "ALBUM_V1 0\nSONG 2 1\nEND 1\n";
    assert(a.save() && b.load(file) && !b.sound && b.medals(2) == 1 && b.medals(1) == 4);
    std::string future = "ALBUM_V2 1\n";
    std::ofstream(file, std::ios::binary) << future;
    assert(!a.load(file) && !a.save() && bytes(file) == future);
    fs::remove_all(folder);
}
