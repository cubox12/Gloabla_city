#include "global_engine/navigation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>

namespace global_engine {
namespace {
struct OpenNode { int index; float score; };
struct LaterNode {
    bool operator()(const OpenNode& a,const OpenNode& b) const noexcept {
        return a.score>b.score;
    }
};
bool contains(const NavigationObstacle& o,float x,float z) noexcept {
    return x>o.min_x&&x<o.max_x&&z>o.min_z&&z<o.max_z;
}
float heuristic(int ax,int az,int bx,int bz) noexcept {
    const float dx=static_cast<float>(std::abs(ax-bx));
    const float dz=static_cast<float>(std::abs(az-bz));
    const float diagonal=std::min(dx,dz);
    return dx+dz+(1.41421356f-2.0f)*diagonal;
}
bool can_cross(const NavigationObstacle& o,const std::vector<NavigationPortal>& portals,
               float ax,float az,float bx,float bz) noexcept {
    const bool a_inside=contains(o,ax,az),b_inside=contains(o,bx,bz);
    if(a_inside==b_inside)return true;
    if(o.portal_index<0||static_cast<std::size_t>(o.portal_index)>=portals.size())return false;
    // This generation uses the front (-Z) face for every ground-floor entrance.
    if((az-o.min_z)*(bz-o.min_z)>0.0f||std::abs(bz-az)<1.0e-6f)return false;
    const float t=(o.min_z-az)/(bz-az);
    if(t<0.0f||t>1.0f)return false;
    const float crossing_x=ax+(bx-ax)*t;
    const NavigationPortal& portal=portals[static_cast<std::size_t>(o.portal_index)];
    return std::abs(crossing_x-portal.center_x)<=portal.half_width-0.12f;
}
}
bool CityNavigation::find_path(const Vec3& start,const Vec3& goal,
    const std::vector<NavigationObstacle>& obstacles,
    const std::vector<NavigationPortal>& portals,std::vector<Vec3>& output,
    float cell_size,std::size_t max_nodes) {
    output.clear();
    if(!(cell_size>=0.5f&&cell_size<=8.0f)||max_nodes<16U)return false;
    if(std::abs(start.x-goal.x)+std::abs(start.z-goal.z)<cell_size*0.35f){
        output={start,goal};return true;
    }
    constexpr float padding=20.0f;
    const float min_x=std::floor((std::min(start.x,goal.x)-padding)/cell_size)*cell_size;
    const float min_z=std::floor((std::min(start.z,goal.z)-padding)/cell_size)*cell_size;
    const float max_x=std::ceil((std::max(start.x,goal.x)+padding)/cell_size)*cell_size;
    const float max_z=std::ceil((std::max(start.z,goal.z)+padding)/cell_size)*cell_size;
    const int width=static_cast<int>(std::ceil((max_x-min_x)/cell_size))+1;
    const int height=static_cast<int>(std::ceil((max_z-min_z)/cell_size))+1;
    if(width<=1||height<=1||static_cast<std::size_t>(width)>
       max_nodes/static_cast<std::size_t>(height))return false;
    const std::size_t count=static_cast<std::size_t>(width)*static_cast<std::size_t>(height);
    auto index_of=[&](int x,int z){return z*width+x;};
    auto world_x=[&](int x){return min_x+(static_cast<float>(x)+0.5f)*cell_size;};
    auto world_z=[&](int z){return min_z+(static_cast<float>(z)+0.5f)*cell_size;};
    auto cell_x=[&](float x){return std::max(0,std::min(width-1,
        static_cast<int>(std::floor((x-min_x)/cell_size))));};
    auto cell_z=[&](float z){return std::max(0,std::min(height-1,
        static_cast<int>(std::floor((z-min_z)/cell_size))));};
    const int sx=cell_x(start.x),sz=cell_z(start.z),gx=cell_x(goal.x),gz=cell_z(goal.z);
    const int start_index=index_of(sx,sz),goal_index=index_of(gx,gz);
    auto blocked=[&](int x,int z){
        const float px=world_x(x),pz=world_z(z);
        for(const auto& obstacle:obstacles)
            if(contains(obstacle,px,pz)&&obstacle.portal_index<0)return true;
        return false;
    };
    const float infinity=std::numeric_limits<float>::infinity();
    std::vector<float> costs(count,infinity);
    std::vector<int> parents(count,-1);
    std::vector<std::uint8_t> closed(count,0U);
    std::priority_queue<OpenNode,std::vector<OpenNode>,LaterNode> open;
    costs[static_cast<std::size_t>(start_index)]=0.0f;
    open.push({start_index,heuristic(sx,sz,gx,gz)});
    constexpr std::array<int,8> dx{{1,-1,0,0,1,1,-1,-1}};
    constexpr std::array<int,8> dz{{0,0,1,-1,1,-1,1,-1}};
    bool found=false;
    while(!open.empty()){
        const OpenNode current=open.top();open.pop();
        const std::size_t ci=static_cast<std::size_t>(current.index);
        if(closed[ci])continue;
        closed[ci]=1U;
        if(current.index==goal_index){found=true;break;}
        const int cx=current.index%width,cz=current.index/width;
        const float wx=world_x(cx),wz=world_z(cz);
        for(std::size_t step=0;step<dx.size();++step){
            const int nx=cx+dx[step],nz=cz+dz[step];
            if(nx<0||nz<0||nx>=width||nz>=height||blocked(nx,nz))continue;
            const float nwx=world_x(nx),nwz=world_z(nz);
            bool transition_ok=true;
            for(const auto& obstacle:obstacles){
                if(!can_cross(obstacle,portals,wx,wz,nwx,nwz)){
                    transition_ok=false;break;
                }
            }
            if(!transition_ok)continue;
            if(dx[step]!=0&&dz[step]!=0){
                if(blocked(cx+dx[step],cz)||blocked(cx,cz+dz[step]))continue;
            }
            const int ni=index_of(nx,nz);
            const std::size_t ui=static_cast<std::size_t>(ni);
            if(closed[ui])continue;
            const float step_cost=(dx[step]!=0&&dz[step]!=0)?1.41421356f:1.0f;
            const float candidate=costs[ci]+step_cost;
            if(candidate>=costs[ui])continue;
            costs[ui]=candidate;parents[ui]=current.index;
            open.push({ni,candidate+heuristic(nx,nz,gx,gz)});
        }
    }
    if(!found)return false;
    std::vector<int> reverse;
    for(int cursor=goal_index;cursor>=0;cursor=parents[static_cast<std::size_t>(cursor)]){
        reverse.push_back(cursor);
        if(cursor==start_index)break;
    }
    if(reverse.empty()||reverse.back()!=start_index)return false;
    output.reserve(reverse.size()+2U);
    output.push_back(start);
    for(auto it=reverse.rbegin();it!=reverse.rend();++it){
        const int x=*it%width,z=*it/width;
        const Vec3 point{world_x(x),0.0f,world_z(z)};
        const Vec3& previous=output.back();
        if(std::abs(previous.x-point.x)+std::abs(previous.z-point.z)>cell_size*0.35f)
            output.push_back(point);
    }
    if(std::abs(output.back().x-goal.x)+std::abs(output.back().z-goal.z)>0.1f)
        output.push_back(goal);
    return output.size()>=2U;
}
} // namespace global_engine
