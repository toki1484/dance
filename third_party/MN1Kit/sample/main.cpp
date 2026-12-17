#include "host.hpp"
#include "card.hpp"
#ifdef ORBIT_MN1_CHECK
#include "runtime.hpp"
#endif
#include <mn1/session.hpp>
#include <mn1/target.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <utility>

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement=1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance=1;
}

namespace {
void clearEye(){
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
}

int run(HINSTANCE instance){
    const auto base=_wgetenv(L"LOCALAPPDATA");
    if(!base)throw std::runtime_error("LOCALAPPDATA not found");
    const auto folder=std::filesystem::path(base)/L"MN1Kit";
    std::filesystem::create_directories(folder);
    const auto path=folder/L"session.log";
    std::ofstream log(path);
    if(!log)throw std::runtime_error("Cannot write MN1Kit/session.log");
    log<<"MN1Check 1.0 | strict stereo array"<<std::endl;
    auto active=mn1::Backend::OpenGL;
#ifdef ORBIT_MN1_CHECK
    const auto options=readLaunch();
    preferSonyRuntime(log,options.system);
#endif

    demo::Host host;
    host.open(instance,static_cast<HMONITOR>(mn1::previewMonitor()));
    demo::Card card;
    mn1::Target target;
    std::unique_ptr<mn1::Session> session;
    int width=0,height=0;
    bool tracked=false;
    ULONGLONG nextPreview=0;
    while(host.pump()){
        if(std::exchange(host.logRequested,false)){
            log.flush();
            wchar_t system[MAX_PATH];
            const UINT length=GetSystemDirectoryW(system,MAX_PATH);
            if(length && length<MAX_PATH)
                ShellExecuteW(nullptr,L"open",(std::filesystem::path(system)/L"notepad.exe").c_str(),(L"\""+path.wstring()+L"\"").c_str(),nullptr,SW_SHOW);
        }

        // A separate, monocular PC drawing. Only this surface uses SwapBuffers.
        if(GetTickCount64()>=nextPreview){
            glBindFramebuffer(GL_FRAMEBUFFER,0);
            glViewport(0,0,296,592);
            clearEye();
            card.draw(glm::ortho(-34.02f,34.02f,-68.04f,68.04f,-30.f,30.f));
            host.presentPreview();
            nextPreview=GetTickCount64()+250;
        }

        try{
            if(std::exchange(host.changed,false) && (!session || session->routesChanged()))
                host.retry=true;
            if(host.retry && (!session || !session->waitPending())){
                host.retry=false;
                session.reset();
                log<<"Opening MN1"<<std::endl;
#ifdef ORBIT_MN1_CHECK
                session=openStereo(log,"MN1Check",options.preferred,active);
#else
                session=std::make_unique<mn1::Session>(log,"MN1Check");
#endif
            }
            if(!session){Sleep(30);continue;}
            if(std::exchange(host.recenter,false))session->recenter();

            // Port this block. Advance simulation ONCE above frame().
            auto frame=session->frame([&](const mn1::Eye& eye){
                target.render(eye,[&]{
                    clearEye(); // one fresh depth buffer per eye
                    card.draw(glm::make_mat4(eye.panelMM.data()),eye.index);
                });
                width=eye.width;height=eye.height;
                tracked=eye.positionTracked;
            });
            if(frame==mn1::Frame::submitted){
                auto details=L"片眼 "+std::to_wstring(width)+L" × "+std::to_wstring(height)+
                    L" px    /    左 0    右 1\n"+(tracked?L"位置追跡中":L"位置追跡を確認中");
                host.message(active==mn1::Backend::D3D11?L"D3D11 / ２層の画像を送信中":
                             L"OpenGL / ２層の画像を送信中",details.c_str(),true);
            }else if(frame==mn1::Frame::closed){
                session.reset();
                host.message(L"接続が終了しました",L"機器を確認して R で再接続してください。");
            }else if(frame==mn1::Frame::held){
                host.message(L"立体描画を保留中",L"顔の位置と、機器の選択を確認してください。");
            }else{
                host.message(L"OpenXR の開始待ち",L"別の立体アプリが動作していないか確認します。");
                Sleep(10);
            }
        }catch(const std::exception& e){
            log<<"XR error: "<<e.what()<<std::endl;
            session.reset();
            host.message(L"PC プレビューのみ",L"SR Display の接続と OpenXR ランタイムを\n確認してください。詳細は F10 で開けます。");
        }
    }
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int){
    if(!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) SetProcessDPIAware();
    try{return run(instance);}
    catch(const std::exception& e){MessageBoxA(nullptr,e.what(),"MN1Check",MB_ICONERROR);return 1;}
}
