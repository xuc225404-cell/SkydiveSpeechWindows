#include "target.h"
#include "ocr.h"
#include <set>
#include <stdexcept>

std::wstring han(std::wstring s){
    std::wstring out;
    for(auto c:s)if(c>=0x4e00&&c<=0x9fff)out+=c;
    return out;
}
Frame snapshot(HWND h){
    Capture c(h);
    Frame f;
    for(int i=0;i<30;++i){
        Sleep(80);
        if(c.read(f))return f;
    }
    throw std::runtime_error("no frame");
}
int main() try{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    init_apartment();
    auto engine=chinese();
    for(auto [h,t]:discover()){
        if(t.w<900||t.h<600)continue;
        Frame first=snapshot(h);
        int l=first.w,r=0,top=first.h,b=0,zero=0;
        for(int y=0;y<first.h;y++)for(int x=0;x<first.w;x++){
            auto p=first.data[y*first.w+x];
            zero+=!p.a;
            if(p.a<100)continue;
            l=std::min(x,l);r=std::max(x,r);top=std::min(y,top);b=std::max(y,b);
        }
        if(zero<int(first.data.size()/2))continue;
        RECT rect{};GetWindowRect(h,&rect);
        if(r<=l){l=100;top=100;r=720;b=240;}
        HWND panel=CreateWindowEx(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,
            rect.left+l-16,rect.top+top-16,std::clamp(r-l+32,660,1100),std::clamp(b-top+32,160,520),nullptr,nullptr,nullptr,nullptr);
        if(!panel) return 2;
        SetWindowPos(panel,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        UpdateWindow(panel);
        for(int i=0;i<2;++i){
            HDC dc=GetDC(panel);
            RECT rc{}; GetClientRect(panel,&rc);
            FillRect(dc,&rc,(HBRUSH)GetStockObject(i?BLACK_BRUSH:WHITE_BRUSH));
            SetTextColor(dc,i?0xffffff:0); SetBkMode(dc,TRANSPARENT);
            HFONT font=CreateFont(-44,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Microsoft YaHei");
            auto old=SelectObject(dc,font);
            DrawText(dc,i?L"背景干扰山川河流":L"背景干扰苹果香蕉",-1,&rc,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            SelectObject(dc,old);DeleteObject(font);ReleaseDC(panel,dc);
            DwmFlush();Sleep(450);
            Target check{};
            if(!trusted(h,check)||!(check==t))return 3;
            auto f=snapshot(h);
            if(f.data.size()!=first.data.size())return 4;
            int changed=0;
            for(size_t k=0;k<f.data.size();++k)
                changed+=memcmp(&f.data[k],&first.data[k],4)!=0;
            printf("test=%d changed=%d zero=%d ",i,changed,zero);
            for(int m:{1,2}){
                auto chars=han(recognize(engine,f,m));
                printf("m%d han=%zu exact=%d interference=%d ",m,chars.size(),int(chars==L"春天来了花儿开了"),int(chars.find(L"背景干扰")!=std::wstring::npos));
            }
            puts("");
        }
        DestroyWindow(panel);
        return 0;
    }
    puts("no suitable overlay");return 5;
}catch(...){puts("capture failed");return 6;}
