#pragma once
#include "input/host.hpp"
#include "render/stage.hpp"
#include "xr/stereo.hpp"
#include "audio/player.hpp"
#include "audio/feedback.hpp"
#include "avatar/avatar_library.hpp"
#include "storage/persistence.hpp"
#include "audio/music_import.hpp"
#include <chrono>
#include <fstream>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
inline constexpr wchar_t title[] = L"Orbit Pop";

class App {
    Host& host;
    std::ostream& log;
    fs::path data;
    Stereo xr;
    Stage stage;
    Avatar dancer;
    Player music;
    Feedback feedback;
    localmusic::Importer importer;
    AvatarLibrary models;
    std::wstring caption;
    bool pcOnly;
    bool dualSensePresent = false;
    storage::ScoreStore scores;
    unsigned heldHeads = 0;
    std::uint64_t trackingGeneration = 0;
    bool stalled = false, unsaved = false, albumUnsaved = false;

    void save();
    void saveAlbum();
    bool loadAvatar(const fs::path& path);
    void showAvatar(int index);
    bool choose(int index);
    void importAvatar(const fs::path& path);
    void browseAvatar();
    void saveLibrary();
    void importFiles(const std::vector<fs::path>& files);
    void menu(int key);
    void beginPlay();
    void finish();
    void pause();
    void playInput();
    void update();
    void setControls(const Press& event);

  public:
    App(Host& host, std::ostream& log, fs::path data, Launch options);
    ~App();
    void loop();
};
