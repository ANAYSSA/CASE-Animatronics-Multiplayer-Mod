#pragma once
#include "scene_api.hpp"

namespace station {
// The station's baked materials have one original flashlight shader slot. Loan
// it to a partner only while the local shader is idle. Other beams keep their
// own Unity lights and surface passes.
class StationBeam {
    Ref helperObject, helper, selected, local;
    void release() {
        if(!selected.id)return;
        auto stock=local.get();
        if(unity.alive(stock) && unity.value<bool>(unity.call(stock,"get_isActiveAndEnabled")))
            unity.call(stock,"SetFlashLight");
        else if(unity.alive(helper.get()))unity.call(helper.get(),"UnsetFlashLight");
        else if(unity.alive(stock))unity.call(stock,"UnsetFlashLight");
        selected.reset();
    }
public:
    bool assigned()const{return selected.id!=0;}
    void clear() {
        release();
        if(unity.loaded && unity.alive(helperObject.get()))unity.destroy(helperObject.get());
        helperObject.reset();helper.reset();local.reset();
    }
    bool available(Obj stock)const {
        return stock && !unity.value<bool>(unity.call(stock,"get_isActiveAndEnabled"));
    }
    bool present(Obj stock,Obj beam) {
        auto& u=unity;
        if(local.get()!=stock){release();local.reset(stock);}
        if(!beam || !available(stock)){release();return false;}
        if(!u.alive(helper.get())){
            // Add the script only after deactivation. Its normal Awake/OnEnable
            // would otherwise immediately claim the local shader slot.
            auto object=u.create("Partner station light parameters");
            if(!object)return false;
            u.active(object,false);
            auto type=u.type(u.object_get_class(stock));
            auto script=u.call(object,"AddComponent","System.Type",{type});
            if(!script){u.destroy(object);return false;}
            helperObject.reset(object);helper.reset(script);selected.reset();
        }
        if(selected.get()!=beam){
            auto script=helper.get();auto klass=u.object_get_class(script);
            auto source=u.class_get_field_from_name(klass,"SourceLight");
            auto cookie=u.class_get_field_from_name(klass,"CookieTexture");
            auto texture=u.call(beam,"get_cookie");
            if(!source||!cookie||!texture){release();return false;}
            auto parent=u.transform(beam);
            bool world=false;u.call(u.transform(helperObject.get()),"SetParent","UnityEngine.Transform,System.Boolean",{parent,&world});
            u.field_set_value_object(script,source,beam);
            u.field_set_value_object(script,cookie,texture);
            selected.reset(beam);u.call(script,"SetFlashLight");
        }else u.call(helper.get(),"UpdateFlashLight");
        return true;
    }
};
}
