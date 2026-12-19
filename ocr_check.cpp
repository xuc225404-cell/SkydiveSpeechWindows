#include "reader.h"
#include "fixture.h"

static std::wstring fromOverlay(OcrEngine const& engine,Frame const& frame){
    // Exercise the production timer path, including early OCR and cached
    // delivery. A still panel need not produce any further capture events.
    Tracker tracker(false);
    Playback queue;
    tracker.update(frame,0);
    if(tracker.tracks.size()!=1)return {};
    ULONGLONG time=0;
    for(int step=0;step<3&&tracker.tracks[0].dirty;++step){
        time+=tracker.waitMs(time,1000);
        tracker.process(frame,engine,queue,time,false,[]{return true;});
    }
    if(queue.pending.size()!=1)return {};
    return queue.pending.front().part;
}
static void moreSentences(OcrEngine const& engine){
    int total=0,correct=0,strict=0;
    for(auto s:{L"幼儿园放学了",L"室外温度是6.8度",L"请在下午五点到站",
                L"请查看第12页",L"文件传输完成",L"这是一份中文报告"}){
        int hits=0;
        for(int size:{19,25,33,41})for(int dark:{0,1})for(auto font:{L"Microsoft YaHei",L"SimSun"}){
            auto f=draw(s,size,dark!=0,1,font);
            auto result=fromOverlay(engine,f);
            strict+=result==s;
            if(keyOf(result)==keyOf(s))++hits;
            else printf("extraMiss|%s|%d|%d|%s|%s\n",to_string(s).c_str(),size,dark,to_string(font).c_str(),to_string(result).c_str());
            ++total;
        }
        correct+=hits;
        printf("extra|%s|%d/16\n",to_string(s).c_str(),hits);
    }
    printf("extraTotal=%d/%d exactWithPunctuation=%d/%d\n",correct,total,strict,total);
}
int main()try{
    init_apartment();
    SetConsoleOutputCP(CP_UTF8);
    auto engine=chinese();
    int reference=0,all=0,strict=0;
    for(auto s:{L"春天来了，花儿开了",L"春天来了，鲜花开了",L"小鸟飞过，鱼儿游走",L"今天下午三点开会",
                L"文件已经保存成功",L"请打开PDF文件",L"温度降至-3.5度",
                L"儿童节快到了",L"请稍等一会儿",L"气温是-12.75度",L"正在使用AI生成图片"}){
        std::wstring phrase=s;
        bool primary=phrase==L"春天来了，花儿开了";
        for(int layout=primary?0:1;layout<2;layout++){
            int n=0,full=0,normalized=0;
            auto start=GetTickCount64();
            for(int size=18;size<=48;size+=2)for(int dark:{0,1}){
                auto f=draw(phrase,size,dark!=0,layout);
                auto answer=fromOverlay(engine,f);
                bool ok=keyOf(answer)==keyOf(phrase);
                ++n;full+=phrase==answer;normalized+=ok;
                if(!ok)printf("miss|%s|%d|%d|%d|%s\n",to_string(phrase).c_str(),layout,size,dark,to_string(answer).c_str());
            }
            printf("grid|%s|layout=%d|N=%d|full=%d|key=%d|meanMs=%llu\n",
                to_string(phrase).c_str(),layout,n,full,normalized,(GetTickCount64()-start)/n);
            if(primary)reference+=normalized;
            strict+=full;all+=normalized;fflush(stdout);
        }
    }
    printf("primary=%d/64 total=%d/384 exactWithPunctuation=%d/384\n",reference,all,strict);
    moreSentences(engine);
    return reference>=55&&all>=340?0:1;
}catch(hresult_error const&e){printf("HRESULT=%08x\n",unsigned(e.code()));return 2;}
catch(...){return 3;}
