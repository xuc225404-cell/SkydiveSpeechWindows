#include "reader.h"
#include "speech.h"
#include <shellapi.h>
#include <conio.h>


namespace {
constexpr UINT TRAY=WM_APP+1;
bool quit=false, toggle=false, paused=false;
NOTIFYICONDATA icon{};

void status(const wchar_t* text){
    wchar_t buffer[256]{};
    swprintf_s(buffer,L"Skydive Speech · %s",text);
    printf("%s\n",to_string(buffer).c_str());
    if(icon.hWnd){
        wcscpy_s(icon.szTip,buffer);
        icon.hIcon=LoadIcon(nullptr,paused?IDI_WARNING:IDI_INFORMATION);
        Shell_NotifyIcon(NIM_MODIFY,&icon);
    }
}
LRESULT CALLBACK windowProc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==TRAY){
        if(l==WM_LBUTTONUP)toggle=true;
        if(l==WM_RBUTTONUP){
            HMENU menu=CreatePopupMenu();
            AppendMenu(menu,MF_STRING,1,paused?L"恢复监听与语音":L"暂停监听与语音");
            AppendMenu(menu,MF_STRING,2,L"退出");
            POINT p{};GetCursorPos(&p);
            SetForegroundWindow(h);
            int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,h,nullptr);
            DestroyMenu(menu);
            if(id==1) toggle=true;
            if(id==2) quit=true;
        }
        return 0;
    }
    if(msg==WM_CLOSE){quit=true;return 0;}
    return DefWindowProc(h,msg,w,l);
}
struct Tray {
    Tray(){
        WNDCLASS wc{};
        wc.lpfnWndProc=windowProc;
        wc.lpszClassName=L"LocalSkydiveReader";
        wc.hInstance=GetModuleHandle(nullptr);
        RegisterClass(&wc);
        icon.cbSize=sizeof(icon);
        icon.hWnd=CreateWindowEx(0,wc.lpszClassName,L"",0,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
        icon.uID=1;icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        icon.uCallbackMessage=TRAY;
        icon.hIcon=LoadIcon(nullptr,IDI_INFORMATION);
        if(!icon.hWnd||!Shell_NotifyIcon(NIM_ADD,&icon))
            puts("托盘不可用，请使用控制台 P 和 Q。");
    }
    ~Tray(){Shell_NotifyIcon(NIM_DELETE,&icon);DestroyWindow(icon.hWnd);}
};
void controls(){
    MSG msg{};
    while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){
        TranslateMessage(&msg);DispatchMessage(&msg);
    }
    if(_kbhit()){
        int ch=_getch();
        if(ch=='p'||ch=='P')toggle=true;
        if(ch=='q'||ch=='Q')quit=true;
    }
}
}
int wmain(int argc,wchar_t** argv) try {
    SetConsoleOutputCP(CP_UTF8);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    init_apartment();
    bool verify=argc==2&&!wcscmp(argv[1],L"--trial");
    bool silent=argc==2&&!wcscmp(argv[1],L"--silent");
    if(argc>1&&!verify&&!silent){puts("SkydiveSpeech.exe [--trial | --silent]");return 2;}
    handle lock(CreateMutex(nullptr,FALSE,L"Local\\SkydiveSpeechLocalWatcher"));
    if(!lock||GetLastError()==ERROR_ALREADY_EXISTS){puts("请先退出已有的监听实例。");return 2;}
    puts("正在加载本机简体中文 OCR…");
    auto engine=chinese();
    std::unique_ptr<Voice> voice;
    if(!silent){
        puts("正在加载 Microsoft Huihui Desktop…");
        voice=std::make_unique<Voice>();
    }

    Watcher watcher;
    auto& playback=watcher.playback;
    SilentOutput muted;
    std::unique_ptr<Tray> tray;
    if(!verify){
        tray=std::make_unique<Tray>();
        puts("单击托盘图标或按 P 暂停 / 恢复，右键菜单或 Q 退出。");
        if(silent) puts("静默诊断，只显示计数，不播放声音。");
    }else{
        puts("请让 Skydive 显示一次“春天来了，花儿开了”。本次会朗读检测到的所有新回复。");
        puts("等待最多 180 秒。整句匹配后再观察 15 秒，检查重复播报。");
    }
    ULONGLONG deadline=GetTickCount64()+180000;
    int previous=-1,count=0,matched=0,errors=0;
    while(!quit){
        if(!verify)controls();
        if(quit)break;
        if(toggle){
            toggle=false;
            if(voice)voice->pause(!paused);
            paused=!paused;
            watcher.reset();
            previous=-1;
            if(paused)status(L"已暂停");
        }
        ULONGLONG now=GetTickCount64();
        bool listening=!verify||now<deadline;
        if(verify&&!listening&&(playback.pending.empty()||now-deadline>30000))break;
        if(!paused&&listening)try{
            watcher.tick(engine,verify||silent);
            int active=int(watcher.streams.size());
            if(active!=previous&&GetTickCount64()>=watcher.retry){
                status(active?L"正在监听回复层":L"等待全屏回复层");
                previous=active;
            }
        }catch(hresult_error const& e){
            watcher.reset();watcher.retry=GetTickCount64()+2500;
            previous=-1;++errors;
            status(L"暂时无法捕获或识别，稍后重试");
            printf("HRESULT=0x%08X\n",unsigned(e.code()));
        }
        if(!paused){
            auto at=GetTickCount64();
            auto text=voice?playback.pump(*voice,at):playback.pump(muted,at);
            if(!text.empty()){
                ++count;
                printf("%s #%d\n",silent?"检测到新文字":"语音处理完成",count);
                if(verify){
                    auto key=keyOf(text);
                    bool match=key==L"春天来了花儿开了";
                    if(match){
                        ++matched;
                        deadline=std::min(deadline,GetTickCount64()+15000);
                    }
                    printf("spokenFirst=%d spokenSecond=%d exact=%d\n",int(key.find(L"春天来了")==0),
                        int(key.size()>=4&&key.substr(key.size()-4)==L"花儿开了"),int(match));
                }
            }
        }
        fflush(stdout);
        if(paused||!listening)Sleep(85);
        else{
            HANDLE done=nullptr;
            if(voice&&voice->voice&&!playback.pending.empty()&&playback.pending.front().submitted)
                done=voice->voice->SpeakCompleteEvent();
            watcher.wait(!verify,done);
        }
    }
    if(verify){
        bool done=playback.pending.empty()&&!playback.failed;
        bool pass=done&&matched==1&&count==1&&!errors;
        printf("events=%d matched=%d errors=%d retries=%d failed=%d voiceDone=%d\n",
            count,matched,errors,playback.retries,playback.failed,int(done&&count>0));
        if(!count&&!errors&&!playback.failed&&playback.pending.empty()){
            puts("未收到新回复，未验证。");return 3;
        }
        puts(pass?"符合单次测试条件，请核对实际听感。":"未满足整句匹配且仅播放一次的条件。");
        return pass?0:1;
    }
    return 0;
}catch(hresult_error const& e){
    printf("启动或语音操作失败 HRESULT=0x%08X，请检查本机 OCR、语音和音频设备。\n",unsigned(e.code()));
    return 1;
}catch(...){puts("发生意外错误，已停止监听。");return 1;}
