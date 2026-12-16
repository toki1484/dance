#include "card.hpp"
#include <glad/gl.h>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace demo {
namespace {
using glm::vec2;
using glm::vec3;
struct Vertex { vec3 mm, rgb; };

// All distances, including each plane's Z, are physical millimetres.
// The three markers are parallel to the panel. Never shift them per eye.
struct Chart {
    std::vector<Vertex> vertices;
    void stroke(vec2 a,vec2 b,float width,vec3 ink,float z=0) {
        const vec2 n=glm::normalize(vec2(a.y-b.y,b.x-a.x))*(width*.5f);
        for(auto p:{a+n,a-n,b+n,b+n,a-n,b-n}) vertices.push_back({{p,z},ink});
    }
    void rect(float x,float y,float w,float h,vec3 ink,float z=0) {
        stroke({x-w*.5f,y},{x+w*.5f,y},h,ink,z);
    }
    void target(float y,float z,float radius,vec3 ink,int sides) {
        // A circle in front of the panel and a diamond behind it.
        auto edge=[&](int i) {
            const float a=6.2831853f*i/sides;
            return vec2(radius*std::cos(a),y+radius*std::sin(a));
        };
        for(int i=0;i<sides;i++) {
            vertices.push_back({{0,y,z},ink});
            vertices.push_back({{edge(i),z},ink});
            vertices.push_back({{edge(i+1),z},ink});
        }
    }
    void distance(float y,float z,vec3 color) {
        // Seven-segment readouts are on the same plane as their markers.
        const float x=z==0?19.f:21.f;
        for(float s:{-1.f,1.f}) {
            rect(x,y+s*2.4f,3.6f,.62f,color,z);
            rect(x-1.5f,y+s*1.2f,.62f,2.4f,color,z);
            if(z==0 || s<0)rect(x+1.5f,y+s*1.2f,.62f,2.4f,color,z);
        }
        if(z==0)return;
        rect(x,y,3.6f,.62f,color,z);
        rect(x-5.5f,y,3.2f,.62f,color,z);
        if(z>0)rect(x-5.5f,y,.62f,3.2f,color,z);
    }
};

const vec3 navy=vec3(12,27,48)/255.f, white(1);
const vec3 amber=vec3(255,181,65)/255.f, cyan=vec3(68,215,240)/255.f;
const vec3 grid=vec3(24,47,71)/255.f, steel=vec3(73,114,149)/255.f;
const vec3 ice=vec3(161,203,227)/255.f;

void guides(Chart& c) {
    c.rect(0,0,72,140,navy);
    for(int i=-4;i<=4;i++) c.rect(5.75f*i,0,.12f,69,grid);
    for(int i=-6;i<=6;i++) c.rect(0,5.75f*i,46,.12f,grid);
    for(float d:{-1.f,1.f}) {
        c.rect(30*d,0,.14f,126,steel);
        c.rect(0,63*d,60,.14f,steel);
        c.rect(0,44*d,52,.18f,steel);
        for(float s:{-1.f,1.f}) {
            c.rect(30*d,60*s,.52f,6,ice);
            c.rect(27*d,63*s,6,.52f,ice);
            c.rect(0,23*d+10*s,.38f,2.6f,white);
            c.rect(11*d,23*s,2.6f,.38f,white);
        }
    }
    for(int i=-15;i<=15;i++) {
        bool major=i%10==0;
        c.rect(-22,i*2.3f,major?6.f:2.f,major?.42f:.18f,major?ice:steel);
    }

    // MN1 and the unit mm.
    for(float x:{-23.f,-18.f,-15.f,-10.f,-6.f}) c.rect(x,54,.72f,5.6f,white);
    c.stroke({-23,56.5f},{-20.5f,53},.72f,white);
    c.stroke({-20.5f,53},{-18,56.5f},.72f,white);
    c.stroke({-15,56.5f},{-10,51.5f},.72f,white);
    c.stroke({-8,55},{-6,56.5f},.72f,white);
    c.rect(-6,51.5f,3.8f,.72f,white);
    for(float x:{14.f,20.f}) {
        c.rect(x,55,4.6f,.6f,ice);
        for(float dx:{-2.f,0.f,2.f})c.rect(x+dx,53.5f,.6f,3,ice);
    }
    // Paired lens marks on the glass.
    for(float x:{-4.f,4.f}) {
        vec2 p(x+2.7f,-54);
        for(int i=1;i<=48;++i) {
            float a=6.2831853f*i/48;
            vec2 q(x+2.7f*std::cos(a),-54+2.7f*std::sin(a));
            c.stroke(p,q,.38f,steel);
            p=q;
        }
    }
}

void letter(Chart& c,bool left) {
    const float x=left?-20.f:20.f;
    c.rect(x,-54,11,12,vec3(35,66,93)/255.f);
    c.rect(x-2,-54,1,7,white);
    if(left) c.rect(x,-57,5,1,white);
    else {
        c.rect(x,-51,4,1,white);
        c.rect(x+2,-52.5f,1,4,white);
        c.rect(x,-54,4,1,white);
        c.stroke({x,-54},{x+2.2f,-57.4f},1,white);
    }
}

void attach(GLuint program,GLenum type,const char* source) {
    GLuint shader=glCreateShader(type);
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);
    glAttachShader(program,shader);
    glDeleteShader(shader); // stays alive until the program is deleted
    GLint ok=0;
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) {
        char message[1024]{};
        glGetShaderInfoLog(shader,sizeof(message),nullptr,message);
        throw std::runtime_error(message);
    }
}
}

Card::Card() {
    Chart c;
    guides(c);
    c.target( 23, 6,6.5f,amber,96);
    c.target(-23,-6,7.5f,cyan,4);
    c.rect(0,0,8,.46f,white);
    c.rect(0,0,.46f,8,white);
    // Lighter labels keep the two exact target colours unique for pixel tests.
    c.distance(23,6,glm::mix(amber,white,.28f));
    c.distance(0,0,white);
    c.distance(-23,-6,glm::mix(cyan,white,.28f));
    common=int(c.vertices.size());
    letters[0]=common;
    letter(c,true);
    letters[1]=int(c.vertices.size());
    letter(c,false);
    letters[2]=int(c.vertices.size());

    program=glCreateProgram();
    try {
        attach(program,GL_VERTEX_SHADER,R"(#version 330 core
            layout(location=0) in vec3 positionMM;
            layout(location=1) in vec3 rgb;
            uniform mat4 panelMM;
            out vec3 color;
            void main(){ gl_Position=panelMM*vec4(positionMM,1); color=rgb; }
        )");
        attach(program,GL_FRAGMENT_SHADER,R"(#version 330 core
            in vec3 color;
            out vec4 pixel;
            void main(){ pixel=vec4(color,1); }
        )");
        glLinkProgram(program);
        GLint ok=0;
        glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok)throw std::runtime_error("Cannot link MN1 calibration shaders");
    } catch(...) { glDeleteProgram(program); throw; }
    transform=glGetUniformLocation(program,"panelMM");
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenBuffers(1,&vbo);
    glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof(Vertex)*c.vertices.size(),c.vertices.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,rgb)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
}

Card::~Card() {
    glDeleteVertexArrays(1,&vao);
    glDeleteBuffers(1,&vbo);
    glDeleteProgram(program);
}

void Card::draw(const glm::mat4& panelMM,int viewIndex) {
    // Opaque printed chart in painter's order with display-encoded values.
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glUseProgram(program);
    glBindVertexArray(vao);
    glUniformMatrix4fv(transform,1,GL_FALSE,glm::value_ptr(panelMM));
    glDrawArrays(GL_TRIANGLES,0,common);
    if(viewIndex==0 || viewIndex==1)
        glDrawArrays(GL_TRIANGLES,letters[viewIndex],letters[viewIndex+1]-letters[viewIndex]);
    glBindVertexArray(0);
    glUseProgram(0);
}
}
