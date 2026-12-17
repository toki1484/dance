#include "host.hpp"
#include "runtime.hpp"
#include "player.hpp"
#include "stage.hpp"
#include "avatar_source.hpp"
#include "scores.hpp"
#include "music_import.hpp"
#include <mn1/session.hpp>
#include <mn1/target.hpp>
#include "third_party/MN1Kit/runtime/include/display.hpp"
#include <optional>
#include <memory>
#include <chrono>
#include <cwchar>

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
static const wchar_t* title = L"Orbit Pop";

// Compare the positions from the actual per-eye transforms against the
// rendered rings, in panel mm. Positive left-minus-right means in front.
struct ProjectionCheck {
    static constexpr int depths[3] = {6, 0, -6};
    struct Sample {
        float projected = 0;
        std::optional<float> measured;
    };
    Sample marks[2][3]{};
    int width[2]{}, height[2]{};

    void sample(const mn1::Eye& eye, const glm::mat4& panel, bool readRings) {
        const int index = eye.index, w = eye.width, h = eye.height;
        width[index] = w;
        height[index] = h;
        // A signed OpenXR FOV can reverse GL storage. Express both logged
        // values in physical panel X without changing either rendered eye.
        const float signX = panel[0][0] < 0 ? -1.f : 1.f;
        // Read the attached layer before Target detaches it. Only the first
        // diagnostic frame needs a readback. Never read a released XR image.
        if (readRings) {
            for (GLenum name : {GL_PIXEL_PACK_BUFFER_BINDING, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_PIXELS,
                                GL_PACK_SKIP_ROWS, GL_PACK_ALIGNMENT}) {
                GLint value = 0;
                glGetIntegerv(name, &value);
                if (name == GL_PACK_ALIGNMENT ? value > 4 : value != 0)
                    readRings = false;
            }
        }
        const int radius = h / 68, rows = radius * 2 + 1;
        std::vector<unsigned char> pixels(readRings ? w * rows * 4 : 0);
        for (int i = 0; i < 3; ++i) {
            auto& m = marks[index][i];
            glm::vec4 p = panel * glm::vec4(0, (1 - i) * 23, depths[i], 1);
            m.projected = signX * 34.02f * p.x / p.w;
            if (!readRings)
                continue;
            int y = int((.5f + .5f * p.y / p.w) * h);
            if (y < radius || y + radius >= h)
                continue;
            std::fill(pixels.begin(), pixels.end(), 0);
            glReadPixels(0, y - radius, w, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            // Average over a 4 mm band to reduce pixel quantization. Only
            // outer edges count; the label inside the ring isn't symmetric.
            float sum = 0;
            int count = 0;
            for (int row = 0; row < rows; ++row) {
                int first = w, last = -1;
                for (int x = w / 4; x < 3 * w / 4; ++x) {
                    auto c = pixels.data() + (row * w + x) * 4;
                    if (std::max({c[0], c[1], c[2]}) > 160) {
                        first = std::min(first, x);
                        last = x;
                    }
                }
                float diameter = (last + 1 - first) * 68.04f / w;
                if (diameter > 14.f && diameter < 18.f) {
                    sum += (first + last + 1 - w) * 34.02f / w;
                    ++count;
                }
            }
            if (count > rows / 2)
                m.measured = signX * sum / count;
        }
    }

    // A pass here describes the pair of render targets only. The optics
    // and the runtime's final scan-out cannot be verified by this app.
    const char* layerStatus() const {
        for (int i = 0; i < 3; ++i) {
            auto& l = marks[0][i];
            auto& r = marks[1][i];
            if (!l.measured || !r.measured)
                return "PIXELS  N/A";
            float delta = *l.measured - *r.measured;
            if (!std::isfinite(delta) || std::abs(delta - (l.projected - r.projected)) > .24f ||
                (i == 0 && delta <= .1f) || (i == 1 && std::abs(delta) > .15f) || (i == 2 && delta >= -.1f))
                return "CHECK L/R";
        }
        return "L/R  OK";
    }
    void report(std::ostream& log, bool tracked, bool readRings) const {
        log << "MN1 submitted: layer 0 L " << width[0] << 'x' << height[0] << ", layer 1 R " << width[1]
            << 'x' << height[1] << ", position tracking=" << tracked << '\n';
        for (int i = 0; i < 3; ++i) {
            auto& l = marks[0][i];
            auto& r = marks[1][i];
            log << "  z=" << depths[i] << " mm, projected x (L,R,L-R) mm: " << l.projected << ", "
                << r.projected << ", " << l.projected - r.projected;
            if (readRings) {
                if (l.measured && r.measured)
                    log << "; F1 readback x (L,R,L-R) mm: " << *l.measured << ", " << *r.measured << ", "
                        << *l.measured - *r.measured;
                else
                    log << "; F1 ring readback unavailable";
            }
            log << '\n';
        }
        log.flush();
    }
};

class Stereo {
    std::ostream& log;
    mn1::Target target;
    std::unique_ptr<mn1::Session> session;
    bool loggedPair = false, loggedTracking = false, loggedRings = false;
    Launch options;
    bool configured = false;
    bool d3d = false;
    Clock::time_point opened{};
    void status(const char* code, const wchar_t* message) {
        if (badge != code)
            log << "Display: " << code << std::endl;
        badge = code;
        if (badge != "MN1 LIVE" && badge != "MN1 TRACKED")
            layers.clear();
        detail = message;
    }
    void fallback(const std::exception& e) {
        log << "PC fallback: " << e.what() << std::endl;
        session.reset();
        head = {};
        // Use the exceptions from the bundled Kit instead of matching localized
        // messages or assuming every OpenXR failure means the runtime is absent.
        if (auto* failure = dynamic_cast<const hi::XrFailure*>(&e)) {
            if (failure->code == XR_ERROR_RUNTIME_UNAVAILABLE)
                return status("NO RUNTIME", L"PC表示｜Sony OpenXR ランタイムを確認 → R");
            if (failure->code == XR_ERROR_FORM_FACTOR_UNAVAILABLE ||
                failure->code == XR_ERROR_FORM_FACTOR_UNSUPPORTED)
                return status("NO MN1", L"PC表示｜MN1 接続・機種選択を確認 → R");
            if (failure->code == XR_ERROR_EXTENSION_NOT_PRESENT)
                return status("XR ERROR", L"PC表示｜OpenXR の描画方式を確認 [F10]");
        }
        if (dynamic_cast<const hi::mn1::WrongTarget*>(&e))
            return status("NO MN1", L"PC表示｜Sony ランタイム・MN1 選択を確認 → R");
        status("XR ERROR", L"PC表示｜XR エラー [F10] ログ [R] 再接続");
    }

  public:
    Lean head;
    std::string badge = "PC ONLY", layers;
    std::wstring detail = L"PC表示のみ [R] MN1 に接続";
    explicit Stereo(std::ostream& out, Launch config) : log(out), options(config) {}
    void connect() {
        session.reset();
        head = {};
        loggedPair = loggedTracking = loggedRings = false;
        try {
            if (!configured) {
                preferSonyRuntime(log, options.system);
                configured = true;
            }
            auto start = [&](bool useDX) {
                d3d = useDX;
                auto api = useDX ? mn1::Backend::D3D11 : mn1::Backend::OpenGL;
                session = std::make_unique<mn1::Session>(log, "Orbit Pop", api);
                opened = Clock::now();
            };
            try {
                start(options.d3d);
            } catch (const std::exception& e) {
                if (dynamic_cast<const hi::mn1::WrongTarget*>(&e))
                    throw;
                if (auto xr = dynamic_cast<const hi::XrFailure*>(&e)) {
                    if (xr->code == XR_ERROR_RUNTIME_UNAVAILABLE ||
                        xr->code == XR_ERROR_FORM_FACTOR_UNAVAILABLE ||
                        xr->code == XR_ERROR_FORM_FACTOR_UNSUPPORTED)
                        throw;
                }
                log << "Initial graphics path failed: " << e.what() << "; trying "
                    << (options.d3d ? "OpenGL" : "D3D11") << std::endl;
                start(!options.d3d);
            }
            status("XR WAIT", L"PC表示｜OpenXR 開始待ち");
        } catch (const std::exception& e) {
            fallback(e);
        }
    }
    void center() {
        head = {};
        loggedPair = loggedTracking = loggedRings = false;
        if (session)
            session->recenter();
    }
    bool draw(Stage& stage, Avatar& dancer, bool changed) {
        try {
            if (changed && (!session || session->routesChanged()))
                connect();
            if (!session)
                return false;
            if (!stage.diagnostic)
                loggedRings = false;
            const bool readRings = stage.diagnostic && !loggedRings;
            ProjectionCheck check;
            // Simulation and vertex updates are complete before frame(). Only
            // the projection matrix and the framebuffer change between eyes.
            float eyes[2]{};
            bool tracked = true;
            auto result = session->frame([&](const mn1::Eye& eye) {
                auto panel = glm::make_mat4(eye.panelMM.data());
                target.render(eye, [&] {
                    stage.render(dancer, panel, eye.index);
                    if (!loggedPair || !loggedTracking || readRings)
                        check.sample(eye, panel, readRings);
                });
                eyes[eye.index] = eye.viewerMM[0];
                tracked = tracked && eye.calibrated && eye.positionTracked;
            });
            bool submitted = result == mn1::Frame::submitted;
            head.sample(submitted && tracked, eyes[0], eyes[1]);
            if (result == mn1::Frame::closed) {
                session.reset();
                status("PC ONLY", L"PC表示｜XR 接続終了 [R] 再接続");
            } else if (result == mn1::Frame::held) {
                loggedRings = false;
                status("XR HELD", L"PC表示｜立体描画保留、顔位置・機種を確認");
            } else if (!submitted && !loggedPair && Clock::now() - opened > std::chrono::seconds(45)) {
                throw std::runtime_error("Timed out waiting for OpenXR READY");
            } else if (!submitted) {
                loggedRings = false;
                status("XR WAIT", L"PC表示｜OpenXR 開始待ち");
            } else {
                if (tracked)
                    status("MN1 TRACKED", L"MN1 立体送信中・位置追跡中");
                else
                    status("MN1 LIVE", L"MN1 立体送信中・位置追跡待ち");
                detail += d3d ? L"｜D3D11" : L"｜OpenGL";
                if (!loggedPair || (tracked && !loggedTracking) || readRings) {
                    check.report(log, tracked, readRings);
                    if (readRings)
                        layers = std::string(d3d ? "D3D11" : "OpenGL") + "    " + check.layerStatus();
                    loggedPair = true;
                    loggedTracking |= tracked;
                    loggedRings |= readRings;
                }
            }
            return submitted;
        } catch (const std::exception& e) {
            fallback(e);
            return false;
        }
    }
};

struct App {
    Host& host;
    std::ostream& log;
    fs::path data;
    Stereo xr;
    Stage stage;
    Avatar dancer;
    Player music;
    localmusic::Importer importer;
    std::vector<fs::path> models{"assets/Melo.vrm", "assets/Seren.vrm", "assets/Lumi.vrm"};
    std::wstring caption;
    bool pcOnly;
    App(Host& h, std::ostream& out, fs::path path, Launch options)
        : host(h), log(out), data(std::move(path)), xr(log, options), pcOnly(options.pc) {
        stage.diagnostic = options.diagnostic;
        std::error_code ec;
        // Search avatars/ first, then beside the executable. Keep only one
        // copy of XYNA when both the archive and extracted model are present.
        std::vector<fs::path> candidates;
        for (auto folder : {fs::path("avatars"), fs::path(".")}) {
            auto first = candidates.size();
            for (fs::directory_iterator it(folder, ec), end; it != end; it.increment(ec)) {
                if (!it->is_regular_file(ec))
                    continue;
                auto file = it->path();
                if (isXynaName(file))
                    candidates.push_back(file);
                else if (folder == "avatars" && !_wcsicmp(file.extension().c_str(), L".vrm"))
                    models.push_back(file);
            }
            std::sort(candidates.begin() + first, candidates.end());
        }
        std::sort(models.begin() + 3, models.end());
        for (const auto& candidate : candidates) {
            try {
                dancer.load(candidate);
                stage.model = int(models.size());
                models.push_back(candidate);
                log << "Avatar: " << candidate.u8string() << std::endl;
                break;
            } catch (const std::exception& e) {
                log << "Skipping XYNA: " << e.what() << std::endl;
            }
        }
        auto preferred = std::find_if(models.begin() + 3, models.end(), [](const fs::path& path) {
            return !_wcsicmp(path.filename().c_str(), L"default.vrm");
        });
        if (preferred != models.end())
            stage.customDefault = int(preferred - models.begin());
        if (stage.model == 0 && preferred != models.end()) {
            try {
                dancer.load(*preferred);
                stage.model = stage.customDefault;
                log << "Avatar: avatars/default.vrm" << std::endl;
            } catch (const std::exception& e) {
                // Skip the invalid entry so V can still reach the other models.
                log << "Cannot load avatars/default.vrm, using Melo: " << e.what() << std::endl;
                models.erase(preferred);
                stage.customDefault = -1;
            }
        }
        if (stage.model == 0)
            dancer.load(models[0]);
        stage.xyna = isXynaName(models[stage.model]);
        std::ifstream in(data / "scores.txt");
        auto saved = readScores(in);
        stage.offset = saved.offset;
        stage.records = saved.records;
        stage.placement = saved.placement;
        stage.game.difficulty = saved.difficulty;
        stage.library.records = std::move(saved.local);
        std::ifstream paths(data / "music.txt");
        stage.library.restore("Music", paths);
        if (!pcOnly)
            xr.connect();
    }
    void save() {
        // Preserve the previous file if writing or closing the new one fails.
        auto temp = data / (L"scores-" + std::to_wstring(GetCurrentProcessId()) + L".tmp");
        std::ofstream out(temp);
        writeScores(out, {stage.offset, stage.records, stage.placement, stage.game.difficulty,
                          stage.library.records});
        out.close();
        if (!out || !MoveFileExW(temp.c_str(), (data / "scores.txt").c_str(), MOVEFILE_REPLACE_EXISTING)) {
            log << "Unable to save scores" << std::endl;
            DeleteFileW(temp.c_str());
        }
    }
    bool choose(int index, bool dropped = false) {
        try {
            dancer.load(models.at(index));
            stage.model = index;
            stage.xyna = isXynaName(models[stage.model]);
            return true;
        } catch (const std::exception& e) {
            log << "VRM: " << e.what() << std::endl;
            if (dropped)
                MessageBoxW(host.window, L"VRM を読み込めませんでした。別のファイルをお試しください。", title,
                            MB_ICONWARNING);
            return false;
        }
    }
    void saveLibrary() {
        auto temp = data / (L"music-" + std::to_wstring(GetCurrentProcessId()) + L".tmp");
        std::ofstream out(temp);
        stage.library.write(out);
        out.close();
        if (!out || !MoveFileExW(temp.c_str(), (data / "music.txt").c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(temp.c_str());
            MessageBoxW(host.window, L"追加曲の一覧を保存できませんでした。", title, MB_ICONWARNING);
        }
    }
    void importFiles(const std::vector<fs::path>& files) {
        if (files.empty())
            return;
        auto& lib = stage.library;
        int selected = -1;
        bool model = false;
        for (const auto& path : files) {
            if (isXynaName(path) || !_wcsicmp(path.extension().c_str(), L".vrm")) {
                model = true;
                models.push_back(path);
                if (!choose(int(models.size() - 1), true))
                    models.pop_back();
            } else {
                int id = lib.add(path);
                if (selected < 0)
                    selected = id;
            }
        }
        if (selected >= 0) {
            stage.studio = stage.help = stage.diagnostic = false;
            lib.select(selected);
            saveLibrary();
        } else if (!model)
            MessageBoxW(host.window, L"MP3、WAV、FLAC、OGG、M4A、AAC、WMA の音楽ファイルを選んでください。",
                        title, MB_ICONINFORMATION);
    }
    void beginPlay() {
        auto& g = stage.game;
        auto& lib = stage.library;
        if (lib.active) {
            if (lib.failed) {
                lib.select(lib.index);
                return;
            }
            if (!lib.track) {
                lib.queued = true;
                return;
            }
            lib.queued = false;
            lib.track->start(g);
            music.playStereo(lib.track->audio);
            log << "Start local music BPM=" << g.tempo() << " seconds=" << lib.track->duration;
        } else {
            music.play(g.id, g.difficulty);
            g.start(g.id, g.difficulty);
            log << "Start " << songs[g.id].title;
        }
        stage.mode = Playing;
        stage.paused = false;
        xr.head = {};
        log << " " << difficulties[g.difficulty] << " (" << g.notes.size() << " notes)" << std::endl;
    }
    void menu(int key) {
        auto& g = stage.game;
        auto& lib = stage.library;
        if (key == VK_ESCAPE && lib.queued) {
            lib.queued = false;
            return;
        }
        if (key == VK_F1 || key == VK_F2 || key == VK_F9 || (key >= VK_F5 && key <= VK_F7))
            lib.queued = false;
        if (key == VK_ESCAPE) {
            if (stage.diagnostic || stage.help || stage.studio)
                stage.diagnostic = stage.help = stage.studio = false;
            else
                host.quit = true;
            return;
        }
        if (key == VK_F1) {
            stage.diagnostic = !stage.diagnostic;
            stage.studio = stage.help = false;
        }
        if (key == VK_F2) {
            stage.help = !stage.help;
            stage.studio = stage.diagnostic = false;
        }
        if (key == VK_F9 || (key >= VK_F5 && key <= VK_F7)) {
            stage.diagnostic = stage.help = false;
            stage.studio = key == VK_F9 ? !stage.studio : true;
            auto& p = stage.placement;
            if (key == VK_F5)
                p.depth = (p.depth + 1) % 3;
            if (key == VK_F6)
                p.size = (p.size + 1) % 3;
            if (key == VK_F7)
                p = {};
            if (key != VK_F9)
                save();
            log << "Studio: foot z=" << p.z() << " mm, scale=" << p.percent() << "%" << std::endl;
            return;
        }
        if (key == 'R') {
            pcOnly = false;
            xr.connect();
        }
        if (key == VK_F10) {
            log.flush();
            ShellExecuteW(host.window, L"open", L"notepad.exe",
                          (L"\"" + (data / "session.log").wstring() + L"\"").c_str(), nullptr, SW_SHOW);
        }
        if (key == VK_LEFT || key == VK_RIGHT) {
            int delta = key == VK_LEFT ? -1 : 1;
            if (stage.help) {
                stage.offset = std::clamp(stage.offset + 5 * delta, -200, 200);
                save();
            } else if (!stage.diagnostic && !stage.studio) {
                if (lib.active)
                    lib.select((lib.index + lib.count() + delta) % lib.count());
                else
                    g.id = (g.id + 10 + delta) % 10;
            }
        }
        if (stage.help || stage.diagnostic) {
            if (key == VK_RETURN)
                stage.help = stage.diagnostic = false;
            return;
        }
        if (key == 'V') {
            // A broken or removed optional file must not block the cycle.
            for (size_t step = 1; step < models.size(); ++step)
                if (choose(int((stage.model + step) % models.size())))
                    break;
        }
        if (stage.studio) {
            if (key == VK_RETURN)
                stage.studio = false;
            return;
        }
        if (key == 'O' || key == VK_TAB || key == 'Q' || key == 'E') {
            lib.queued = false;
            if (key == 'O' || !lib.count())
                importFiles(localmusic::browse(host.window));
            else
                lib.select(lib.active ? -1 : lib.index);
        }
        if (lib.active && (key == VK_NEXT || key == VK_PRIOR))
            lib.select(std::clamp(lib.index + (key == VK_NEXT ? 10 : -10), 0, lib.count() - 1));
        if (lib.active && key == VK_DELETE) {
            lib.queued = false;
            if (size_t(lib.index) < lib.automatic)
                MessageBoxW(host.window,
                            L"この曲は Music "
                            L"フォルダーから読み込んでいます。一覧から外すには、曲を別の場所に移してからゲー"
                            L"ムを再起動してください。",
                            title, MB_ICONINFORMATION);
            else {
                lib.forget();
                saveLibrary();
            }
        }
        if (key == VK_UP || key == VK_DOWN) {
            g.difficulty = (g.difficulty + (key == VK_UP ? 1 : 2)) % 3;
            save();
        }
        if (key == VK_RETURN)
            beginPlay();
    }
    void finish() {
        music.stop();
        auto& g = stage.game;
        stage.mode = Result;
        stage.paused = false;
        if (g.hp) {
            auto& lib = stage.library;
            auto& best =
                lib.active ? lib.records[lib.track->key][g.difficulty] : stage.records[g.difficulty][g.id];
            best = std::max(best, g.score);
            save();
        }
        log << "End HP=" << g.hp << " score=" << g.score << " combo=" << g.best << " grades=" << g.counts[0]
            << "," << g.counts[1] << "," << g.counts[2] << "," << g.counts[3] << std::endl;
    }
    void update() {
        auto& g = stage.game;
        if (stage.mode == Menu) {
            if (!host.dropped.empty())
                importFiles(host.dropped);
            importer.update(stage.library, log);
        }
        stage.tracked = xr.head.ready;
        int manual = host.lean();
        stage.lean = manual || (g.home && g.manualHome) ? float(manual) : xr.head.mm;
        if (stage.mode == Playing && !host.active()) {
            if (!stage.paused) {
                stage.paused = true;
                music.pause(true);
            }
            return;
        }
        double seconds = stage.mode == Playing ? music.seconds() - stage.offset * .001 : 0;
        DWORD now = GetTickCount();
        auto advance = [&](double age) {
            g.tick((seconds - age) * g.tempo() / 60, stage.lean, stage.tracked, manual);
        };
        for (auto& event : host.presses) {
            int key = event.key;
            if (key == 'C') {
                xr.center();
                stage.tracked = false;
                stage.lean = 0;
                continue;
            }
            bool vertical = key == VK_UP || key == VK_DOWN;
            if (vertical && (stage.mode != Menu || stage.help || stage.diagnostic || stage.studio))
                continue;
            if (event.controller)
                stage.pad = true;
            else if (vertical || key == VK_RETURN || key == VK_LEFT || key == VK_RIGHT || key == 'V' ||
                     key == VK_F2)
                stage.pad = false;
            if (stage.mode == Menu) {
                menu(key);
                if (stage.mode == Playing || host.quit)
                    return;
            } else if (stage.mode == Result) {
                if (key == VK_RETURN || key == VK_ESCAPE) {
                    stage.mode = Menu;
                    return;
                }
            } else if (key == VK_ESCAPE) {
                music.stop();
                stage.paused = false;
                stage.mode = Menu;
                return;
            } else if (key == 'P') {
                stage.paused = !stage.paused;
                // Focus loss can swallow key-up events. Recheck physical
                // inputs at the frozen beat before restarting the clock.
                if (!stage.paused) {
                    for (int lane = 0; lane < 4; ++lane)
                        if (!host.laneDown(lane))
                            g.release(lane);
                    if (g.over()) {
                        finish();
                        return;
                    }
                }
                music.pause(stage.paused);
                return;
            } else if (!stage.paused) {
                size_t lane = std::string(Host::laneKeys).find(char(key));
                if (lane == std::string::npos)
                    continue;
                stage.pad = event.controller;
                advance((now - event.time) * .001);
                if (event.released)
                    g.release(int(lane));
                else
                    g.press(int(lane));
                if (g.over()) {
                    finish();
                    return;
                }
            }
        }
        if (stage.mode == Menu && stage.library.queued && stage.library.track && host.active()) {
            beginPlay();
            return;
        }
        if (stage.mode == Playing && !stage.paused) {
            advance(0);
            if (g.over())
                finish();
        }
    }
    void loop() {
        const auto start = Clock::now();
        auto nextPreview = start, previousPreview = start;
        while (host.pump(stage.mode == Playing)) {
            auto before = Clock::now();
            try {
                update();
            } catch (const std::exception& e) {
                music.stop();
                stage.mode = Menu;
                stage.paused = false;
                log << e.what() << std::endl;
                MessageBoxA(host.window, e.what(), "Orbit Pop", MB_ICONWARNING);
            }
            if (host.quit)
                break;
            stage.make(dancer, std::chrono::duration<float>(before - start).count());
            bool live = !pcOnly && xr.draw(stage, dancer, std::exchange(host.changed, false));
            if ((!live || before >= nextPreview) && !IsIconic(host.window)) {
                auto panel = host.preview(std::chrono::duration<float>(before - previousPreview).count());
                previousPreview = before;
                // Use the same posed mesh and song tick for the second aspect ratio.
                if (host.landscape)
                    stage.layout(dancer, true);
                stage.pcStatus(xr.badge, xr.layers);
                stage.render(dancer, panel);
                SwapBuffers(host.dc);
                nextPreview = before + std::chrono::milliseconds(33);
            }
            auto label = L"Orbit Pop｜" + xr.detail + (host.active() ? L"" : L"｜入力待ち") + L"｜" +
                         models[stage.model].stem().wstring();
            if (stage.library.active)
                label += L"｜" + stage.library.files[stage.library.index].stem().wstring();
            if (label != caption) {
                caption = label;
                SetWindowTextW(host.window, caption.c_str());
            }
            if (!live) {
                auto elapsed =
                    std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - before).count();
                if (elapsed < 12)
                    Sleep(DWORD(12 - elapsed));
            }
        }
    }
};

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        SetProcessDPIAware();
    try {
        std::wstring exe(32768, L'\0');
        exe.resize(GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())));
        fs::current_path(fs::path(exe).parent_path());
        const auto local = _wgetenv(L"LOCALAPPDATA");
        auto folder = (local ? fs::path(local) : fs::temp_directory_path()) / L"OrbitPop";
        fs::create_directories(folder);
        std::ofstream log(folder / "session.log");
        Host host;
        host.open(instance, static_cast<HMONITOR>(mn1::previewMonitor()));
        App app(host, log, folder, Launch{});
        app.loop();
        return 0;
    } catch (const std::exception& e) {
        MessageBoxA(nullptr, e.what(), "Orbit Pop", MB_ICONERROR);
        return 1;
    }
}
