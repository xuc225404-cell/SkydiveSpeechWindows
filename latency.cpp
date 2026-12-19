#include "reader.h"
#include "fixture.h"
#include "speech.h"
#include <chrono>

// Only this process's transparent test panel is captured. SAPI writes to RAM.
// Start after the blank frame, so window creation does not count as response time.
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point t=Clock::now()){
    static const auto start=Clock::now();
    return std::chrono::duration<double,std::milli>(t-start).count();
}
struct Panel{
    int w=3840,h=2160;
    HWND window=nullptr;
    HDC dc=nullptr;
    HBITMAP bmp=nullptr;
    HGDIOBJ old=nullptr;
    Pixel* pixels=nullptr;
    Panel(){
        window=CreateWindowEx(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,
            L"STATIC",L"Skydive Speech benchmark",WS_POPUP,0,0,w,h,nullptr,nullptr,nullptr,nullptr);
        if(!window)throw_last_error();
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        dc=CreateCompatibleDC(nullptr);
        bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
        if(!dc||!bmp||!pixels)throw_last_error();
        old=SelectObject(dc,bmp);prepare(nullptr);present();
        if(!SetWindowPos(window,HWND_BOTTOM,0,0,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW))throw_last_error();
    }
    void prepare(const Frame* f){
        std::fill_n(pixels,w*h,Pixel{});
        if(f)for(int y=0;y<f->h;y++)std::copy_n(f->data.data()+y*f->w,f->w,pixels+(y+400)*w+500);
    }
    void present(){
        POINT pos{},src{};SIZE sz{w,h};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if(!UpdateLayeredWindow(window,nullptr,&pos,&sz,dc,&src,0,&blend,ULW_ALPHA))throw_last_error();
    }
    ~Panel(){DestroyWindow(window);SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);}
};

int main()try{
    init_apartment();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto engine=chinese();MemoryVoice speaker;Panel panel;
    double started=ms();
    Capture capture(panel.window);
    FrameSignal frames;
    frames.attach(capture);
    Frame frame;
    auto drainBlank=[&](){
        auto begin=ms();
        for(;;){
            if(capture.read(frame)&&frame.w==panel.w&&frame.h==panel.h&&
               std::all_of(frame.data.begin(),frame.data.end(),[](Pixel p){return p.a==0;}))break;
            if(ms()-begin>2500)throw std::runtime_error("no blank window frame");
            Sleep(5);
        }
        DwmFlush();
    };
    drainBlank();
    printf("openToBlank=%.1f width=%d height=%d\n",ms()-started,frame.w,frame.h);
    std::vector<std::wstring> samples={L"春天来了，花儿开了",L"文件已经保存成功",L"气温是-12.75度",L"今天下午三点开会"};
    printf("sample,phase,detect,copy,regions,wait,ocr,submit,pcm,totalSubmit,totalPcm,correct\n");
    int correct=0;
    std::vector<double> submissions,audio;
    for(int i=0;i<20;i++){
        MSG msg{};
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg);DispatchMessage(&msg);
        }
        std::wstring const& phrase=samples[i%4];
        auto message=draw(phrase,36,i%2,1);
        panel.prepare(&message);
        int phase=(i*47)%170;
        const auto oldSize=speaker.size();
        Tracker tracker(false);Playback playback;
        ResetEvent(frames.ready->get());
        ULONGLONG lastFrame=0;
        double t0=ms();panel.present();
        double detect=0,copy=0,regions=0,wait=0,ocr=0;
        // Vary the phase of the 170 ms idle fallback just as for fixed polling.
        frames.wait(DWORD(std::max(0.,170-phase-(ms()-t0))),lastFrame);
        while(playback.pending.empty()){
            auto now=GetTickCount64();
            double poll=ms();
            if(capture.read(frame)){
                lastFrame=now;
                auto read=ms();
                tracker.update(frame,now);
                if(!detect&&!tracker.tracks.empty()){
                    detect=poll-t0;copy=read-poll;regions=ms()-read;
                }
            }
            double before=ms();
            tracker.process(frame,engine,playback,now,false,[]{return true;});
            ocr+=ms()-before;
            if(!playback.pending.empty()){
                wait=ms()-t0-detect-copy-regions-ocr;
                break;
            }
            if(ms()-t0>4000)throw std::runtime_error("no speech queued");
            frames.wait(tracker.waitMs(GetTickCount64(),170),lastFrame);
        }
        bool exact=playback.pending.size()==1&&keyOf(playback.pending.front().part)==keyOf(phrase);
        correct+=exact;
        double t1=ms();
        playback.pump(speaker.voice,GetTickCount64());
        double submitted=ms();
        if(!speaker.voice.voice||playback.retries)throw std::runtime_error("speech submission failed");
        while(speaker.size()<=oldSize&&ms()-submitted<2000)Sleep(1);
        double pcm=ms();
        if(speaker.size()<=oldSize||speaker.voice.voice->WaitUntilDone(5000)!=S_OK)throw std::runtime_error("no audio");
        submissions.push_back(submitted-t0);
        audio.push_back(pcm-t0);
        printf("%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d\n",i,phase,detect,copy,regions,wait,ocr,submitted-t1,pcm-submitted,submitted-t0,pcm-t0,int(exact));
        fflush(stdout);
        panel.prepare(nullptr);panel.present();drainBlank();
    }
    std::sort(submissions.begin(),submissions.end());
    std::sort(audio.begin(),audio.end());
    printf("correct=%d/20 medianSubmitMs=%.1f p95SubmitMs=%.1f medianPcmMs=%.1f p95PcmMs=%.1f\n",
        correct,(submissions[9]+submissions[10])/2,submissions[18],(audio[9]+audio[10])/2,audio[18]);
    return correct==20?0:2;
}catch(hresult_error const& e){printf("HRESULT %08x\n",unsigned(e.code()));return 1;}
catch(std::exception const& e){printf("FAIL %s\n",e.what());return 1;}
