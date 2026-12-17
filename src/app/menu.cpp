#include "app.hpp"
#include <commdlg.h>

bool App::loadAvatar(const fs::path& path) {
    try {
        dancer.load(path);
        return true;
    } catch (const std::exception&) {
        log << "VRM load failed" << std::endl;
        return false;
    }
}
void App::showAvatar(int index) {
    const auto& path = models.files[index];
    stage.model = index;
    stage.xyna = isXynaName(path);
    if (stage.customModel())
        stage.avatarName.set(path, stage.text.texture, "VRM");
    log << "Avatar: " << (stage.customModel() ? "custom" : "built-in") << std::endl;
}
bool App::choose(int index) {
    if (index < 0 || !loadAvatar(models.files.at(index)))
        return false;
    showAvatar(index);
    if (!storage::atomicWrite(data / "avatar.txt", [&](std::ostream& out) { models.write(out, index); })) {
        MessageBoxW(host.window, L"キャラを変更しましたが、次回の起動用に保存できませんでした。", title,
                    MB_ICONWARNING);
    }
    return true;
}
void App::importAvatar(const fs::path& path) {
    int before = models.count();
    if (choose(models.add(path))) {
        stage.help = stage.diagnostic = false;
        stage.library.queued = false;
        return;
    }
    if (models.count() > before)
        models.files.pop_back();
    MessageBoxW(host.window,
                L"モデルを読み込めませんでした。現在のキャラで続けます。\n"
                L"ローカルにある VRM 0.x / 1.0（256 MiB 以下）を選んでください。",
                title, MB_ICONWARNING);
}
void App::browseAvatar() {
    std::vector<wchar_t> name(32768);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = host.window;
    ofn.lpstrFile = name.data();
    ofn.nMaxFile = DWORD(name.size());
    ofn.lpstrTitle = L"中央で踊るキャラを選択";
    ofn.lpstrFilter = L"VRM モデル (*.vrm)\0*.vrm\0XYNA v1.0.0 (ZIP)\0*XYNA-avatar_v1.0.0.zip\0\0";
    ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
                OFN_DONTADDTORECENT;
    if (GetOpenFileNameW(&ofn))
        importAvatar(name.data());
    else if (CommDlgExtendedError())
        MessageBoxW(host.window, L"ファイル選択を開けません。VRM を画面にドロップしてください。", title,
                    MB_ICONWARNING);
}
void App::saveLibrary() {
    if (!storage::atomicWrite(data / "music.txt", [&](std::ostream& out) { stage.library.write(out); })) {
        MessageBoxW(host.window, L"追加曲の一覧を保存できませんでした。", title, MB_ICONWARNING);
    }
}
void App::importFiles(const std::vector<fs::path>& files) {
    if (files.empty())
        return;
    auto& lib = stage.library;
    int selected = -1;
    bool model = false;
    for (const auto& path : files) {
        if (AvatarLibrary::accepts(path)) {
            model = true;
            importAvatar(path);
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
        MessageBoxW(host.window, L"対応する音楽ファイルか VRM モデルを選んでください。", title,
                    MB_ICONINFORMATION);
}
void App::menu(int key) {
    auto& g = stage.game;
    auto& lib = stage.library;
    if (key == VK_F3) {
        stage.album.sound = !stage.album.sound;
        if (stage.album.sound)
            feedback.hit(0, 1, 0, 0);
        else
            feedback.stop();
        saveAlbum();
        return;
    }
    if (key == VK_F8) {
        lib.queued = false;
        stage.albumOpen = !stage.albumOpen;
        stage.albumIndex = g.id;
        stage.studio = stage.help = stage.diagnostic = false;
        return;
    }
    if (stage.albumOpen) {
        auto& index = stage.albumIndex;
        if (key == VK_UP || key == VK_LEFT)
            index = (index + 9) % 10;
        if (key == VK_DOWN || key == VK_RIGHT)
            index = (index + 1) % 10;
        if (key == VK_RETURN) {
            if (lib.active)
                lib.select(-1);
            g.id = index;
            stage.albumOpen = false;
        }
        if (key == VK_ESCAPE)
            stage.albumOpen = false;
        return;
    }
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
    if (key == VK_F4 && stage.diagnostic) {
        pcOnly = false;
        xr.switchBinding();
        return;
    }
    if (key == 'R') {
        pcOnly = false;
        xr.connect();
    }
    if (key == VK_F10) {
        log.flush();
        wchar_t dir[MAX_PATH];
        const UINT len = GetSystemDirectoryW(dir, MAX_PATH);
        if (!len || len >= MAX_PATH ||
            reinterpret_cast<INT_PTR>(ShellExecuteW(
                host.window, L"open", (fs::path(dir) / "notepad.exe").c_str(),
                (L"\"" + (data / "session.log").wstring() + L"\"").c_str(), nullptr, SW_SHOW)) <= 32)
            MessageBoxW(host.window, L"メモ帳でログを開けませんでした。", title, MB_ICONWARNING);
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
    if (key == 'M') {
        lib.queued = false;
        browseAvatar();
        return;
    }
    if (key == 'V') {
        // Skip missing entries and equivalent ZIP / VRM copies of XYNA.
        for (int step = 1; step < models.count(); ++step) {
            int index = (stage.model + step) % models.count();
            if (stage.xyna && isXynaName(models.files[index]))
                continue;
            if (choose(index))
                break;
        }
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
