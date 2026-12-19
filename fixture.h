#pragma once
#include "capture.h"
#include "speech.h"
#include <stdexcept>

// Route SAPI to an in-memory PCM stream for silent tests.
struct MemoryVoice {
    Voice voice;
    com_ptr<IStream> bytes;
    com_ptr<ISpStream> stream;
    MemoryVoice(){
        check_hresult(CreateStreamOnHGlobal(nullptr,TRUE,bytes.put()));
        check_hresult(CoCreateInstance(CLSID_SpStream,nullptr,CLSCTX_INPROC_SERVER,__uuidof(ISpStream),stream.put_void()));
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,1,22050,44100,2,16,0};
        check_hresult(stream->SetBaseStream(bytes.get(),SPDFID_WaveFormatEx,&fmt));
        check_hresult(voice.voice->SetOutput(stream.get(),FALSE));
    }
    uint64_t size()const{
        STATSTG stats{};
        check_hresult(bytes->Stat(&stats,STATFLAG_NONAME));
        return stats.cbSize.QuadPart;
    }
};

inline Frame draw(std::wstring const& s,int size,bool dark,int bubble=0,const wchar_t* face=L"Microsoft YaHei"){
    Frame f{1280,360,{}};
    f.data.resize(f.w*f.h);
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),f.w,-f.h,1,32,BI_RGB};
    HDC dc=CreateCompatibleDC(nullptr);
    void* ptr=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&ptr,nullptr,0);
    if(!bitmap||!dc)throw std::runtime_error("GDI");
    auto old=SelectObject(dc,bitmap);
    HFONT font=CreateFont(-size,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,0,0,face);
    if(!font)throw std::runtime_error("font");
    auto previous=SelectObject(dc,font);
    RECT rc{350,110,930,250};
    if(bubble){
        SIZE ext{};
        GetTextExtentPoint32(dc,s.c_str(),(int)s.size(),&ext);
        rc.left=640-ext.cx/2-17;rc.right=rc.left+ext.cx+34;
        rc.top=180-ext.cy/2-8;rc.bottom=rc.top+ext.cy+16;
    }
    FillRect(dc,&rc,(HBRUSH)GetStockObject(dark?BLACK_BRUSH:WHITE_BRUSH));
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,dark?0xffffff:0);
    DrawText(dc,s.c_str(),-1,&rc,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    GdiFlush();
    for(int y=rc.top;y<rc.bottom;++y)for(int x=rc.left;x<rc.right;++x){
        auto k=y*f.w+x;
        f.data.at(k)=static_cast<Pixel*>(ptr)[k];f.data.at(k).a=255;
    }
    SelectObject(dc,previous);SelectObject(dc,old);DeleteObject(font);DeleteObject(bitmap);DeleteDC(dc);
    return f;
}


