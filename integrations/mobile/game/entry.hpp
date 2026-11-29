#pragma once
#include "scene_api.hpp"
namespace station {
class Entry {
    Ref button, marker, signal, adsManager;
    double nextAdsCheck{};
    void configureAdFormats(double now);
    void configureMenu(Obj stock);
    double attempt{},nextLayout{};
    bool selected{};
public:
    void tick(double now, void(*open)());
    bool launch(bool fromStation=false);
};
}
