#include "../room_checkpoint.hpp"
#include <cassert>
using namespace station;
using Json=nlohmann::json;
int main(){
    RoomCheckpoint cp;
    assert(!cp.available());
    Json snapshot={{"story",2},{"code","0026"},{"sounds",{"old click"}},{"soundSeq",10}};
    snapshot["campaign"] = {{"fixtures",{{"charger",{{"owner","player1"},{"power",true},{"full",false}}}}},{"action",{{"owner","player2"}}}};
    cp.remember(0,snapshot);
    assert(!cp.saved["campaign"].contains("action"));
    assert(cp.saved["campaign"]["fixtures"]["charger"]["owner"]=="");
    cp.remember(0,{{"story",3},{"code","later"}});
    assert(cp.saved.at("code")=="0026" && !cp.saved.contains("sounds"));
    assert(cp.accepts(Json::object()));
    assert(cp.beginRestore(snapshot,5.) && !cp.beginRestore(snapshot,5.));
    assert(!cp.expired(7.,1) && cp.expired(22.,1));
    assert(!cp.expired(22.,2));
    assert(cp.useFallback(30.) && !cp.useFallback(31.));
    assert(cp.target().at("story")==2);
    assert(!cp.accepts({{"run",0}}) && cp.accepts({{"run",1}}));
    cp.remember(4,{{"story",6}});
    assert(cp.saved.at("story")==2);
    cp.restoring=false;
    cp.remember(4,{{"story",6},{"code","later"}});
    assert(cp.saved.at("story")==6);
    assert(!cp.accepts({{"run",-1}}));
    assert(!cp.accepts({{"run","1"}}));
    cp=RoomCheckpoint{};
    assert(!cp.available() && cp.run==0);
}
