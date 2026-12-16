// Exercise the production picker and projection path. The mock verifies the
// chosen system ID on calls all the way from graphics requirements to session
// creation, and requires a matching xrEndFrame for every suppressed frame.
#include "display.hpp"
#include "mn1.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>

extern "C" void mock_select(const char* hmd,const char* handheld,int expected,
                            bool duplicate,bool landscape,bool cold);
extern "C" void mock_switch_target(bool renamed);
extern "C" void mock_next_sample(bool landscape);
extern "C" void mock_properties_fault(bool duringSession,XrResult result);
extern "C" void mock_verify_selection(int layers);

namespace {
using namespace hi;
using mn1::Model;
#define CHECK(x) do {if(!(x))throw std::runtime_error("MN1 routing: " #x);} while(false)
constexpr auto gl=XR_MAKE_VERSION(4,5,0);
constexpr mn1::Inventory mixed{1,2};
constexpr const char* mini="SR Display MN";
constexpr const char* generic="Sony Spatial Reality Display";
constexpr const char* sr2="ELF-SR2";
constexpr const char* sr1="Sony ELF-SR1";

void names(){
    using mn1::classify;
    CHECK(classify("ELF-MN1")==Model::MN1);
    CHECK(classify("  sR    Display  Mn  ")==Model::MN1);
    CHECK(classify("Sony ELF_MN1 (USB-C)")==Model::MN1);
    CHECK(classify("Spatial Reality Display Mini")==Model::MN1);
    CHECK(classify("sony elf sr1")==Model::SR1);
    CHECK(classify("ELF-SR2")==Model::SR2);
    CHECK(classify("SR Display")==Model::Generic);
    CHECK(classify("Sony")==Model::Unknown);
    CHECK(classify("ELF-MN10")!=Model::MN1);
    CHECK(classify("ELF-MN1A")!=Model::MN1);
    CHECK(classify("SR Display MN10")!=Model::MN1);
    CHECK(classify("StudioMN1")!=Model::MN1);
    CHECK(classify("Sony ELF-MN1 / ELF-SR2")==Model::Other);
}
enum Target { None=0, Hmd=1, Handheld=2 };
void accept(const char* hmd,const char* handheld,Target wanted,bool duplicate=false,bool cold=false,
            XrFormFactor avoid=XR_FORM_FACTOR_MAX_ENUM){
    mock_select(hmd,handheld,wanted,duplicate,false,cold);
    std::ostringstream log;
    int draws=0;
    {
        Display display(log);
        display.outputMonitor=[] {return Model::Unknown;};
        display.avoidForm=avoid;
        display.open(nullptr,gl,false,Graphics::Auto,mixed);
        CHECK(display.selectedForm==(wanted==Hmd?XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY:XR_FORM_FACTOR_HANDHELD_DISPLAY));
        auto draw=[&](const Eye& eye){CHECK(eye.calibrated);++draws;};
        CHECK(display.step({},draw));
        CHECK(draws==(cold?0:2));
        if(cold)CHECK(!display.tracking);
        CHECK(display.step({},draw)); // Runtime skipped rendering on this frame.
        CHECK(draws==(cold?0:2));
        CHECK(display.step({},draw));
        CHECK(draws==(cold?2:4) && display.tracking);
        CHECK(!display.step({},draw));
    }
    mock_verify_selection(cold?1:2);
}
void reject(const char* hmd,const char* handheld,Target probe=None,
            Model monitor=Model::Unknown,bool landscape=false,bool allowUnknown=false){
    mock_select(hmd,handheld,probe,false,landscape,false);
    bool held=false;
    std::ostringstream log;
    try{
        Display display(log);
        display.outputMonitor=[monitor]{return monitor;};
        display.open(nullptr,gl,allowUnknown,Graphics::Auto,mixed);
        CHECK(probe!=None);
        auto noDraw=[](const Eye&){CHECK(false);};
        if(landscape){
            // First sample must be held, a sustained mismatch must be rejected.
            CHECK(display.step({},noDraw) && display.live() && !display.tracking && display.checkingTarget());
            CHECK(display.step({},noDraw)); // skipped frame
            held=true;
        }
        display.step({},noDraw);
        CHECK(false);
    }catch(const mn1::WrongTarget& error){
        if(landscape)CHECK(held && error.detected==Model::Other);
    }
    mock_verify_selection(0);
}
void liveSwitch(bool renamed,bool persistent=false){
    mock_select(mini,sr1,Hmd,false,false,false);
    bool held=false;
    std::ostringstream log;
    int draws=0;
    try{
        Display display(log);
        display.open(nullptr,gl,false,Graphics::Auto,mixed);
        auto draw=[&](const Eye&){++draws;};
        CHECK(display.step({},draw) && draws==2);
        mock_switch_target(renamed);
        CHECK(display.step({},draw)); // skipped frame
        if(!renamed){
            CHECK(display.step({},draw));
            CHECK(draws==2 && display.live() && !display.tracking && display.checkingTarget());
            mock_next_sample(persistent);
            held=true;
        }
        if(renamed || persistent){
            display.step({},draw);
            CHECK(false);
        }else{
            CHECK(display.step({},draw));
            CHECK(draws==4 && display.tracking && !display.checkingTarget());
            CHECK(!display.step({},draw));
        }
    }catch(const mn1::WrongTarget& error){
        CHECK(renamed || (persistent && held));
        CHECK(error.detected==(renamed?Model::SR2:Model::Other));
        CHECK(draws==2); // no eye acquired after switching to SR2
    }
    mock_verify_selection(renamed || persistent?1:2);
}
void propertiesFault(bool duringSession,XrResult fault){
    mock_select(generic,generic,Hmd,false,false,false);
    mock_properties_fault(duringSession,fault);
    std::ostringstream log;
    int draws=0;
    try{
        Display display(log);
        display.open(nullptr,gl,false,Graphics::Auto,mixed);
        auto draw=[&](const Eye& eye){CHECK(eye.calibrated);++draws;};
        CHECK(display.step({},draw));
        CHECK(fault!=XR_ERROR_INSTANCE_LOST && draws==2);
        CHECK(display.step({},draw));
        CHECK(display.step({},draw) && draws==4);
        CHECK(!display.step({},draw));
    }catch(const XrFailure& error){
        CHECK(fault==XR_ERROR_INSTANCE_LOST && error.code==fault && !draws);
    }
    mock_verify_selection(fault==XR_ERROR_INSTANCE_LOST?0:2);
}
void offline(){
    mock_select(nullptr,nullptr,None,false,false,false);
    std::ostringstream log;
    try{
        Display display(log);
        display.open(nullptr,gl,false,Graphics::Auto,mixed);
        CHECK(false);
    }catch(const XrFailure& failure){
        CHECK(failure.code==XR_ERROR_FORM_FACTOR_UNAVAILABLE);
    }
    mock_verify_selection(0);
}
}

int main(){
    names();
    // Reuse the very same IDs for different panels on successive instances.
    accept(sr2,mini,Handheld);
    reject(sr2,sr1);
    offline();
    liveSwitch(true);
    liveSwitch(false);
    liveSwitch(false,true);
    for(bool duringSession:{false,true}){
        propertiesFault(duringSession,XR_ERROR_RUNTIME_FAILURE);
        propertiesFault(duringSession,XR_ERROR_INSTANCE_LOST);
    }
    accept("Sony ELF-MN1",sr2,Hmd);
    accept(sr1,"elf-mn1",Handheld);
    accept(generic,mini,Handheld);
    accept(nullptr,mini,Handheld);
    reject(sr1,nullptr,None,Model::Unknown,false,true);
    // A generic Sony name and a portrait texture alone do not prove the model.
    accept(generic,generic,Hmd,true);
    accept(generic,nullptr,Hmd,false,true);
    reject(generic,nullptr,Hmd,Model::Unknown,true);
    // The next instance exposes two generic systems. Avoid the last failed form.
    accept(generic,generic,Handheld,false,false,XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY);
    reject(generic,nullptr,Hmd,Model::SR1);
    reject(mini,sr2,Hmd,Model::SR2);
    reject(mini,sr1,Hmd,Model::Other);
    reject(mini,sr1,Hmd,Model::Generic);
    accept(sr2,mini,Handheld);
    std::cout<<"PASS mixed MN1/SR1/SR2, aliases, duplicate IDs, hot reconnect, output conflicts and cold tracking\n";
}
