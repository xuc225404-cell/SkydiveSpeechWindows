#pragma once
#include "capture.h"
#include "text.h"
#include <deque>

struct Playback {
    struct Spoken {std::wstring key; ULONGLONG time;};
    struct Task {
        std::wstring key,part;
        int failures=0;
        ULONGLONG retryAt=0;
        bool submitted=false;
    };
    std::deque<Spoken> recent;
    std::deque<Task> pending;
    int failed=0,retries=0;

    void remember(std::wstring const& key,ULONGLONG now){
        recent.push_back({key,now});
        if(recent.size()>64)recent.pop_front();
    }
    void offer(std::wstring const& text,std::wstring& visible,ULONGLONG now,bool baseline){
        auto key=keyOf(text);
        if(!readable(key)||key==visible)return;
        while(!recent.empty()&&now-recent.front().time>=90000)recent.pop_front();
        auto same=[&](auto const& item){return item.key==key;};
        bool known=std::any_of(recent.begin(),recent.end(),same)||
                   std::any_of(pending.begin(),pending.end(),same);
        auto part=continuation(text,key,visible);
        visible=key;
        if(known)return;
        if(baseline){remember(key,now);return;}
        if(!readable(part))part=text;
        pending.push_back({std::move(key),std::move(part)});
    }

    // Only one SAPI stream at a time. An unsuccessful attempt stays in the
    // queue even if the window vanishes. Only completed speech enters history.
    template<class Output>
    std::wstring pump(Output& output,ULONGLONG now){
        if(pending.empty()||now<pending.front().retryAt)return {};
        auto& task=pending.front();
        try{
            if(!task.submitted){
                output.say(pronounce(task.part));
                task.submitted=true;
            }
            if(!output.finished())return {};
        }catch(hresult_error const& ex){
            output.reset();
            task.submitted=false;
            ++task.failures;
            if(task.failures>=3){
                printf("语音连续三次失败，已跳过本条。HRESULT=0x%08X\n",unsigned(ex.code()));
                pending.pop_front();
                ++failed;
            }else{
                ++retries;
                task.retryAt=now+750*task.failures;
                printf("语音失败，将自动重试。HRESULT=0x%08X\n",unsigned(ex.code()));
            }
            return {};
        }
        remember(task.key,now);
        auto completed=std::move(task.part);
        pending.pop_front();
        return completed;
    }
};

struct SilentOutput {
    void say(std::wstring const&) {}
    bool finished()const{return true;}
    void reset(){}
};
