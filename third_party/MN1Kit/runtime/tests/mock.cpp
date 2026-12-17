// In-process OpenXR API double for the native tests only. No device access.
// The default is an upright panel on the XY plane. An opt-in fixture can move
// the viewer relative to a rigidly transformed display.
#ifndef XR_USE_GRAPHICS_API_OPENGL
#define XR_USE_GRAPHICS_API_OPENGL
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <algorithm>
#include <atomic>
#include <thread>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
#define CHECK(cond) do { if (!(cond)) { \
    std::fprintf(stderr, "%s:%d: mock XR check failed: %s\n",__FILE__,__LINE__,#cond); \
    std::abort(); } } while(false)

std::atomic<bool> blockFrame{false};
constexpr XrViewConfigurationType stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr int64_t srgb=0x8C43; // GL_SRGB8_ALPHA8
constexpr int64_t rgba=0x8058; // GL_RGBA8
// Opt in only from reconnect.cpp. The usual test runtime still advertises
// STAGE, opaque composition, GL_SRGB8_ALPHA8 and an unrestricted 2160² SBS.
struct Compatibility {
    bool expectPackedRetry=false;
    XrResult reject=XR_SUCCESS;
    bool repeat=false;
    int detects=0,spaceAttempts=0,chainAttempts=0;
    int width=2160;
    bool enabled()const{return reject!=XR_SUCCESS;}
    XrEnvironmentBlendMode blend()const{
        return enabled()?XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND:XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    }
} compat;
// Recommended eye size, maximum eye size and maximum texture size can differ.
// Only opt-in tests constrain the physical signal and array capabilities.
struct ActiveArea {
    int signal=0, recommended=0, maxWidth=0;
    bool expectArray=false, refuseArray=false;
    XrResult rejectRect=XR_SUCCESS;
    bool repeat=false;
    int arrayAttempts=0;
    int maxEyeHeight=2160;
    bool waitTimeout=false,fullPortrait=false;
    bool stalled=false;
    int stalledWaits=0;
    int srdWidth=0,srdRectLimit[2]{},srdCreates=0;
    bool generic=false,sonyRuntime=false,reverseOrder=false;
    bool enabled()const{return signal!=0;}
    bool layers()const{return expectArray && !refuseArray;}
    int height()const{return enabled()?std::min(fullPortrait?signal:recommended,maxEyeHeight):compat.width;}
    int eyeWidth()const{
        if(srdWidth)return std::min({srdWidth,maxWidth/2,srdRectLimit[0]/2,srdRectLimit[1]/2});
        return enabled()?std::min(height()/2,maxWidth/(layers()?1:2)):compat.width/2;
    }
} area;
// Opt-in runtime with separate swapchains. The right eye deliberately has a
// different number of images and acquires different indices than the left.
struct Independent {
    bool enabled=false,refuseRight=false,rightLive=false,waitTimeout=false;
    int rightAttempts=0;
} separate;
// The draw callback paints a distinct marker across each complete viewport.
// Sample these markers through the actual submitted OpenXR subimages below.
struct Painted {
    int x,width,height,slice;
    XrSwapchain target;
    bool covers(int u,int v,const XrSwapchainSubImage& image)const{
        return image.swapchain==target && int(image.imageArrayIndex)==slice && u>=x && u<x+width && v>=0 && v<height;
    }
} painted[2];
int drawCount=0;
void sampleEye(const XrSwapchainSubImage& image,int eyeIndex){
    CHECK(drawCount==2);
    const auto& r=image.imageRect;
    for(int u:{0,r.extent.width/2,r.extent.width-1}){
        for(int v:{0,r.extent.height/2,r.extent.height-1}){
            const int x=r.offset.x+u,y=r.offset.y+v;
            CHECK(painted[eyeIndex].covers(x,y,image));
            CHECK(!painted[1-eyeIndex].covers(x,y,image));
        }
    }
}
XrTime period=16666667;
// Opt-in fixtures for selection. System IDs are opaque, not monitor indices.
// Keep the usual single-device mock unchanged unless mock_select is called.
constexpr XrSystemId primaryId=17, alternateId=0x501a23;
XrSystemId systemId=primaryId;
struct Selection {
    bool enabled=false;
    const char* names[2]{};
    bool duplicate=false, landscape=false;
    bool queried[2]{}, inspected[2]{};
    int frameCount=3;
    XrResult propertyFault=XR_SUCCESS;
    bool duringSession=false;
    XrSystemId id(int slot)const {return slot && !duplicate ? alternateId : primaryId;}
} selection;
int tokens[5];
auto instance=reinterpret_cast<XrInstance>(&tokens[0]);
auto session=reinterpret_cast<XrSession>(&tokens[1]);
auto space=reinterpret_cast<XrSpace>(&tokens[2]);
auto chain=reinterpret_cast<XrSwapchain>(&tokens[3]);
auto rightChain=reinterpret_cast<XrSwapchain>(&tokens[4]);

bool instanceLive=false, sessionLive=false, spaceLive=false, chainLive=false, graphicsChecked=false;
int frames=0, rendered=0;
bool located=false, started=false;
XrView locatedViews[2]{};
enum Phase { Idle, Waited, Begun, Acquired, LeftReady, RightAcquired, Writable, LeftReleased, Released } phase=Idle;
XrSessionState state=XR_SESSION_STATE_IDLE;

struct PanelFixture {
    bool enabled=false;
    float tilt=0, x=0, y=0, distance=.4f;
    bool cold=false;
    bool rebase=false,announced=false,reversed=false;
    bool stand=false,toeIn=false;
    float stageScale=1.f;
} panel;

XrView eye(unsigned index) {
    float x=index ? .032f : -.032f;
    XrView v{};
    v.type=XR_TYPE_VIEW;
    if(panel.enabled){
        // Frustum tangents are relative to the physical panel. Only the poses
        // are expressed in the arbitrary, translated and rotated XR stage.
        x+=panel.x;
        float y=panel.y, d=panel.distance;
        float s=std::sin(panel.tilt), c=std::cos(panel.tilt);
        if(panel.stand){
            // The runtime uses ten units per metre. Its origin is at the
            // centre of the bottom edge, not the centre of the LCD.
            const float h=y+.06804f;
            v.pose.position={10*x,10*(c*h-s*d),10*(s*h+c*d)};
            // R_x(-25 degrees) * R_y(local yaw). The origins do not toe in.
            const float yaw=panel.toeIn?std::atan2(x,d):0.f;
            const float sx=std::sin(.5f*panel.tilt), cx=std::cos(.5f*panel.tilt);
            const float sy=std::sin(.5f*yaw), cy=std::cos(.5f*yaw);
            v.pose.orientation={sx*cy,cx*sy,sx*sy,cx*cy};
            const float halfX=std::atan(.03402f/d),halfY=std::atan(.06804f/d);
            v.fov={-halfX,halfX,halfY,-halfY};
            return v;
        }
        const float scale=panel.stageScale;
        v.pose={{std::sin(.5f*panel.tilt),0,0,std::cos(.5f*panel.tilt)},
                {scale*(.127f+x),scale*(.183f+c*y-s*d),scale*(-.073f+s*y+c*d)}};
        v.fov={std::atan((-.03402f-x)/d),std::atan((.03402f-x)/d),
               std::atan((.06804f-y)/d),std::atan((-.06804f-y)/d)};
        // A large landscape panel can still advertise portrait eye textures.
        if(selection.landscape)
            v.fov={std::atan((-.3f-x)/d),std::atan((.3f-x)/d),
                   std::atan((.169f-y)/d),std::atan((-.169f-y)/d)};
        if(panel.rebase){
            // Invert one texture axis per eye. Physical panel axes are unchanged.
            if(index)std::swap(v.fov.angleLeft,v.fov.angleRight);
            else std::swap(v.fov.angleDown,v.fov.angleUp);
            if(frames>=2)v.pose.position.x+=.14f;
        }
        if(panel.cold && frames==0)v.fov={-.08f,.08f,.16f,-.16f};
        return v;
    }
    v.pose={{0,0,0,1},{x,.06804f,.4f}};
    v.fov={std::atan((-.03402f-x)/.4f),std::atan((.03402f-x)/.4f),
           std::atan(.06804f/.4f),std::atan(-.06804f/.4f)};
    return v;
}

template<class T>
XrResult single(uint32_t n,uint32_t* count,T* values,T value) {
    *count=1;
    if (n) { CHECK(values); values[0]=value; }
    return XR_SUCCESS;
}
}

extern "C" {
void mock_panel(float tiltDegrees) {
    CHECK(phase==Idle && !instanceLive && !sessionLive && !spaceLive && !chainLive && !started);
    CHECK(frames==0 || (frames==3 && rendered==(panel.reversed?1:2) && state==XR_SESSION_STATE_EXITING));
    CHECK(!separate.rightLive);
    compat={};selection={};area={};separate={};systemId=primaryId;
    frames=rendered=0;
    graphicsChecked=located=false;
    state=XR_SESSION_STATE_IDLE;
    panel={true,tiltDegrees*0.01745329252f};
    period=16666667;
}
void mock_stand(bool toeIn){
    mock_panel(-25.f);
    panel.stand=true;
    panel.toeIn=toeIn;
}
// Expected target is HMD (1), handheld (2) or no permitted session (0).
void mock_select(const char* hmd,const char* handheld,int expected,
                 bool duplicate,bool landscape,bool cold){
    CHECK(phase==Idle && !instanceLive && !sessionLive && !spaceLive && !chainLive);
    frames=0;
    mock_panel(-25.f);
    selection={true,{hmd,handheld},duplicate,landscape};
    systemId=expected ? selection.id(expected-1) : XR_NULL_SYSTEM_ID;
    panel.cold=cold;
    if(cold)period=300000000;
    if(landscape)period=250000000; // Two steps to the 500 ms rejection threshold.
}
void mock_properties_fault(bool duringSession,XrResult result){
    CHECK(selection.enabled && !instanceLive);
    selection.duringSession=duringSession;
    selection.propertyFault=result;
}
void mock_switch_target(bool renamed){
    CHECK(selection.enabled && sessionLive && rendered==1 && phase==Idle);
    if(renamed){
        selection.names[0]="ELF-SR2";
        period=300000000;
    }else{
        selection.landscape=true;
        selection.frameCount=4; // Allow one more sample for recovery or confirmation.
    }
}
void mock_next_sample(bool landscape){
    CHECK(selection.enabled && sessionLive && rendered==1 && frames==3 && phase==Idle);
    selection.landscape=landscape;
    if(landscape)period=200000000; // Next sample is beyond the veto threshold.
}
void mock_verify_selection(int layers){
    CHECK(!instanceLive && !sessionLive && !spaceLive && !chainLive && phase==Idle);
    CHECK(selection.queried[0] && rendered==layers);
    CHECK(selection.propertyFault==XR_SUCCESS);
}
void mock_reconnect(XrResult reject,bool repeat,bool expectPackedRetry){
    mock_panel(-25.f);
    compat.expectPackedRetry=expectPackedRetry;
    compat.reject=reject;
    compat.repeat=repeat;
    compat.width=reject==XR_ERROR_SWAPCHAIN_RECT_INVALID?1728:1620;
}
void mock_active_area(int signal,int recommended,int maxWidth,bool expectArray,bool refuseArray,
                      XrResult rejectRect,bool repeat){
    mock_panel(-25.f);
    area={signal,recommended,maxWidth,expectArray,refuseArray,rejectRect,repeat};
}
void mock_windows_mn1(){ area.generic=true; }
void mock_sony_mn1(bool reverseOrder,bool expectRetry){
    mock_windows_mn1();
    area.sonyRuntime=true;
    area.reverseOrder=reverseOrder;
    compat.expectPackedRetry=expectRetry;
}
void mock_srd_packed(int width,int leftLimit,int rightLimit){
    CHECK(area.enabled() && !instanceLive && !area.expectArray);
    CHECK(width>0 && leftLimit>=width && rightLimit>=width);
    area.srdWidth=width;
    area.srdRectLimit[0]=leftLimit;
    area.srdRectLimit[1]=rightLimit;
}
void mock_independent(bool refuseRight){
    CHECK(area.enabled() && !instanceLive);
    separate.enabled=true;
    separate.refuseRight=refuseRight;
    separate.waitTimeout=true;
}
void mock_verify_independent(){
    CHECK(separate.enabled && separate.rightAttempts>0);
    CHECK(!instanceLive && !sessionLive && !spaceLive && !chainLive && !separate.rightLive && phase==Idle);
    if(separate.refuseRight)CHECK(area.arrayAttempts>0);
    else CHECK(!separate.waitTimeout && !area.waitTimeout && area.arrayAttempts==0);
}
void mock_full_portrait(){
    CHECK(area.enabled() && !instanceLive);
    area.fullPortrait=true;
}
void mock_limit_eye(int height){
    CHECK(area.enabled() && !instanceLive);
    area.maxEyeHeight=height;
}
void mock_block_frame(bool block){blockFrame=block;}
void mock_wait_timeout(){
    CHECK(area.enabled() && !instanceLive);
    area.waitTimeout=true;
}
void mock_stalled_image(){
    CHECK(area.layers() && !instanceLive);
    area.stalled=true;
}
void mock_verify_stall(){
    CHECK(area.stalled && area.stalledWaits==2 && frames==1 && !rendered);
    CHECK(!instanceLive && !sessionLive && !spaceLive && !chainLive && phase==Idle);
    frames=0; // Permit a new session after the timed-out one was discarded.
}
void mock_paint(unsigned texture,int layer,int x,int width,int height){
    CHECK(phase==Writable && drawCount<2);
    const bool right=separate.rightLive && drawCount==1;
    CHECK(texture==unsigned(right?(rendered==0?202:200):100+rendered));
    painted[drawCount++]={x,width,height,layer<0?0:layer,right?rightChain:chain};
}
void mock_cold_start(){
    mock_panel(-25.f);
    panel.cold=true;
    period=300000000; // second submitted frame lands 600 ms later
}
void mock_translated_stage(bool cold){
    // The 10-unit scale is the same as the stand fixture. The stage origin
    // differs, and asymmetric FOVs identify the measured panel unambiguously.
    if(cold)mock_cold_start();else mock_panel(-25.f);
    panel.stageScale=10.f;
}
void mock_change_origin(){panel.rebase=true;}
void mock_inverted_start(){panel.reversed=true;}
void mock_viewer(float xMM,float yMM,float distanceMM) {
    CHECK(panel.enabled && phase==Idle && distanceMM>0);
    panel.x=xMM*.001f;
    panel.y=yMM*.001f;
    panel.distance=distanceMM*.001f;
}
bool mock_complete() {
    return frames==3 && rendered==(panel.reversed?1:2) && phase==Idle && state==XR_SESSION_STATE_EXITING &&
           !instanceLive && !sessionLive && !spaceLive && !chainLive;
}

XrResult xrEnumerateInstanceExtensionProperties(const char*,uint32_t n,uint32_t* count,XrExtensionProperties* p) {
    *count=1;
    if (n) {
        CHECK(p && p->type==XR_TYPE_EXTENSION_PROPERTIES);
        std::strcpy(p->extensionName,XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
        p->extensionVersion=XR_KHR_opengl_enable_SPEC_VERSION;
    }
    return XR_SUCCESS;
}
XrResult xrCreateInstance(const XrInstanceCreateInfo* info,XrInstance* out) {
    CHECK(!instanceLive && info->type==XR_TYPE_INSTANCE_CREATE_INFO);
    CHECK(info->enabledExtensionCount==1 &&
          !std::strcmp(info->enabledExtensionNames[0],XR_KHR_OPENGL_ENABLE_EXTENSION_NAME));
    *out=instance;
    instanceLive=true;
    return XR_SUCCESS;
}
XrResult xrGetInstanceProperties(XrInstance h,XrInstanceProperties* p) {
    CHECK(h==instance && p->type==XR_TYPE_INSTANCE_PROPERTIES);
    std::strcpy(p->runtimeName,area.sonyRuntime?"Sony_SpatialRealityDisplay_OpenXrRuntime":
                compat.enabled()?"Test Runtime":"Spatial Reality Display");
    p->runtimeVersion=area.sonyRuntime?XR_MAKE_VERSION(1,0,40):XR_MAKE_VERSION(3,0,0);
    return XR_SUCCESS;
}
XrResult xrGetSystem(XrInstance h,const XrSystemGetInfo* info,XrSystemId* out) {
    CHECK(h==instance && instanceLive);
    const int slot=info->formFactor==XR_FORM_FACTOR_HANDHELD_DISPLAY;
    CHECK(slot || info->formFactor==XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY);
    if(selection.enabled){
        CHECK(!selection.queried[slot]);
        selection.queried[slot]=true;
        if(!selection.names[slot])return XR_ERROR_FORM_FACTOR_UNAVAILABLE;
        *out=selection.id(slot);
        return XR_SUCCESS;
    }
    if(compat.enabled()){
        // First instance is disconnected. Next instance is handheld only.
        if(!slot){
            ++compat.detects;
            return compat.detects==1?XR_ERROR_FORM_FACTOR_UNAVAILABLE:XR_ERROR_FORM_FACTOR_UNSUPPORTED;
        }
        if(compat.detects==1)return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
        CHECK(compat.detects==2);
    }else if(slot)return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
    *out=systemId;
    return XR_SUCCESS;
}
XrResult xrGetSystemProperties(XrInstance h,XrSystemId id,XrSystemProperties* p) {
    CHECK(h==instance && p->type==XR_TYPE_SYSTEM_PROPERTIES);
    p->systemId=id;
    if(selection.enabled){
        const int slot=id==alternateId;
        CHECK(id==selection.id(slot) && selection.queried[slot] && selection.names[slot]);
        CHECK(!selection.inspected[slot] || sessionLive);
        selection.inspected[slot]=true;
        if(selection.propertyFault!=XR_SUCCESS && (selection.duringSession?sessionLive:slot && !sessionLive)){
            const auto result=selection.propertyFault;
            selection.propertyFault=XR_SUCCESS;
            return result;
        }
        p->vendorId=0x054c;
        std::strcpy(p->systemName,selection.names[slot]);
    }else{
        CHECK(id==systemId);
        std::strcpy(p->systemName,compat.enabled()||area.generic?"Test Display":"Sony ELF-MN1");
    }
    p->graphicsProperties={4096,4096,1};
    if(area.enabled()){
        p->vendorId=area.generic?195951310u:0x054c;
        p->graphicsProperties.maxSwapchainImageWidth=area.maxWidth;
        p->graphicsProperties.maxSwapchainImageHeight=2160;
    }
    if(compat.enabled()){
        p->vendorId=0x054c; // Sony VID with an unfamiliar system name
        if(compat.width==1728)p->graphicsProperties.maxSwapchainImageWidth=1728;
        else p->graphicsProperties.maxSwapchainImageHeight=1620;
    }
    p->trackingProperties={XR_TRUE,XR_TRUE};
    return XR_SUCCESS;
}
XrResult xrGetOpenGLGraphicsRequirementsKHR(XrInstance h,XrSystemId id,XrGraphicsRequirementsOpenGLKHR* p) {
    CHECK(h==instance && id==systemId && p->type==XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR);
    p->minApiVersionSupported=XR_MAKE_VERSION(3,3,0);
    p->maxApiVersionSupported=XR_MAKE_VERSION(4,6,0);
    graphicsChecked=true;
    return XR_SUCCESS;
}
XrResult xrCreateSession(XrInstance h,const XrSessionCreateInfo* info,XrSession* out) {
    CHECK(h==instance && !sessionLive && graphicsChecked && info->systemId==systemId);
    *out=session;
    sessionLive=true;
    return XR_SUCCESS;
}
XrResult xrEnumerateReferenceSpaces(XrSession h,uint32_t n,uint32_t* count,XrReferenceSpaceType* values) {
    CHECK(h==session);
    if(!compat.enabled())return single(n,count,values,XR_REFERENCE_SPACE_TYPE_STAGE);
    *count=2;
    if(n){
        CHECK(values && n>=2);
        values[0]=XR_REFERENCE_SPACE_TYPE_STAGE;values[1]=XR_REFERENCE_SPACE_TYPE_LOCAL;
    }
    return XR_SUCCESS;
}
XrResult xrGetReferenceSpaceBoundsRect(XrSession h,XrReferenceSpaceType type,XrExtent2Df* rect) {
    CHECK(h==session && type==XR_REFERENCE_SPACE_TYPE_STAGE);
    *rect={0,0};
    return XR_SPACE_BOUNDS_UNAVAILABLE;
}
XrResult xrCreateReferenceSpace(XrSession h,const XrReferenceSpaceCreateInfo* info,XrSpace* out) {
    CHECK(h==session && !spaceLive);
    if(compat.enabled()){
        if(++compat.spaceAttempts==1){
            CHECK(info->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_STAGE);
            return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
        }
        CHECK(compat.spaceAttempts==2 && info->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL);
    }else CHECK(info->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_STAGE);
    CHECK(info->poseInReferenceSpace.orientation.w==1);
    *out=space;
    spaceLive=true;
    return XR_SUCCESS;
}
XrResult xrEnumerateViewConfigurations(XrInstance h,XrSystemId id,uint32_t n,uint32_t* count,XrViewConfigurationType* values) {
    CHECK(h==instance && id==systemId);
    return single(n,count,values,stereo);
}
XrResult xrEnumerateEnvironmentBlendModes(XrInstance h,XrSystemId id,XrViewConfigurationType type,
                                          uint32_t n,uint32_t* count,XrEnvironmentBlendMode* values) {
    CHECK(h==instance && id==systemId && type==stereo);
    return single(n,count,values,compat.blend());
}
XrResult xrEnumerateViewConfigurationViews(XrInstance h,XrSystemId id,XrViewConfigurationType type,
                                          uint32_t n,uint32_t* count,XrViewConfigurationView* views) {
    CHECK(h==instance && id==systemId && type==stereo);
    *count=2;
    if (!n) return XR_SUCCESS;
    if (n<2) return XR_ERROR_SIZE_INSUFFICIENT;
    for (int i=0;i<2;++i) {
        auto& v=views[i];
        CHECK(v.type==XR_TYPE_VIEW_CONFIGURATION_VIEW);
        v.recommendedImageRectWidth=1080;
        v.recommendedImageRectHeight=2160;
        v.maxImageRectWidth=v.maxImageRectHeight=4096;
        if(area.enabled()){
            v.recommendedImageRectWidth=area.srdWidth?area.srdWidth:area.recommended/2;
            v.recommendedImageRectHeight=area.recommended;
            v.maxImageRectWidth=area.srdWidth?area.srdRectLimit[i]:area.maxEyeHeight/2;
            v.maxImageRectHeight=area.maxEyeHeight;
        }
        v.recommendedSwapchainSampleCount=v.maxSwapchainSampleCount=1;
    }
    return XR_SUCCESS;
}
XrResult xrEnumerateSwapchainFormats(XrSession h,uint32_t n,uint32_t* count,int64_t* values) {
    CHECK(h==session);
    if(!compat.enabled())return single(n,count,values,srgb);
    *count=2;
    if(n){
        CHECK(values && n>=2);
        values[0]=srgb;values[1]=rgba;
    }
    return XR_SUCCESS;
}
XrResult xrCreateSwapchain(XrSession h,const XrSwapchainCreateInfo* info,XrSwapchain* out) {
    CHECK(h==session && spaceLive && !separate.rightLive);
    CHECK(info->sampleCount==1 && (info->usageFlags&XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT));
    if(separate.enabled && !(area.refuseArray && area.arrayAttempts>0 && info->arraySize==1)){
        CHECK(info->width==unsigned(area.height()/2) && info->height==unsigned(area.height()));
        CHECK(info->format==srgb); // This fixture never accepts a packed pair.
        if(info->arraySize==1){
            CHECK(area.arrayAttempts==0);
            if(!chainLive){
                *out=chain;
                chainLive=true;
            }else{
                CHECK(++separate.rightAttempts<=2);
                if(separate.refuseRight)return XR_ERROR_FEATURE_UNSUPPORTED;
                *out=rightChain;
                separate.rightLive=true;
            }
            return XR_SUCCESS;
        }
        // The first chain must be released before falling back to an array.
        CHECK(separate.refuseRight && separate.rightAttempts>0 && info->arraySize==2);
    }
    CHECK(!chainLive);
    if(area.enabled()){
        if(area.srdWidth)CHECK(++area.srdCreates==1 && info->arraySize==1);
        CHECK(info->width<=unsigned(area.maxWidth) && info->height==unsigned(area.height()));
        if(info->arraySize==2){
            CHECK(area.expectArray && info->width==unsigned(area.height()/2));
            CHECK(++area.arrayAttempts<=2); // one advertised format, with or without SAMPLED
            if(area.refuseArray)return XR_ERROR_FEATURE_UNSUPPORTED;
        }else{
            CHECK(info->arraySize==1 && !area.layers() && info->width==unsigned(2*area.eyeWidth()));
            if(area.refuseArray)CHECK(area.arrayAttempts>0);
        }
    }else{
        CHECK(info->width==unsigned(compat.width) && info->height==unsigned(compat.width));
        CHECK(info->arraySize==1);
    }
    if(compat.enabled()){
        // sRGB is advertised but cannot be used. RGBA accepts attachment only.
        const int attempt=compat.chainAttempts++;
        CHECK(attempt<4 && info->format==(attempt<2?srgb:rgba));
        CHECK(bool(info->usageFlags&XR_SWAPCHAIN_USAGE_SAMPLED_BIT)==(attempt%2==0));
        if(info->format==srgb)return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
        if(info->usageFlags&XR_SWAPCHAIN_USAGE_SAMPLED_BIT)return XR_ERROR_FEATURE_UNSUPPORTED;
        CHECK(info->usageFlags==XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT);
    }else CHECK(info->format==srgb);
    *out=chain;
    chainLive=true;
    return XR_SUCCESS;
}
XrResult xrEnumerateSwapchainImages(XrSwapchain h,uint32_t n,uint32_t* count,XrSwapchainImageBaseHeader* values) {
    const bool right=h==rightChain;
    CHECK(right?separate.rightLive:h==chain && chainLive);
    *count=right?3:2;
    if (!n) return XR_SUCCESS;
    if (n<*count) return XR_ERROR_SIZE_INSUFFICIENT;
    auto images=reinterpret_cast<XrSwapchainImageOpenGLKHR*>(values);
    for (uint32_t i=0;i<*count;++i) {
        CHECK(images[i].type==XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR);
        images[i].image=(right?200:100)+i;
    }
    return XR_SUCCESS;
}

XrResult xrPollEvent(XrInstance h,XrEventDataBuffer* out) {
    CHECK(h==instance && out->type==XR_TYPE_EVENT_DATA_BUFFER);
    if(panel.rebase && !panel.announced && started){
        XrEventDataReferenceSpaceChangePending pending{XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING};
        pending.session=session;pending.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_STAGE;
        pending.changeTime=3*period;
        std::memcpy(out,&pending,sizeof pending);
        panel.announced=true;
        return XR_SUCCESS;
    }
    if (state==XR_SESSION_STATE_IDLE && sessionLive)
        state=frames==selection.frameCount ? XR_SESSION_STATE_EXITING : XR_SESSION_STATE_READY;
    else if (state==XR_SESSION_STATE_READY && started) state=XR_SESSION_STATE_SYNCHRONIZED;
    else if (state==XR_SESSION_STATE_SYNCHRONIZED) state=XR_SESSION_STATE_VISIBLE;
    else if (state==XR_SESSION_STATE_VISIBLE) state=XR_SESSION_STATE_FOCUSED;
    else if (state==XR_SESSION_STATE_FOCUSED && frames==selection.frameCount) state=XR_SESSION_STATE_STOPPING;
    else return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged event{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED,nullptr,session,state,(frames+1)*period};
    std::memcpy(out,&event,sizeof event);
    return XR_SUCCESS;
}
XrResult xrBeginSession(XrSession h,const XrSessionBeginInfo* info) {
    CHECK(h==session && state==XR_SESSION_STATE_READY && info->primaryViewConfigurationType==stereo);
    CHECK(!started);
    started=true;
    return XR_SUCCESS;
}
XrResult xrWaitFrame(XrSession h,const XrFrameWaitInfo*,XrFrameState* out) {
    CHECK(h==session && started && phase==Idle && frames<selection.frameCount);
    CHECK(out->type==XR_TYPE_FRAME_STATE);
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(blockFrame){
        CHECK(std::chrono::steady_clock::now()<deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    out->predictedDisplayTime=(frames+1)*period;
    out->predictedDisplayPeriod=period;
    out->shouldRender=frames!=1;
    phase=Waited;
    located=false;
    return XR_SUCCESS;
}
XrResult xrBeginFrame(XrSession h,const XrFrameBeginInfo*) {
    CHECK(h==session && phase==Waited);
    phase=Begun;
    return XR_SUCCESS;
}
XrResult xrLocateViews(XrSession h,const XrViewLocateInfo* info,XrViewState* out,uint32_t n,
                       uint32_t* count,XrView* views) {
    CHECK(h==session && info->space==space && info->displayTime==(frames+1)*period);
    CHECK(info->viewConfigurationType==stereo && out->type==XR_TYPE_VIEW_STATE);
    out->viewStateFlags=XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT |
                        XR_VIEW_STATE_ORIENTATION_TRACKED_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
    *count=2;
    if (!n) return XR_SUCCESS;
    if (n<2) return XR_ERROR_SIZE_INSUFFICIENT;
    CHECK(views[0].type==XR_TYPE_VIEW && views[1].type==XR_TYPE_VIEW);
    views[0]=eye(0);
    views[1]=eye(1);
    if(panel.reversed && frames==0)std::swap(views[0],views[1]);
    std::copy_n(views,2,locatedViews);
    located=true;
    return XR_SUCCESS;
}
XrResult xrAcquireSwapchainImage(XrSwapchain h,const XrSwapchainImageAcquireInfo*,uint32_t* index) {
    if(h==rightChain){
        CHECK(separate.rightLive && phase==LeftReady);
        *index=rendered==0?2:0;
        phase=RightAcquired;
        return XR_SUCCESS;
    }
    CHECK(h==chain && phase==Begun && frames!=1);
    *index=rendered;
    drawCount=0;
    phase=Acquired;
    return XR_SUCCESS;
}
XrResult xrWaitSwapchainImage(XrSwapchain h,const XrSwapchainImageWaitInfo* info) {
    const bool right=h==rightChain;
    CHECK(right?separate.rightLive && phase==RightAcquired:h==chain && phase==Acquired);
    CHECK(info && info->timeout>0 && info->timeout<=50000000);
    if(area.stalled){
        CHECK(++area.stalledWaits<=2);
        return XR_TIMEOUT_EXPIRED;
    }
    auto& timeout=right?separate.waitTimeout:area.waitTimeout;
    if(timeout){
        timeout=false;
        return XR_TIMEOUT_EXPIRED; // Still acquired. It is not writable yet.
    }
    phase=separate.rightLive && !right?LeftReady:Writable;
    return XR_SUCCESS;
}
XrResult xrReleaseSwapchainImage(XrSwapchain h,const XrSwapchainImageReleaseInfo*) {
    if(separate.rightLive){
        CHECK(drawCount==2);
        CHECK(h==chain?phase==Writable:h==rightChain && phase==LeftReleased);
        phase=h==chain?LeftReleased:Released;
    }else{
        CHECK(h==chain && phase==Writable);
        if(area.srdWidth)CHECK(drawCount==2);
        phase=Released;
    }
    return XR_SUCCESS;
}
XrResult xrEndFrame(XrSession h,const XrFrameEndInfo* info) {
    CHECK(h==session && info->displayTime==(frames+1)*period && info->environmentBlendMode==compat.blend());
    // A reversed pair must be held even when the array-size fixture is active.
    if(area.stalled){
        CHECK(phase==Acquired && drawCount==0 && info->layerCount==0);
    } else if (frames==1 || (panel.reversed && frames==0) || (selection.enabled && info->layerCount==0)) {
        CHECK(phase==Begun && info->layerCount==0);
    } else {
        CHECK(phase==Released && located && info->layerCount==1 && info->layers[0]);
        auto layer=reinterpret_cast<const XrCompositionLayerProjection*>(info->layers[0]);
        CHECK(layer->type==XR_TYPE_COMPOSITION_LAYER_PROJECTION && layer->space==space && layer->viewCount==2);
        for (int i=0;i<2;++i) {
            const auto& v=layer->views[i];
            const auto& r=v.subImage.imageRect;
            CHECK(v.type==XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW);
            CHECK(v.subImage.swapchain==(separate.rightLive && i?rightChain:chain));
            CHECK(v.subImage.imageArrayIndex==unsigned(area.layers()?i:0));
            if(area.srdWidth || (compat.expectPackedRetry && rendered==1)){
                // Model the SRD compositor only for an explicit full pair. Both
                // views describe the whole image, split internally at W.
                CHECK(v.subImage.swapchain==chain && v.subImage.imageArrayIndex==0);
                CHECK(r.offset.x==0 && r.offset.y==0);
                CHECK(r.extent.width==2*area.eyeWidth() && r.extent.height==area.height());
                auto half=v.subImage;
                half.imageRect.extent.width/=2;
                half.imageRect.offset.x=(area.reverseOrder?1-i:i)*half.imageRect.extent.width;
                sampleEye(half,i);
            }else{
                CHECK(r.offset.x==(separate.rightLive || area.layers()?0:(area.reverseOrder?1-i:i)*area.eyeWidth()) && r.offset.y==0);
                CHECK(r.extent.width==(separate.rightLive?area.height()/2:area.eyeWidth()) && r.extent.height==area.height());
                if(area.enabled() || compat.enabled())sampleEye(v.subImage,i);
            }
            const auto& expected=locatedViews[i];
            // The application can use a different rendering projection,
            // but the compositor must always receive the original XR views.
            CHECK(!std::memcmp(&v.pose,&expected.pose,sizeof v.pose));
            CHECK(!std::memcmp(&v.fov,&expected.fov,sizeof v.fov));
        }
        ++rendered;
    }
    ++frames;
    phase=Idle;
    // Even rejected layer submissions consume this frame. Never accept a
    // second xrEndFrame without xrWaitFrame, xrBeginFrame and image release.
    if(area.enabled() && info->layerCount && (rendered==1 || area.repeat))return area.rejectRect;
    if(compat.enabled() && info->layerCount && (rendered==1 || compat.repeat))return compat.reject;
    return XR_SUCCESS;
}
XrResult xrEndSession(XrSession h) {
    CHECK(h==session && state==XR_SESSION_STATE_STOPPING && phase==Idle);
    started=false;
    state=XR_SESSION_STATE_IDLE;
    return XR_SUCCESS;
}
XrResult xrDestroySwapchain(XrSwapchain h) {
    CHECK(phase==Idle);
    if(h==rightChain){
        CHECK(separate.rightLive);
        separate.rightLive=false;
    }else{
        CHECK(h==chain && chainLive);
        chainLive=false;
    }
    return XR_SUCCESS;
}
XrResult xrDestroySpace(XrSpace h) {
    CHECK(h==space && spaceLive);
    spaceLive=false;
    return XR_SUCCESS;
}
XrResult xrDestroySession(XrSession h) {
    CHECK(h==session && sessionLive && !spaceLive && !chainLive && !separate.rightLive);
    sessionLive=false;
    started=false;
    return XR_SUCCESS;
}
XrResult xrDestroyInstance(XrInstance h) {
    CHECK(h==instance && instanceLive && !sessionLive);
    instanceLive=false;
    return XR_SUCCESS;
}
XrResult xrResultToString(XrInstance,XrResult result,char* out) {
    std::snprintf(out,XR_MAX_RESULT_STRING_SIZE,"mock error %d",int(result));
    return XR_SUCCESS;
}
XrResult xrGetInstanceProcAddr(XrInstance,const char* name,PFN_xrVoidFunction* out) {
#define EXPOSE(f) if (!std::strcmp(name,#f)) { *out=reinterpret_cast<PFN_xrVoidFunction>(f); return XR_SUCCESS; }
    EXPOSE(xrGetInstanceProcAddr)
    EXPOSE(xrEnumerateInstanceExtensionProperties)
    EXPOSE(xrCreateInstance)
    EXPOSE(xrGetInstanceProperties)
    EXPOSE(xrGetSystem)
    EXPOSE(xrGetSystemProperties)
    EXPOSE(xrGetOpenGLGraphicsRequirementsKHR)
    EXPOSE(xrCreateSession)
    EXPOSE(xrEnumerateReferenceSpaces)
    EXPOSE(xrGetReferenceSpaceBoundsRect)
    EXPOSE(xrCreateReferenceSpace)
    EXPOSE(xrEnumerateViewConfigurations)
    EXPOSE(xrEnumerateViewConfigurationViews)
    EXPOSE(xrEnumerateEnvironmentBlendModes)
    EXPOSE(xrEnumerateSwapchainFormats)
    EXPOSE(xrCreateSwapchain)
    EXPOSE(xrEnumerateSwapchainImages)
    EXPOSE(xrPollEvent)
    EXPOSE(xrBeginSession)
    EXPOSE(xrWaitFrame)
    EXPOSE(xrBeginFrame)
    EXPOSE(xrLocateViews)
    EXPOSE(xrAcquireSwapchainImage)
    EXPOSE(xrWaitSwapchainImage)
    EXPOSE(xrReleaseSwapchainImage)
    EXPOSE(xrEndFrame)
    EXPOSE(xrEndSession)
    EXPOSE(xrDestroySwapchain)
    EXPOSE(xrDestroySpace)
    EXPOSE(xrDestroySession)
    EXPOSE(xrDestroyInstance)
    EXPOSE(xrResultToString)
#undef EXPOSE
    *out=nullptr;
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}
}
