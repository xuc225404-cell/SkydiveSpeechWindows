#pragma once
#include "capture.h"
#include "text.h"
#include <cmath>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Media.Ocr.h>
using namespace winrt::Windows::Media::Ocr;
using namespace winrt::Windows::Graphics::Imaging;

inline OcrEngine chinese(){
    auto engine=OcrEngine::TryCreateFromLanguage(winrt::Windows::Globalization::Language(L"zh-Hans-CN"));
    if(!engine) throw hresult_error(E_NOTIMPL);
    return engine;
}

inline int luminance(Pixel p){return (p.r*3+p.g*6+p.b)/10;}

// A cropped opacity mask, composited with either black or white. Source is
// premultiplied BGRA. Transparent pixels never contribute desktop colours.
struct Ink {
    int w=0,h=0,lineHeight=0;
    std::vector<BYTE> pixels;
    Ink(Frame const& f,int mode){
        int left=f.w,right=-1,top=f.h,bottom=-1;
        for(int y=0;y<f.h;++y)for(int x=0;x<f.w;++x){
            if(f.data[y*f.w+x].a<70)continue;
            left=std::min(left,x);right=std::max(right,x);
            top=std::min(top,y);bottom=std::max(bottom,y);
        }
        if(right-left<6||bottom-top<6)return;
        w=right-left+1;h=bottom-top+1;
        pixels.resize(size_t(w)*h);
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            auto p=f.data[(y+top)*f.w+x+left];
            int lum=std::min(int(p.a),luminance(p));
            pixels[y*w+x]=BYTE(mode==1?p.a-lum:lum);
        }
    }
    // Use only rows with ink to estimate the letter height. Keep all lines.
    void trim(){
        int left=w,right=-1,top=h,bottom=-1,first=-1;
        std::vector<int> heights;
        for(int y=0;y<=h;++y){
            int n=0;
            if(y<h)for(int x=0;x<w;++x)if(pixels[y*w+x]>96){
                left=std::min(left,x);right=std::max(right,x);++n;
            }
            if(n){
                if(first<0)first=y;
                top=std::min(top,y);bottom=y;
            }else if(first>=0){
                if(y-first>=7)heights.push_back(y-first);
                first=-1;
            }
        }
        if(heights.empty())return;
        std::sort(heights.begin(),heights.end());
        lineHeight=heights[heights.size()/2];
        int width=right-left+1;
        for(int y=top;y<=bottom;++y)
            memmove(pixels.data()+(y-top)*width,pixels.data()+y*w+left,width);
        w=width;h=bottom-top+1;
        pixels.resize(size_t(w)*h);
    }
    double sample(double x,double y)const{
        if(x<=-1||y<=-1||x>=w||y>=h)return 0;
        int i=int(std::floor(x)),j=int(std::floor(y));
        double u=x-i,v=y-j;
        auto at=[&](int xx,int yy){return xx>=0&&xx<w&&yy>=0&&yy<h?pixels[yy*w+xx]:0;};
        return (at(i,j)*(1-u)+at(i+1,j)*u)*(1-v)+(at(i,j+1)*(1-u)+at(i+1,j+1)*u)*v;
    }
};

// A minus misread as Chinese "one" is physically much shorter than a Han glyph.
// Only reinterpret punctuation with both numeric neighbours and matching geometry.
// Some OCR results omit an isolated dash altogether. Check the space just
// left of the first digit for a short, thin horizontal component.
inline bool dashBefore(Pixel const* pixels,int w,int h,winrt::Windows::Foundation::Rect box,float lastRight){
    int ht=int(box.Height+.5f);
    if(ht<12||ht>300)return false;
    int end=std::min(w,int(box.X)-1);
    int left=std::max({0,int(lastRight),int(box.X-.88f*ht)});
    if(end-left<.29*ht)return false;
    int top=std::max(0,int(box.Y)),bottom=std::min(h,int(box.Y+box.Height+.5f));
    int right=-1,start=-1,a=bottom,b=-1,count=0;
    for(int x=end-1;x>=left;--x){
        int before=count;
        for(int y=top;y<bottom;++y)if(pixels[y*w+x].r<135){
            a=std::min(a,y);b=std::max(b,y);++count;
        }
        if(before!=count){
            if(right<0)right=x;
            start=x;
        }else if(right>=0)break;
    }
    int length=right-start+1,thickness=b-a+1;
    return count>0&&length>=.28*ht&&length<=.68*ht&&thickness<=.23*ht&&
           length>=2*thickness&&a>=top+.27*ht&&b<top+.8*ht&&
           count>=.65*length*thickness;
}
inline std::wstring decodeLine(OcrLine const& line,Pixel const* pixels,int w,int h){
    auto words=line.Words();
    std::wstring s;
    float lastRight=0;
    for(uint32_t i=0;i<words.Size();++i){
        auto word=words.GetAt(i);
        auto box=word.BoundingRect();
        auto part=clean(word.Text().c_str());
        if(part.empty())continue;
        if(i+1<words.Size()&&part.size()==1){
            auto next=words.GetAt(i+1);
            auto value=next.Text();
            auto nb=next.BoundingRect();
            if(!value.empty()&&digit(narrowChar(value[0]))&&nb.Height>0){
                if(inSet(part[0],L"一—–·")&&box.Width<.82f*nb.Height&&
                   box.Width>=1.65f*box.Height&&box.Height<.32f*nb.Height)
                    part=L"-";
                if(!s.empty()&&digit(s.back())&&inSet(part[0],L"·，,、。")&&
                   box.Width<=nb.Height*.36f&&box.Height<=nb.Height*.31f&&
                   box.Y+box.Height*.5f>nb.Y+.67f*nb.Height)
                    part=L".";
            }
        }
        if(part.size()==1&&inSet(part[0],L"|丨")&&!s.empty()&&s.back()>=L'A'&&s.back()<=L'Z'&&
           box.Width<.34f*box.Height&&box.X-lastRight<.42f*box.Height)
            part=L"I";
        if(digit(part.front())&&(s.empty()||han(s.back())||inSet(s.back(),L"=<>:("))&&
           dashBefore(pixels,w,h,box,lastRight))s+=L'-';
        if(!s.empty()&&asciiWord(s.back())&&asciiWord(part.front())&&
           box.X-lastRight>box.Height*(digit(s.back())&&digit(part.front())?.48f:.32f))s+=L' ';
        s+=part;
        lastRight=box.X+box.Width;
    }
    return s;
}

inline std::wstring recognizeInk(OcrEngine const& engine,Ink const& ink,double sy,
                                 double aspect=1.,double spread=0){
    if(!ink.w||!ink.h)return {};
    const double limit=OcrEngine::MaxImageDimension()-40.;
    sy=std::min({sy,limit/ink.h,limit/(ink.w*aspect)});
    double sx=sy*aspect;
    if(sx<=0||sy<=0)return {};
    int pad=spread>0?20:16;
    int w=int(ink.w*sx+.5)+2*pad,h=int(ink.h*sy+.5)+2*pad;
    winrt::Windows::Storage::Streams::Buffer buf(w*h*4);
    buf.Length(w*h*4);
    auto dest=reinterpret_cast<Pixel*>(buf.data());
    std::fill_n(dest,w*h,Pixel{255,255,255,255});
    bool integer=spread==0&&aspect==1.&&(sy==1.||sy==2.);
    for(int j=pad;j<h-pad;++j)for(int i=pad;i<w-pad;++i){
        int value;
        if(integer)value=ink.pixels[(j-pad)/int(sy)*ink.w+(i-pad)/int(sx)];
        else{
            double x=(i-pad+.5)/sx-.5,y=(j-pad+.5)/sy-.5;
            double v=ink.sample(x,y);
            if(spread>0)v=std::max({v,ink.sample(x-spread/sx,y),ink.sample(x+spread/sx,y)});
            value=int(v);
        }
        BYTE gray=BYTE(255-std::clamp(value,0,255));
        dest[j*w+i]={gray,gray,gray,255};
    }
    auto bitmap=SoftwareBitmap::CreateCopyFromBuffer(buf,BitmapPixelFormat::Bgra8,w,h,BitmapAlphaMode::Ignore);
    auto result=engine.RecognizeAsync(bitmap).get();
    std::wstring s;
    for(auto const& line:result.Lines()){
        if(!s.empty())s+=L'\n';
        s+=decodeLine(line,dest,w,h);
    }
    return s;
}

// Used by the independent background comparison tool.
inline std::wstring recognize(OcrEngine const& engine,Frame const& f,int mode,int scale=2){
    return recognizeInk(engine,Ink(f,mode),scale);
}

inline int fragments(std::wstring_view s){
    return int(std::count_if(s.begin(),s.end(),[](wchar_t c){
        return inSet(c,L"丿丨丶丷乀氵亻刂扌讠彳纟忄犭饣");
    }));
}
inline int digitCount(std::wstring_view s){return int(std::count_if(s.begin(),s.end(),digit));}

inline std::wstring consensus(std::vector<std::wstring> const& variants){
    std::vector<std::wstring> keys;
    for(auto const& v:variants)keys.push_back(keyOf(v));
    int best=-100000;
    std::wstring result;
    for(size_t i=0;i<keys.size();++i){
        auto const& k=keys[i];
        if(!readable(k))continue;
        int score=0;
        for(auto const& other:keys){
            if(k==other)score+=6;
            else if(!other.empty()){
                size_t n=std::min(k.size(),other.size()),l=0,r=0;
                while(l<n&&k[l]==other[l])++l;
                while(l+r<n&&k[k.size()-1-r]==other[other.size()-1-r])++r;
                score+=int(4*(l+r)/std::max(k.size(),other.size()));
            }
        }
        score-=30*fragments(k);
        if(fragments(k)&&std::any_of(k.begin(),k.end(),asciiWord))score-=6;
        // Favour explicit signed/decimal numbers over dropped symbols.
        for(size_t j=0;j+1<k.size();++j)if(digit(k[j+1])){
            if(k[j]==L'-'||k[j]==L'+')score+=5;
            if(j&&digit(k[j-1])&&k[j]==L'.')score+=5;
        }
        // Do not lose a short acronym present in the two unmodified images.
        if(keys.size()>=2&&keys[0]==keys[1]&&i<2&&!digitCount(k)&&
           std::any_of(k.begin(),k.end(),asciiWord))score+=4;
        if(k.find_first_of(L"《》|")!=k.npos&&
           std::any_of(k.begin(),k.end(),asciiWord))score-=8;
        if(score>best){best=score;result=variants[i];}
    }
    return result;
}

inline std::wstring readText(OcrEngine const& engine,Frame const& f,int mode,bool diagnostic=false,
                             bool* corroborated=nullptr){
    Ink ink(f,mode);
    std::vector<std::wstring> v;
    v.push_back(recognizeInk(engine,ink,2));
    v.push_back(recognizeInk(engine,ink,1));
    if(!readable(v[0])&&!readable(v[1])){
        ink=Ink(f,3-mode);
        v[0]=recognizeInk(engine,ink,2);v[1]=recognizeInk(engine,ink,1);
    }
    bool suspicious=fragments(v[0])||fragments(v[1]);
    bool numeric=digitCount(v[0])||digitCount(v[1]);
    bool uncertainLatin=v[0].find_first_of(L"《》|")!=std::wstring::npos;
    if(suspicious||keyOf(v[0])!=keyOf(v[1])||numeric||uncertainLatin){
        ink.trim();
        if(ink.lineHeight>=7){
            v.push_back(recognizeInk(engine,ink,28./ink.lineHeight,1.,.7));
            v.push_back(recognizeInk(engine,ink,42./ink.lineHeight,1.15,.7));
            if(suspicious||numeric||uncertainLatin||keyOf(v[2])!=keyOf(v[3])){
                v.push_back(recognizeInk(engine,ink,28./ink.lineHeight,1.15,.7));
                v.push_back(recognizeInk(engine,ink,42./ink.lineHeight,1.,.7));
                if(numeric||uncertainLatin)
                    v.push_back(recognizeInk(engine,ink,35./ink.lineHeight,1.08,.48));
            }
        }
    }
    auto answer=consensus(v);
    // Timing hint only. Do not change the candidate set or the winning text.
    if(corroborated){
        auto key=keyOf(answer);
        *corroborated=false;
        if(readable(key)&&!fragments(key)){
            *corroborated=std::count_if(v.begin(),v.end(),[&](auto const& a){return keyOf(a)==key;})>=2;
            // A single intact reading can win over split glyphs. Check it at
            // a different scale without feeding that new reading back into consensus.
            if(!*corroborated&&ink.lineHeight>=7){
                try{*corroborated=keyOf(recognizeInk(engine,ink,32./ink.lineHeight))==key;}
                catch(hresult_error const&){/* Keep the original answer and the conservative delay. */}
            }
        }
    }
    if(diagnostic)printf("ocrCandidates=%zu double=%zu native=%zu chosen=%zu fragments=%d\n",
        v.size(),keyOf(v[0]).size(),keyOf(v[1]).size(),keyOf(answer).size(),fragments(answer));
    return answer;
}

