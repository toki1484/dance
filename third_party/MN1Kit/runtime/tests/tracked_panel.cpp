// Analytic ray / screen-plane intersection, independent of the renderer.
#include "display.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

extern "C" void mock_panel(float tiltDegrees);
extern "C" void mock_stand(bool toeIn);
extern "C" void mock_translated_stage(bool cold);
extern "C" void mock_viewer(float xMM,float yMM,float distanceMM);
extern "C" bool mock_complete();
extern "C" void mock_cold_start();
extern "C" void mock_change_origin();
extern "C" void mock_inverted_start();
extern "C" void mock_select(const char* hmd,const char* handheld,int expected,
                            bool duplicate,bool landscape,bool cold);

namespace {
using namespace hi;
void nearValue(float actual,float expected,float tolerance,const char* what){
    if(!std::isfinite(actual) || std::abs(actual-expected)>tolerance){
        std::cerr<<what<<": got "<<actual<<", expected "<<expected<<" +/- "<<tolerance<<"\n";
        throw std::runtime_error(what);
    }
}

// Both eyes must cover the same 68.04 x 136.08 mm rectangle. In particular
// the physical centre must project to the centre of *each* eye texture.
void glass(const Eye& eye){
    for(float x:{-34.02f,0.f,34.02f})for(float y:{-68.04f,0.f,68.04f}){
        const vec4 clip=eye.panelMM*vec4(x,y,0.f,1.f);
        if(!(clip.w>0 && std::abs(clip.z)<clip.w))
            throw std::runtime_error("LCD outside clip volume");
        nearValue(34.02f*clip.x/clip.w,x,.025f,"LCD horizontal (mm)");
        nearValue(68.04f*clip.y/clip.w,y,.025f,"LCD vertical (mm)");
    }
}

// Distances in mm from the middle of the LCD. Positive z faces the viewer.
constexpr float depths[]={-18.f,0.f,8.f};
void checkSession(float tilt,vec3 first,vec3 second,bool stand=false,bool toeIn=false){
    if(stand)mock_stand(toeIn);else mock_panel(tilt);
    int draws=0;
    vec2 hits[2][2][3]{};
    {
        Display display(std::cout);
        display.open(nullptr,XR_MAKE_VERSION(4,5,0));
        for(int step=0;step<8;++step){
            const vec3 head=draws<2?first:second;
            mock_viewer(head.x,head.y,head.z);
            auto draw=[&](const Eye& eye){
                if(draws>=4 || !display.calibrated || !display.tracking)
                    throw std::runtime_error("Unexpected draw or failed panel calibration");
                glass(eye);
                nearValue(display.distanceCm,glm::length(head)*.1f,.15f,"Eye midpoint to screen centre (cm)");
                const int frame=draws/2,side=draws%2;
                const vec2 viewer(head.x+(side?32.f:-32.f),head.y);
                if(eye.x!=side*1080 || eye.viewWidth!=1080 || eye.viewHeight!=2160)
                    throw std::runtime_error("Eye rectangle");
                for(int i=0;i<3;++i){
                    const float z=depths[i];
                    const vec2 p(7.f,14.f);
                    const vec4 clip=eye.panelMM*vec4(p,z,1.f);
                    if(!(clip.w>0 && std::abs(clip.z)<clip.w))
                        throw std::runtime_error("Target outside clip volume");
                    const vec2 hit=vec2(clip)/clip.w*vec2(34.02f,68.04f);
                    hits[frame][side][i]=hit;
                    const vec2 expected=(head.z*p-z*viewer)/(head.z-z);
                    nearValue(hit.x,expected.x,.025f,"Horizontal position (mm)");
                    nearValue(hit.y,expected.y,.025f,"Vertical position (mm)");
                    if(side){
                        vec2 disparity=hits[frame][0][i]-hit;
                        nearValue(disparity.x,64.f*z/(head.z-z),.01f,"Signed stereo disparity (mm)");
                        nearValue(disparity.y,0.f,.005f,"Vertical disparity (mm)");
                    }
                }
                ++draws;
            };
            if(!display.step({},draw))break;
        }
    }
    if(draws!=4 || !mock_complete())throw std::runtime_error("Incomplete tracking session");
    // Fixed-depth head motion must move virtual points in opposite directions
    // on either side of the glass. The point on the glass stays fixed.
    if(first.z==second.z){
        for(int side=0;side<2;++side)for(int i=0;i<3;++i){
            const float z=depths[i];
            const vec2 expected=vec2(second-first)*(-z/(first.z-z));
            const vec2 delta=hits[1][side][i]-hits[0][side][i];
            nearValue(delta.x,expected.x,.01f,"Horizontal motion parallax (mm)");
            nearValue(delta.y,expected.y,.01f,"Vertical motion parallax (mm)");
        }
    }
}
void coldSession(bool unnamed,mn1::Inventory inventory){
    if(unnamed)mock_select("",nullptr,1,false,false,true);
    else mock_cold_start();
    {
        int draws=0;
        Display display(std::cout);
        display.open(nullptr,XR_MAKE_VERSION(4,5,0),false,Graphics::Auto,inventory);
        auto verify=[&](const Eye& eye){
            const bool ready=draws>=2;
            if(eye.calibrated!=ready || display.calibrated!=ready ||
               !display.tracking || display.checkingTarget())
                throw std::runtime_error("First-frame recovery failed");
            glass(eye);
            nearValue(display.distanceCm,ready?40.f:0.f,.15f,"Recovery distance");
            const float distance=ready?400.f:34.02f/std::tan(.08f);
            const float x=draws%2?32.f:-32.f;
            nearValue(eye.viewerMM.x,x,.025f,"Eye origin");
            nearValue(eye.viewerMM.z,distance,.1f,"Projection distance");
            // Convergence at the LCD must preserve parallax in front and behind.
            for(float z:depths){
                vec4 clip=eye.panelMM*vec4(0,0,z,1);
                nearValue(34.02f*clip.x/clip.w,-x*z/(distance-z),.025f,"Initial stereo projection");
            }
            ++draws;
        };
        for(int i=0;i<8 && display.step({},verify);++i){}
        if(draws!=4)throw std::runtime_error("Missing recovery frames");
    }
    if(!mock_complete())throw std::runtime_error("Recovery session incomplete");
}

void translatedStageSession(bool cold){
    mock_translated_stage(cold);
    int draws=0;
    {
        Display display(std::cout);
        display.restore9=true;
        display.open(nullptr,XR_MAKE_VERSION(4,5,0));
        for(int step=0;step<8;++step){
            const vec3 head=draws<2?vec3(0,0,400):vec3(40,-22,400);
            mock_viewer(head.x,head.y,head.z);
            if(!display.step({},[&](const Eye& eye){
                const int side=draws%2;
                const bool placeholder=cold && draws<2;
                ++draws;
                if(!display.tracking || eye.viewIndex!=side)
                    throw std::runtime_error("Lost translated stage eye");
                // Symmetric first-frame views have no convergence plane yet.
                // They must not leave the LCD centre split between the eyes.
                glass(eye);
                if(placeholder)return;
                if(!eye.calibrated || !display.calibrated)
                    throw std::runtime_error("Translated stage did not recover the measured panel");
                const vec3 viewer=head+vec3(side?32.f:-32.f,0,0);
                nearValue(eye.viewerMM.x,viewer.x,.05f,"Measured eye X (mm)");
                nearValue(eye.viewerMM.y,viewer.y,.05f,"Measured eye Y (mm)");
                nearValue(eye.viewerMM.z,viewer.z,.05f,"Measured eye Z (mm)");
                nearValue(display.distanceCm,glm::length(head)*.1f,.02f,"Measured stage range (cm)");
                // The raw frustum spans the measured rectangle at head.z.
                // Its homogeneous distance remains in XR units (10 per m).
                for(float z:depths){
                    const vec2 pt(7,14);
                    const vec4 clip=eye.panelMM*vec4(pt,z,1);
                    nearValue(clip.w,(viewer.z-z)*.01f,.002f,"Runtime projection distance");
                    const vec2 hit=vec2(clip)/clip.w*vec2(34.02f,68.04f);
                    const vec2 expected=(viewer.z*pt-z*vec2(viewer))/(viewer.z-z);
                    nearValue(hit.x,expected.x,.025f,"Measured asymmetric FOV X (mm)");
                    nearValue(hit.y,expected.y,.025f,"Measured asymmetric FOV Y (mm)");
                }
            }))break;
        }
    }
    if(draws!=4 || !mock_complete())throw std::runtime_error("Incomplete translated stage");
}

void rebaseSession(){
    mock_panel(-25.f);mock_change_origin();
    int draws=0;
    {
        Display display(std::cout);
        display.open(nullptr,XR_MAKE_VERSION(4,5,0));
        auto verify=[&](const Eye& eye){
            if(!eye.calibrated)throw std::runtime_error("Missing signed FOV calibration");
            const vec4 p=eye.panelMM*vec4(8,12,0,1);
            nearValue(34.02f*p.x/p.w,eye.viewIndex?-8.f:8.f,.025f,"Signed horizontal FOV");
            nearValue(68.04f*p.y/p.w,eye.viewIndex?12.f:-12.f,.025f,"Signed vertical FOV");
            ++draws;
        };
        for(int i=0;i<8 && display.step({},verify);++i){}
    }
    if(!mock_complete() || draws!=4)throw std::runtime_error("Missing frames after space change");
}
void reversedSession(){
    mock_select("ELF-MN1",nullptr,1,false,false,false);
    mock_inverted_start();
    Display display(std::cout);
    display.open(nullptr,XR_MAKE_VERSION(4,5,0));
    int draws=0;
    auto draw=[&](const Eye& eye){glass(eye);++draws;};
    if(!display.step({},draw) || draws || !display.reversedPair)
        throw std::runtime_error("Reversed poses must not be submitted");
    for(int i=0;i<8 && display.step({},draw);++i){}
    if(draws!=2 || display.reversedPair)throw std::runtime_error("Recovery from reversed pair");
}

}

int main(){
    for(float tilt:{0.f,-25.f}){
        for(float d:{300.f,450.f,800.f})
            checkSession(tilt,{-35,18,d},{35,-18,d});
        checkSession(tilt,{0,0,450},{80,50,625});
    }
    coldSession(false,{});
    coldSession(true,{1,0}); // Sole Windows MN1, Sony provider omits its system name.
    coldSession(true,{});    // Sony SRD runtime without monitor or system identity.
    for(bool toeIn:{false,true}){
        for(float d:{300.f,400.f,800.f}){
            checkSession(-25,{0,0,d},{80,22,d},true,toeIn);
            checkSession(-25,{-44,16,d},{15,-25,415},true,toeIn);
        }
    }
    std::cout<<"PASS 12 Sony-scale stand sessions: both eyes, centre, edges and corners, parallel and toe-in\n";
    translatedStageSession(false);
    translatedStageSession(true);
    std::cout<<"PASS translated 10-unit stage: measured frusta, head motion and symmetric startup recovery\n";
    rebaseSession();reversedSession();
    std::cout<<"PASS signed FOV, timed reference space change and reversed pair recovery\n";
    std::cout<<"PASS 8 tracked sessions, LCD centre and edges, 3 off-axis startup and recovery sessions\n";
}
