#include "pause_entry.hpp"

namespace station {
void PauseEntry::clear(){
    auto& u=unity;
    if(u.alive(load.get()) && previousEvent.id)u.invoke(setClick,load.get(),{previousEvent.get()});
    if(u.alive(label.get()))u.call(label.get(),"set_text","System.String",{u.string_new(oldText.c_str())});
    if(u.alive(localization.get()))u.call(localization.get(),"set_enabled","System.Boolean",{&localized});
    if(u.alive(deathLoad.get()))u.call(deathLoad.get(),"set_enabled","System.Boolean",{&deathEnabled});
    if(u.alive(signal.get()))u.destroy(u.go(signal.get()));
    if(u.alive(marker.get()))u.destroy(u.go(marker.get()));
    load.reset();resume.reset();deathLoad.reset();previousEvent.reset();label.reset();localization.reset();marker.reset();signal.reset();
    setClick=nullptr;oldText.clear();retryAt=0;
}
void PauseEntry::tick(double now,void (*open)()){
    auto& u=unity;
    if(load.id && !u.alive(load.get()))clear();
    if(!load.id){
        if(now<retryAt)return;
        retryAt=now+.5;
        auto hud=u.transform(u.find("UI_Player"));if(!hud)return;
        auto child=[&](const char* path){return u.go(u.call(hud,"Find","System.String",{u.string_new(path)}));};
        auto button=u.component(child("Panel_Pause/LoadButton"),u.ui("Button"));
        auto other=u.component(child("Panel_Pause/ResumeButton"),u.ui("Button"));
        auto text=u.component(child("Panel_Pause/LoadButton/Text (2)"),u.ui("Text"));
        auto stock=u.call(button,"get_onClick");if(!stock||!other||!text)return;
        auto kind=u.object_get_class(stock);void* it=nullptr;Method setter=nullptr;
        while(auto m=u.class_get_methods(u.ui("Button"),&it)){
            if(!std::strcmp(u.method_get_name(m),"set_onClick") && u.method_get_param_count(m)==1 &&
               u.class_from_type(u.method_get_param(m,0))==kind){setter=m;break;}
        }
        if(!setter)return;
        auto click=u.object_new(kind);u.invoke(u.method(kind,".ctor",""),click);
        auto markerGO=u.create("CoopPauseAction"),signalGO=u.create("CoopPausePending");
        auto mt=u.transform(markerGO),st=u.transform(signalGO);bool world=false;
        u.call(mt,"SetParent","UnityEngine.Transform,System.Boolean",{u.transform(button),&world});
        u.call(st,"SetParent","UnityEngine.Transform,System.Boolean",{mt,&world});
        auto delegate=u.cls("UnityEngine.CoreModule.dll","UnityEngine.Events","UnityAction");
        auto action=u.stat(u.system("Delegate"),"CreateDelegate","System.Type,System.Object,System.String",
                           {u.type(delegate),mt,u.string_new("DetachChildren")});
        if(action)u.call(click,"AddListener","UnityEngine.Events.UnityAction",{action});
        u.invoke(setter,button,{click});
        if(u.call(button,"get_onClick")!=click){u.destroy(markerGO);return;}
        load.reset(button);resume.reset(other);previousEvent.reset(stock);setClick=setter;
        marker.reset(mt);signal.reset(st);label.reset(text);oldText=u.text(u.call(text,"get_text"));
        auto loc=u.component(u.go(text),u.game("UILocalization"));
        if(loc){localized=u.value<bool>(u.call(loc,"get_enabled"));localization.reset(loc);u.call(loc,"set_enabled","System.Boolean",{&world});}
        u.call(text,"set_text","System.String",{u.string_new("Мультиплеер")});
        auto death=u.component(child("Panel_Die/CheckpointButton"),u.ui("Button"));
        if(death){deathLoad.reset(death);deathEnabled=u.value<bool>(u.call(death,"get_enabled"));u.call(death,"set_enabled","System.Boolean",{&world});}
        u.note("CASE station pause entry installed");
    }
    if(!open||!u.value<bool>(u.call(u.go(load.get()),"get_activeInHierarchy")))return;
    bool fired=u.value<int>(u.call(marker.get(),"get_childCount"),1)==0;
    auto es=u.stat(u.cls("UnityEngine.UI.dll","UnityEngine.EventSystems","EventSystem"),"get_current");
    int mouse=0;
    if(!fired && u.call(es,"get_currentSelectedGameObject")==u.go(load.get()))
        fired=u.value<bool>(u.stat(u.cls("UnityEngine.InputLegacyModule.dll","UnityEngine","Input"),"GetMouseButtonUp","System.Int32",{&mouse}));
    if(!fired)return;
    bool world=false;
    u.call(signal.get(),"SetParent","UnityEngine.Transform,System.Boolean",{marker.get(),&world});
    if(es)u.call(es,"SetSelectedGameObject","UnityEngine.GameObject",{nullptr});
    // Close the stock pause (including its time-scale change) before presenting
    // the room. The host keeps running the investigation while inspecting it.
    u.call(u.call(resume.get(),"get_onClick"),"Invoke");
    open();
}
}
