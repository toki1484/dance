#include "avatar_library.hpp"
#include <cassert>
#include <chrono>
#include <sstream>

namespace fs = std::filesystem;

struct Fixture {
    fs::path previous = fs::current_path();
    fs::path root =
        fs::temp_directory_path() /
        ("orbit-vrm-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() {
        if (!fs::create_directory(root))
            throw std::runtime_error("Cannot create test directory");
        fs::create_directories(root / "game/avatars");
        fs::current_path(root / "game");
    }
    ~Fixture() {
        std::error_code ec;
        fs::current_path(previous, ec);
        fs::remove_all(root, ec);
    }
};

int main() {
    Fixture fixture;
    const auto mine = fixture.root / fs::u8path(u8"星空 るみ.VrM");
    const auto xyna = fs::path("avatars/XYNA-avatar_v1.0.0.zip");
    const auto base = fs::path("avatars/default.vrm");
    std::ofstream(mine) << "personal";
    std::ofstream(xyna) << "archive";
    std::ofstream(base) << "automatic";
    std::ofstream("avatars/no.zip") << "unrelated";
    fs::create_directory("avatars/directory.vrm");
    auto available = [](const fs::path& file) { return fs::is_regular_file(file) || file.parent_path() == "assets"; };
    auto startup = [&](std::string record, fs::path expected) {
        AvatarLibrary library;
        std::istringstream saved(record);
        int index = library.start(saved, available);
        assert(library.files.at(index) == expected);
        return library;
    };
    auto models = startup("", xyna);
    assert(models.count() == 5);
    assert(models.add(fs::absolute(base)) == 3);
    assert(models.add(fs::absolute("assets/Seren.vrm")) == 1);
    assert(models.add(fs::absolute("avatars/no.zip")) < 0);
    assert(models.add("../untrusted.vrm") < 0);
    assert(models.add(mine) == 5);
    assert(models.add(fixture.root / "game" / ".." / mine.filename()) == 5);

    std::ostringstream saved;
    models.write(saved, 5);
    assert(saved.str() == mine.generic_u8string() + "\n");
    auto restored = startup(saved.str(), mine);
    assert(restored.count() == 6 && restored.add(mine) == 5);
    startup(mine.generic_u8string() + "\r\n", mine);
    std::ostringstream bundled;
    restored.write(bundled, 1);
    startup(bundled.str(), "assets/Seren.vrm");
    startup("avatars/default.vrm\n", base);
    startup("../untrusted.vrm\n", xyna);
    startup(std::string("assets/Lumi.vrm\0.xyz", 20), xyna);

    std::string contents;
    std::ifstream(mine) >> contents;
    assert(contents == "personal");
    fs::rename(mine, fixture.root / "moved.vrm");
    assert(startup(saved.str(), xyna).count() == 5);
    fs::rename(xyna, "disabled.zip");
    startup(saved.str(), base);
    fs::rename(base, "disabled.vrm");
    startup(saved.str(), "assets/Melo.vrm");
}
