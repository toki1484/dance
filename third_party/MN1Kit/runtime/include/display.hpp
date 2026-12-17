#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "mn1.hpp"
#if defined(_WIN32)
#include <windows.h>
#include <unknwn.h>
#define XR_USE_PLATFORM_WIN32
#endif
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "frame_wait.hpp"
#include <functional>
#include <ostream>
#include <stdexcept>

namespace hi {
using glm::mat4; using glm::vec2; using glm::vec3; using glm::vec4;
struct Optics {
    vec3 offset{0};
    float zoom=1, tilt=0;
    // Uniform scene scale: 1 = 90%, 2 = 100%, 3 = 110%.
    int relief=2;
    // Rigid third-person placement. 0 = previous, 1 = closer, 2 = extra.
    int pop=1;
    bool frontClip=true; // session-only comparison switch
    mat4 legacyMM() const;
};
struct Eye {
    unsigned texture;
    int width,height,x,viewWidth,viewHeight;
    mat4 matrix;
    // Panel centre is (0,0,0), +Z points at the viewer. Includes this eye's
    // full asymmetric frustum, independent of user changes to scene placement.
    mat4 panelMM{1};
    vec3 viewerMM{};
    Optics optics{};
    bool calibrated=false;
    int layer=-1; // GL texture-array slice, or -1 for a 2D texture
    int viewIndex=0; // PRIMARY_STEREO: left 0, right 1, independent of storage
    bool screenHud=false; // preview.9 HUD lives in clip space
};
enum class Graphics { Auto, GL, D3D11 };
struct XrFailure : std::runtime_error {
    XrResult code;
    XrFailure(XrResult r,const char* message)
        :std::runtime_error(std::string(message)+" (XrResult "+std::to_string(int(r))+")"),code(r){}
};
class XrD3D;
class Display {
    FrameWait pacing;
    std::shared_ptr<XrD3D> d3d;
    bool hasD3D=false;
    Graphics alternate=Graphics::Auto;
    bool canRetryFull=false,retriedFull=false;
    bool layers=false,loggedViews=false,stand=false,physical=false;
    XrViewStateFlags lastFlags=0;
    bool viewStateKnown=false,pairValid=false;
    XrReferenceSpaceType reference=XR_REFERENCE_SPACE_TYPE_MAX_ENUM;
    std::vector<XrTime> originChanges;
    std::vector<bool> inspected[2];
    void inspectTexture(int slot,uint32_t idx,unsigned texture);
    unsigned int maxWidth=0,maxHeight=0;
    XrEnvironmentBlendMode blend=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    std::ostream& log;
    XrInstance instance=XR_NULL_HANDLE;
    XrSystemId system=XR_NULL_SYSTEM_ID;
    XrSession session=XR_NULL_HANDLE;
    XrSpace space=XR_NULL_HANDLE;
    XrSwapchain chain=XR_NULL_HANDLE,rightChain=XR_NULL_HANDLE;
    std::vector<XrSwapchainImageOpenGLKHR> images[2];
    XrRect2Di rect[2]{};
    int width=0,height=0;
    bool running=false, positioned=false;
    mat4 panel{1};
    float panelWidth=.06804f;
    void locatePanel(const XrView* eyes);
    void initChain(bool sonySrd);
    bool sharedPortrait=false,rightFirst=false;
    void selectSystem(const XrInstanceProperties&,bool,mn1::Inventory);
    bool validatePanel(XrTime time);
    bool requirePanel=false, verified=false, windowConfirmed=false;
    bool explicitMini=false, measured=false, landscape=false, knownWindowsMini=false, warned=false;
    XrTime verifyUntil=0,nextWindowCheck=0;
public:
    explicit Display(std::ostream& out):log(out){}
    Display(const Display&)=delete;
    ~Display();
    // Call before open(). Keep the full recommended portrait per array slice.
    void useArray() noexcept {
        restore9=srdPacked=disableLayers=fullPortrait=false;
        preferArray=independent=arrayOnly=true;
    }
    std::string applicationName="Hiyori MN1", engineName="Hiyori Native";
    void open(const void* graphicsBinding, XrVersion glVersion, bool allowUnknown=false, Graphics api=Graphics::Auto,
              mn1::Inventory inventory={});
    // Model identity belongs to the current XR instance. Only remember form
    // preference between attempts, never a stale runtime system ID.
    std::function<mn1::Model()> outputMonitor;
    std::vector<mn1::Model> candidates;
    XrFormFactor avoidForm=XR_FORM_FACTOR_MAX_ENUM, selectedForm=XR_FORM_FACTOR_MAX_ENUM;
    bool namedMini()const{return explicitMini;}
    bool checkingTarget()const{return !verified && (requirePanel || landscape);}
    bool usingD3D()const{return bool(d3d);}
    Graphics alternateApi()const{return alternate;}
    bool fullPair()const{return srdPacked || retriedFull;}
    bool sharedMN1()const{return sharedPortrait;}
    bool rightHalfFirst()const{return sharedPortrait && rightFirst;}
    void setRightFirst(bool value){
        if(rightFirst!=value)loggedViews=false;
        rightFirst=value;
    }
    bool dual()const{return rightChain!=XR_NULL_HANDLE;}
    // The legacy automatic mode uses preview.9 optics and negotiates image storage.
    // Other layouts remain available for runtimes with different needs.
    bool restore9=false;
    bool independent=false,arrayOnly=false;
    // Explicit SRD sample comparison only. Rendering rects still refer to
    // individual eyes, but the compositor is given the entire packed pair.
    bool srdPacked=false;
    // Only the explicit full-portrait option uses the Windows signal size.
    int signalHeight=0;
    bool disableLayers=false,fullPortrait=false,preferArray=false;
    std::function<XrExtent2Di(unsigned,bool)> textureExtent;
    bool layered()const{return layers;}
    int eyeWidth()const{return rect[0].extent.width;}
    int eyeHeight()const{return rect[0].extent.height;}
    bool waitPending(){return pacing.pending();}
    bool step(const Optics&, const std::function<void(const Eye&)>& draw);
    void recenter(){positioned=calibrated=verified=loggedViews=stand=false;distanceCm=0;verifyUntil=nextWindowCheck=0;}
    bool positionTracked()const{
        return running && tracking && calibrated && (lastFlags&XR_VIEW_STATE_POSITION_TRACKED_BIT);
    }
    bool live() const {return running;}
    bool tracking=false,calibrated=false,reversedPair=false,registrationFailed=false;
    float distanceCm=0;
    vec2 gaze{};
};
}
