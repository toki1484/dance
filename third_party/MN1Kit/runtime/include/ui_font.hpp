#pragma once
#include <windows.h>
#include <initializer_list>

namespace hi {
inline int CALLBACK markFont(const LOGFONTW*,const TEXTMETRICW*,DWORD,LPARAM param) {
    *reinterpret_cast<bool*>(param)=true;
    return 0;
}
inline const wchar_t* uiFont(HDC d) {
    static const wchar_t* choice=[d](){
        for(auto face:{L"Yu Gothic UI",L"Meiryo UI",L"Noto Sans CJK JP",L"Noto Sans JP"}){
            LOGFONTW lf{};
            lf.lfCharSet=DEFAULT_CHARSET;
            lstrcpynW(lf.lfFaceName,face,LF_FACESIZE);
            bool available=false;
            EnumFontFamiliesExW(d,&lf,markFont,reinterpret_cast<LPARAM>(&available),0);
            if(available)return face;
        }
        return L"MS UI Gothic";
    }();
    return choice;
}
}
