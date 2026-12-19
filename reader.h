#pragma once
#include "ocr.h"
#include "target.h"
#include "playback.h"
#include <climits>
#include <map>
#include <memory>

// Find separated groups of ink on the trusted surface. A cursor or animation
// outside a text group must not keep resetting that group's stability timer.
struct Region {
    int l=INT_MAX,t=INT_MAX,r=-1,b=-1;
    int light=0,dark=0;
    uint64_t signature=14695981039346656037ULL;
    int count()const{return light+dark;}
    int overlap(Region const& other)const{
        int w=std::min(r,other.r)-std::max(l,other.l)+1;
        int h=std::min(b,other.b)-std::max(t,other.t)+1;
        return w>0&&h>0?w*h:0;
    }
    int mode()const{
        // Most replies have a contrasting backdrop. Also handle plain glyphs.
        if(std::min(light,dark)*100<count())return light>dark?2:1;
        return light>dark?1:2;
    }
    Frame crop(Frame const& f)const{
        Frame out{r-l+1,b-t+1,{}};
        out.data.resize(size_t(out.w)*out.h);
        for(int y=t;y<=b;++y)
            std::copy_n(f.data.data()+y*f.w+l,out.w,out.data.data()+(y-t)*out.w);
        return out;
    }
};

struct Marks {
    bool isolated=false;
    std::vector<Region> regions;
    explicit Marks(Frame const& f){
        if(f.w<=0||f.h<=0||f.data.size()!=size_t(f.w)*f.h)return;
        constexpr int side=16;
        int cols=(f.w+side-1)/side,rows=(f.h+side-1)/side;
        std::vector<Region> tiles(size_t(cols)*rows);
        size_t transparent=0;
        for(int y=0;y<f.h;y++)for(int x=0;x<f.w;x++){
            auto p=f.data[y*f.w+x];
            if(!p.a)++transparent;
            if(p.a<120)continue;
            auto& tile=tiles[(y/side)*cols+x/side];
            tile.l=std::min(tile.l,x);tile.r=std::max(tile.r,x);
            tile.t=std::min(tile.t,y);tile.b=std::max(tile.b,y);
            bool light=luminance(p)>p.a/2;
            if(light)++tile.light;else ++tile.dark;
            // Re-evaluate a cached reading if the same strokes are fading in.
            const auto tone=unsigned(luminance(p))|(unsigned(p.a)<<8);
            tile.signature=(tile.signature^((uint64_t(y*f.w+x)<<16)|tone))*1099511628211ULL;
        }
        isolated=transparent*2>=f.data.size();
        if(!isolated)return;
        std::vector<int> queue;
        std::vector<bool> seen(tiles.size());
        auto visit=[&](int i){
            if(!seen[i]&&tiles[i].count()>=5){seen[i]=true;queue.push_back(i);}
        };
        for(int i=0;i<cols*rows;++i){
            queue.clear();visit(i);
            if(queue.empty())continue;
            Region region;
            for(size_t n=0;n<queue.size();++n){
                int k=queue[n],cx=k%cols,cy=k/cols;
                auto const& a=tiles[k];
                region.l=std::min(region.l,a.l);region.r=std::max(region.r,a.r);
                region.t=std::min(region.t,a.t);region.b=std::max(region.b,a.b);
                region.light+=a.light;region.dark+=a.dark;
                region.signature=(region.signature^a.signature)*1099511628211ULL;
                for(int y=std::max(0,cy-1);y<=std::min(rows-1,cy+1);++y)
                    for(int x=std::max(0,cx-2);x<=std::min(cols-1,cx+2);++x)
                        visit(y*cols+x);
            }
            if(region.count()>=90&&region.r-region.l>=7&&region.b-region.t>=6)
                regions.push_back(region);
        }
    }
    bool eligible()const{return isolated&&!regions.empty();}
};

struct Track {
    Region box;
    bool baseline=false,dirty=true,sampled=false,growing=false;
    ULONGLONG changed=0,started=0,probeAt=0,readyAt=0,nextScan=0;
    std::wstring visible,candidate;

    // Run full OCR inside the settling interval, never on every animation frame.
    ULONGLONG due()const{
        if(!dirty)return ULLONG_MAX;
        return sampled?readyAt:std::max(nextScan,std::min(changed+50,probeAt));
    }
    static DWORD settle(std::wstring_view text,bool corroborated){
        if(!corroborated||text.empty())return 800;
        auto key=keyOf(text);
        if(key.size()<4)return 800;
        if(inSet(text.back(),L"。！？!?"))return 100;
        // Keep the original guard for partial numbers, words, short fragments
        // and open clauses. A later update might complete the same token.
        if(!han(text.back())||
           inSet(text.back(),L"零〇一二三四五六七八九十百千万亿两点第负"))return 800;
        return key.size()<6?300:150;
    }
    void observe(std::wstring text,bool corroborated,ULONGLONG now){
        auto delay=settle(text,corroborated);
        auto old=keyOf(candidate),key=keyOf(text);
        bool same=readable(key)&&old==key;
        if(!old.empty()&&key.size()>old.size()&&key.find(old)==0)growing=true;
        if(growing&&delay==150)delay=300;
        bool confirmed=same&&now>=probeAt&&now-started>=(delay<800?delay:1650);
        readyAt=confirmed?now:changed+delay;
        if(!same||now>=probeAt)probeAt=now+(delay<800?std::max<DWORD>(170,delay):550);
        nextScan=now+110;
        candidate=std::move(text);
        sampled=true;
    }
};

// Capture and time are separate so the same state transitions can be replayed
// in tests without opening a window or sleeping.
struct Tracker {
    bool baseline;
    std::vector<Track> tracks;
    explicit Tracker(bool initial):baseline(initial){}

    DWORD waitMs(ULONGLONG now,DWORD limit)const{
        for(auto const& track:tracks){
            auto due=track.due();
            if(due<=now)return 0;
            if(due-now<limit)limit=DWORD(due-now);
        }
        return limit;
    }

    void update(Frame const& frame,ULONGLONG now){
        Marks marks(frame);
        if(!marks.isolated){tracks.clear();return;}
        std::vector<Track> next;
        for(auto const& box:marks.regions){
            auto best=tracks.end();
            int area=0;
            for(auto it=tracks.begin();it!=tracks.end();++it){
                int a=it->box.overlap(box);
                if(a>area){area=a;best=it;}
            }
            Track track;
            if(best==tracks.end()){
                track.baseline=baseline;
                track.changed=track.started=now;
                track.probeAt=now+180;
            }else{
                track=std::move(*best);tracks.erase(best);
                if(track.box.signature!=box.signature){
                    if(!track.dirty){
                        track.started=now;
                        track.growing=false;
                        track.probeAt=now+180;
                    }
                    track.dirty=true;
                    track.sampled=false;
                    track.changed=now;
                }
            }
            track.box=box;
            next.push_back(std::move(track));
        }
        tracks=std::move(next);
        // Even a few low-alpha residual pixels represent an empty surface.
        // Only regions present in the initial isolated frame are old content.
        baseline=false;
    }

    template<class Confirm>
    void process(Frame const& frame,OcrEngine const& engine,Playback& playback,
                 ULONGLONG now,bool diagnostic,Confirm confirm){
        for(auto& track:tracks){
            if(now<track.due())continue;
            if(!track.sampled){
                bool corroborated=false;
                auto text=readText(engine,track.box.crop(frame),track.box.mode(),diagnostic,&corroborated);
                track.observe(std::move(text),corroborated,now);
            }
            if(now<track.readyAt)continue;
            if(!confirm())throw hresult_error(E_CHANGED_STATE);
            size_t count=playback.pending.size();
            playback.offer(track.candidate,track.visible,now,track.baseline);
            if(diagnostic)printf("ocr=%zu baseline=%d new=%d regionAgeMs=%llu\n",
                keyOf(track.candidate).size(),int(track.baseline),int(playback.pending.size()>count),
                now-track.started);
            track.candidate.clear();
            track.baseline=false;
            track.dirty=false;
        }
    }
};

// The free-threaded callback signals only. Capture, OCR and playback remain
// serial on the watcher thread. A late callback retains only the event handle.
struct FrameSignal {
    std::shared_ptr<handle> ready=std::make_shared<handle>(CreateEventW(nullptr,FALSE,FALSE,nullptr));
    FrameSignal(){if(!*ready)throw_last_error();}
    void attach(Capture& capture)const{
        capture.pool.FrameArrived([event=ready](auto const&,auto const&) noexcept{
            SetEvent(event->get());
        });
    }
    void wait(DWORD timeout,ULONGLONG lastFrame,bool messages=false,HANDLE speech=nullptr)const{
        if(!timeout)return;
        HANDLE handles[2]{};
        DWORD count=0;
        auto now=GetTickCount64();
        // Coalesce animation bursts. After idle the first frame wakes immediately.
        if(lastFrame&&now<lastFrame+45)
            timeout=std::min(timeout,DWORD(lastFrame+45-now));
        else handles[count++]=ready->get();
        if(speech&&speech!=INVALID_HANDLE_VALUE)handles[count++]=speech;
        if(messages)MsgWaitForMultipleObjectsEx(count,handles,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        else if(count)WaitForMultipleObjects(count,handles,FALSE,timeout);
        else Sleep(timeout);
    }
};

struct Stream {
    Target target;
    Capture capture;
    Frame frame;
    Tracker tracker;
    bool received=false;
    ULONGLONG opened=GetTickCount64(),lastFrame=0;
    Stream(HWND hwnd,Target t,bool initial):target(t),capture(hwnd),tracker(initial){}
    void tick(HWND h,OcrEngine const& engine,Playback& playback,bool diagnostic){
        ULONGLONG now=GetTickCount64();
        if(capture.read(frame)){
            if(frame.w!=target.w||frame.h!=target.h)throw hresult_error(E_CHANGED_STATE);
            lastFrame=now;
            received=true;
            size_t before=tracker.tracks.size();
            tracker.update(frame,now);
            if(diagnostic&&tracker.tracks.size()!=before)
                printf("frame=%dx%d regions=%zu\n",frame.w,frame.h,tracker.tracks.size());
        }
        if(!received&&now-opened>4500)throw hresult_error(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        tracker.process(frame,engine,playback,now,diagnostic,[&]{
            Target current{};
            return trusted(h,current)&&current==target;
        });
    }
};

inline Targets largeOverlays(){
    Targets out;
    for(auto [h,t]:discover()){
        MONITORINFO info{sizeof(MONITORINFO)};
        if(!GetMonitorInfo(MonitorFromWindow(h,MONITOR_DEFAULTTONULL),&info))continue;
        RECT r=info.rcMonitor;
        if(t.w*10>=(r.right-r.left)*9&&t.h*10>=(r.bottom-r.top)*9)
            out.emplace(h,t);
    }
    return out;
}
struct Watcher {
    FrameSignal wake;
    std::map<HWND,std::unique_ptr<Stream>> streams;
    Playback playback;
    bool initial=true;
    ULONGLONG retry=0;
    void reset(){
        streams.clear();initial=true;retry=0;
    }
    void wait(bool messages,HANDLE speech)const{
        auto now=GetTickCount64();
        DWORD timeout=streams.empty()?85:170;
        ULONGLONG lastFrame=0;
        for(auto const& entry:streams){
            auto& stream=*entry.second;
            lastFrame=std::max(lastFrame,stream.lastFrame);
            timeout=stream.tracker.waitMs(now,timeout);
        }
        if(!playback.pending.empty()&&!playback.pending.front().submitted){
            auto due=playback.pending.front().retryAt;
            if(due<=now)return;
            if(due-now<timeout)timeout=DWORD(due-now);
        }
        wake.wait(timeout,lastFrame,messages,speech);
    }
    void tick(OcrEngine const& engine,bool diagnostic){
        if(GetTickCount64()<retry)return;
        auto targets=largeOverlays();
        for(auto it=streams.begin();it!=streams.end();){
            auto found=targets.find(it->first);
            if(found==targets.end()||!(it->second->target==found->second))
                it=streams.erase(it);
            else ++it;
        }
        for(auto [h,t]:targets){
            auto it=streams.find(h);
            if(it==streams.end()){
                it=streams.emplace(h,std::make_unique<Stream>(h,t,initial)).first;
                wake.attach(it->second->capture);
            }
            it->second->tick(h,engine,playback,diagnostic);
        }
        initial=false;
    }
};
