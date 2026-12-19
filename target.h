#pragma once
#include "capture.h"
#include <map>

struct Target {
    DWORD pid;
    int w,h;
    bool operator==(Target const& other) const {
        return pid==other.pid&&w==other.w&&h==other.h;
    }
};

inline bool trusted(HWND hwnd, Target& out) {
    wchar_t cls[128]{};
    if(!IsWindowVisible(hwnd)||IsIconic(hwnd)||!GetClassName(hwnd,cls,128)
       ||wcscmp(cls,L"OpenAI.Skydive.Overlay")) return false;
    DWORD pid=0,affinity=0,cloak=0;
    GetWindowThreadProcessId(hwnd,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process) return false;
    wchar_t path[2048]{};
    DWORD n=2048;
    bool ok=QueryFullProcessImageName(process,0,path,&n)!=0;
    CloseHandle(process);
    if(!ok) return false;
    std::wstring file(path);
    const std::wstring tail=L"_x64__2p2nqsd0c76g0\\app\\resources\\skydive\\Skydive.exe";
    if(file.find(L"\\Program Files\\WindowsApps\\OpenAI.Codex_")!=2||file.size()<=tail.size()
       ||file.compare(file.size()-tail.size(),tail.size(),tail)!=0) return false;
    RECT rect{};
    if(!GetWindowRect(hwnd,&rect)||!GetWindowDisplayAffinity(hwnd,&affinity)||affinity
       ||FAILED(DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloak,sizeof cloak))||cloak
       ||!MonitorFromWindow(hwnd,MONITOR_DEFAULTTONULL)) return false;
    out={pid,rect.right-rect.left,rect.bottom-rect.top};
    return out.w>0&&out.h>0;
}
using Targets=std::map<HWND,Target>;
inline Targets discover(){
    Targets results;
    EnumWindows([](HWND h, LPARAM p)->BOOL{
        Target t{};
        if(trusted(h,t)) reinterpret_cast<Targets*>(p)->emplace(h,t);
        return TRUE;
    },reinterpret_cast<LPARAM>(&results));
    return results;
}

