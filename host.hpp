#pragma once
#include <windows.h>
#include <shellapi.h>
#include <xinput.h>
#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <vector>
#include <string>
#include <stdexcept>
#include <filesystem>
#include <algorithm>
#include <utility>
#include <optional>

struct Press {
    int key;
    DWORD time;
    bool controller = false;
    bool released = false;
};
class Host {
    HGLRC gl = nullptr;
    glm::vec2 previewOffset{0};
    RECT viewport{};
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
                UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
                for (UINT i = 0; i < count; ++i) {
                    std::wstring path(DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
                    path.resize(DragQueryFileW(drop, i, path.data(), DWORD(path.size())));
                    if (!path.empty())
                        self->dropped.emplace_back(path);
                }
                DragFinish(drop);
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
            state.Gamepad.wButtons = 0; // disconnect releases any held notes
            port = (port + 1) % XUSER_MAX_COUNT;
            nextPoll = GetTickCount64() + 250;
        }
        WORD down = state.Gamepad.wButtons;
        WORD edge = down & ~buttons;
        WORD up = buttons & ~down;
        buttons = down;
        if (!active())
            return;
        DWORD time = GetTickCount();
        auto emit = [&](int mask, int key) {
            if (edge & mask)
                presses.push_back({key, time, true});
        };
        emit(XINPUT_GAMEPAD_DPAD_LEFT, VK_LEFT);
        emit(XINPUT_GAMEPAD_DPAD_RIGHT, VK_RIGHT);
        emit(XINPUT_GAMEPAD_DPAD_UP, VK_UP);
        emit(XINPUT_GAMEPAD_DPAD_DOWN, VK_DOWN);
        emit(XINPUT_GAMEPAD_START, playing ? 'P' : VK_RETURN);
        emit(XINPUT_GAMEPAD_BACK, VK_ESCAPE);
        constexpr int menuKeys[] = {VK_F2, VK_RETURN, 'V', VK_ESCAPE};
        for (int i = 0; i < 4; ++i) {
            emit(laneButtons[i], playing ? laneKeys[i] : menuKeys[i]);
            if (playing && (up & laneButtons[i]) && !laneDown(i))
                presses.push_back({laneKeys[i], time, true, true});
        }
        emit(XINPUT_GAMEPAD_LEFT_SHOULDER, 'Q');
        emit(XINPUT_GAMEPAD_RIGHT_SHOULDER, 'E');
    }

  public:
    static constexpr char laneKeys[] = "DFJK";
    static constexpr WORD laneButtons[] = {XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_Y,
                                           XINPUT_GAMEPAD_B};
    bool laneDown(int lane) const {
        return (buttons & laneButtons[lane]) || (GetKeyState(laneKeys[lane]) & 0x8000);
    }
    bool landscape = true;
    HWND window = nullptr;
    HDC dc = nullptr;
    bool changed = false, quit = false;
    std::vector<Press> presses;
    std::optional<glm::vec2> click;
    std::vector<std::filesystem::path> dropped;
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
        int w = int(std::min((area.bottom - area.top - 104) * 16 / 9, area.right - area.left - 56));
        w = std::clamp(w, 480, 1600);
        const DWORD style = WS_OVERLAPPEDWINDOW;
        RECT box{0, 0, w, w * 9 / 16};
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
        click.reset();
        dropped.clear();
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT)
                quit = true;
            if (!playing && m.hwnd == window && m.message == WM_LBUTTONDOWN) {
                POINT p{short(LOWORD(m.lParam)), short(HIWORD(m.lParam))};
                // Menu buttons are at z = 0, fixed on the panel even as the
                // mouse moves the virtual camera. Ignore the letterbox area.
                if (PtInRect(&viewport, p)) {
                    float x = float(p.x - viewport.left) / (viewport.right - viewport.left);
                    float y = float(p.y - viewport.top) / (viewport.bottom - viewport.top);
                    click = glm::vec2((x - .5f) * (landscape ? 16.f / 9 : .5f), .5f - y) * 136.08f;
                }
            }
            if (playing && (m.message == WM_KEYUP || m.message == WM_SYSKEYUP)) {
                for (int i = 0; i < 4; ++i)
                    if (m.wParam == WPARAM(laneKeys[i]) && !(buttons & laneButtons[i]))
                        presses.push_back({laneKeys[i], m.time, false, true});
            }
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
    // Monocular desktop preview only. The real stereo cameras are supplied by
    // OpenXR. An off-axis frustum keeps the glass (z = 0) stationary as the
    // virtual viewer moves; rotating the entire model would also move the HUD.
    glm::mat4 preview(float elapsed) {
        RECT r{};
        GetClientRect(window, &r);
        landscape = r.right >= r.bottom;
        float ratio = landscape ? 16.f / 9 : .5f;
        int w = std::max(1, std::min(int(r.right), int(r.bottom * ratio)));
        int h = std::max(1, int(std::lround(w / ratio)));
        int x = (r.right - w) / 2, y = (r.bottom - h) / 2;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(x, y, w, h);
        viewport = {x, y, x + w, y + h};
        POINT p{};
        glm::vec2 offset(0);
        if (GetCursorPos(&p) && WindowFromPoint(p) == window && ScreenToClient(window, &p) &&
            PtInRect(&viewport, p)) {
            offset.x = 50.f * (2.f * (p.x - x) / w - 1.f);
            offset.y = 24.f * (1.f - 2.f * (p.y - y) / h);
        }
        previewOffset += (offset - previewOffset) * (1.f - std::exp(-12.f * elapsed));
        const float eyeX = previewOffset.x, eyeY = previewOffset.y;
        constexpr float distance = 400.f, nearMM = 100.f, k = nearMM / distance;
        float half = ratio * 68.04f;
        return glm::frustum((-half - eyeX) * k, (half - eyeX) * k, (-68.04f - eyeY) * k, (68.04f - eyeY) * k,
                            nearMM, 1000.f) *
               glm::translate(glm::mat4(1), glm::vec3(-eyeX, -eyeY, -distance));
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
