#pragma once
#include <windows.h>
#include <shellapi.h>
#include <xinput.h>
#include <glad/gl.h>
#include <vector>
#include <string>
#include <stdexcept>
#include <filesystem>
#include <algorithm>
#include <utility>

struct Press {
    int key;
    DWORD time;
    bool controller = false;
};
class Host {
    HGLRC gl = nullptr;
    WORD buttons = 0;
    DWORD port = 0;
    ULONGLONG nextPoll = 0;
    static LRESULT CALLBACK handle(HWND w, UINT msg, WPARAM a, LPARAM b) {
        auto* self = reinterpret_cast<Host*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Host*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);
            SetWindowLongPtrW(w, GWLP_USERDATA, LONG_PTR(self));
        }
        if (self) {
            switch (msg) {
            case WM_CLOSE:
                self->quit = true;
                return 0;
            case WM_DISPLAYCHANGE:
                self->changed = true;
                return 0;
            case WM_DROPFILES: {
                auto drop = reinterpret_cast<HDROP>(a);
                std::wstring path(DragQueryFileW(drop, 0, nullptr, 0) + 1, L'\0');
                path.resize(DragQueryFileW(drop, 0, path.data(), DWORD(path.size())));
                DragFinish(drop);
                self->dropped = path;
                return 0;
            }
            }
        }
        return DefWindowProcW(w, msg, a, b);
    }
    static GLADapiproc proc(const char* name) {
        auto p = wglGetProcAddress(name);
        if (uintptr_t(p) < 4 || uintptr_t(p) == uintptr_t(-1))
            p = GetProcAddress(GetModuleHandleW(L"opengl32.dll"), name);
        return reinterpret_cast<GLADapiproc>(p);
    }
    void context() {
        PIXELFORMATDESCRIPTOR p{sizeof(p), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                PFD_TYPE_RGBA, 32};
        p.cDepthBits = 24;
        p.cAlphaBits = 8;
        int format = ChoosePixelFormat(dc, &p);
        if (!format || !SetPixelFormat(dc, format, &p) || !(gl = wglCreateContext(dc)) ||
            !wglMakeCurrent(dc, gl))
            throw std::runtime_error("Cannot create WGL context");
        using Create = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
        if (auto create = reinterpret_cast<Create>(proc("wglCreateContextAttribsARB"))) {
            for (int v : {46, 45, 43, 41, 33}) {
                const int attribs[] = {0x2091, v / 10, 0x2092, v % 10, 0x9126, 1, 0};
                HGLRC modern = create(dc, nullptr, attribs);
                if (!modern)
                    continue;
                if (wglMakeCurrent(dc, modern)) {
                    wglDeleteContext(gl);
                    gl = modern;
                    break;
                }
                wglDeleteContext(modern);
                wglMakeCurrent(dc, gl);
            }
        }
        if (!gladLoadGL(proc) || !GLAD_GL_VERSION_3_3)
            throw std::runtime_error("OpenGL 3.3 or later required");
        using Interval = BOOL(WINAPI*)(int);
        if (auto swap = reinterpret_cast<Interval>(proc("wglSwapIntervalEXT")))
            swap(0);
    }
    void gamepad(bool playing) {
        if (GetTickCount64() < nextPoll)
            return;
        XINPUT_STATE state{};
        if (XInputGetState(port, &state) != ERROR_SUCCESS) {
            buttons = 0;
            port = (port + 1) % XUSER_MAX_COUNT;
            nextPoll = GetTickCount64() + 250;
            return;
        }
        WORD down = state.Gamepad.wButtons;
        WORD edge = down & ~buttons;
        buttons = down;
        if (!active())
            return;
        auto emit = [&](int mask, int key) {
            if (edge & mask)
                presses.push_back({key, GetTickCount(), true});
        };
        emit(XINPUT_GAMEPAD_DPAD_LEFT, VK_LEFT);
        emit(XINPUT_GAMEPAD_DPAD_RIGHT, VK_RIGHT);
        emit(XINPUT_GAMEPAD_START, playing ? 'P' : VK_RETURN);
        emit(XINPUT_GAMEPAD_BACK, VK_ESCAPE);
        emit(XINPUT_GAMEPAD_X, playing ? 'D' : VK_F2);
        emit(XINPUT_GAMEPAD_A, playing ? 'F' : VK_RETURN);
        emit(XINPUT_GAMEPAD_Y, playing ? 'J' : 'V');
        emit(XINPUT_GAMEPAD_B, playing ? 'K' : VK_ESCAPE);
        emit(XINPUT_GAMEPAD_LEFT_SHOULDER, 'Q');
        emit(XINPUT_GAMEPAD_RIGHT_SHOULDER, 'E');
    }

  public:
    HWND window = nullptr;
    HDC dc = nullptr;
    bool changed = false, quit = false;
    std::vector<Press> presses;
    std::filesystem::path dropped;
    bool active() const {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        return pid == GetCurrentProcessId() && !IsIconic(window);
    }
    int lean() const {
        if (!active())
            return 0;
        int right = (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) || (GetKeyState('E') & 0x8000);
        int left = (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) || (GetKeyState('Q') & 0x8000);
        return 25 * (right - left);
    }
    void open(HINSTANCE instance, HMONITOR monitor) {
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
        wc.lpfnWndProc = handle;
        wc.lpszClassName = L"OrbitPop";
        wc.style = CS_OWNDC;
        if (!RegisterClassW(&wc))
            throw std::runtime_error("Cannot register window");
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(monitor, &mi))
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
        auto area = mi.rcWork;
        int w = int(std::min((area.bottom - area.top - 104) / 2, area.right - area.left - 48));
        w = std::clamp(w, 240, 760);
        const DWORD style = WS_OVERLAPPEDWINDOW;
        RECT box{0, 0, w, 2 * w};
        AdjustWindowRect(&box, style, FALSE);
        int width = box.right - box.left, h = box.bottom - box.top;
        window = CreateWindowW(wc.lpszClassName, L"Orbit Pop", style, (area.left + area.right - width) / 2,
                               (area.top + area.bottom - h) / 2, width, h, nullptr, nullptr, instance, this);
        if (!window)
            throw std::runtime_error("Cannot create window");
        DragAcceptFiles(window, TRUE);
        dc = GetDC(window);
        context();
        ShowWindow(window, SW_SHOW);
        UpdateWindow(window);
    }
    bool pump(bool playing) {
        presses.clear();
        dropped.clear();
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT)
                quit = true;
            if ((m.message == WM_KEYDOWN || (m.message == WM_SYSKEYDOWN && m.wParam == VK_F10)) &&
                !(m.lParam & (1L << 30))) {
                presses.push_back({int(m.wParam), m.time});
                continue;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        gamepad(playing);
        return !quit;
    }
    void viewport() {
        RECT r{};
        GetClientRect(window, &r);
        int w = std::min(r.right, r.bottom / 2);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport((r.right - w) / 2, (r.bottom - 2 * w) / 2, w, 2 * w);
    }
    ~Host() {
        if (gl) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(gl);
        }
        if (dc)
            ReleaseDC(window, dc);
        if (window)
            DestroyWindow(window);
    }
};
