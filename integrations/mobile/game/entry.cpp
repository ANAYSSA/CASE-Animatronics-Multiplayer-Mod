#include "entry.hpp"
#include <cmath>
namespace station {
namespace {
const char* newGamePath="UI/Windows/Menu/Left/ButtonNewGame";
const char* continuePath="UI/Windows/Menu/Left/ButtonLoadGame";
Obj cloneUnder(Obj go, Obj parent) {
    bool originalWorld=false;
    auto objClass=unity.core("Object");
    auto under=unity.method(objClass,"Instantiate","UnityEngine.Object,UnityEngine.Transform,System.Boolean");
    if(under)return unity.invoke(under,nullptr,{go,parent,&originalWorld});
    auto clone=unity.stat(objClass,"Instantiate","UnityEngine.Object",{go});
    if(clone)unity.call(unity.transform(clone),"SetParent","UnityEngine.Transform,System.Boolean",{parent,&originalWorld});
    return clone;
}
}
void Entry::configureAdFormats(double now){
    if(now<nextAdsCheck)return;
    nextAdsCheck=now+1;
    auto& u=unity;auto ads=u.game("Ads");
    auto field=ads?u.class_get_field_from_name(ads,"manager"):nullptr;
    auto manager=field?u.field_get_value_object(field,nullptr):nullptr;
    if(!manager||manager==adsManager.get())return;
    auto kind=u.object_get_class(manager);
    auto enable=u.method(kind,"SetEnableAd","CAS.AdType,System.Boolean");
    auto returns=u.method(kind,"SetAppReturnAdsEnabled","System.Boolean");
    if(!enable||!returns)return;
    bool off=false;u.invoke(returns,manager,{&off});
    // In both SDK versions the first three formats are banner, interstitial and rewarded.
    // The fourth is native on iOS 13 and app-open on Android 104.
    for(int type=0;type<4;type++)u.invoke(enable,manager,{&type,&off});
    auto isEnabled=u.method(kind,"IsEnabledAd","CAS.AdType");
    for(int type=0;type<3;type++)
        if(!isEnabled||u.value<bool>(u.invoke(isEnabled,manager,{&type}),true))return;
    adsManager.reset(manager);u.note("CASE test app: ad formats disabled by mediation SDK");
}
void Entry::configureMenu(Obj stock){
    auto& u=unity;auto hidden=u.create("CASE co-op inactive menu elements");
    if(!hidden)return;
    bool world=false;auto ht=u.transform(hidden);
    u.call(ht,"SetParent","UnityEngine.Transform,System.Boolean",{u.call(u.transform(stock),"get_parent"),&world});
    u.active(hidden,false);
    auto stash=[&](const char* path){
        if(auto go=u.find(path))u.call(u.transform(go),"SetParent","UnityEngine.Transform,System.Boolean",{ht,&world});
    };
    auto count=u.find("UI/Windows/Menu/Button/Image (1)/Image/Text");
    if(count){
        auto parent=u.call(u.transform(count),"get_parent");
        if(auto clone=cloneUnder(count,parent)){
            auto label=u.component(clone,u.ui("Text"));
            auto f=u.cls("UnityEngine.TextRenderingModule.dll","UnityEngine","Font");
            auto font=u.call(label,"get_font");uint16_t glyph=0x221e;
            if(f&&!u.value<bool>(u.call(font,"HasCharacter","System.Char",{&glyph}))){
                auto standard=u.stat(u.core("Resources"),"GetBuiltinResource","System.Type,System.String",{u.type(f),u.string_new("Arial.ttf")});
                if(standard)u.call(label,"set_font","UnityEngine.Font",{standard});
            }
            u.call(clone,"set_name","System.String",{u.string_new("CoopLives")});
            u.call(label,"set_text","System.String",{u.string_new("∞")});
            u.call(u.transform(count),"SetParent","UnityEngine.Transform,System.Boolean",{ht,&world});
        }
    }
    auto badge=u.find("UI/Windows/Menu/Button");auto buttonComponent=u.component(badge,u.ui("Button"));
    u.call(buttonComponent,"set_enabled","System.Boolean",{&world});
    u.call(u.component(badge,u.game("PlusButtonDisabler")),"set_enabled","System.Boolean",{&world});
    stash("UI/Windows/Menu/Button/Plus");
    stash("UI/Windows/Menu/Button/Image (1)/Text (1)");
    stash("UI/Windows/Menu/Offer");
    stash("UI/Windows/Menu/Left/Logo/Case2URLButton");
    stash("UI/Windows/Menu/Left/Logo/BillyURLButton");
    stash("UI/Windows/Menu/PlayServicesPanel/DisableAds");
}
void Entry::tick(double now,void(*open)()) {
    auto& u=unity;
    configureAdFormats(now);
    if(button.id&&!u.alive(button.get())){button.reset();marker.reset();signal.reset();selected=false;}
    if(!button.id){
        if(now<attempt)return;
        attempt=now+.5;
        Obj stock=u.find(newGamePath); if(!stock)return;
        auto originalButton=u.component(stock,u.ui("Button"));
        auto oldEvent=u.call(originalButton,"get_onClick");
        if(!oldEvent)return;
        auto eventClass=u.object_get_class(oldEvent);
        Method setter=nullptr;void* iterator=nullptr;
        while(auto m=u.class_get_methods(u.ui("Button"),&iterator)){
            if(strcmp(u.method_get_name(m),"set_onClick")==0 && u.method_get_param_count(m)==1 &&
               u.class_from_type(u.method_get_param(m,0))==eventClass){setter=m;break;}
        }
        if(!setter)return;
        auto replacement=u.object_new(eventClass);
        u.invoke(u.method(eventClass,".ctor",""),replacement);
        auto clone=cloneUnder(stock,u.call(u.transform(stock),"get_parent")); if(!clone)return;
        auto cloneButton=u.component(clone,u.ui("Button"));
        u.invoke(setter,cloneButton,{replacement});
        // Verify the copied persistent single-player listener was replaced before the button is usable.
        if(u.call(cloneButton,"get_onClick")!=replacement){u.destroy(clone);return;}
        u.call(clone,"set_name","System.String",{u.string_new("CaseCoopButton")});
        bool inactive=true;
        auto label=u.call(clone,"GetComponentInChildren","System.Type,System.Boolean",{u.type(u.ui("Text")),&inactive});
        if(!label){u.destroy(clone);u.note("CASE menu label unavailable");return;}
        auto loc=u.component(u.go(label),u.game("UILocalization"));bool off=false;
        if(loc)u.call(loc,"set_enabled","System.Boolean",{&off});
        u.call(label,"set_text","System.String",{u.string_new("Мультиплеер")});
        auto rect=u.transform(clone);
        // A real Button click calls Transform.DetachChildren on an invisible marker. This works
        // for controller, keyboard and touch, without binding a delegate to native code.
        auto mark=u.create("CaseCoopMenuSignal"); auto child=u.create("CaseCoopMenuPending");
        auto mt=u.transform(mark); auto ct=u.transform(child); bool world=false;
        u.call(mt,"SetParent","UnityEngine.Transform,System.Boolean",{rect,&world});
        u.call(ct,"SetParent","UnityEngine.Transform,System.Boolean",{mt,&world});
        auto actionType=u.cls("UnityEngine.CoreModule.dll","UnityEngine.Events","UnityAction");
        auto del=u.stat(u.system("Delegate"),"CreateDelegate","System.Type,System.Object,System.String",
                        {u.type(actionType),mt,u.string_new("DetachChildren")});
        if(del)u.call(replacement,"AddListener","UnityEngine.Events.UnityAction",{del});
        configureMenu(stock);
        button.reset(clone);marker.reset(mt);signal.reset(ct);u.active(clone,true);
        u.note("CASE co-op menu entry installed");
    }
    if(button.id && now>=nextLayout){
        nextLayout=now+.45;
        auto stock=u.find(newGamePath);
        if(stock){
            auto rect=u.transform(stock);auto base=u.value<Vec2>(u.call(rect,"get_anchoredPosition"));
            struct Rect {float x,y,width,height;};
            float gap=std::abs(u.value<Rect>(u.call(rect,"get_rect")).height)+12;
            auto load=u.find(continuePath);
            if(load){
                auto loadRect=u.transform(load);
                auto loc=u.value<Vec2>(u.call(loadRect,"get_anchoredPosition"));
                float delta=std::abs(loc.y-base.y);
                if(delta>1){gap=delta;base=loc;}
            }
            base.y+=gap;u.call(u.transform(button.get()),"set_anchoredPosition","UnityEngine.Vector2",{&base});
        }
    }
    if(!open||!button.id)return;
    bool fired=marker.id && signal.id && u.value<int>(u.call(marker.get(),"get_childCount"),1)==0;
    if(fired){
        bool world=false;u.call(signal.get(),"SetParent","UnityEngine.Transform,System.Boolean",{marker.get(),&world});
    }
    // Some stripped players omit Delegate.CreateDelegate's named overload; the event system
    // still records the selected button at the end of a normal tap.
    auto es=u.stat(u.cls("UnityEngine.UI.dll","UnityEngine.EventSystems","EventSystem"),"get_current");
    bool ours=es && u.call(es,"get_currentSelectedGameObject")==button.get();
    int mouse=0;
    bool released=ours&&u.value<bool>(u.stat(u.cls("UnityEngine.InputLegacyModule.dll","UnityEngine","Input"),
                                            "GetMouseButtonUp","System.Int32",{&mouse}));
    if(fired || (released && !selected)){open();if(es)u.call(es,"SetSelectedGameObject","UnityEngine.GameObject",{nullptr});}
    selected=released;
}
bool Entry::launch(bool fromStation){
    auto& u=unity;
    // Start a LAN session through the station loader shared by builds 13 and 104.
    // NewGameClick / LoadGameClick can open a solo save dialog or an interstitial.
    if(!fromStation && !u.find(newGamePath))return false;
    auto loader=u.game("SceneLoader");
    if(u.value<bool>(u.stat(loader,"get_IsSceneStartLoading")))return false;
    auto enter=u.method(loader,"LoadScene","System.String");
    if(!enter)return false;
    u.stat(u.game("SaveManager"),"DisableLoadFromSave");
    Obj scene=u.string_new("2_PoliceStation"),error=nullptr;void* args[]={scene};
    u.runtime_invoke(enter,nullptr,args,&error);
    if(error){u.note(std::string("CASE station load failed: ")+u.class_get_name(u.object_get_class(error)));return false;}
    u.note("CASE host or guest requested 2_PoliceStation through SceneLoader");
    return true;
}
}
