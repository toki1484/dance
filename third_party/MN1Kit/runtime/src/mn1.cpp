#include "mn1.hpp"
#include <string>
#include <vector>

namespace hi::mn1 {
const char* label(Model model){
    switch(model){
    case Model::MN1:return "ELF-MN1";
    case Model::SR1:return "ELF-SR1";
    case Model::SR2:return "ELF-SR2";
    case Model::Generic:return "SR display (unspecified)";
    case Model::Other:return "other/conflicting display";
    default:return "unknown";
    }
}

Model classify(std::string_view text){
    // Match complete model codes, allowing separate words in EDID, runtime
    // and product names. "MN10" is not MN1. A driver listing multiple models
    // is not positive evidence of the actual output.
    std::vector<std::string> words;
    bool space=true;
    for(unsigned char c:text){
        if(c>='a' && c<='z')c-=32;
        if((c>='A' && c<='Z')||(c>='0' && c<='9')){
            if(space)words.emplace_back();
            words.back()+=char(c);
            space=false;
        }else space=true;
    }
    Model result=Model::Unknown;
    bool generic=false;
    for(size_t i=0;i<words.size();++i){
        std::string key;
        for(size_t j=i;j<words.size() && j<i+6;++j){
            key+=words[j];
            Model part=Model::Unknown;
            if(key=="ELFMN1" || key=="MN1" || key=="SRDISPLAYMN" || key=="SRDISPLAYMN1" ||
               key=="SPATIALREALITYDISPLAYMINI" || key=="SRDMN1")part=Model::MN1;
            else if(key=="ELFSR1" || key=="SR1" || key=="SRDISPLAY1" || key=="SRDISPLAYSR1")part=Model::SR1;
            else if(key=="ELFSR2" || key=="SR2" || key=="SRDISPLAY2" || key=="SRDISPLAYSR2")part=Model::SR2;
            else if(key=="SPATIALREALITYDISPLAY" || key=="SRDISPLAY" || key=="SRD")generic=true;
            else if((key.rfind("ELFSR",0)==0 || key.rfind("ELFMN",0)==0) &&
                    key.size()>5 && key[5]>='0' && key[5]<='9')part=Model::Other;
            if(part!=Model::Unknown){
                if(result!=Model::Unknown && result!=part)return Model::Other;
                result=part;
                break;
            }
        }
    }
    return result==Model::Unknown && generic?Model::Generic:result;
}
}
