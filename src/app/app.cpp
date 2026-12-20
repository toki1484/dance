#include "app.hpp"
#include "input/chord.hpp"
#include "input/head.hpp"
#include <tuple>

App::App(Host& h, std::ostream& out, fs::path path, Launch options)
    : host(h), log(out), data(std::move(path)), xr(log, options), pcOnly(options.pc) {
    stage.diagnostic = options.diagnostic;
    std::ifstream avatar(data / "avatar.txt");
    auto initial = models.start(avatar, [&](const auto& file) { return loadAvatar(file); });
    showAvatar(initial);
    auto saved = scores.load(data / "scores.txt");
    if (scores.state() == storage::LoadState::ReadError) {
        unsaved = true;
        MessageBoxW(host.window,
                    L"スコアを読み込めないか、原本を退避できません。安全に読み直せるまで保存を保留します。",
                    title, MB_ICONWARNING);
    } else if (scores.state() == storage::LoadState::Recovered) {
        MessageBoxW(host.window,
                    L"保存ファイルの欠損または破損を検出しました。読み取れた記録と利用可能なバックアップから"
                    L"復元しました。",
                    title, MB_ICONWARNING);
    }
    stage.offset = saved.offset;
    stage.records = saved.records;
    stage.placement = saved.placement;
    stage.game.difficulty = saved.difficulty;
    stage.library.records = std::move(saved.local);
    if (!stage.album.load(data / "album.txt")) {
        albumUnsaved = true;
        MessageBoxW(host.window, L"アルバムを読み込めません。書き込みを保留しました。", title,
                    MB_ICONWARNING);
    } else if (stage.album.recovered())
        MessageBoxW(host.window, L"アルバムを読み取れる記録から復元しました。", title, MB_ICONWARNING);
    std::ifstream paths(data / "music.txt");
    stage.library.restore("Music", paths);
    if (!pcOnly)
        xr.connect();
}

App::~App() {
    feedback.stop();
    music.stop();
    importer.cancel();
}

void App::saveAlbum() {
    while (!stage.album.save()) {
        albumUnsaved = true;
        if (MessageBoxW(host.window,
                        L"メダルや効果音設定を保存できません。空き容量と権限を確認してください。", title,
                        MB_RETRYCANCEL | MB_ICONWARNING) != IDRETRY)
            return;
    }
    albumUnsaved = false;
}

void App::save() {
    while (!scores.save(stage.offset, stage.records, stage.placement, stage.game.difficulty,
                        stage.library.records)) {
        unsaved = true;
        log << "Score or backup write failed" << std::endl;
        if (MessageBoxW(host.window,
                        L"記録またはバックアップの保存に失敗しました。空き容量とアクセス権をご確認ください。"
                        L"キャンセルすると、変更が残らない場合があります。",
                        title, MB_RETRYCANCEL | MB_ICONWARNING) != IDRETRY)
            return;
    }
    unsaved = false;
}

void App::beginPlay() {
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
    stage.addedMedals = 0;
    stage.mode = Playing;
    stage.paused = false;
    heldHeads = host.headButtons();
    xr.resetTracking();
    log << " " << difficulties[g.difficulty] << " (" << g.notes.size() << " notes)" << std::endl;
}

void App::finish() {
    feedback.stop();
    if (!music.stop())
        throw std::runtime_error("Audio stop failed");
    auto& g = stage.game;
    stage.mode = Result;
    stage.paused = false;
    if (!g.failed()) {
        auto& lib = stage.library;
        auto& best =
            lib.active ? lib.records[lib.track->key][g.difficulty] : stage.records[g.difficulty][g.id];
        best = std::max(best, g.score);
        stage.addedMedals = stage.recordFinale();
        if (stage.addedMedals || albumUnsaved)
            saveAlbum();
        save();
    }
    log << "End HP=" << g.hp << " score=" << g.score << " combo=" << g.best << " route=" << g.route
        << " highFive=" << g.returns << " links=" << g.links << " medals=" << stage.medals()
        << " grades=" << g.counts[0] << "," << g.counts[1] << "," << g.counts[2] << "," << g.counts[3]
        << " headGrades=" << g.headCounts[0] << "," << g.headCounts[1] << "," << g.headCounts[2] << ","
        << g.headCounts[3] << " palmTaps=" << g.palm.count << " palmChain=" << g.palm.streak
        << " heartFinales=" << g.palm.finales << " heartCatches=" << g.palm.catches << std::endl;
}

void App::pause() {
    feedback.stop();
    auto& g = stage.game;
    const double seconds = music.pause() - stage.offset * .001;
    g.advance(seconds * g.tempo() / 60);
    if (g.over())
        finish();
    else
        stage.paused = true;
}

void App::setControls(const Press& event) {
    if (event.released)
        return;
    if (event.controller)
        stage.controls = event.dualSense ? Controls::DualSense : Controls::XInput;
    else if (laneIndex(event.key) >= 0 || (event.key >= VK_LEFT && event.key <= VK_DOWN) ||
             event.key == VK_RETURN || event.key == 'V' || event.key == 'M' ||
             dualsense::headBit(event.key) || event.key == VK_F2)
        stage.controls = Controls::Keyboard;
}

void App::playInput() {
    auto& g = stage.game;
    const double seconds = stage.paused ? 0 : music.seconds() - stage.offset * .001;
    const DWORD now = GetTickCount();
    const bool sfx = stage.album.sound;
    const int wall = g.dodgeBeat();
    const bool approaching = wall && g.seconds(wall - g.beat) > .35;
    const int choices = g.bonus, returns = g.returns, links = g.links, catches = g.palm.catches;
    const int ducks = g.ducksCleared, rises = g.rises;
    auto advance = [&](double age) { advanceButtons(g, (seconds - age) * g.tempo() / 60, heldHeads); };
    for (size_t i = 0; i < host.presses.size(); ++i) {
        const auto& event = host.presses[i];
        setControls(event);
        int key = event.key;
        if (key == VK_ESCAPE) {
            feedback.stop();
            if (!music.stop())
                throw std::runtime_error("Audio stop failed");
            stage.paused = false;
            stage.mode = Menu;
            return;
        }
        if (key == 'P') {
            if (!stage.paused) {
                pause();
                return;
            }
            // Focus loss can swallow key-up events. Recheck physical
            // inputs at the frozen beat before restarting the clock.
            for (int lane = 0; lane < 4; ++lane)
                if (!host.laneDown(lane))
                    g.release(lane);
            if (g.over())
                finish();
            else {
                heldHeads = host.headButtons();
                music.resume();
                stage.paused = false;
            }
            return;
        }
        if (!stage.paused && dualsense::headBit(key)) {
            advance((now - event.time) * .001);
            heldHeads = headChord(host.presses, i, heldHeads);
            g.headBeat(0, false, headDirection(heldHeads), 0, headDuck(heldHeads));
            if (g.over()) {
                finish();
                return;
            }
            continue;
        }
        const int lane = laneIndex(key);
        if (stage.paused || lane < 0)
            continue;
        advance((now - event.time) * .001);
        if (event.released)
            g.release(lane);
        else {
            const auto before = g.hits;
            unsigned lanes = chord(host.presses, i);
            g.pressMask(lanes);
            if (sfx)
                for (int keyLane = 0; keyLane < 4; ++keyLane) {
                    const auto& hit = g.hits[keyLane];
                    if ((lanes & (1u << keyLane)) && hit.grade < 3 && hit.beat != before[keyLane].beat)
                        feedback.hit(hit.grade, keyLane, hit.chain, g.route);
                }
        }
        if (g.over()) {
            finish();
            return;
        }
    }
    if (!stage.paused) {
        // Never project this frame's head pose back to an earlier lane event.
        const unsigned current = host.headButtons();
        if (headDirection(current) == headDirection(heldHeads) && headDuck(current) == headDuck(heldHeads))
            advance(0);
        else
            g.advance(seconds * g.tempo() / 60); // Missing edge: the transition time is unknown.
        heldHeads = current;
        g.headBeat(xr.head.mm, stage.tracked, headDirection(heldHeads), xr.head.downMM, headDuck(heldHeads));
        if (sfx && !g.over()) {
            if (approaching && g.dodgeBeat() == wall && g.beat < wall && g.seconds(wall - g.beat) <= .35)
                feedback.dodge();
            if (g.palm.catches != catches)
                feedback.catchHeart();
            if (g.bonus != choices)
                feedback.choose(g.route);
            if (g.returns != returns || g.ducksCleared != ducks || g.rises != rises)
                feedback.highFive(g.route);
            if (g.links != links)
                feedback.link(g.route);
        }
        if (g.over())
            finish();
    }
}

void App::update() {
    auto& g = stage.game;
    if (dualSensePresent != host.dualSenseConnected()) {
        dualSensePresent = host.dualSenseConnected();
        if (dualSensePresent && stage.mode == Menu)
            stage.controls = Controls::DualSense;
        else if (!dualSensePresent && stage.ps5())
            stage.controls = Controls::Keyboard;
        log << "DualSense " << (dualSensePresent ? "connected" : "disconnected") << std::endl;
    }

    for (const auto& event : host.presses)
        if (event.key == 'C') {
            xr.center();
            break;
        }
    stage.tracked = xr.freshTracking();
    if (trackingGeneration != xr.trackingGeneration()) {
        trackingGeneration = xr.trackingGeneration();
        g.loseTracking();
    }
    if (!stage.tracked)
        g.loseTracking();
    const unsigned held = host.headButtons();
    const int manual = headDirection(held);
    stage.downMM = xr.head.downMM;
    stage.duckHeld = stage.mode == Playing && headDuck(held);
    stage.manualLean = manual;
    stage.lean =
        manual || (g.home && g.manualHome) ? float(manual == Game::conflict ? 0 : manual) : xr.head.mm;
    const bool displayStalled = xr.stalled();
    const bool justStalled = displayStalled && !stalled;
    stalled = displayStalled;
    if (stage.mode == Playing) {
        if (!host.active() || host.lostFocus || justStalled) {
            if (!stage.paused)
                pause();
            return;
        }
        playInput();
        return;
    }
    if (stage.mode == Menu) {
        if (host.click && !stage.albumOpen && !stage.help && !stage.studio && !stage.diagnostic) {
            if (Stage::albumButton(host.landscape).contains(*host.click)) {
                menu(VK_F8);
                return;
            }
            if (Stage::avatarButton(host.landscape).contains(*host.click)) {
                menu('M');
                return;
            }
            if (Stage::avatarCycle(host.landscape).contains(*host.click)) {
                menu('V');
                return;
            }
        }
        if (!host.dropped.empty() && !stage.albumOpen)
            importFiles(host.dropped);
        importer.update(stage.library, log);
    }
    auto view = [&] {
        return std::make_tuple(stage.mode, stage.albumOpen, stage.help, stage.diagnostic, stage.studio,
                               stage.library.active, stage.library.queued);
    };
    for (const auto& event : host.presses) {
        int key = event.key;
        if (event.released || ((key == VK_UP || key == VK_DOWN) &&
                               (stage.mode != Menu || stage.help || stage.diagnostic || stage.studio)))
            continue;
        setControls(event);
        if (stage.mode == Result) {
            if (key == VK_RETURN || key == VK_ESCAPE) {
                stage.mode = Menu;
                return;
            }
            continue;
        }
        const auto before = view();
        menu(key);
        if (host.quit || view() != before)
            return;
    }
    if (stage.mode == Menu && stage.library.queued && stage.library.track && host.active())
        beginPlay();
}

void App::loop() {
    const auto start = Clock::now();
    auto nextPreview = start, previousPreview = start;
    while (host.pump(stage.mode == Playing)) {
        auto before = Clock::now();
        try {
            update();
        } catch (const std::exception&) {
            feedback.stop();
            bool stopped = music.stop();
            stage.mode = Menu;
            stage.paused = stage.library.queued = false;
            log << "Input or playback error, audio stopped=" << stopped << std::endl;
            MessageBoxW(host.window,
                        stopped ? L"操作を中断しました。音声出力先とファイルを確認してください。"
                                : L"音声デバイスを解放できません。出力先を確認し、再起動してください。",
                        title, MB_ICONWARNING);
        }
        if (host.quit)
            break;
        const int taps = stage.game.palm.count;
        const float priorHeart = stage.response.heartAge;
        stage.make(dancer, std::chrono::duration<float>(before - start).count());
        if (stage.game.palm.count != taps && stage.album.sound)
            feedback.highFive(stage.game.palm.side);
        if (stage.album.sound && !stage.paused && priorHeart < Game::PalmTap::release &&
            stage.response.heartAge >= Game::PalmTap::release)
            feedback.heart();
        bool live = !pcOnly && xr.draw(stage, dancer, std::exchange(host.changed, false));
        if ((!live || before >= nextPreview) && !IsIconic(host.window)) {
            auto panel = host.preview(std::chrono::duration<float>(before - previousPreview).count());
            previousPreview = before;
            // Use the same posed mesh and song tick for the second aspect ratio.
            if (host.landscape)
                stage.layout(dancer, true);
            stage.pcStatus(xr.badge, xr.layers, xr.binding());
            stage.render(dancer, panel);
            SwapBuffers(host.dc);
            nextPreview = before + std::chrono::milliseconds(33);
        }
        auto label = L"Orbit Pop｜" + xr.detail + (host.active() ? L"" : L"｜入力待ち") +
                     ((unsaved || albumUnsaved) ? L"｜未保存" : L"");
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
