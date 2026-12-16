#pragma once
// Include your OpenGL 3.3 declarations (e.g. <glad/gl.h>) before this file.
#include "session.hpp"
#include <stdexcept>

namespace mn1 {
// Optional FBO helper. No GL loader is linked into the kit. Construct and
// destroy on the render thread with your original context current.
class Target final {
    GLuint fbo=0, depth=0;
    int w=0,h=0;

    struct Saved {
        GLint read,draw,renderbuffer,viewport[4];
        GLboolean scissor;
        Saved(){
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
            glGetIntegerv(GL_RENDERBUFFER_BINDING,&renderbuffer);
            glGetIntegerv(GL_VIEWPORT,viewport);
            scissor=glIsEnabled(GL_SCISSOR_TEST);
        }
        ~Saved(){
            glBindFramebuffer(GL_READ_FRAMEBUFFER,read);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
            glBindRenderbuffer(GL_RENDERBUFFER,renderbuffer);
            glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
            if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
        }
    };
public:
    Target(){
        glGenFramebuffers(1,&fbo);
        glGenRenderbuffers(1,&depth);
    }
    Target(const Target&)=delete;
    Target& operator=(const Target&)=delete;
    ~Target(){
        glDeleteFramebuffers(1,&fbo);
        glDeleteRenderbuffers(1,&depth);
    }

    template<class Draw> void render(const Eye& eye,Draw draw){
        Saved saved;
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        if(w!=eye.width || h!=eye.height){
            glBindRenderbuffer(GL_RENDERBUFFER,depth);
            glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,eye.width,eye.height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
            w=eye.width;h=eye.height;
        }
        glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,eye.texture,0,eye.index);
        struct Detach {
            GLuint id;
            ~Detach(){
                glBindFramebuffer(GL_FRAMEBUFFER,id);
                glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,0,0,0);
            }
        } detach{fbo}; // drop borrowed attachment before xrReleaseSwapchainImage
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete MN1 eye framebuffer");
        glDisable(GL_SCISSOR_TEST);
        glViewport(0,0,w,h);
        // Caller supplies all other GL state, including colour space, masks,
        // depth test and a fresh clear for every eye (depth storage is shared).
        draw();
    }
};
}
