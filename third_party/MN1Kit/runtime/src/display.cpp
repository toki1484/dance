#if defined(_WIN32) && defined(HIYORI_D3D11)
#include "xrd3d.hpp"
#endif
#include "display.hpp"
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>
#include <cstring>
#include <cctype>
#include <algorithm>

namespace hi {
namespace {
void check(XrResult r,const char* operation) {
    if (XR_FAILED(r))
        throw XrFailure(r,operation);
}
#define XR(call) check((call),#call)
void need(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
constexpr auto stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr float panelMetres=.06804f; // ELF-MN1 active width; height is twice this
vec3 pos(const XrView& v) { auto p=v.pose.position; return {p.x,p.y,p.z}; }
glm::quat rot(const XrView& v) { auto q=v.pose.orientation; return glm::normalize(glm::quat(q.w,q.x,q.y,q.z)); }
// Unit-distance ray to normalized screen coordinates, preserving off-axis projections.
vec3 ray(const XrView& v,float x,float y) {
    auto f=v.fov;
    return rot(v)*vec3(glm::mix(tanf(f.angleLeft),tanf(f.angleRight),x),
                       glm::mix(tanf(f.angleDown),tanf(f.angleUp),y),-1);
}
// A provider hint can make an unnamed system eligible. It is never allowed
// to override an explicit model, a conflicting output or a mixed setup.
bool srProvider(std::string_view name){
    std::string token;
    for(unsigned char c:name)if(std::isalnum(c))token+=char(std::tolower(c));
    return token.find("spatialreality")!=std::string::npos ||
           token.find("srdisplay")!=std::string::npos ||
           token.find("srdopenxr")!=std::string::npos ||
           token.find("openxrsrd")!=std::string::npos ||
           token.find("sonysrd")!=std::string::npos;
}
bool validPair(const XrView* eyes){
    for(int i=0;i<2;++i){
        const auto& v=eyes[i];
        const auto& o=v.pose.orientation;
        float q=o.x*o.x+o.y*o.y+o.z*o.z+o.w*o.w;
        if(!(q>=.99f*.99f && q<=1.01f*1.01f))return false;
        const auto& f=v.fov;
        // XrFovf permits inverted texture axes. Neither edge need straddle 0.
        if(!(std::abs(f.angleLeft)<1.57079f && std::abs(f.angleRight)<1.57079f &&
             std::abs(f.angleDown)<1.57079f && std::abs(f.angleUp)<1.57079f &&
             std::abs(f.angleRight-f.angleLeft)>1e-5f && std::abs(f.angleUp-f.angleDown)>1e-5f))return false;
    }
    const vec3 baseline=pos(eyes[1])-pos(eyes[0]);
    return std::isfinite(glm::length(baseline)) && glm::length(baseline)>.001f;
}

// In the image used for one eye, +X and +Y may be stored backwards.
vec2 imageAxes(const XrFovf& f){
    return {f.angleLeft>f.angleRight?-1.f:1.f,f.angleDown>f.angleUp?-1.f:1.f};
}
// Project the miniature through the physical aperture. The camera origin is
// the tracked eye, in millimetres relative to the glass. No toe-in, IPD
// scaling or second application of the stand angle to the eye orientation.
mat4 aperture(vec3 eye,vec2 axes){
    constexpr float nearMM=2.f;
    const float k=nearMM/eye.z;
    return glm::frustum((-34.02f*axes.x-eye.x)*k,(34.02f*axes.x-eye.x)*k,
                        (-68.04f*axes.y-eye.y)*k,(68.04f*axes.y-eye.y)*k,nearMM,34020.f)
         * glm::translate(mat4(1),-eye);
}
// A pair of inward-looking cameras can agree at the centre and disagree
// vertically at the corners. Bound each view's error against the same grid.
float registration(const mat4& vp,vec2 axes,XrExtent2Di extent){
    const vec2 pixels(extent.width*.5f,extent.height*.5f);
    float worst=0;
    for(float y:{-1.f,0.f,1.f})for(float x:{-1.f,0.f,1.f}){
        const vec4 q=vp*vec4(34.02f*x,68.04f*y,0,1);
        if(!(q.w>0) || !std::isfinite(q.x) || !std::isfinite(q.y))return 1e9f;
        auto error=glm::abs((vec2(q)/q.w*axes-vec2(x,y))*pixels);
        worst=std::max({worst,error.x,error.y});
    }
    return worst;
}
mat4 project(const XrView& v,float size) {
    const auto& f=v.fov;
    float n=size*.03f;
    return glm::frustum(n*tanf(f.angleLeft),n*tanf(f.angleRight),
                        n*tanf(f.angleDown),n*tanf(f.angleUp),n,size*500) *
           glm::mat4_cast(glm::conjugate(rot(v))) * glm::translate(mat4(1),-pos(v));
}
}
// Keep the comparison projection and its clipping planes in the same basis.
mat4 Optics::legacyMM() const {
    return glm::scale(mat4(1),vec3(68.04f/1.23f*zoom))*
           glm::translate(mat4(1),offset+vec3(0,0,-.14f))*
           glm::rotate(mat4(1),glm::radians(tilt),vec3(1,0,0))*
           glm::translate(mat4(1),vec3(0,-1.03f,0));
}
Display::~Display(){
    pacing.stop();
    if(rightChain)xrDestroySwapchain(rightChain);
    if(chain) xrDestroySwapchain(chain);
    if(space) xrDestroySpace(space);
    if(session) xrDestroySession(session);
    d3d.reset();
    if(instance) xrDestroyInstance(instance);
}
void Display::selectSystem(const XrInstanceProperties& ip,bool allowUnknown,mn1::Inventory inventory){
    using mn1::Model;
    auto runtime=mn1::classify(ip.runtimeName);
    // OpenXR has one opaque ID per supported form factor, not a monitor
    // enumeration. A successful HMD query may point at an SR1 or SR2.
    XrSystemId seen=XR_NULL_SYSTEM_ID;
    XrResult missing=XR_ERROR_FORM_FACTOR_UNSUPPORTED;
    Model excluded=Model::Unknown;
    bool foreign=false,srHint=false;
    enum Rank { Missing, Override, Provider, Exact };
    Rank best=Missing;
    for(auto form:{XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY,XR_FORM_FACTOR_HANDHELD_DISPLAY}){
        const char* tag=form==XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY?"HMD":"handheld";
        XrSystemGetInfo get{XR_TYPE_SYSTEM_GET_INFO};
        get.formFactor=form;
        XrSystemId id=XR_NULL_SYSTEM_ID;
        auto rc=xrGetSystem(instance,&get,&id);
        const bool optional=system!=XR_NULL_SYSTEM_ID;
        if(XR_FAILED(rc)){
            log<<"XR probe "<<tag<<" result "<<int(rc)<<std::endl;
            if(rc==XR_ERROR_FORM_FACTOR_UNAVAILABLE)missing=rc;
            else if(rc!=XR_ERROR_FORM_FACTOR_UNSUPPORTED &&
                    (!optional || rc==XR_ERROR_INSTANCE_LOST))check(rc,"xrGetSystem");
            continue;
        }
        if(id==XR_NULL_SYSTEM_ID){
            log<<"XR probe "<<tag<<" returned null ID"<<std::endl;
            continue;
        }
        if(id==seen){
            log<<"XR probe "<<tag<<" same system"<<std::endl;
            continue;
        }
        seen=id;
        XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
        auto props=xrGetSystemProperties(instance,id,&sp);
        if(XR_FAILED(props) && optional && props!=XR_ERROR_INSTANCE_LOST){
            log<<"XR optional probe "<<tag<<" properties unavailable "<<int(props)<<std::endl;
            continue;
        }
        check(props,"xrGetSystemProperties");
        const Model device=mn1::classify(sp.systemName);
        candidates.push_back(device);
        log<<"XR probe "<<tag<<" model="<<mn1::label(device)<<" vendor="<<sp.vendorId<<std::endl;
        if(device==Model::SR1 || device==Model::SR2 || device==Model::Other){
            excluded=device;
            continue; // Never override an explicit conflict, even for --allow-unknown.
        }
        const bool exact=device==Model::MN1;
        const bool provider=device==Model::Generic || runtime==Model::Generic || runtime==Model::MN1 ||
                            srProvider(ip.runtimeName) || srProvider(sp.systemName);
        const bool sony=exact || provider || sp.vendorId==0x054c;
        if(!sony && !allowUnknown){foreign=true;continue;}
        // A failed ambiguous route may be followed by a different generic ID.
        // Prefer that one on the next attempt. Never carry an ID across instances.
        const Rank score=exact?Exact:sony?Provider:Override;
        if(score<best || (score==best && selectedForm!=avoidForm))continue;
        best=score;srHint=provider;
        selectedForm=form;
        system=id;
        maxWidth=sp.graphicsProperties.maxSwapchainImageWidth;
        maxHeight=sp.graphicsProperties.maxSwapchainImageHeight;
        if(exact || (provider && inventory.mini==1 && !inventory.others))break;
    }
    if(!system){
        if(excluded!=Model::Unknown)
            throw mn1::WrongTarget(excluded,"XR rejected other SR model. Select Single Display / ELF-MN1 in Spatial Reality Display Settings.");
        if(foreign)throw mn1::WrongTarget(Model::Unknown,"Select Spatial Reality Display as Active Runtime");
        check(missing,"xrGetSystem");
    }
    // A Sony SRD runtime may expose only a generic name and no EDID.
    // Preserve the previous nominal path in the absence of a competing SR
    // device. A vendor ID alone is insufficient when the screen is unknown.
    if(srdPacked && best!=Exact && !srHint)
        throw mn1::WrongTarget(Model::Unknown,"SRD sample layout requires a Spatial Reality Display runtime");
    explicitMini=best==Exact;
    knownWindowsMini=inventory.mini>0;
    const bool competing=inventory.others || inventory.mini>1 || excluded!=Model::Unknown ||
                         runtime==Model::SR1 || runtime==Model::SR2 || runtime==Model::Other;
    requirePanel=best!=Exact && (competing || best==Override || (!knownWindowsMini && !srHint));
    log<<"XR route "<<(selectedForm==XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY?"HMD":"handheld")
       <<(best==Exact?" explicit ELF-MN1":requirePanel?" pending physical check":
          knownWindowsMini?" sole Windows MN1":" SRD, no conflicting target")<<std::endl;
}
void Display::open(const void* graphicsBinding,XrVersion version,bool allowUnknown,Graphics api,
                   mn1::Inventory inventory) {
    uint32_t n=0;
    XR(xrEnumerateInstanceExtensionProperties(nullptr,0,&n,nullptr));
    std::vector<XrExtensionProperties> list(n,{XR_TYPE_EXTENSION_PROPERTIES});
    XR(xrEnumerateInstanceExtensionProperties(nullptr,n,&n,list.data()));
    auto has=[&](const char* name){
        return std::any_of(list.begin(),list.end(),[&](const auto& e){return !strcmp(name,e.extensionName);});
    };
    constexpr const char* glName=XR_KHR_OPENGL_ENABLE_EXTENSION_NAME;
    constexpr const char* dxName="XR_KHR_D3D11_enable";
#if defined(_WIN32) && defined(HIYORI_D3D11)
    hasD3D=has(dxName);
#endif
    const bool dx=api==Graphics::D3D11 ||
                  (api==Graphics::Auto && hasD3D && (!restore9 || !has(glName)));
    log<<"XR extensions: OpenGL="<<has(glName)<<" D3D11="<<has(dxName)
       <<"; requesting "<<(dx?"D3D11":"OpenGL")<<std::endl;
    if(!(dx?hasD3D:has(glName)))throw XrFailure(XR_ERROR_EXTENSION_NOT_PRESENT,dx?dxName:glName);
    const char* ext=dx?dxName:glName;
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    auto copyName=[](auto& dst,const std::string& name) {
        need(!name.empty() && name.size()<sizeof(dst) && name.find('\0')==std::string::npos,
             "Invalid OpenXR application or engine name");
        std::memcpy(dst,name.c_str(),name.size()+1);
    };
    copyName(info.applicationInfo.applicationName,applicationName);
    copyName(info.applicationInfo.engineName,engineName);
    info.applicationInfo.applicationVersion=20;
    info.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
    info.enabledExtensionCount=1; info.enabledExtensionNames=&ext;
    XR(xrCreateInstance(&info,&instance));
    XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
    XR(xrGetInstanceProperties(instance,&ip));
    log<<"OpenXR runtime: "<<ip.runtimeName<<" "<<XR_VERSION_MAJOR(ip.runtimeVersion)<<"."
       <<XR_VERSION_MINOR(ip.runtimeVersion)<<"."<<XR_VERSION_PATCH(ip.runtimeVersion)<<std::endl;
    selectSystem(ip,allowUnknown,inventory);
    XR(xrEnumerateViewConfigurations(instance,system,0,&n,nullptr));
    need(n>0,"No OpenXR view configurations");
    std::vector<XrViewConfigurationType> configs(n);
    XR(xrEnumerateViewConfigurations(instance,system,n,&n,configs.data()));
    if(std::find(configs.begin(),configs.end(),stereo)==configs.end())
        throw XrFailure(XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED,"PRIMARY_STEREO is unavailable");
    log<<"XR configuration PRIMARY_STEREO"<<std::endl;
    auto blendResult=xrEnumerateEnvironmentBlendModes(instance,system,stereo,0,&n,nullptr);
    if(blendResult!=XR_ERROR_FUNCTION_UNSUPPORTED){
        check(blendResult,"xrEnumerateEnvironmentBlendModes");
        need(n>0,"No OpenXR blend modes");
        std::vector<XrEnvironmentBlendMode> modes(n);
        XR(xrEnumerateEnvironmentBlendModes(instance,system,stereo,n,&n,modes.data()));
        if(std::find(modes.begin(),modes.end(),blend)==modes.end())blend=modes.front();
    }
    // Only graphics initialization failures should change the requested API.
    if(has(glName) && hasD3D)alternate=dx?Graphics::GL:Graphics::D3D11;
#if defined(_WIN32) && defined(HIYORI_D3D11)
    if(dx){
        need(graphicsBinding && independent && arrayOnly && !restore9 && !fullPortrait &&
             !disableLayers && !srdPacked,"D3D11 requires the native stereo array profile");
        const auto* gl=static_cast<const XrGraphicsBindingOpenGLWin32KHR*>(graphicsBinding);
        d3d=std::make_shared<XrD3D>(instance,system,log,*gl);
        graphicsBinding=d3d->binding();
    }else
#endif
    {
        PFN_xrVoidFunction fn=nullptr;
        XR(xrGetInstanceProcAddr(instance,"xrGetOpenGLGraphicsRequirementsKHR",&fn));
        XrGraphicsRequirementsOpenGLKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
        need(fn!=nullptr,"No OpenGL graphics requirements function");
        XR(reinterpret_cast<PFN_xrGetOpenGLGraphicsRequirementsKHR>(fn)(instance,system,&req));
        need(version>=req.minApiVersionSupported,"OpenGL below OpenXR runtime minimum");
    }
    XrSessionCreateInfo create{XR_TYPE_SESSION_CREATE_INFO};
    create.next=graphicsBinding; create.systemId=system;
    XR(xrCreateSession(instance,&create,&session));
    XR(xrEnumerateReferenceSpaces(session,0,&n,nullptr));
    std::vector<XrReferenceSpaceType> spaces(n);
    XR(xrEnumerateReferenceSpaces(session,n,&n,spaces.data()));
    XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    ref.poseInReferenceSpace.orientation.w=1;
    XrResult result=XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
    for(auto type:{XR_REFERENCE_SPACE_TYPE_STAGE,XR_REFERENCE_SPACE_TYPE_LOCAL}){
        if(std::find(spaces.begin(),spaces.end(),type)==spaces.end())continue;
        ref.referenceSpaceType=type;
        result=xrCreateReferenceSpace(session,&ref,&space);
        if(XR_SUCCEEDED(result))break;
        log<<"Reference space "<<int(type)<<" unavailable: "<<int(result)<<std::endl;
        if(result!=XR_ERROR_REFERENCE_SPACE_UNSUPPORTED && result!=XR_ERROR_RUNTIME_FAILURE)break;
    }
    check(result,"xrCreateReferenceSpace");
    reference=ref.referenceSpaceType;
    log<<"Reference space "<<int(reference)<<std::endl;
    initChain(std::strcmp(ip.runtimeName,"Sony_SpatialRealityDisplay_OpenXrRuntime")==0);
}
void Display::initChain(bool sonySrd){
    uint32_t n=0;
    XR(xrEnumerateViewConfigurationViews(instance,system,stereo,0,&n,nullptr));
    need(n==2,"Expected two PRIMARY_STEREO views");
    XrViewConfigurationView views[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    XR(xrEnumerateViewConfigurationViews(instance,system,stereo,2,&n,views));
    need(n==2,"Stereo views changed");
    log<<"MN1 signal height="<<signalHeight<<" max swapchain="<<maxWidth<<"x"<<maxHeight<<std::endl;
    for(int i=0;i<2;i++){
        const auto& v=views[i];
        int w=int(v.recommendedImageRectWidth),h=int(v.recommendedImageRectHeight);
        need(w>0&&h>0&&w<=16384&&h<=16384,"Invalid recommended image size");
        log<<"Eye "<<i<<" recommended "<<w<<"x"<<h<<" max "<<v.maxImageRectWidth<<"x"<<v.maxImageRectHeight<<std::endl;
        rect[i].extent={w,h};
    }
    XR(xrEnumerateSwapchainFormats(session,0,&n,nullptr));
    std::vector<int64_t> formats(n);
    XR(xrEnumerateSwapchainFormats(session,n,&n,formats.data()));
    std::vector<int64_t> preferred{0x8C43,0x8058}; // GL_SRGB8_ALPHA8, GL_RGBA8
#if defined(_WIN32) && defined(HIYORI_D3D11)
    if(d3d){
        const auto& dxFormats=d3d->formats();
        preferred.assign(dxFormats.begin(),dxFormats.end());
    }
#endif
    XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    ci.sampleCount=ci.faceCount=ci.mipCount=1;
    XrResult created=XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    auto create=[&](int w,int h,bool array){
        if(d3d){
            for(const auto& view:views)
                need(array && w==int(view.recommendedImageRectWidth) &&
                     h==int(view.recommendedImageRectHeight),
                     "D3D11 requires two equal full-size eye images");
        }
        ci.width=w;ci.height=h;ci.arraySize=array?2:1;
        log<<"XR request "<<w<<"x"<<h<<" layers="<<ci.arraySize<<std::endl;
        for(int64_t f:preferred){
            if(std::find(formats.begin(),formats.end(),f)==formats.end())continue;
            ci.format=f;
            const auto extra=d3d?XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT:XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            for(int attempt=0;attempt<(d3d?1:2);++attempt){
                ci.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | (attempt?0:extra);
                XrSwapchain candidate=XR_NULL_HANDLE;
                created=xrCreateSwapchain(session,&ci,&candidate);
                if(XR_SUCCEEDED(created)){
                    need(candidate!=XR_NULL_HANDLE,"Missing OpenXR swapchain");
                    chain=candidate;layers=array;
                    return true;
                }
                log<<"Swapchain rejected format="<<f<<" usage="<<ci.usageFlags<<" result="<<int(created)<<std::endl;
                if(created==XR_ERROR_INSTANCE_LOST || created==XR_ERROR_SESSION_LOST ||
                   created==XR_ERROR_SESSION_NOT_RUNNING || created==XR_ERROR_HANDLE_INVALID)
                    check(created,"xrCreateSwapchain");
                if(created!=XR_ERROR_FEATURE_UNSUPPORTED && created!=XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED &&
                   created!=XR_ERROR_VALIDATION_FAILURE && created!=XR_ERROR_RUNTIME_FAILURE)break;
            }
        }
        return false;
    };

    // Prefer the sizes returned by xrEnumerateViewConfigurationViews.
    // A 3840x2160 desktop is not evidence of a particular XR texture size.
    const auto eye=rect[0].extent;
    const bool same=eye.width==rect[1].extent.width && eye.height==rect[1].extent.height;
    const bool overrideSize=fullPortrait && (signalHeight==2160 || signalHeight==1080);
    auto limit=[](int size,unsigned cap){return cap && cap<unsigned(size)?int(cap):size;};
    // Some MN1 runtimes cap a whole swapchain at ONE recommended portrait
    // view. Uniformly fitting an SBS pair would also halve the image height.
    // Keep preview.9 optics, but negotiate two full-size views in that case.
    const bool nativeEyes=restore9 && !srdPacked && !disableLayers &&
        (explicitMini || (knownWindowsMini && !requirePanel)) && same &&
        eye.height==2*eye.width && maxWidth>=unsigned(eye.width) && maxWidth<unsigned(2*eye.width) &&
        limit(eye.height,maxHeight)==eye.height &&
        std::all_of(views,views+2,[&](const auto& v){
            return limit(eye.width,v.maxImageRectWidth)==eye.width &&
                   limit(eye.height,v.maxImageRectHeight)==eye.height;
        });
    const bool mini=nativeEyes || (!restore9 && (independent || overrideSize || (same && (preferArray || signalHeight>0))));
    // Sony's SRD sample puts both cameras in a single texture. With a
    // one-portrait width cap, preserve all rows and divide only the columns.
    // Keep PRIMARY_STEREO and distinct subimages, as in preview.9. Explicit
    // dual, array and SRD full-pair modes bypass this compatibility path.
    if(sonySrd && nativeEyes && !independent && !arrayOnly && maxWidth==unsigned(eye.width) &&
       eye.width%2==0 && create(eye.width,eye.height,false)){
        width=eye.width;height=eye.height;
        rect[0]={{0,0},{width/2,height}};
        rect[1]={{width/2,0},{width/2,height}};
        sharedPortrait=true;
        log<<"MN1 Sony SRD shared portrait "<<width<<"x"<<height
           <<" separate eye rectangles, full height"<<std::endl;
    }
    if(srdPacked){
        // The SR2 sample submits the same single-layer 2W x H image twice.
        // It expects the SRD compositor to select halves internally. This
        // is not the usual OpenXR packed layout. Never infer it from 4K.
        need(!independent && !arrayOnly && !fullPortrait,"Conflicting SRD layout options");
        need(same,"SRD sample requires identical eye recommendations");
        int total=limit(2*eye.width,maxWidth);
        int h=limit(eye.height,maxHeight);
        for(const auto& view:views){
            // Each submitted XrSwapchainSubImage spans the ENTIRE pair.
            total=limit(total,view.maxImageRectWidth);
            h=limit(h,view.maxImageRectHeight);
        }
        const int w=total/2;
        need(w>0 && h>0,"SRD sample has no valid image size");
        width=2*w;height=h;
        log<<"XR SRD sample: recommended pair "<<2*eye.width<<"x"<<eye.height
           <<" viewport L=0 R="<<w<<" each "<<w<<"x"<<height
           <<" submitted pair "<<width<<"x"<<height<<std::endl;
        if(!create(width,height,false))check(created,"xrCreateSwapchain(SRD sample pair)");
        rect[0]={{0,0},{w,height}};
        rect[1]={{w,0},{w,height}};
    }else if(mini && !sharedPortrait){
        int w=limit(overrideSize?signalHeight/2:std::max(eye.width,rect[1].extent.width),maxWidth);
        int h=limit(overrideSize?signalHeight:std::max(eye.height,rect[1].extent.height),maxHeight);
        for(const auto& view:views){
            w=limit(w,view.maxImageRectWidth);
            h=limit(h,view.maxImageRectHeight);
        }
        if(independent || nativeEyes){
            // Explicit independent modes must never fall back to SBS.
            if(!arrayOnly && create(w,h,false)){
                XrSwapchain right=XR_NULL_HANDLE;
                created=xrCreateSwapchain(session,&ci,&right);
                if(XR_SUCCEEDED(created)){
                    need(right && right!=chain,"Expected distinct OpenXR eye swapchains");
                    rightChain=right;
                }else{
                    log<<"XR second eye chain rejected result="<<int(created)<<std::endl;
                    XR(xrDestroySwapchain(chain));chain=XR_NULL_HANDLE;
                    if(created==XR_ERROR_INSTANCE_LOST || created==XR_ERROR_SESSION_LOST ||
                       created==XR_ERROR_SESSION_NOT_RUNNING || created==XR_ERROR_HANDLE_INVALID)
                        check(created,"xrCreateSwapchain(right)");
                }
            }
            if(!dual() && !create(w,h,true) && independent)check(created,"xrCreateSwapchain(stereo array)");
        }else if(!disableLayers){
            create(w,h,true);
        }
        if(chain){
            width=w;height=h;
            for(int i=0;i<2;++i){
                const auto e=rect[i].extent;
                rect[i]={{0,0},{overrideSize?w:std::min(w,e.width),overrideSize?h:std::min(h,e.height)}};
            }
        }else{
            // A single-layer-only runtime can still retain the full height.
            if(nativeEyes)log<<"MN1: native views unavailable, trying full-height SBS"<<std::endl;
            const int half=limit(2*w,maxWidth)/2;
            need(half>0,"No room for two OpenXR views");
            width=2*half;height=h;
            rect[0]={{0,0},{half,h}};
            rect[1]={{half,0},{half,h}};
            create(width,height,false);
        }
    }
    if(!chain){
        need(!independent && !srdPacked,"Missing required OpenXR swapchain");
        // One packed texture with a separate region for each view. Apply a
        // single scale to both axes when the entire texture exceeds a cap.
        int w=0,h=0;
        for(int i=0;i<2;++i){
            auto& e=rect[i].extent;
            e.width=limit(int(views[i].recommendedImageRectWidth),views[i].maxImageRectWidth);
            e.height=limit(int(views[i].recommendedImageRectHeight),views[i].maxImageRectHeight);
            w+=e.width;h=std::max(h,e.height);
        }
        const double scale=std::min(double(limit(w,maxWidth))/w,double(limit(h,maxHeight))/h);
        width=height=0;
        for(auto& view:rect){
            view.offset.x=width;
            view.extent.width=int(view.extent.width*scale);
            view.extent.height=int(view.extent.height*scale);
            need(view.extent.width>0 && view.extent.height>0,"Invalid XR swapchain limit");
            width+=view.extent.width;height=std::max(height,view.extent.height);
        }
        if(mini && unsigned(width)==ci.width && unsigned(height)==ci.height)check(created,"xrCreateSwapchain");
        if(!create(width,height,false))check(created,"xrCreateSwapchain");
    }
    if(restore9){
        // Some SRD versions reject split rects. The fallback can only
        // describe equal halves and may not exceed either view's limits.
        canRetryFull=!dual() && !layers && rect[0].extent.width==rect[1].extent.width &&
                     rect[0].extent.height==rect[1].extent.height;
        for(const auto& view:views)
            canRetryFull=canRetryFull && limit(width,view.maxImageRectWidth)==width &&
                         limit(height,view.maxImageRectHeight)==height;
        log<<"XR profile=preview.9, located projection, "
           <<(sharedPortrait?"MN1 shared portrait":nativeEyes?"MN1 auto":"uniform fit")<<", full retry="<<canRetryFull<<std::endl;
    }
    log<<(srdPacked?"SRD pair ":dual()?"Dual ":layers?"Array ":"SBS ")<<width<<"x"<<height<<" format "<<ci.format
       <<" submission="<<(srdPacked?"full pair per view":dual()?"two swapchains":layers?"layers":"separate")<<std::endl;
#if defined(_WIN32) && defined(HIYORI_D3D11)
    if(d3d){
        need(layers && !dual(),"D3D11 requires a single array swapchain");
        n=d3d->init(chain,width,height,ci.format);
        log<<"D3D11 images "<<n<<std::endl;
        return;
    }
#endif
    for(int slot=0;slot<(dual()?2:1);++slot){
        const auto handle=slot?rightChain:chain;
        XR(xrEnumerateSwapchainImages(handle,0,&n,nullptr));
        need(n>0,"No OpenXR swapchain images");
        auto& list=images[slot];
        list.resize(n,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        XR(xrEnumerateSwapchainImages(handle,n,&n,reinterpret_cast<XrSwapchainImageBaseHeader*>(list.data())));
        need(n==list.size(),"OpenXR swapchain image count changed");
        inspected[slot].assign(n,false);
    }
}
void Display::inspectTexture(int slot,uint32_t idx,unsigned texture){
    if(!textureExtent || inspected[slot].at(idx))return;
    const auto actual=textureExtent(texture,layers);
    log<<"XR GL texture "<<idx<<" actual="<<actual.width<<"x"<<actual.height
       <<" declared="<<width<<"x"<<height<<std::endl;
    // Allocation padding never changes the pixels selected by imageRect.
    need(actual.width>=width && actual.height>=height,"OpenXR texture smaller than declared");
    inspected[slot][idx]=true;
}
void Display::locatePanel(const XrView* views) {
    // Triangulate physical edges regardless of how each image is stored.
    // The original signed FOV stays intact in projection and submission.
    XrView e[2]={views[0],views[1]};
    for(auto& view:e){
        auto& f=view.fov;
        if(f.angleLeft>f.angleRight)std::swap(f.angleLeft,f.angleRight);
        if(f.angleDown>f.angleUp)std::swap(f.angleDown,f.angleUp);
    }
    // A failed ray pair must not turn into a point at the stage origin.
    // Centre and all four edge measurements must agree in the same frame.
    const vec3 l=pos(e[0]), r=pos(e[1]),mid=(l+r)*.5f;
    const float ipd=glm::length(l-r);
    auto point=[&](float x,float y,vec3& out){
        vec3 a=glm::normalize(ray(e[0],x,y)), b=glm::normalize(ray(e[1],x,y));
        float d=glm::dot(a,b), den=1-d*d;
        if(!(den>1e-6f))return false;
        float t=glm::dot(r-l,a-d*b)/den;
        float u=glm::dot(l-r,b-d*a)/den;
        vec3 first=l+t*a,second=r+u*b;
        if(!(t>0 && u>0))return false;
        if(!restore9 && !(glm::length(first-second)<.08f*ipd))return false;
        out=(l+r+t*a+u*b)*.5f;
        return true;
    };
    vec3 center{},east{},west{},top{},bottom{};
    const bool complete=point(.5f,.5f,center) && point(1,.5f,east) && point(0,.5f,west)
                     && point(.5f,1,top) && point(.5f,0,bottom);
    vec3 right=east-west,up=top-bottom;
    float w=glm::length(right),h=glm::length(up);
    const bool centered=glm::length((east+west)*.5f-center)<.08f*w &&
                        glm::length((top+bottom)*.5f-center)<.08f*h;
    const bool flat=complete && (restore9 || centered) &&
                    glm::dot(glm::cross(right,up),mid-center)>0 &&
                    std::abs(glm::dot(right,up))<.15f*w*h;
    landscape=flat && centered && w>2.7f*ipd && h>.25f*w && h<.90f*w;
    measured=flat && w>.4f*ipd && w<2.5f*ipd && h>1.45f*w && h<2.55f*w &&
             glm::length(mid-center)>2*w && glm::length(mid-center)<25*w;

    // The MN1 standard-stand profile uses a STAGE origin at the lower
    // edge on the 10-units/metre Sony runtime. Check units and eye positions
    // first. This profile must never serve as evidence of device identity.
    if(!restore9 && !landscape && reference==XR_REFERENCE_SPACE_TYPE_STAGE &&
       (explicitMini || knownWindowsMini || !requirePanel) && ipd>.30f && ipd<1.f){
        const float angle=glm::radians(mn1::standDegrees);
        const vec3 along(0,std::cos(angle),-std::sin(angle));
        const vec3 normal(0,std::sin(angle),std::cos(angle));
        const vec3 middle=along*(10.f*panelMetres);
        const auto distance=glm::length(mid-middle);
        if(distance>=2.f && distance<=15.f && glm::dot(l-middle,normal)>.8f &&
           glm::dot(r-middle,normal)>.8f && r.x>l.x){
            if(!stand){
                panel=mat4(vec4(1,0,0,0),vec4(along,0),vec4(normal,0),vec4(middle,1));
                panelWidth=10.f*panelMetres;
                positioned=stand=true;loggedViews=false;
                log<<"Panel: MN1 STAGE 10 units/m, lower-edge origin, tilt 25 deg"<<std::endl;
            }
            // An ambiguous mixed setup still needs independent confirmation.
            calibrated=explicitMini || !requirePanel || windowConfirmed || measured;
            return;
        }
    }
    if(stand)return; // Never retarget a fixed stage on a bad tracking sample.
    // Preserve a stable stage while checking subsequent frames. A measured
    // panel can replace a nominal one immediately when tracking comes online.
    if(calibrated || (positioned && !measured))return;
    if(measured){
        calibrated=true;loggedViews=false;
        log<<"Panel: triangulated, ";
    }else if(restore9){
        // Keep the first frame fixed until the two views actually converge.
        right=rot(e[0])*vec3(1,0,0);up=rot(e[0])*vec3(0,1,0);
        w=panelMetres*((ipd<.04f || ipd>.09f)?ipd/.064f:1.f);
        const float span=glm::length(ray(e[0],1,.5f)-ray(e[0],0,.5f));
        const float distance=glm::clamp(w/std::max(.001f,span),w*3.f,w*14.f);
        center=mid+distance*.5f*(ray(e[0],.5f,.5f)+ray(e[1],.5f,.5f));
        log<<"Panel: preview.9 nominal, waiting for converging views, ";
    }else{
        const auto q=glm::normalize(glm::slerp(rot(e[0]),rot(e[1]),.5f));
        right=q*vec3(1,0,0);up=q*vec3(0,1,0);
        w=panelMetres*((ipd<.04f || ipd>.09f)?ipd/.064f:1.f);
        float span=.5f*(glm::length(ray(e[0],1,.5f)-ray(e[0],0,.5f))+
                        glm::length(ray(e[1],1,.5f)-ray(e[1],0,.5f)));
        float distance=w/std::max(.001f,span);
        if(distance<3.f*w || distance>14.f*w)distance=w*(.4f/panelMetres);
        center=mid+q*vec3(0,0,-distance);
        log<<"Panel: nominal MN1 off-axis pair, ";
    }
    panelWidth=w;
    auto x=glm::normalize(right),z=glm::normalize(glm::cross(x,up)),y=glm::cross(z,x);
    panel=mat4(vec4(x,0),vec4(y,0),vec4(z,0),vec4(center,1));
    positioned=true;
    log<<"width "<<w<<", center "<<center.x<<","<<center.y<<","<<center.z<<std::endl;
}
bool Display::validatePanel(XrTime time){
    using mn1::Model;
    if(!nextWindowCheck || time>=nextWindowCheck){
        // The system was already queried before creating this session.
        // Don't destroy a good route if a supplemental query is unsupported
        // or temporarily fails. A real instance/system loss still propagates.
        XrSystemProperties now{XR_TYPE_SYSTEM_PROPERTIES};
        auto rc=xrGetSystemProperties(instance,system,&now);
        if(XR_SUCCEEDED(rc)){
            const auto current=mn1::classify(now.systemName);
            if(current==Model::SR1 || current==Model::SR2 || current==Model::Other){
                candidates={current};
                throw mn1::WrongTarget(current,"XR target changed to another model");
            }
            if(current==Model::MN1){requirePanel=false;explicitMini=true;}
        }else if(rc==XR_ERROR_RUNTIME_FAILURE || rc==XR_ERROR_FUNCTION_UNSUPPORTED ||
                 rc==XR_ERROR_CALL_ORDER_INVALID || rc==XR_ERROR_VALIDATION_FAILURE){
            if(!warned)log<<"XR supplementary model probe deferred: "<<int(rc)<<std::endl;
            warned=true;
        }else check(rc,"xrGetSystemProperties");
        const auto window=outputMonitor?outputMonitor():Model::Unknown;
        nextWindowCheck=time+(verified?500000000LL:100000000LL);
        if(window==Model::SR1 || window==Model::SR2 || window==Model::Other ||
           (window==Model::Generic && knownWindowsMini))
            throw mn1::WrongTarget(window,"XR output window is on a different SR display");
        if(window==Model::MN1 && !windowConfirmed)
            log<<"XR output window verified on ELF-MN1"<<std::endl;
        windowConfirmed=window==Model::MN1;
    }
    // Never send an ambiguous frame to a competing panel. A single bad
    // tracking sample must not tear down an otherwise working session.
    if(landscape || (requirePanel && !windowConfirmed && !calibrated)){
        if(!verifyUntil){
            log<<(landscape?"XR landscape sample, holding output":"XR waiting for MN1 evidence")<<std::endl;
            verifyUntil=time+(landscape?500000000LL:2500000000LL);
        }
        if(time>=verifyUntil)
            throw mn1::WrongTarget(landscape?Model::Other:Model::Unknown,
                "XR target not verified. Select Single Display / ELF-MN1.");
        verified=false;
        return false;
    }
    if(!verified)log<<"XR route accepted"<<(windowConfirmed?" (MN1 window)":requirePanel?" (measured portrait)":"")<<std::endl;
    verified=true;
    verifyUntil=0;
    return true;
}
bool Display::step(const Optics& settings,const std::function<void(const Eye&)>& draw){
    // Do not poll or end a session during an outstanding wait.
    while(!pacing.pending()){
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        auto rc=xrPollEvent(instance,&event);
        if(rc==XR_EVENT_UNAVAILABLE)break;
        check(rc,"xrPollEvent");
        if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)return false;
        if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING){
            const auto& change=*reinterpret_cast<const XrEventDataReferenceSpaceChangePending*>(&event);
            if(change.session==session && change.referenceSpaceType==reference)
                originChanges.push_back(change.changeTime);
        }
        if(event.type!=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)continue;
        auto s=reinterpret_cast<XrEventDataSessionStateChanged*>(&event)->state;
        log<<"XR session "<<int(s)<<std::endl;
        if(s==XR_SESSION_STATE_READY && !running){
            XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
            begin.primaryViewConfigurationType=stereo;
            XR(xrBeginSession(session,&begin)); running=true;
        }else if(s==XR_SESSION_STATE_STOPPING && running){
            XR(xrEndSession(session)); running=false; tracking=false;
        }else if(s==XR_SESSION_STATE_EXITING || s==XR_SESSION_STATE_LOSS_PENDING)return false;
    }
    if(!running)return true;
    XrFrameState state{XR_TYPE_FRAME_STATE};
    XrResult waitResult{};
    if(!pacing.next(session,state,waitResult)){
        tracking=false;
        return true;
    }
    check(waitResult,"xrWaitFrame");
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    XR(xrBeginFrame(session,&begin));
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime=state.predictedDisplayTime;
    end.environmentBlendMode=blend;
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    XrCompositionLayerProjectionView pv[2]{};
    auto base=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    tracking=false;distanceCm=0;
    if(state.shouldRender){
        // The old origin remains valid until the event's changeTime.
        for(auto it=originChanges.begin();it!=originChanges.end();){
            if(*it<=end.displayTime){recenter();it=originChanges.erase(it);}
            else ++it;
        }
        XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
        li.viewConfigurationType=stereo; li.displayTime=end.displayTime; li.space=space;
        XrViewState vs{XR_TYPE_VIEW_STATE};
        XrView eyes[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
        uint32_t count=0;
        XR(xrLocateViews(session,&li,&vs,2,&count,eyes));
        constexpr auto valid=XR_VIEW_STATE_POSITION_VALID_BIT|XR_VIEW_STATE_ORIENTATION_VALID_BIT;
        tracking=count==2 && (vs.viewStateFlags&valid)==valid && validPair(eyes);
        // VALID permits rendering even when TRACKED is temporarily absent.
        // Expose transitions without recording a time series of viewer poses.
        if(!viewStateKnown || lastFlags!=vs.viewStateFlags || pairValid!=tracking){
            log<<"XR located views="<<count<<" flags="<<vs.viewStateFlags
               <<" valid="<<tracking<<" position tracked="
               <<bool(vs.viewStateFlags&XR_VIEW_STATE_POSITION_TRACKED_BIT)<<std::endl;
            viewStateKnown=true;lastFlags=vs.viewStateFlags;pairValid=tracking;
        }
        if(tracking){
            // Check orientation in the eyes' local basis, never world X.
            // A transient swapped pose must not present pseudoscopic depth.
            const vec3 xAxis(1,0,0);
            const vec3 right=rot(eyes[0])*xAxis + rot(eyes[1])*xAxis;
            const bool inverted=glm::dot(pos(eyes[1])-pos(eyes[0]),right)<=0;
            if(inverted!=reversedPair)log<<(inverted?"XR reversed eye poses, holding output":"XR eye order recovered")<<std::endl;
            reversedPair=inverted;
            tracking=!inverted;
        }
        if(tracking){
            locatePanel(eyes);
            try{
                tracking=validatePanel(end.displayTime);
                if(tracking && stand){
                    const float ipd=glm::length(pos(eyes[1])-pos(eyes[0]));
                    const auto distance=glm::length((pos(eyes[0])+pos(eyes[1]))*.5f-vec3(panel[3]));
                    tracking=ipd>.30f && ipd<1.f && distance>=2.f && distance<=15.f;
                }
            }catch(...){
                xrEndFrame(session,&end); // zero layers and no image acquired
                throw;
            }
            if(!tracking){
                XR(xrEndFrame(session,&end));
                return true;
            }
            auto viewer=vec3(glm::inverse(panel)*vec4((pos(eyes[0])+pos(eyes[1]))*.5f,1.f));
            distanceCm=calibrated?glm::length(viewer)*(6.804f/panelWidth):0.f;
            auto mm=panel*glm::scale(mat4(1),vec3(panelWidth/68.04f));
            gaze=glm::clamp(vec2(viewer)/std::max(viewer.z,.001f)*2.f,vec2(-1),vec2(1));
            // The two images are full-screen eye textures. Keep the OpenXR
            // projection layer's located poses and FOVs immutable. The content
            // inside those textures has its own calibrated panel camera.
            const mat4 toMM=glm::inverse(mm);
            mat4 panelProjection[2];
            vec3 origin[2];
            float nativeError=0,finalError=0;
            for(int i=0;i<2;++i){
                origin[i]=vec3(toMM*vec4(pos(eyes[i]),1));
                panelProjection[i]=project(eyes[i],panelWidth)*mm;
                nativeError=std::max(nativeError,registration(panelProjection[i],imageAxes(eyes[i].fov),rect[i].extent));
            }
            // Use raw projections where they already describe the aperture.
            // Always change both eyes together. Do not publish a failed pair.
            // Do not replace a valid measured, asymmetric pair with a
            // synthetic 25-degree stand. Only compensate for startup views
            // with no usable convergence, e.g. parallel symmetric frusta.
            const bool usePhysical=restore9?!measured:(stand || nativeError>.125f);
            if(usePhysical!=physical){physical=usePhysical;loggedViews=false;}
            bool usable=origin[1].x>origin[0].x;
            for(int i=0;i<2 && usable;++i){
                const auto axes=imageAxes(eyes[i].fov);
                usable=origin[i].z>80.f && origin[i].z<3400.f;
                if(!usable)break;
                if(physical)panelProjection[i]=aperture(origin[i],axes);
                finalError=std::max(finalError,registration(panelProjection[i],axes,rect[i].extent));
            }
            const bool failed=!usable || !std::isfinite(finalError) || finalError>=1e9f ||
                              ((!restore9 || physical) && finalError>.25f);
            if(failed!=registrationFailed){
                log<<"XR glass alignment "<<(failed?"held":"recovered")<<std::endl;
                registrationFailed=failed;
            }
            if(failed){tracking=false;XR(xrEndFrame(session,&end));return true;}
            const XrSwapchain handles[2]={chain,rightChain};
            const int slots=dual()?2:1;
            uint32_t indices[2]{};
            bool ready[2]{};
            XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            // One short retry accommodates a transient compositor delay.
            // After a timeout the image is still acquired but NOT writable
            // or releasable. End with no layers and discard this session.
            wi.timeout=50000000; // 50 ms in OpenXR nanoseconds
            XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            try{
                for(int slot=0;slot<slots;++slot){
                    XR(xrAcquireSwapchainImage(handles[slot],&ai,&indices[slot]));
                    XrResult waited=xrWaitSwapchainImage(handles[slot],&wi);
                    if(waited==XR_TIMEOUT_EXPIRED)waited=xrWaitSwapchainImage(handles[slot],&wi);
                    if(waited==XR_TIMEOUT_EXPIRED)
                        throw XrFailure(waited,"xrWaitSwapchainImage timed out twice");
                    check(waited,"xrWaitSwapchainImage");
                    ready[slot]=true;
                }
                // D3D11 uses private GL array storage with the very same
                // viewport and layer addressing as the GL swapchain.
                unsigned textures[2]{};
                for(int slot=0;slot<slots;++slot){
#if defined(_WIN32) && defined(HIYORI_D3D11)
                    if(d3d){textures[slot]=d3d->texture();continue;}
#endif
                    textures[slot]=images[slot].at(indices[slot]).image;
                    inspectTexture(slot,indices[slot],textures[slot]);
                }
                if(dual() && !d3d)need(textures[0]!=textures[1],"XR eye textures alias");
                for(int i=0;i<2;i++){
                    const int slot=dual()?i:0;
                    auto& view=pv[i];
                    view.type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                    view.pose=eyes[i].pose; view.fov=eyes[i].fov;
                    view.subImage.swapchain=handles[slot];
                    view.subImage.imageArrayIndex=layers?i:0;
                    // Some compositors read fixed physical halves. Reorder
                    // storage only when explicitly requested. Keep each pose,
                    // FOV, camera and submitted imageRect together.
                    const auto& region=rect[rightHalfFirst()?1-i:i];
                    auto& submitted=view.subImage.imageRect;
                    submitted=fullPair()?XrRect2Di{{0,0},{width,height}}:region;
                    draw({textures[slot],width,height,region.offset.x,region.extent.width,
                          region.extent.height,panelProjection[i]*settings.legacyMM(),panelProjection[i],
                          origin[i],settings,calibrated,
                          layers?i:-1,i,restore9});
                }
                if(!loggedViews){
                    if(sharedPortrait)log<<"XR SBS memory order="<<(rightFirst?"RL":"LR")<<std::endl;
                    log<<"XR views=located image="<<(physical?"aperture":"runtime")
                       <<" glass grid 3x3 max error px raw="<<nativeError<<" rendered="<<finalError<<std::endl;
                    for(int i=0;i<2;++i){
                        const auto& sub=pv[i].subImage;
                        const auto& r=sub.imageRect;
                        log<<"XR "<<(i?"R":"L")<<" chain="<<(dual()?i:0)<<" slice="<<sub.imageArrayIndex
                           <<" rect="<<r.offset.x<<","<<r.offset.y<<"+"<<r.extent.width<<"x"<<r.extent.height<<'\n';
                    }
                    const auto hit=[&](int i,float z){
                        const vec4 c=panelProjection[i]*vec4(0,0,z,1);
                        return 34.02f*c.x/c.w*imageAxes(eyes[i].fov).x;
                    };
                    log<<"XR view flags="<<vs.viewStateFlags<<" predicted L-R mm (front,glass,back)="
                       <<hit(0,6)-hit(1,6)<<","<<hit(0,0)-hit(1,0)<<","<<hit(0,-6)-hit(1,-6)<<std::endl;
                    loggedViews=true;
                }
#if defined(_WIN32) && defined(HIYORI_D3D11)
                if(d3d)d3d->submit(indices[0]);
#endif
                for(int slot=0;slot<slots;++slot){
                    ready[slot]=false;
                    XR(xrReleaseSwapchainImage(handles[slot],&ri));
                }
            }catch(...){
                for(int slot=0;slot<slots;++slot)if(ready[slot])xrReleaseSwapchainImage(handles[slot],&ri);
                xrEndFrame(session,&end);
                throw;
            }
            layer.space=space; layer.viewCount=2; layer.views=pv;
            end.layerCount=1;end.layers=&base;
        }
    }
    const XrResult result=xrEndFrame(session,&end);
    if(restore9 && canRetryFull && !retriedFull && end.layerCount &&
       (result==XR_ERROR_SWAPCHAIN_RECT_INVALID || result==XR_ERROR_LAYER_INVALID)){
        // xrEndFrame consumed this frame. Never submit it twice.
        retriedFull=true;
        loggedViews=tracking=false;
        log<<"XR split rectangles rejected ("<<int(result)<<"), full pair on next frame"<<std::endl;
        return true;
    }
    check(result,"xrEndFrame");
    return true;
}
}
