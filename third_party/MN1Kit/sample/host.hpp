#pragma once
// Win32 shell for the sample only. Projects with a WGL context can omit it.
#include <windows.h>
#include "ui_font.hpp"
#include <shellapi.h>
#include <glad/gl.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace demo {
inline GLADapiproc proc(const char* name){
    auto p=wglGetProcAddress(name);
    if(uintptr_t(p)<4 || uintptr_t(p)==uintptr_t(-1))
        p=GetProcAddress(GetModuleHandleW(L"opengl32.dll"),name);
    return reinterpret_cast<GLADapiproc>(p);
}

class Host {
    HWND window=nullptr,canvas=nullptr;
    HDC dc=nullptr;
    HGLRC rc=nullptr;
    HFONT font=nullptr;
    std::wstring status=L"接続を確認中";
    std::wstring detail;
    bool online=false;
    static constexpr int retryId=101,logId=102,cardW=296,height=592;
    static LRESULT CALLBACK handle(HWND w,UINT msg,WPARAM a,LPARAM b){
        auto self=reinterpret_cast<Host*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            self=static_cast<Host*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if(self)switch(msg){
        case WM_CLOSE:self->quit=true;return 0;
        case WM_DISPLAYCHANGE:self->changed=true;return 0;
        case WM_COMMAND:
            if(LOWORD(a)==retryId)self->retry=true;
            if(LOWORD(a)==logId)self->logRequested=true;
            return 0;
        case WM_PAINT:self->paint(w);return 0;
        }
        return DefWindowProcW(w,msg,a,b);
    }
    void paint(HWND w){
        PAINTSTRUCT ps{};
        HDC out=BeginPaint(w,&ps);
        SetBkMode(out,TRANSPARENT);
        const COLORREF ice=RGB(231,241,252),muted=RGB(159,185,210);
        const COLORREF cyan=RGB(68,215,240),amber=RGB(255,181,65);
        HBRUSH bg=CreateSolidBrush(RGB(7,18,33));
        FillRect(out,&ps.rcPaint,bg);
        DeleteObject(bg);
        auto text=[&](int y,int size,COLORREF color,const wchar_t* value,bool bold=false,int x=332){
            HFONT face=CreateFontW(-size,0,0,0,bold?FW_BOLD:FW_NORMAL,0,0,0,DEFAULT_CHARSET,
                0,0,CLEARTYPE_QUALITY,0,hi::uiFont(out));
            auto old=SelectObject(out,face);
            SetTextColor(out,color);
            RECT r{x,y,718,y+size*4};
            DrawTextW(out,value,-1,&r,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
            SelectObject(out,old);
            DeleteObject(face);
        };
        text(34,16,cyan,L"ELF-MN1     /     OpenXR    /    Stereo Array",true);
        text(65,31,ice,L"立体表示の確認",true);
        text(136,21,online?cyan:amber,status.c_str(),true);
        text(173,16,muted,detail.c_str());
        text(255,17,ice,L"MN1 本体で、３つの奥行きを確認します。");
        auto mark=[&](int y,COLORREF ink,const wchar_t* shape,const wchar_t* mm,const wchar_t* label){
            text(y,20,ink,shape,true);
            text(y,20,ink,mm,true,378);
            text(y,19,ice,label,false,492);
        };
        mark(299,amber,L"●",L"+6 mm",L"手前の円");
        mark(338,ice,L"＋",L"  0 mm",L"液晶面の十字");
        mark(377,cyan,L"◆",L"−6 mm",L"奥のひし形");
        text(443,15,muted,L"左の図は PC 用の平面プレビューです。\nC で再計測、Esc で終了します。");
        EndPaint(w,&ps);
    }
    void openGL(){
        dc=GetDC(canvas);
        PIXELFORMATDESCRIPTOR p{sizeof(p),1,PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER,PFD_TYPE_RGBA,32};
        p.cDepthBits=24;p.cAlphaBits=8;
        int format=ChoosePixelFormat(dc,&p);
        if(!format || !SetPixelFormat(dc,format,&p) || !(rc=wglCreateContext(dc)) || !wglMakeCurrent(dc,rc))
            throw std::runtime_error("Cannot create WGL context");
        using Create=HGLRC(WINAPI*)(HDC,HGLRC,const int*);
        if(auto create=reinterpret_cast<Create>(proc("wglCreateContextAttribsARB"))){
            for(int v:{46,45,43,41,33}){
                const int attribs[]={0x2091,v/10,0x2092,v%10,0x9126,1,0};
                HGLRC modern=create(dc,nullptr,attribs);
                if(!modern)continue;
                if(wglMakeCurrent(dc,modern)){wglDeleteContext(rc);rc=modern;break;}
                wglDeleteContext(modern);
                wglMakeCurrent(dc,rc);
            }
        }
        if(!gladLoadGL(proc) || !GLAD_GL_VERSION_3_3)
            throw std::runtime_error("OpenGL 3.3 or later required");
    }
public:
    bool quit=false, retry=true, changed=false, recenter=false, logRequested=false;
    void open(HINSTANCE instance,HMONITOR monitor){
        WNDCLASSW wc{};
        wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.lpfnWndProc=handle;wc.lpszClassName=L"MN1CheckWindow";
        if(!RegisterClassW(&wc))throw std::runtime_error("Cannot register window");
        wc.style=CS_OWNDC;wc.lpfnWndProc=DefWindowProcW;wc.lpszClassName=L"MN1Preview";
        if(!RegisterClassW(&wc))throw std::runtime_error("Cannot register preview");
        const DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
        RECT box{0,0,736,height};AdjustWindowRect(&box,style,FALSE);
        int width=box.right-box.left,h=box.bottom-box.top;
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(monitor,&mi);
        const auto area=mi.rcWork;
        window=CreateWindowW(L"MN1CheckWindow",L"MN1 Check   /   Stereo calibration",style,
            (area.left+area.right-width)/2,(area.top+area.bottom-h)/2,width,h,
            nullptr,nullptr,instance,this);
        if(!window)throw std::runtime_error("Cannot create PC window");
        canvas=CreateWindowW(L"MN1Preview",L"",WS_CHILD|WS_VISIBLE,0,0,cardW,height,
                             window,nullptr,instance,nullptr);
        if(!canvas)throw std::runtime_error("Cannot create PC preview");
        HDC uiDC=GetDC(window);
        font=CreateFontW(-16,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,hi::uiFont(uiDC));
        ReleaseDC(window,uiDC);
        for(int i=0;i<2;++i){
            HWND button=CreateWindowW(L"BUTTON",i?L"ログを開く   F10":L"再接続   R",WS_CHILD|WS_VISIBLE,
                332+i*188,514,178,42,window,reinterpret_cast<HMENU>(INT_PTR(i?logId:retryId)),instance,nullptr);
            SendMessageW(button,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        }
        openGL();
        ShowWindow(window,SW_SHOW);UpdateWindow(window);
    }
    void message(const wchar_t* title,const wchar_t* body,bool success=false){
        if(status==title && detail==body && online==success)return;
        status=title;detail=body;online=success;
        InvalidateRect(window,nullptr,FALSE);
    }
    bool pump(){
        MSG m;
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
            if(m.message==WM_QUIT)quit=true;
            if((m.message==WM_KEYDOWN || m.message==WM_SYSKEYDOWN) && !(m.lParam&(1L<<30))){
                if(m.wParam==VK_ESCAPE)quit=true;
                if(m.wParam=='R')retry=true;
                if(m.wParam=='C')recenter=true;
                if(m.wParam==VK_F10){logRequested=true;continue;}
            }
            TranslateMessage(&m);DispatchMessageW(&m);
        }
        return !quit;
    }
    void presentPreview(){SwapBuffers(dc);}
    ~Host(){
        if(rc){wglMakeCurrent(nullptr,nullptr);wglDeleteContext(rc);}
        if(dc)ReleaseDC(canvas,dc);
        if(window)DestroyWindow(window);
        if(font)DeleteObject(font);
    }
};
}
