#pragma once
#include "scene_api.hpp"
#include <memory>
namespace station {
class Detective {
    struct Model;
    std::shared_ptr<Model> model;
    Ref root, mesh, filter, renderer, vertices, normals, plate, label, labelMaterial;
    int appearance{-1}, frame{-1};
    std::string nickname;
public:
    ~Detective();
    void update(const std::string& directory,int style,const std::string& name,Vec3 feet,Quat facing,
                bool moving,bool running,bool hidden, double time);
};
}
