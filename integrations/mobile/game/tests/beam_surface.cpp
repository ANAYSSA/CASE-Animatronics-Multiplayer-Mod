#include "../beam_surface.hpp"
#include <cassert>
using namespace station;
int main(){
    using namespace beam;
    auto center=ray(4,4,1,{}),top=ray(4,8,1,{}),right=ray(8,4,1,{});
    assert(center.z==1 && right.x>.7f && top.y>.7f);
    Hit a{{0,0,2},{0,0,-1},1},b{{1,0,2},{0,0,-1},1},c{{.4f,.5f,2},{0,0,-1},1};
    assert(surface(a,b,c));
    c.id=2;assert(!surface(a,b,c));
    c.id=1;c.normal={0,1,0};assert(!surface(a,b,c));
    c.normal={0,0,-1};c.point.z=3;assert(!surface(a,b,c));
    c.point.z=2;c.id=0;assert(!surface(a,b,c));
    auto bounds=surfaceBounds({24.66f,-2,23},{24.66f,1,30});
    assert(bounds.centre.x>24&&bounds.extents.x>=.009f&&bounds.extents.x<.011f&&bounds.extents.z>=3.5f);
    assert(thinSlab({1.8f,.169f,3.03f}));     // original station door
    assert(!thinSlab({1.34f,1.73f,1.27f}));   // a chair's bounds include empty air
    assert(falloff(2,30,1)>falloff(15,30,1));
    assert(falloff(30,30,1)==0&&falloff(2,30,-.5f)==0);
}
