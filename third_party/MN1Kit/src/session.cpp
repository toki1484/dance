#include <mn1/session.hpp>
#include "display.hpp"
#include "mn1_windows.hpp"
#include <GL/gl.h>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <utility>

namespace mn1 {
namespace {
void require(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
struct Context {
    HDC dc=wglGetCurrentDC();
    HGLRC rc=wglGetCurrentContext();
    void bind() const {
        if(wglGetCurrentDC()!=dc || wglGetCurrentContext()!=rc)
            require(wglMakeCurrent(dc,rc)!=FALSE,"Cannot restore WGL context");
    }
};

// Some runtimes temporarily bind another context during OpenXR calls.
struct Restore {
    Context original;
    ~Restore(){
        if(wglGetCurrentContext()!=original.rc || wglGetCurrentDC()!=original.dc)
            wglMakeCurrent(original.dc,original.rc);
    }
};

XrExtent2Di inspect(GLuint texture,bool array){
    // OpenGL 1.1 entry points are exported by opengl32.dll even in core
    // contexts. The Win32 GL header predates GL_TEXTURE_2D_ARRAY.
    constexpr GLenum array2D=0x8C1A, binding2DArray=0x8C1D, depth=0x8071;
    require(array && texture,"Expected a nonzero GL texture array");
    GLint previous=0,w=0,h=0,layers=0;
    glGetIntegerv(binding2DArray,&previous);
    glBindTexture(array2D,texture);
    glGetTexLevelParameteriv(array2D,0,GL_TEXTURE_WIDTH,&w);
    glGetTexLevelParameteriv(array2D,0,GL_TEXTURE_HEIGHT,&h);
    glGetTexLevelParameteriv(array2D,0,depth,&layers);
    glBindTexture(array2D,GLuint(previous));
    require(layers==2,"Expected two OpenGL texture array layers");
    return {w,h};
}
}

void* previewMonitor(){
    hi::mn1::Screens screens;
    screens.refresh();
    return screens.previewMonitor();
}

struct Session::Impl {
    Context gl;
    hi::mn1::Screens screens;
    std::ostream& log;
    hi::Display xr;
    bool first=true,closed=false;

    Impl(std::ostream& out,const std::string& app,Backend backend):log(out),xr(out){
        require(gl.dc && gl.rc,"Make a WGL context current before opening MN1");
        constexpr GLenum majorVersion=0x821B,minorVersion=0x821C;
        GLint major=0,minor=0;
        glGetIntegerv(majorVersion,&major);
        glGetIntegerv(minorVersion,&minor);
        require(major>3 || (major==3 && minor>=3),"OpenGL 3.3+ required");
        log<<"GL "<<glGetString(GL_VERSION)<<" / "<<glGetString(GL_RENDERER)<<std::endl;

        screens.scan(WindowFromDC(gl.dc));
        const auto inventory=screens.inventory;
        const auto size=screens.miniSize();
        log<<"Windows SR targets: MN1="<<inventory.mini<<" SR1="<<inventory.sr1
           <<" SR2="<<inventory.sr2<<" size="<<size.cx<<"x"<<size.cy<<std::endl;
        xr.useArray();
        xr.applicationName=app;
        xr.engineName="MN1 OpenGL Kit";
        xr.signalHeight=size.cy; // diagnostic only, never force the viewport
        xr.outputMonitor=[this]{return screens.output();};
        xr.textureExtent=[this](GLuint texture,bool array){
            gl.bind();
            return inspect(texture,array);
        };
        XrGraphicsBindingOpenGLWin32KHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
        binding.hDC=gl.dc;
        binding.hGLRC=gl.rc;
        const auto api=backend==Backend::D3D11?hi::Graphics::D3D11:hi::Graphics::GL;
        xr.open(&binding,XR_MAKE_VERSION(major,minor,0),false,api,inventory);
        require(xr.layered(),"MN1 requires the two-layer array profile");
    }

    Frame step(const std::function<void(const Eye&)>& draw){
        if(closed)return Frame::closed;
        gl.bind();
        int count=0;
        const bool keep=xr.step({},[&](const hi::Eye& e){
            gl.bind();
            require(e.layer==count && e.viewIndex==count && !e.x,"Unexpected eye layout");
            Eye view{e.texture,count,e.viewWidth,e.viewHeight,{},{
                e.viewerMM.x,e.viewerMM.y,e.viewerMM.z},e.calibrated,xr.positionTracked()};
            std::copy_n(glm::value_ptr(e.panelMM),16,view.panelMM.begin());
            draw(view);
            // D3D11 reads back both completed layers synchronously before release.
            if(++count==2 && !xr.usingD3D())glFinish();
        });
        gl.bind();
        if(!keep){closed=true; return Frame::closed;}
        if(!xr.live())return Frame::idle;
        if(count!=2)return Frame::held;
        if(first){
            log<<"First stereo frame submitted via "<<(xr.usingD3D()?"D3D11":"OpenGL")
               <<", array 0=L 1=R"<<std::endl;
            first=false;
        }
        return Frame::submitted;
    }
};

Session::Session(std::ostream& log,const std::string& app,Backend backend){
    Restore guard;
    impl=std::make_unique<Impl>(log,app,backend);
}
Session::~Session(){
    Restore guard;
    impl.reset();
}
Frame Session::frame(const std::function<void(const Eye&)>& draw){
    Restore guard;
    return impl->step(draw);
}
bool Session::waitPending() const {return impl->xr.waitPending();}
bool Session::routesChanged(){return impl->screens.refresh();}
void Session::recenter(){impl->xr.recenter();}
}
