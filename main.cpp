#include "host.hpp"
#include "player.hpp"
#include "stage.hpp"
#include <mn1/session.hpp>
#include <mn1/target.hpp>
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

class Stereo {
    std::ostream& log;
    mn1::Target target;
    std::unique_ptr<mn1::Session> session;

  public:
    Lean head;
    std::wstring status = L"PC";
    explicit Stereo(std::ostream& out) : log(out) {}
    void connect() {
        session.reset();
        head = {};
        status = L"PC";
        try {
            session = std::make_unique<mn1::Session>(log, "Orbit Pop");
            status = L"MN1 waiting";
        } catch (const std::exception& e) {
            log << "PC fallback: " << e.what() << std::endl;
        }
    }
    void center() {
        head = {};
        if (session)
            session->recenter();
    }
    bool draw(Stage& stage, Avatar& dancer, bool changed) {
        try {
            if (changed && (!session || session->routesChanged()))
                connect();
            if (!session)
                return false;
            // Simulation and vertex updates are complete before frame(). Only
            // the projection matrix and the framebuffer change between eyes.
            float eyes[2]{};
            bool tracked = true;
            auto result = session->frame([&](const mn1::Eye& eye) {
                target.render(eye, [&] { stage.render(dancer, glm::make_mat4(eye.panelMM.data())); });
                eyes[eye.index] = eye.viewerMM[0];
                tracked = tracked && eye.calibrated && eye.positionTracked;
            });
            bool submitted = result == mn1::Frame::submitted;
            head.sample(submitted && tracked, eyes[0], eyes[1]);
            if (result == mn1::Frame::closed) {
                session.reset();
                status = L"PC";
            } else if (!submitted)
                status = L"MN1 waiting";
            else
                status = tracked ? L"MN1 3D + tracking" : L"MN1 3D";
            return submitted;
        } catch (const std::exception& e) {
            log << "XR stopped: " << e.what() << std::endl;
            session.reset();
            head = {};
            status = L"PC";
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
    std::vector<fs::path> models{"assets/Lumi.vrm"};
    std::wstring caption;
    bool pcOnly;
    App(Host& h, std::ostream& out, fs::path path, bool pc)
        : host(h), log(out), data(std::move(path)), xr(log), pcOnly(pc) {
        dancer.load(models[0]);
        std::error_code ec;
        for (auto& f : fs::directory_iterator("avatars", ec))
            if (f.is_regular_file(ec) && !_wcsicmp(f.path().extension().c_str(), L".vrm"))
                models.push_back(f.path());
        std::sort(models.begin() + 1, models.end());
        std::ifstream in(data / "scores.txt");
        int n = 0;
        if (in >> n)
            stage.offset = std::clamp(n, -200, 200);
        for (auto& rec : stage.records)
            if (in >> n)
                rec = std::clamp(n, 0, 1000000);
        if (!pcOnly)
            xr.connect();
    }
    void save() {
        std::ofstream out(data / "scores.txt");
        out << stage.offset << '\n';
        for (int score : stage.records)
            out << score << '\n';
        if (!out)
            log << "Unable to save scores" << std::endl;
    }
    void choose(int index) {
        try {
            Avatar next;
            next.load(models.at(index));
            dancer = std::move(next);
            stage.model = index;
        } catch (const std::exception& e) {
            log << "VRM: " << e.what() << std::endl;
            MessageBoxW(host.window, L"VRM を読み込めませんでした。別のファイルをお試しください。", title,
                        MB_ICONWARNING);
        }
    }
    void menu(int key) {
        auto& g = stage.game;
        if (key == VK_ESCAPE) {
            if (stage.diagnostic || stage.help)
                stage.diagnostic = stage.help = false;
            else
                host.quit = true;
            return;
        }
        if (key == VK_F1) {
            stage.diagnostic = !stage.diagnostic;
            stage.help = false;
        }
        if (key == VK_F2) {
            stage.help = !stage.help;
            stage.diagnostic = false;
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
            } else if (!stage.diagnostic)
                g.id = (g.id + 10 + delta) % 10;
        }
        if (stage.help || stage.diagnostic) {
            if (key == VK_RETURN)
                stage.help = stage.diagnostic = false;
            return;
        }
        if (key == 'V') {
            if (models.size() > 1)
                choose((stage.model + 1) % models.size());
            else
                MessageBoxW(
                    host.window,
                    L"選曲画面に .vrm をドロップするか、avatars フォルダーに入れて再起動してください。",
                    title, MB_OK);
        }
        if (key == VK_RETURN) {
            music.play(g.id);
            g.start(g.id);
            stage.mode = Playing;
            stage.paused = false;
            xr.head = {};
            log << "Start " << songs[g.id].title << " (" << g.notes.size() << " notes)" << std::endl;
        }
    }
    void finish() {
        music.stop();
        auto& g = stage.game;
        stage.mode = Result;
        stage.paused = false;
        if (g.hp) {
            auto& best = stage.records[g.id];
            best = std::max(best, g.score);
            save();
        }
        log << "End HP=" << g.hp << " score=" << g.score << " combo=" << g.best << " grades=" << g.counts[0]
            << "," << g.counts[1] << "," << g.counts[2] << "," << g.counts[3] << std::endl;
    }
    void update() {
        auto& g = stage.game;
        if (stage.mode == Menu && !host.dropped.empty() &&
            !_wcsicmp(host.dropped.extension().c_str(), L".vrm")) {
            models.push_back(host.dropped);
            choose(int(models.size() - 1));
            if (stage.model != int(models.size() - 1))
                models.pop_back();
        }
        stage.tracked = xr.head.ready;
        stage.lean = host.lean() ? float(host.lean()) : xr.head.mm;
        double seconds = stage.mode == Playing ? music.seconds() - stage.offset * .001 : 0;
        DWORD now = GetTickCount();
        auto advance = [&](double age) { g.tick((seconds - age) * songs[g.id].bpm / 60, stage.lean); };
        for (auto& event : host.presses) {
            int key = event.key;
            if (key == 'C') {
                xr.center();
                stage.lean = 0;
                continue;
            }
            if (event.controller)
                stage.pad = true;
            else if (key == VK_RETURN || key == VK_LEFT || key == VK_RIGHT || key == 'V' || key == VK_F2)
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
                music.pause(stage.paused);
                return;
            } else if (!stage.paused) {
                size_t lane = std::string("DFJK").find(char(key));
                if (lane == std::string::npos)
                    continue;
                stage.pad = event.controller;
                advance((now - event.time) * .001);
                g.press(int(lane));
                if (g.over()) {
                    finish();
                    return;
                }
            }
        }
        if (stage.mode == Playing && !stage.paused) {
            advance(0);
            if (g.over())
                finish();
        }
    }
    void loop() {
        const auto start = Clock::now();
        auto nextPreview = start;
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
                host.viewport();
                stage.render(dancer, glm::ortho(-34.02f, 34.02f, -68.04f, 68.04f, -96.f, 96.f));
                SwapBuffers(host.dc);
                nextPreview = before + std::chrono::milliseconds(33);
            }
            auto label = L"Orbit Pop    /    " + xr.status + L"    /    " +
                         models[stage.model].stem().wstring() + L"    /    F2 Help";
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

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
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
        App app(host, log, folder, std::wcscmp(args, L"--pc") == 0);
        app.loop();
        return 0;
    } catch (const std::exception& e) {
        MessageBoxA(nullptr, e.what(), "Orbit Pop", MB_ICONERROR);
        return 1;
    }
}
