#include "reader.h"
#include "speech.h"
#include "fixture.h"

namespace {
int checked=0,failures=0;
const std::wstring sentence=L"春天来了，花儿开了";
void expect(bool ok,const char* label){
    ++checked;failures+=!ok;
    printf("%s %s\n",ok?"PASS":"FAIL",label);
}

void audioTest(){
    MemoryVoice sink;
    auto& voice=sink.voice;
    Playback queue;
    std::wstring visible;
    queue.offer(sentence,visible,0,false);
    voice.pause(true);
    expect(queue.pump(voice,0).empty()&&queue.recent.empty(),"no premature SAPI completion");
    expect(voice.voice->WaitUntilDone(300)==S_FALSE,"SAPI paused");
    auto done=voice.voice->SpeakCompleteEvent();
    voice.pause(false);
    expect(done&&WaitForSingleObject(done,5000)==WAIT_OBJECT_0,"SAPI wakes the queue on completion");
    expect(voice.voice->WaitUntilDone(10000)==S_OK,"SAPI resumed");
    expect(queue.pump(voice,1000)==sentence&&queue.pending.empty()&&queue.recent.size()==1,
           "commit on SAPI completion");
    printf("PCM bytes=%llu\n",sink.size());
    expect(sink.size()>22050,"Huihui synthesized audio in memory");
}

void textTests(){
    Playback playback;
    std::wstring visible;
    SilentOutput out;
    auto test=[&](std::wstring const& text,ULONGLONG at,bool baseline=false){
        playback.offer(clean(text),visible,at,baseline);
        return playback.pump(out,at);
    };
    expect(test(L"已有回复",0,true).empty(),"startup baseline");
    expect(test(L"已有回复。",100).empty(),"stable baseline");
    expect(test(L"春 天 来 了",1000)==L"春天来了","new Chinese");
    expect(test(L"春天，来了。",1100).empty(),"punctuation dedup");
    expect(test(sentence,2000)==L"花儿开了","stream suffix");
    visible.clear();
    expect(test(sentence,3000).empty(),"redisplay dedup");
    expect(test(sentence,95000).empty(),"unchanged beyond timeout");
    visible.clear();
    expect(!test(sentence,96000).empty(),"new after timeout");
    expect(test(L"。",97000).empty(),"noise rejected");
    expect(test(L"好",98000)==L"好","short Chinese reply");
    expect(clean(L"你 好 Windows 11")==L"你好Windows 11","mixed spacing");
    ULONGLONG clock=99000;
    auto pair=[&](const wchar_t* a,const wchar_t* b,bool blank){
        visible.clear();
        auto first=test(a,++clock);
        if(blank)visible.clear();
        auto second=test(b,++clock);
        return first==a&&second==b;
    };
    expect(pair(L"温度是5度",L"温度是-5度",true),"minus sign");
    expect(pair(L"结果是3.5",L"结果是35",true),"decimal point");
    expect(pair(L"条件是x<10",L"条件是x>10",true),"comparisons");
    expect(pair(L"回答是1",L"回答是10",false),"stream number");
    expect(pair(L"温度等于3",L"温度等于3.5度",false),"stream decimal with unit");
    expect(pair(L"请打开Word",L"请打开WordPad",false),"stream English token");
    expect(pair(L"进度是10",L"进度是10%",false),"stream percentage");
    expect(pronounce(L"温度降至-3.5度")==L"温度降至负3点5度","signed decimal speech");
    expect(pronounce(L"x<=10")==L"x小于等于10","comparison speech");
    expect(keyOf(L"长度1.23")!=keyOf(L"长度123"),"precision preserved");
    expect(keyOf(L"结果1+2")!=keyOf(L"结果1-2"),"operator preserved");
    expect(consensus({L"可以用AI读取图片",L"可以用AI读取图片",L"可以用读取图片"})==L"可以用AI读取图片",
           "preserve short acronym");
    expect(consensus({L"海风吹过，树几IJ落了",L"海风吹过，树叶落了",L"海风吹过，树叶落了"})==
           L"海风吹过，树叶落了","independent mixed glyph");
}

struct FakeVoice {
    int submissions=0;
    bool permanent=false;
    void say(std::wstring const&){
        ++submissions;
        if(permanent||submissions==1)throw hresult_error(E_FAIL);
    }
    bool finished(){
        if(submissions==2)throw hresult_error(E_FAIL);
        return true;
    }
    void reset(){}
};
void failureTests(){
    Playback q;
    FakeVoice fake;
    std::wstring visible;
    q.offer(sentence,visible,0,false);
    expect(q.pump(fake,0).empty()&&q.recent.empty()&&q.pending.size()==1,"submit failure retained");
    visible.clear();
    q.offer(sentence,visible,50,false);
    expect(q.pump(fake,100).empty()&&fake.submissions==1&&q.pending.size()==1,"backoff and pending dedup");
    expect(q.pump(fake,800).empty()&&q.recent.empty()&&q.pending.size()==1,"async failure retained");
    expect(q.pump(fake,2300)==sentence&&q.recent.size()==1&&q.retries==2,"retry success without another frame");
    visible.clear();q.offer(sentence,visible,2400,false);
    expect(q.pending.empty(),"no repeated delivery after success");
    fake.permanent=true;
    q.offer(L"失败测试",visible,2500,false);
    q.pump(fake,2500);q.pump(fake,3500);q.pump(fake,5500);
    expect(q.failed==1&&q.pending.empty()&&q.recent.size()==1,"bounded retries and no failed entry in history");
    visible.clear();fake.permanent=false;
    q.offer(L"失败测试",visible,5600,false);
    expect(q.pump(fake,5600)==L"失败测试","fresh delivery after exhausted retries");
}

void settleTests(){
    expect(Track::settle(L"文件已经保存成功。",true)==100,"clear sentence boundary");
    expect(Track::settle(sentence,false)==800,"no fast path without corroboration");
    expect(Track::settle(L"春天来了，",true)==800&&Track::settle(L"好了。",true)==800,
           "open clause and short prefix wait");
    expect(Track::settle(L"现在气温是-12",true)==800&&Track::settle(L"现在是三点",true)==800&&
           Track::settle(L"请打开Word",true)==800,"unfinished numbers and words wait");
}

void timingTests(OcrEngine const& engine){
    auto message=draw(sentence,36,false,1);
    auto first=draw(L"春天来了",36,false,1);
    Frame blank{message.w,message.h,std::vector<Pixel>(message.data.size())};
    Tracker tracker(false);
    Playback q;
    auto tick=[&](ULONGLONG time,Frame const& f,bool fresh=false){
        if(fresh)tracker.update(f,time);
        tracker.process(f,engine,q,time,false,[]{return true;});
    };
    tick(0,message,true);
    expect(tracker.waitMs(0,170)==50,"wake for OCR without another frame");
    tick(50,message);
    expect(q.pending.empty()&&tracker.waitMs(50,170)==100,"early scan inside settling time");
    tick(149,message);
    expect(q.pending.empty(),"do not submit before the deadline");
    tick(150,message);
    expect(q.pending.size()==1&&keyOf(q.pending.front().part)==keyOf(sentence),
           "confirmed Chinese on a static frame at 150 ms");
    tick(250,message,true);tick(350,blank,true);tick(400,message,true);tick(550,message);
    expect(q.pending.size()==1,"no duplicate while queued across blank");
    SilentOutput muted;
    q.pump(muted,600);
    tick(750,blank,true);tick(800,message,true);tick(1700,message);
    expect(q.pending.empty()&&q.recent.size()==1,"no duplicate after completion and redisplay");

    tracker=Tracker(false);q=Playback{};
    tick(0,message,true);tick(50,message);tick(85,blank,true);tick(1000,blank);
    expect(q.pending.empty(),"disappearing frame cancels cached OCR");
    tick(1100,message,true);tick(1150,message);tick(1200,first,true);tick(1250,first);tick(1260,first);
    expect(q.pending.empty(),"changed ink cancels prior submission deadline");
    tick(1380,message,true);tick(1430,message);tick(1530,message);
    expect(q.pending.empty(),"hold growing text through a short gap");
    tick(1680,message);
    expect(q.pending.size()==1&&keyOf(q.pending.front().part)==keyOf(sentence),
           "rapid continuation delivered once as complete text");

    tracker=Tracker(false);q=Playback{};
    tick(0,first,true);tick(50,first);tick(850,first);
    tick(900,message,true);tick(950,message);tick(1050,message);tick(1800,message);
    expect(q.pending.size()==2&&keyOf(q.pending.front().part)==L"春天来了"&&
           keyOf(q.pending.back().part)==L"花儿开了","late continuation queues only the suffix");

    tracker=Tracker(true);q=Playback{};
    tick(0,message,true);tick(50,message);tick(150,message);tick(1200,message,true);
    expect(q.pending.empty()&&q.recent.size()==1,"fast startup baseline stays silent");
}

void frameTests(OcrEngine const& engine){
    auto message=draw(sentence,42,true);
    Frame blank{message.w,message.h,std::vector<Pixel>(message.data.size())};
    auto trace=blank;trace.data[41]={0,0,0,1};
    auto opaque=message;
    for(auto& p:opaque.data)p.a=255;
    expect(!Marks(blank).eligible(),"empty rejected");
    expect(!Marks(opaque).eligible(),"opaque rejected");
    for(bool inverse:{false,true}){
        auto f=draw(sentence,42,inverse);
        auto result=readText(engine,f,inverse?2:1);
        expect(keyOf(result)==keyOf(sentence),inverse?"white text OCR":"black text OCR");
    }
    for(int mode=0;mode<=7;++mode){
        Tracker tracker(true);Playback q;
        auto step=[&](ULONGLONG time,Frame const& f,bool fresh=true){
            if(fresh)tracker.update(f,time);
            tracker.process(f,engine,q,time,false,[]{return true;});
        };
        if(mode==0){
            step(0,message);step(950,message,false);
            expect(q.pending.empty()&&q.recent.size()==1,"existing text skipped on resume");
        }else if(mode<=2){
            step(0,mode==1?blank:trace);
            step(1000,message);step(1900,message,false);
            expect(q.pending.size()==1&&keyOf(q.pending.front().part)==keyOf(sentence),
                   mode==1?"new after blank":"first reply after alpha residue");
        }else if(mode==3){
            step(0,blank);step(300,opaque);step(1800,opaque,false);
            expect(q.pending.empty(),"opaque never reaches playback");
        }else if(mode==4){
            step(0,blank);step(300,message);step(750,blank);step(1900,blank,false);
            expect(q.pending.empty(),"transient reply skipped");
        }else{
            step(0,blank);
            for(int n=1;n<=18;++n){
                auto moving=message;
                if(mode==5)moving.data[1+n]={200,200,200,255};
                if(mode==6)for(int j=20;j<32;++j)for(int i=n*5;i<n*5+12;++i)
                    moving.data[j*moving.w+i]={160,160,160,255};
                if(mode==7)moving.data[118*moving.w+375+n]={200,200,200,255};
                step(200*n,moving);
            }
            step(4000,blank);
            expect(q.pending.size()==1&&keyOf(q.pending.front().part)==keyOf(sentence),
                mode==5?"single moving pixel":mode==6?"separate animated area":"motion inside reply");
        }
    }
    Tracker tracker(false);Playback q;
    tracker.update(message,0);
    bool rejected=false;
    try{tracker.process(message,engine,q,900,false,[]{return false;});}
    catch(hresult_error const& e){rejected=e.code()==E_CHANGED_STATE;}
    expect(rejected&&q.pending.empty(),"lost window identity before delivery");
}
}
int wmain(int argc,wchar_t** argv)try{
    init_apartment();SetConsoleOutputCP(CP_UTF8);
    if(argc==2&&!wcscmp(argv[1],L"--speaker")){
        Voice voice;voice.say(sentence);
        return voice.voice->WaitUntilDone(10000)==S_OK&&voice.finished()?0:1;
    }
    const bool core=argc==2&&!wcscmp(argv[1],L"--core");
    if(argc!=1&&!core){
        fprintf(stderr,"Usage: tests.exe [--core|--speaker]\n");
        return 2;
    }
    textTests();failureTests();settleTests();
    if(!core){
        auto engine=chinese();
        frameTests(engine);timingTests(engine);audioTest();
    }
    printf("passed=%d failed=%d\n",checked-failures,failures);
    return failures?1:0;
}catch(hresult_error const& e){printf("HRESULT=%08x\n",unsigned(e.code()));return 1;}
catch(...){return 1;}


