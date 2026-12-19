#pragma once
#include "capture.h"
#include <sapi.h>
struct Voice {
    com_ptr<ISpVoice> voice;
    Voice(){open();}
    void open(){
        com_ptr<ISpObjectToken> token;
        check_hresult(CoCreateInstance(CLSID_SpObjectToken,nullptr,CLSCTX_INPROC_SERVER,
            __uuidof(ISpObjectToken),token.put_void()));
        check_hresult(token->SetId(nullptr,
            L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens\\TTS_MS_ZH-CN_HUIHUI_11.0",FALSE));
        check_hresult(CoCreateInstance(CLSID_SpVoice,nullptr,CLSCTX_INPROC_SERVER,
            __uuidof(ISpVoice),voice.put_void()));
        check_hresult(voice->SetVoice(token.get()));
    }
    void say(std::wstring const& text){
        if(!voice)open();
        check_hresult(voice->Speak(text.c_str(),SPF_ASYNC|SPF_IS_NOT_XML,nullptr));
    }
    bool finished(){
        HRESULT hr=voice->WaitUntilDone(0);
        if(hr==S_FALSE)return false;
        check_hresult(hr);
        SPVOICESTATUS status{};
        check_hresult(voice->GetStatus(&status,nullptr));
        check_hresult(status.hrLastResult);
        return true;
    }
    void pause(bool value){
        if(voice)check_hresult(value?voice->Pause():voice->Resume());
    }
    void reset(){
        if(voice)voice->Speak(nullptr,SPF_ASYNC|SPF_PURGEBEFORESPEAK,nullptr);
        voice=nullptr;
    }
    ~Voice(){reset();}
};
