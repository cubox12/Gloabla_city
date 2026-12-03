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
    if(!std::isfinite(cell_size)||!(cell_size>=0.5f&&cell_size<=8.0f)||max_nodes<16U||
       !std::isfinite(start.x)||!std::isfinite(start.y)||!std::isfinite(start.z)||
       !std::isfinite(goal.x)||!std::isfinite(goal.y)||!std::isfinite(goal.z)||
       obstacles.size()>static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))return false;
    for(const NavigationObstacle&obstacle:obstacles){
        if(!std::isfinite(obstacle.min_x)||!std::isfinite(obstacle.max_x)||
           !std::isfinite(obstacle.min_z)||!std::isfinite(obstacle.max_z)||
           obstacle.min_x>obstacle.max_x||obstacle.min_z>obstacle.max_z)return false;
    }
    if(std::abs(start.x-goal.x)+std::abs(start.z-goal.z)<cell_size*0.35f){
        output={start,goal};return true;
    }
    constexpr float padding=20.0f;
    const float min_x=std::floor((std::min(start.x,goal.x)-padding)/cell_size)*cell_size;
    const float min_z=std::floor((std::min(start.z,goal.z)-padding)/cell_size)*cell_size;
    const float max_x=std::ceil((std::max(start.x,goal.x)+padding)/cell_size)*cell_size;
    const float max_z=std::ceil((std::max(start.z,goal.z)+padding)/cell_size)*cell_size;
    const float width_cells=std::ceil((max_x-min_x)/cell_size)+1.0f;
    const float height_cells=std::ceil((max_z-min_z)/cell_size)+1.0f;
    const double max_int=static_cast<double>(std::numeric_limits<int>::max());
    if(!std::isfinite(width_cells)||!std::isfinite(height_cells)||
       static_cast<double>(width_cells)>=max_int||static_cast<double>(height_cells)>=max_int||
       static_cast<double>(width_cells)*static_cast<double>(height_cells)>static_cast<double>(max_nodes)||
       static_cast<double>(width_cells)*static_cast<double>(height_cells)>max_int)return false;
    const int width=static_cast<int>(width_cells);
    const int height=static_cast<int>(height_cells);
    if(width<=1||height<=1)return false;
    const std::size_t count=static_cast<std::size_t>(width)*static_cast<std::size_t>(height);
    auto index_of=[&](int x,int z){return z*width+x;};
    auto world_x=[&](int x){return min_x+(static_cast<float>(x)+0.5f)*cell_size;};
    auto world_z=[&](int z){return min_z+(static_cast<float>(z)+0.5f)*cell_size;};
    auto cell_x=[&](float x){
        if(x<=min_x)return 0;
        if(x>=max_x)return width-1;
        return std::max(0,std::min(width-1,static_cast<int>(std::floor((x-min_x)/cell_size))));
    };
    auto cell_z=[&](float z){
        if(z<=min_z)return 0;
        if(z>=max_z)return height-1;
        return std::max(0,std::min(height-1,static_cast<int>(std::floor((z-min_z)/cell_size))));
    };
    const int sx=cell_x(start.x),sz=cell_z(start.z),gx=cell_x(goal.x),gz=cell_z(goal.z);
    const int start_index=index_of(sx,sz),goal_index=index_of(gx,gz);

    // Compact CSR-style cell -> obstacle index. A vector per grid cell used to
    // allocate tens of thousands of tiny vector objects on every NPC route query.
    // Flat offsets keep the same local obstacle lookup with much lower allocator
    // traffic and a smaller memory footprint.
    std::vector<std::uint8_t> blocked_cells(count,0U);
    std::vector<std::size_t> cell_obstacle_offsets(count+1U,0U);
    auto visit_obstacle_cells=[&](std::size_t obstacle_index,auto&&visitor){
        const NavigationObstacle&obstacle=obstacles[obstacle_index];
        const int x0=std::max(0,cell_x(obstacle.min_x)-1);
        const int x1=std::min(width-1,cell_x(obstacle.max_x)+1);
        const int z0=std::max(0,cell_z(obstacle.min_z)-1);
        const int z1=std::min(height-1,cell_z(obstacle.max_z)+1);
        const std::int32_t stored_index=static_cast<std::int32_t>(obstacle_index);
        for(int z=z0;z<=z1;++z){
            for(int x=x0;x<=x1;++x){
                const float px=world_x(x),pz=world_z(z);
                if(!contains(obstacle,px,pz))continue;
                const std::size_t cell=static_cast<std::size_t>(index_of(x,z));
                visitor(cell,stored_index);
                if(obstacle.portal_index<0)blocked_cells[cell]=1U;
            }
        }
    };
    for(std::size_t obstacle_index=0;obstacle_index<obstacles.size();++obstacle_index){
        visit_obstacle_cells(obstacle_index,[&](std::size_t cell,std::int32_t){
            ++cell_obstacle_offsets[cell+1U];
        });
    }
    for(std::size_t cell=0;cell<count;++cell){
        if(cell_obstacle_offsets[cell+1U]>
           std::numeric_limits<std::size_t>::max()-cell_obstacle_offsets[cell])return false;
        cell_obstacle_offsets[cell+1U]+=cell_obstacle_offsets[cell];
    }
    std::vector<std::int32_t> cell_obstacle_ids(cell_obstacle_offsets.back());
    std::vector<std::size_t> write_positions(cell_obstacle_offsets.begin(),
        cell_obstacle_offsets.end()-1);
    for(std::size_t obstacle_index=0;obstacle_index<obstacles.size();++obstacle_index){
        visit_obstacle_cells(obstacle_index,[&](std::size_t cell,std::int32_t stored_index){
            cell_obstacle_ids[write_positions[cell]++]=stored_index;
        });
    }
    auto blocked=[&](int x,int z){
        return blocked_cells[static_cast<std::size_t>(index_of(x,z))]!=0U;
    };
    if(blocked(sx,sz)||blocked(gx,gz))return false;
    auto transition_allowed=[&](std::size_t from,std::size_t to,
                                float ax,float az,float bx,float bz){
        for(std::size_t i=cell_obstacle_offsets[from];i<cell_obstacle_offsets[from+1U];++i)
            if(!can_cross(obstacles[static_cast<std::size_t>(cell_obstacle_ids[i])],
                          portals,ax,az,bx,bz))return false;
        for(std::size_t i=cell_obstacle_offsets[to];i<cell_obstacle_offsets[to+1U];++i)
            if(!can_cross(obstacles[static_cast<std::size_t>(cell_obstacle_ids[i])],
                          portals,ax,az,bx,bz))return false;
        return true;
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
            if(!transition_allowed(ci,static_cast<std::size_t>(index_of(nx,nz)),
                                   wx,wz,nwx,nwz))continue;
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
    output.reserve(std::min<std::size_t>(reverse.size()+2U,32U));
    output.push_back(start);
    if(reverse.size()>2U){
        auto path_it=reverse.rbegin();
        int previous=*path_it++;
        int current=*path_it++;
        int direction_x=(current%width)-(previous%width);
        int direction_z=(current/width)-(previous/width);
        for(;path_it!=reverse.rend();++path_it){
            const int next=*path_it;
            const int next_direction_x=(next%width)-(current%width);
            const int next_direction_z=(next/width)-(current/width);
            if(next_direction_x!=direction_x||next_direction_z!=direction_z){
                const Vec3 corner{world_x(current%width),0.0f,world_z(current/width)};
                const Vec3& last=output.back();
                if(std::abs(last.x-corner.x)+std::abs(last.z-corner.z)>cell_size*0.35f)
                    output.push_back(corner);
            }
            current=next;
            direction_x=next_direction_x;
            direction_z=next_direction_z;
        }
    }
    if(std::abs(output.back().x-goal.x)+std::abs(output.back().z-goal.z)>0.1f)
        output.push_back(goal);
    return output.size()>=2U;
}
} // namespace global_engine
