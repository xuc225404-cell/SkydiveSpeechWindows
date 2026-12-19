#pragma once
#include <algorithm>
#include <string>
#include <string_view>

inline bool han(wchar_t c){return c>=0x3400&&c<=0x9fff;}
inline bool digit(wchar_t c){return c>=L'0'&&c<=L'9';}
inline bool asciiWord(wchar_t c){
    return (c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||digit(c);
}
inline bool inSet(wchar_t c,std::wstring_view chars){return chars.find(c)!=chars.npos;}
inline wchar_t narrowChar(wchar_t c){
    if(c==L'−')return L'-';
    if(c>=0xff01&&c<=0xff5e&&c!=L'，'&&c!=L'！'&&c!=L'？')return wchar_t(c-0xfee0);
    return c;
}
inline std::wstring clean(std::wstring_view raw){
    std::wstring s;
    bool space=false;
    for(wchar_t c:raw){
        if(c<=32||c==0x3000){space=true;continue;}
        c=narrowChar(c);
        if(space&&!s.empty()&&asciiWord(s.back())&&asciiWord(c)) s+=L' ';
        space=false;
        s+=c;
    }
    return s;
}

// Keep signs, units, comparison operators and the punctuation inside numbers.
inline bool meaningful(std::wstring_view s,size_t i){
    wchar_t c=s[i];
    bool numeric=i>0&&i+1<s.size()&&digit(s[i-1])&&digit(s[i+1]);
    if(numeric&&inSet(c,L".,，:、·。"))return true;
    if(c==L' ')return i>0&&i+1<s.size()&&asciiWord(s[i-1])&&asciiWord(s[i+1]);
    return c>32&&!inSet(c,L"。，,、.!！?？；;：:…“”‘’\"「」");
}
inline std::wstring keyOf(std::wstring_view s){
    std::wstring k;
    for(size_t i=0;i<s.size();i++)if(meaningful(s,i))k+=narrowChar(s[i]);
    return k;
}
inline bool readable(std::wstring_view s){
    return std::any_of(s.begin(),s.end(),[](wchar_t c){return han(c)||digit(c);})||
           std::count_if(s.begin(),s.end(),asciiWord)>=2;
}

// Avoid reading only a trailing digit, unit, or the second half of an English word.
inline std::wstring continuation(std::wstring_view text,std::wstring_view key,std::wstring_view visible){
    if(visible.size()<4||key.find(visible)!=0)return std::wstring(text);
    size_t i=0,n=0;
    for(;i<text.size()&&n<visible.size();++i)if(meaningful(text,i))++n;
    if(i==0||i==text.size())return std::wstring(text);
    auto prev=text[i-1],next=text[i];
    bool numberTail=digit(prev)||inSet(prev,L"+-<>.×=≤≥");
    bool tokenTail=asciiWord(prev)&&asciiWord(next);
    if(tokenTail||(numberTail&&!inSet(next,L"。，,、!！?？；; "))||
       (digit(prev)&&i+1<text.size()&&digit(text[i+1])&&inSet(next,L",，、"))){
        size_t start=text.find_last_of(L"。！？；!?;\n",i-1);
        return std::wstring(text.substr(start==text.npos?0:start+1));
    }
    while(i<text.size()&&!meaningful(text,i))++i;
    return std::wstring(text.substr(i));
}

// Make unambiguous arithmetic signs audible even when SAPI skips punctuation.
inline std::wstring pronounce(std::wstring_view text){
    std::wstring result;
    for(size_t i=0;i<text.size();++i){
        auto c=text[i];
        bool after=i&&digit(text[i-1]);
        bool before=i+1<text.size()&&digit(text[i+1]);
        if(before&&c==L'-'&&!after&&(!i||!asciiWord(text[i-1])))result+=L"负";
        else if(before&&c==L'+'&&!after&&(!i||!asciiWord(text[i-1])))result+=L"正";
        else if(before&&after&&c==L'.')result+=L"点";
        else if((c==L'<'||c==L'>')&&i+1<text.size()&&text[i+1]==L'='){
            result+=(c==L'<'?L"小于等于":L"大于等于");++i;
        }
        else if(c==L'≤')result+=L"小于等于";
        else if(c==L'≥')result+=L"大于等于";
        else if(c==L'<'||c==L'>')result+=(c==L'<'?L"小于":L"大于");
        else result+=c;
    }
    return result;
}
