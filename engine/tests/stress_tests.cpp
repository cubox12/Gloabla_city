#include "global_engine/world.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {
struct Agent { float x,z,vx,vz; };
std::size_t vertex_count(const global_engine::Box&box,bool high_detail=true){
    using global_engine::GeometryShape;
    switch(box.shape){
        case GeometryShape::Ellipsoid:return high_detail?576U:240U;
        case GeometryShape::Foliage:return high_detail?360U:144U;
        case GeometryShape::Cylinder:return high_detail?144U:96U;
        case GeometryShape::SoftBox:return high_detail?324U:144U;
        case GeometryShape::TaperedHead:return 576U;
        case GeometryShape::TaperedTorso:return 576U;
        case GeometryShape::TaperedLimb:return 504U;
        case GeometryShape::Box:return 36U;
    }
    return 36U;
}
}
int main(){
    using clock=std::chrono::steady_clock;
    global_engine::CityWorld world;
    constexpr int frames=20000;
    constexpr int synthetic_agents=2048;
    constexpr float dt=1.0f/30.0f;
    std::vector<Agent> agents;agents.reserve(synthetic_agents);
    for(int i=0;i<synthetic_agents;++i){
        const float f=static_cast<float>(i);
        agents.push_back({f*0.37f,f*0.19f,std::sin(f)*1.4f,std::cos(f)*1.4f});
    }
    std::vector<double> frame_ms;frame_ms.reserve(frames);
    assert(world.ambient_npc_count()==8U);
    assert(world.crowd_pedestrian_count()==24U);
    std::vector<global_engine::Box> dynamic_boxes;dynamic_boxes.reserve(720);
    std::vector<global_engine::Box> render_boxes;render_boxes.reserve(19000);
    std::size_t peak_chunks=0,peak_boxes=0,peak_gpu_boxes=0,peak_gpu_vertices=0;
    for(int frame=0;frame<frames;++frame){
        const auto begin=clock::now();
        world.update(dt,{1.0f,0.0f});
        for(Agent&a:agents){
            a.x+=a.vx*dt;a.z+=a.vz*dt;
            if(a.x>64.0f)a.x-=64.0f;if(a.x<0.0f)a.x+=64.0f;
            if(a.z>64.0f)a.z-=64.0f;if(a.z<0.0f)a.z+=64.0f;
        }
        // Simulate CPU draw-list assembly for the resident city plus a dense crowd.
        render_boxes.clear();
        std::size_t static_gpu_boxes=0,static_gpu_vertices=0;
        const auto&player_position=world.player_position();
        for(const auto&chunk:world.active_chunks()){
            render_boxes.insert(render_boxes.end(),chunk.high_detail_boxes.begin(),chunk.high_detail_boxes.end());
            // Match the renderer's one-buffer-per-sector policy and 105-unit LOD threshold.
            const float dx=chunk.center_x-player_position.x;
            const float dz=chunk.center_z-player_position.z;
            const bool high_lod=dx*dx+dz*dz<105.0f*105.0f;
            const auto&lod_boxes=high_lod?chunk.high_detail_boxes:chunk.low_detail_boxes;
            static_gpu_boxes+=lod_boxes.size();
            for(const auto&box:lod_boxes)static_gpu_vertices+=vertex_count(box,high_lod);
        }
        world.gather_dynamic_draw_boxes(dynamic_boxes);
        render_boxes.insert(render_boxes.end(),dynamic_boxes.begin(),dynamic_boxes.end());
        for(const Agent&a:agents)
            render_boxes.push_back({{a.x,0.9f,a.z},{0.22f,0.45f,0.22f},{0.4f,0.5f,0.6f,1},false});
        assert(render_boxes.size()==world.static_box_count()+dynamic_boxes.size()+agents.size());
        const auto end=clock::now();
        frame_ms.push_back(std::chrono::duration<double,std::milli>(end-begin).count());
        const auto&s=world.streaming_stats();
        peak_chunks=std::max(peak_chunks,s.active_chunks);
        peak_boxes=std::max(peak_boxes,s.resident_boxes);
        peak_gpu_boxes=std::max(peak_gpu_boxes,static_gpu_boxes+dynamic_boxes.size()+agents.size());
        std::size_t dynamic_vertices=0;
        for(const auto&box:dynamic_boxes)dynamic_vertices+=vertex_count(box,true);
        const std::size_t total_gpu_vertices=static_gpu_vertices+dynamic_vertices+agents.size()*36U;
        peak_gpu_vertices=std::max(peak_gpu_vertices,total_gpu_vertices);
        assert(s.active_chunks<=25);
        assert(s.resident_boxes<19000);
        assert(!world.player_intersects_building());
    }
    std::sort(frame_ms.begin(),frame_ms.end());
    const double p50=frame_ms[frame_ms.size()/2];
    const double p95=frame_ms[frame_ms.size()*95/100];
    const double worst=frame_ms.back();
    const auto&s=world.streaming_stats();
    assert(s.generated_chunks>100);
    assert(s.evicted_chunks>0);
    assert(peak_chunks==25);
    // Estimate active scene VBOs and the depth-only shadow target (D24 rounded
    // to four bytes). The shadow pass reuses the dynamic VBO; transparent contact
    // decals are discarded by alpha in the shadow shader, so no duplicate is needed.
    constexpr std::size_t bytes_per_vertex=10U*sizeof(float);
    constexpr std::size_t shadow_map_size=1536U;
    const std::size_t active_vbo_bytes=peak_gpu_vertices*bytes_per_vertex;
    const std::size_t shadow_depth_bytes=shadow_map_size*shadow_map_size*4U;
    const std::size_t estimated_gpu_bytes=active_vbo_bytes+shadow_depth_bytes;
    // Eight full residents plus 24 lightweight sidewalk pedestrians share the
    // dynamic VBO. Background walkers use no pathfinding or relationship graph.
    // Keep the scene plus D24 shadow target under 48 MiB on the low-end profile.
    std::cout<<"VBO_DIAGNOSTIC vertices="<<peak_gpu_vertices
             <<" active="<<(active_vbo_bytes/(1024.0*1024.0))
             <<" MiB shadow="<<(shadow_depth_bytes/(1024.0*1024.0))
             <<" MiB total="<<(estimated_gpu_bytes/(1024.0*1024.0))
             <<" MiB"<<std::endl;
    assert(active_vbo_bytes<36U*1024U*1024U);
    assert(estimated_gpu_bytes<48U*1024U*1024U);
    assert(world.building_count()<=100);
    for(const Agent&a:agents)assert(std::isfinite(a.x)&&std::isfinite(a.z));
    std::cout<<"LOW-END CPU STRESS PASS\n"
             <<"profile: 30 FPS target; synthetic crowd: "<<synthetic_agents<<" agents\n"
             <<"frames: "<<frames<<"\n"
             <<"chunk generated/evicted: "<<s.generated_chunks<<"/"<<s.evicted_chunks<<"\n"
             <<"peak resident chunks/high-detail boxes: "<<peak_chunks<<"/"<<peak_boxes<<"\n"
             <<"peak selected LOD + dynamic/crowd boxes: "<<peak_gpu_boxes<<"\n"
             <<"peak active-LOD vertices: "<<peak_gpu_vertices<<"\n"
             <<"active VBO memory: "<<(active_vbo_bytes/(1024.0*1024.0))<<" MiB\n"
             <<"shadow dynamic VBO: reused (no duplicate allocation)\n"
             <<"1536x1536 D24 shadow target: "<<(shadow_depth_bytes/(1024.0*1024.0))<<" MiB\n"
             <<"estimated scene GPU memory: "<<(estimated_gpu_bytes/(1024.0*1024.0))<<" MiB\n"
             <<"CPU frame ms p50/p95/max: "<<p50<<"/"<<p95<<"/"<<worst<<"\n"
             <<"30 FPS CPU budget: 33.33 ms (host result; not Android GPU performance)\n";
    return 0;
}
