#include "gles_renderer.hpp"
#include "global_engine/touch_controls.hpp"
#include <android/log.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace global_engine::platform {
namespace {
struct Mat4{std::array<float,16>v{};};
struct Plane{float x,y,z,w;};
Mat4 identity(){Mat4 m;m.v[0]=m.v[5]=m.v[10]=m.v[15]=1;return m;}
Mat4 multiply(const Mat4&a,const Mat4&b){Mat4 o;for(int c=0;c<4;++c)for(int r=0;r<4;++r){float s=0;for(int k=0;k<4;++k)s+=a.v[k*4+r]*b.v[c*4+k];o.v[c*4+r]=s;}return o;}
Mat4 perspective(float fov,float aspect,float n,float f){Mat4 m;float t=1/std::tan(fov*.5f);m.v[0]=t/aspect;m.v[5]=t;m.v[10]=(f+n)/(n-f);m.v[11]=-1;m.v[14]=(2*f*n)/(n-f);return m;}
Mat4 orthographic(float left,float right,float bottom,float top,float near_plane,float far_plane){
    Mat4 m=identity();m.v[0]=2.0f/(right-left);m.v[5]=2.0f/(top-bottom);
    m.v[10]=-2.0f/(far_plane-near_plane);m.v[12]=-(right+left)/(right-left);
    m.v[13]=-(top+bottom)/(top-bottom);m.v[14]=-(far_plane+near_plane)/(far_plane-near_plane);return m;
}
Vec3 normalize(const Vec3&v){float l=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);return l>1e-5f?Vec3{v.x/l,v.y/l,v.z/l}:Vec3{0,0,-1};}
Vec3 cross(const Vec3&a,const Vec3&b){return{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float dot(const Vec3&a,const Vec3&b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Mat4 look_at(const Vec3&eye,const Vec3&target){Vec3 f=normalize(target-eye),s=normalize(cross(f,{0,1,0})),u=cross(s,f);Mat4 m=identity();m.v[0]=s.x;m.v[4]=s.y;m.v[8]=s.z;m.v[1]=u.x;m.v[5]=u.y;m.v[9]=u.z;m.v[2]=-f.x;m.v[6]=-f.y;m.v[10]=-f.z;m.v[12]=-dot(s,eye);m.v[13]=-dot(u,eye);m.v[14]=dot(f,eye);return m;}
std::array<Plane,6> extract_planes(const Mat4&m){
    std::array<Plane,6>p{{
        {m.v[3]+m.v[0],m.v[7]+m.v[4],m.v[11]+m.v[8],m.v[15]+m.v[12]},
        {m.v[3]-m.v[0],m.v[7]-m.v[4],m.v[11]-m.v[8],m.v[15]-m.v[12]},
        {m.v[3]+m.v[1],m.v[7]+m.v[5],m.v[11]+m.v[9],m.v[15]+m.v[13]},
        {m.v[3]-m.v[1],m.v[7]-m.v[5],m.v[11]-m.v[9],m.v[15]-m.v[13]},
        {m.v[3]+m.v[2],m.v[7]+m.v[6],m.v[11]+m.v[10],m.v[15]+m.v[14]},
        {m.v[3]-m.v[2],m.v[7]-m.v[6],m.v[11]-m.v[10],m.v[15]-m.v[14]}}};
    for(Plane&v:p){float l=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);if(l>1e-6f){v.x/=l;v.y/=l;v.z/=l;v.w/=l;}}
    return p;
}
bool sphere_visible(const std::array<Plane,6>&p,float x,float y,float z,float radius){
    for(const Plane&v:p)if(v.x*x+v.y*y+v.z*z+v.w < -radius)return false;
    return true;
}
GLuint compile(GLenum type,const char*source){
    GLuint sh=glCreateShader(type);glShaderSource(sh,1,&source,nullptr);glCompileShader(sh);
    GLint ok=0;glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);if(ok==GL_TRUE)return sh;
    GLint n=0;glGetShaderiv(sh,GL_INFO_LOG_LENGTH,&n);
    std::string log(static_cast<std::size_t>(n>1?n:1),'\0');
    glGetShaderInfoLog(sh,n,nullptr,log.data());
    __android_log_print(ANDROID_LOG_ERROR,"GlobalEngine","Shader error: %s",log.c_str());
    glDeleteShader(sh);return 0;
}
Vec3 rotate_shape_vector(const Vec3&v,float yaw,float pitch){
    const float cp=std::cos(pitch),sp=std::sin(pitch);
    const float cy=std::cos(yaw),sy=std::sin(yaw);
    const float py=cp*v.y-sp*v.z;
    const float pz=sp*v.y+cp*v.z;
    return {cy*v.x+sy*pz,py,-sy*v.x+cy*pz};
}
Vec3 normalized_or(const Vec3&v,const Vec3&fallback){
    const float length=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
    return length>1.0e-6f?Vec3{v.x/length,v.y/length,v.z/length}:fallback;
}
void append_lit_vertex(std::vector<float>&out,const Vec3&position,const Vec3&normal,const Color&color){
    const Vec3 n=normalized_or(normal,{0,1,0});
    // Position + world normal + linear albedo + alpha (10 floats per vertex).
    // Lighting is evaluated per pixel in the GLES fragment shader.
    out.insert(out.end(),{position.x,position.y,position.z,n.x,n.y,n.z,
        color.r,color.g,color.b,color.a});
}
void append_ellipsoid(std::vector<float>&out,const Box&b,bool high_detail,bool foliage=false){
    const int rings=foliage?(high_detail?6:4):(high_detail?8:5);
    const int segments=foliage?(high_detail?10:6):(high_detail?12:8);
    const float pi=3.14159265358979323846f;
    auto sample=[&](float theta,float phi){
        const Vec3 n{std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi)};
        const Vec3 local{n.x*b.half_extent.x,n.y*b.half_extent.y,n.z*b.half_extent.z};
        const Vec3 position=b.center+rotate_shape_vector(local,b.yaw,b.pitch);
        const Vec3 normal=normalized_or(rotate_shape_vector({
            n.x/std::max(b.half_extent.x,1.0e-5f),
            n.y/std::max(b.half_extent.y,1.0e-5f),
            n.z/std::max(b.half_extent.z,1.0e-5f)},b.yaw,b.pitch),{0,1,0});
        return std::pair<Vec3,Vec3>{position,normal};
    };
    for(int ring=0;ring<rings;++ring){
        const float t0=pi*static_cast<float>(ring)/static_cast<float>(rings);
        const float t1=pi*static_cast<float>(ring+1)/static_cast<float>(rings);
        for(int segment=0;segment<segments;++segment){
            const float p0=2.0f*pi*static_cast<float>(segment)/static_cast<float>(segments);
            const float p1=2.0f*pi*static_cast<float>(segment+1)/static_cast<float>(segments);
            const auto a=sample(t0,p0),b0=sample(t1,p0),c=sample(t1,p1),d=sample(t0,p1);
            append_lit_vertex(out,a.first,a.second,b.color);
            append_lit_vertex(out,b0.first,b0.second,b.color);
            append_lit_vertex(out,c.first,c.second,b.color);
            append_lit_vertex(out,a.first,a.second,b.color);
            append_lit_vertex(out,c.first,c.second,b.color);
            append_lit_vertex(out,d.first,d.second,b.color);
        }
    }
}
void append_cylinder(std::vector<float>&out,const Box&b,bool high_detail){
    const int segments=high_detail?12:8;
    const float pi=3.14159265358979323846f;
    auto point=[&](float angle,float y){
        const Vec3 local{std::cos(angle)*b.half_extent.x,y*b.half_extent.y,
            std::sin(angle)*b.half_extent.z};
        return b.center+rotate_shape_vector(local,b.yaw,b.pitch);
    };
    auto normal=[&](float angle,float ny){
        return normalized_or(rotate_shape_vector({std::cos(angle),ny,std::sin(angle)},
            b.yaw,b.pitch),{0,1,0});
    };
    const Vec3 top=b.center+rotate_shape_vector({0,b.half_extent.y,0},b.yaw,b.pitch);
    const Vec3 bottom=b.center+rotate_shape_vector({0,-b.half_extent.y,0},b.yaw,b.pitch);
    for(int i=0;i<segments;++i){
        const float a0=2.0f*pi*static_cast<float>(i)/static_cast<float>(segments);
        const float a1=2.0f*pi*static_cast<float>(i+1)/static_cast<float>(segments);
        const Vec3 p00=point(a0,-1),p01=point(a1,-1),p10=point(a0,1),p11=point(a1,1);
        const Vec3 n0=normal((a0+a1)*0.5f,0);
        append_lit_vertex(out,p00,n0,b.color);append_lit_vertex(out,p01,n0,b.color);
        append_lit_vertex(out,p11,n0,b.color);append_lit_vertex(out,p00,n0,b.color);
        append_lit_vertex(out,p11,n0,b.color);append_lit_vertex(out,p10,n0,b.color);
        const Vec3 nt=normal(0,1),nb=normal(0,-1);
        const Vec3 ct=top,cb=bottom;
        append_lit_vertex(out,ct,nt,b.color);append_lit_vertex(out,p10,nt,b.color);
        append_lit_vertex(out,p11,nt,b.color);
        append_lit_vertex(out,cb,nb,b.color);append_lit_vertex(out,p01,nb,b.color);
        append_lit_vertex(out,p00,nb,b.color);
    }
}
void append_tapered_limb(std::vector<float>&out,const Box&b){
    struct Profile {float y,r;};
    static constexpr std::array<Profile,7> profile{{
        {-1.00f,0.55f},
        {-0.88f,0.80f},
        {-0.62f,0.94f},
        { 0.08f,1.00f},
        { 0.55f,0.89f},
        { 0.88f,0.76f},
        { 1.00f,0.55f}
    }};
    constexpr int segments=14;
    constexpr float pi=3.14159265358979323846f;
    const Vec3&h=b.half_extent;
    auto sample=[&](int ring,float angle){
        const Profile&current=profile[static_cast<std::size_t>(ring)];
        const Profile&before=profile[static_cast<std::size_t>(std::max(0,ring-1))];
        const Profile&after=profile[static_cast<std::size_t>(std::min(
            static_cast<int>(profile.size())-1,ring+1))];
        const float dy=std::max(1.0e-4f,after.y-before.y);
        const float slope=(after.r-before.r)/dy;
        const float c=std::cos(angle),sn=std::sin(angle);
        const float radius=std::max(0.001f,current.r);
        const Vec3 local_position{c*h.x*radius,current.y*h.y,sn*h.z*radius};
        const Vec3 local_normal=normalized_or({
            c/std::max(1.0e-4f,h.x*radius),
            -slope/std::max(1.0e-4f,h.y),
            sn/std::max(1.0e-4f,h.z*radius)},{0,1,0});
        return std::pair<Vec3,Vec3>{
            b.center+rotate_shape_vector(local_position,b.yaw,b.pitch),
            normalized_or(rotate_shape_vector(local_normal,b.yaw,b.pitch),{0,1,0})};
    };
    for(int ring=0;ring<static_cast<int>(profile.size())-1;++ring){
        for(int segment=0;segment<segments;++segment){
            const float a0=2.0f*pi*static_cast<float>(segment)/static_cast<float>(segments);
            const float a1=2.0f*pi*static_cast<float>(segment+1)/static_cast<float>(segments);
            const auto p00=sample(ring,a0),p01=sample(ring,a1);
            const auto p10=sample(ring+1,a0),p11=sample(ring+1,a1);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p10.first,p10.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p01.first,p01.second,b.color);
        }
    }
}
void append_tapered_head(std::vector<float>&out,const Box&b){
    struct Profile {float y,rx,rz;};
    static constexpr std::array<Profile,7> profile{{
        {-1.00f,0.54f,0.68f},
        {-0.76f,0.72f,0.82f},
        {-0.40f,0.91f,0.96f},
        { 0.00f,1.00f,1.00f},
        { 0.42f,0.99f,0.96f},
        { 0.78f,0.87f,0.85f},
        { 1.00f,0.66f,0.72f}
    }};
    constexpr int segments=16;
    constexpr float pi=3.14159265358979323846f;
    const Vec3&h=b.half_extent;
    auto sample=[&](int ring,float angle){
        const Profile&current=profile[static_cast<std::size_t>(ring)];
        const Profile&before=profile[static_cast<std::size_t>(std::max(0,ring-1))];
        const Profile&after=profile[static_cast<std::size_t>(std::min(
            static_cast<int>(profile.size())-1,ring+1))];
        const float dy=std::max(1.0e-4f,after.y-before.y);
        const float drx=(after.rx-before.rx)/dy;
        const float drz=(after.rz-before.rz)/dy;
        const float c=std::cos(angle),sn=std::sin(angle);
        const Vec3 local_position{c*h.x*current.rx,current.y*h.y,sn*h.z*current.rz};
        const float nx=c/std::max(1.0e-4f,h.x*current.rx);
        const float nz=sn/std::max(1.0e-4f,h.z*current.rz);
        const float ny=-(c*c*(drx/current.rx)+sn*sn*(drz/current.rz))/
            std::max(1.0e-4f,h.y);
        const Vec3 local_normal=normalized_or({nx,ny,nz},{0,1,0});
        return std::pair<Vec3,Vec3>{
            b.center+rotate_shape_vector(local_position,b.yaw,b.pitch),
            normalized_or(rotate_shape_vector(local_normal,b.yaw,b.pitch),{0,1,0})};
    };
    for(int ring=0;ring<static_cast<int>(profile.size())-1;++ring){
        for(int segment=0;segment<segments;++segment){
            const float a0=2.0f*pi*static_cast<float>(segment)/static_cast<float>(segments);
            const float a1=2.0f*pi*static_cast<float>(segment+1)/static_cast<float>(segments);
            const auto p00=sample(ring,a0),p01=sample(ring,a1);
            const auto p10=sample(ring+1,a0),p11=sample(ring+1,a1);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p10.first,p10.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p01.first,p01.second,b.color);
        }
    }
}
void append_tapered_torso(std::vector<float>&out,const Box&b){
    struct Profile {float y,rx,rz;};
    static constexpr std::array<Profile,7> profile{{
        {-1.00f,0.70f,0.72f},
        {-0.70f,0.78f,0.82f},
        {-0.25f,0.84f,0.93f},
        { 0.22f,0.96f,1.00f},
        { 0.56f,1.00f,0.92f},
        { 0.84f,0.86f,0.78f},
        { 1.00f,0.69f,0.68f}
    }};
    constexpr int segments=16;
    constexpr float pi=3.14159265358979323846f;
    const Vec3&h=b.half_extent;
    auto sample=[&](int ring,float angle){
        const Profile&current=profile[static_cast<std::size_t>(ring)];
        const Profile&before=profile[static_cast<std::size_t>(std::max(0,ring-1))];
        const Profile&after=profile[static_cast<std::size_t>(std::min(
            static_cast<int>(profile.size())-1,ring+1))];
        const float dy=std::max(1.0e-4f,after.y-before.y);
        const float drx=(after.rx-before.rx)/dy;
        const float drz=(after.rz-before.rz)/dy;
        const float c=std::cos(angle),sn=std::sin(angle);
        const Vec3 local_position{c*h.x*current.rx,current.y*h.y,sn*h.z*current.rz};
        const float nx=c/std::max(1.0e-4f,h.x*current.rx);
        const float nz=sn/std::max(1.0e-4f,h.z*current.rz);
        const float ny=-(c*c*(drx/current.rx)+sn*sn*(drz/current.rz))/
            std::max(1.0e-4f,h.y);
        const Vec3 local_normal=normalized_or({nx,ny,nz},{0,1,0});
        return std::pair<Vec3,Vec3>{
            b.center+rotate_shape_vector(local_position,b.yaw,b.pitch),
            normalized_or(rotate_shape_vector(local_normal,b.yaw,b.pitch),{0,1,0})};
    };
    for(int ring=0;ring<static_cast<int>(profile.size())-1;++ring){
        for(int segment=0;segment<segments;++segment){
            const float a0=2.0f*pi*static_cast<float>(segment)/static_cast<float>(segments);
            const float a1=2.0f*pi*static_cast<float>(segment+1)/static_cast<float>(segments);
            const auto p00=sample(ring,a0),p01=sample(ring,a1);
            const auto p10=sample(ring+1,a0),p11=sample(ring+1,a1);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p10.first,p10.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p01.first,p01.second,b.color);
        }
    }
}
void append_soft_box(std::vector<float>&out,const Box&b,bool high_detail){
    const Vec3&h=b.half_extent;
    const float bevel=std::min(0.075f,std::min({h.x,h.y,h.z})*0.085f);
    const Vec3 inner{std::max(0.001f,h.x-bevel),std::max(0.001f,h.y-bevel),
        std::max(0.001f,h.z-bevel)};
    // Close geometry uses three subdivisions; distant LOD uses two to keep vertex memory bounded.
    const int subdivisions=high_detail?3:2;
    auto grid_coordinate=[&](int index){
        if(subdivisions==3){
            static constexpr float values[4]={-1.0f,-0.33333334f,0.33333334f,1.0f};
            return values[index];
        }
        static constexpr float values[3]={-1.0f,0.0f,1.0f};
        return values[index];
    };
    auto face_point=[&](int face,int row,int col){
        switch(face){
            case 0:return Vec3{ h.x,grid_coordinate(row)*h.y,grid_coordinate(col)*h.z};
            case 1:return Vec3{-h.x,grid_coordinate(row)*h.y,-grid_coordinate(col)*h.z};
            case 2:return Vec3{grid_coordinate(col)*h.x,h.y,grid_coordinate(row)*h.z};
            case 3:return Vec3{-grid_coordinate(col)*h.x,-h.y,grid_coordinate(row)*h.z};
            case 4:return Vec3{grid_coordinate(col)*h.x,grid_coordinate(row)*h.y,h.z};
            default:return Vec3{-grid_coordinate(col)*h.x,grid_coordinate(row)*h.y,-h.z};
        }
    };
    auto rounded=[&](const Vec3&p,const Vec3&fallback){
        const Vec3 q{std::max(-inner.x,std::min(inner.x,p.x)),
            std::max(-inner.y,std::min(inner.y,p.y)),
            std::max(-inner.z,std::min(inner.z,p.z))};
        const Vec3 delta=p-q;
        const Vec3 n=normalized_or(delta,fallback);
        const Vec3 rotated=rotate_shape_vector(q+n*bevel,b.yaw,b.pitch);
        const Vec3 world_normal=normalized_or(rotate_shape_vector(n,b.yaw,b.pitch),fallback);
        return std::pair<Vec3,Vec3>{b.center+rotated,world_normal};
    };
    const std::array<Vec3,6> normals{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    for(int face=0;face<6;++face){
        for(int row=0;row<subdivisions;++row)for(int col=0;col<subdivisions;++col){
            const auto p00=rounded(face_point(face,row,col),normals[face]);
            const auto p10=rounded(face_point(face,row,col+1),normals[face]);
            const auto p11=rounded(face_point(face,row+1,col+1),normals[face]);
            const auto p01=rounded(face_point(face,row+1,col),normals[face]);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p10.first,p10.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p00.first,p00.second,b.color);
            append_lit_vertex(out,p11.first,p11.second,b.color);
            append_lit_vertex(out,p01.first,p01.second,b.color);
        }
    }
}
void append_box(std::vector<float>&out,const Box&b,bool high_detail=true){
    if(b.shape==GeometryShape::TaperedLimb){append_tapered_limb(out,b);return;}
    if(b.shape==GeometryShape::TaperedHead){append_tapered_head(out,b);return;}
    if(b.shape==GeometryShape::TaperedTorso){append_tapered_torso(out,b);return;}
    if(b.shape==GeometryShape::Foliage){append_ellipsoid(out,b,high_detail,true);return;}
    if(b.shape==GeometryShape::Ellipsoid){append_ellipsoid(out,b,high_detail);return;}
    if(b.shape==GeometryShape::Cylinder){append_cylinder(out,b,high_detail);return;}
    if(b.shape==GeometryShape::SoftBox){append_soft_box(out,b,high_detail);return;}
    const Vec3&c=b.center;const Vec3&h=b.half_extent;
    const std::array<Vec3,8>p={{{c.x-h.x,c.y-h.y,c.z-h.z},{c.x+h.x,c.y-h.y,c.z-h.z},{c.x+h.x,c.y+h.y,c.z-h.z},{c.x-h.x,c.y+h.y,c.z-h.z},{c.x-h.x,c.y-h.y,c.z+h.z},{c.x+h.x,c.y-h.y,c.z+h.z},{c.x+h.x,c.y+h.y,c.z+h.z},{c.x-h.x,c.y+h.y,c.z+h.z}}};
    constexpr int f[6][6]={{0,1,2,0,2,3},{5,4,7,5,7,6},{4,0,3,4,3,7},{1,5,6,1,6,2},{3,2,6,3,6,7},{4,5,1,4,1,0}};
    for(int face=0;face<6;++face){
        const Vec3 edge_a=p[f[face][1]]-p[f[face][0]];
        const Vec3 edge_b=p[f[face][2]]-p[f[face][0]];
        // The legacy face index order is inward-facing; flip the cross product
        // so diffuse/specular response uses the actual exterior of each box.
        const Vec3 normal=normalized_or(cross(edge_b,edge_a),{0,1,0});
        for(int j=0;j<6;++j)
            append_lit_vertex(out,p[f[face][j]],normal,b.color);
    }
}
std::size_t geometry_vertex_count(const Box&box,bool high_detail=true){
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
void attributes(){
    constexpr GLsizei stride=static_cast<GLsizei>(10U*sizeof(float));
    glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);glEnableVertexAttribArray(2);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<const void*>(3U*sizeof(float)));
    glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<const void*>(6U*sizeof(float)));
}

// Compact 5x7 bitmap font: 26 capitals followed by digits 0-9.
constexpr std::uint8_t kFont[36][7]={
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}
};
} // namespace

void GlesRenderer::apply_adaptive_quality() noexcept {
    const int level=adaptive_quality_.level();
    constexpr float render_scales[7]={1.00f,0.99f,0.97f,0.95f,0.92f,0.88f,0.84f};
    constexpr float detail_scales[7]={1.00f,0.99f,0.97f,0.94f,0.90f,0.85f,0.80f};
    constexpr float shadow_scales[7]={1.00f,1.00f,0.96f,0.90f,0.82f,0.70f,0.52f};
    constexpr std::size_t light_limits[7]={8U,8U,7U,7U,6U,5U,4U};
    render_distance_=base_render_distance_*render_scales[level];
    high_detail_distance_=base_high_detail_distance_*detail_scales[level];
    shadow_distance_=base_shadow_distance_*shadow_scales[level];
    local_light_limit_=std::min(base_local_light_limit_,light_limits[level]);
    // Keep sun shadows through every tier; shrink their coverage gradually instead
    // of abruptly switching the scene to flat lighting.
    adaptive_shadows_enabled_=true;
}
void GlesRenderer::record_frame_time(float frame_ms) noexcept {
    if(adaptive_quality_.record_frame_time(frame_ms))apply_adaptive_quality();
}
void GlesRenderer::destroy_scene_target() noexcept {
    if(scene_framebuffer_)glDeleteFramebuffers(1,&scene_framebuffer_);
    if(scene_color_texture_)glDeleteTextures(1,&scene_color_texture_);
    if(scene_depth_buffer_)glDeleteRenderbuffers(1,&scene_depth_buffer_);
    scene_framebuffer_=0;scene_color_texture_=0;scene_depth_buffer_=0;
    scene_target_width_=0;scene_target_height_=0;
}
bool GlesRenderer::ensure_scene_target(int width,int height) {
    if(!scene_scaling_supported_||width<=0||height<=0)return false;
    if(scene_framebuffer_&&scene_target_width_==width&&scene_target_height_==height)
        return true;
    destroy_scene_target();
    while(glGetError()!=GL_NO_ERROR){}
    glGenTextures(1,&scene_color_texture_);
    if(scene_color_texture_){
        glBindTexture(GL_TEXTURE_2D,scene_color_texture_);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    }
    glGenRenderbuffers(1,&scene_depth_buffer_);
    if(scene_depth_buffer_){
        glBindRenderbuffer(GL_RENDERBUFFER,scene_depth_buffer_);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT16,width,height);
    }
    glGenFramebuffers(1,&scene_framebuffer_);
    GLenum status=0;
    const bool resources_ready=scene_color_texture_!=0&&scene_depth_buffer_!=0&&scene_framebuffer_!=0;
    if(resources_ready){
        glBindFramebuffer(GL_FRAMEBUFFER,scene_framebuffer_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,scene_color_texture_,0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,scene_depth_buffer_);
        status=glCheckFramebufferStatus(GL_FRAMEBUFFER);
    }
    const GLenum creation_error=glGetError();
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glBindTexture(GL_TEXTURE_2D,0);
    glBindRenderbuffer(GL_RENDERBUFFER,0);
    if(!resources_ready||status!=GL_FRAMEBUFFER_COMPLETE||creation_error!=GL_NO_ERROR){
        __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
            "Dynamic-resolution target unavailable (status=0x%x error=0x%x); keeping native resolution",
            static_cast<unsigned>(status),static_cast<unsigned>(creation_error));
        destroy_scene_target();
        scene_scaling_supported_=false;
        return false;
    }
    scene_target_width_=width;scene_target_height_=height;
    __android_log_print(ANDROID_LOG_INFO,"GlobalEngine","Dynamic-resolution target: %dx%d",width,height);
    return true;
}

bool GlesRenderer::initialize(){
    adaptive_quality_=AdaptiveQualityController{};
    scene_scaling_supported_=true;
    current_render_scale_=1.0f;
    const char* renderer_raw=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    std::string renderer_name=renderer_raw?renderer_raw:"unknown mobile GPU";
    std::transform(renderer_name.begin(),renderer_name.end(),renderer_name.begin(),
        [](unsigned char c){return static_cast<char>(std::tolower(c));});
    GLint max_texture_size=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max_texture_size);
    const bool low_end=renderer_name.find("adreno (tm) 5")!=std::string::npos||
        renderer_name.find("adreno (tm) 6")!=std::string::npos||
        renderer_name.find("mali")!=std::string::npos||
        renderer_name.find("powervr")!=std::string::npos||max_texture_size<=4096;
    if(low_end){
        shadow_map_size_=768;render_distance_=158.0f;shadow_distance_=100.0f;
        high_detail_distance_=68.0f;local_light_limit_=4U;
    }else if(max_texture_size<=8192){
        shadow_map_size_=1024;render_distance_=180.0f;shadow_distance_=124.0f;
        high_detail_distance_=84.0f;local_light_limit_=6U;
    }else{
        shadow_map_size_=1536;render_distance_=205.0f;shadow_distance_=145.0f;
        high_detail_distance_=105.0f;local_light_limit_=8U;
    }
    base_render_distance_=render_distance_;
    base_shadow_distance_=shadow_distance_;
    base_high_detail_distance_=high_detail_distance_;
    base_local_light_limit_=local_light_limit_;
    apply_adaptive_quality();
    __android_log_print(ANDROID_LOG_INFO,"GlobalEngine",
        "GPU profile: %s | shadow=%d | render=%.0fm | lights=%zu",
        renderer_name.c_str(),shadow_map_size_,render_distance_,local_light_limit_);
    static constexpr char vs[]=
        "#version 300 es\n"
        "layout(location=0) in vec3 aPosition;layout(location=1) in vec3 aNormal;layout(location=2) in vec4 aColor;"
        "uniform mat4 uMVP;uniform mat4 uView;uniform mat4 uLightMVP;uniform vec4 uAtmosphere;"
        "out vec4 vColor;out vec3 vNormal;out vec3 vWorldPosition;out vec3 vViewPosition;out vec4 vShadowPosition;"
        "out float vFogDepth;out float vViewHeight;"
        "void main(){float foliage=smoothstep(0.07,0.15,aColor.g-aColor.r)*smoothstep(0.24,0.32,aColor.g)*(1.0-smoothstep(0.30,0.45,aColor.r));"
        "float sway=sin(aPosition.x*0.43+aPosition.z*0.37+uAtmosphere.w*6.2831853);"
        "float amplitude=min(0.075,uAtmosphere.z*0.0065);"
        "vec3 position=aPosition+vec3(uAtmosphere.x*sway*amplitude*foliage,0.0,"
        "uAtmosphere.y*sway*amplitude*0.55*foliage);"
        "vec4 p=vec4(position,1.0);vec4 viewPosition=uView*p;gl_Position=uMVP*p;vShadowPosition=uLightMVP*p;"
        "vColor=aColor;vNormal=aNormal;vWorldPosition=position;vViewPosition=viewPosition.xyz;"
        "vFogDepth=length(viewPosition.xyz);vViewHeight=viewPosition.y;}\n";
    static constexpr char fs[]=
        "#version 300 es\nprecision highp float;"
        "in vec4 vColor;in vec3 vNormal;in vec3 vWorldPosition;in vec3 vViewPosition;in vec4 vShadowPosition;"
        "in float vFogDepth;in float vViewHeight;uniform float uLightingEnabled;uniform vec3 uCameraPosition;"
        "uniform vec3 uSunDirection;uniform vec3 uSunColor;uniform vec3 uAmbientColor;"
        "uniform vec3 uFogColor;uniform vec3 uSkyZenith;uniform vec3 uSkyHorizon;"
        "uniform vec4 uEnvironment;uniform vec4 uAtmosphere;uniform float uFogDensity;uniform vec4 uLocalLights[8];"
        "uniform sampler2D uShadowMap;uniform float uShadowsEnabled;"
        "out vec4 outColor;"
        "float hash31(vec3 p){p=fract(p*0.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}"
        "float valueNoise(vec3 p){vec3 i=floor(p);vec3 f=fract(p);f=f*f*(3.0-2.0*f);"
        "float a=hash31(i);float b=hash31(i+vec3(1,0,0));float c=hash31(i+vec3(0,1,0));float d=hash31(i+vec3(1,1,0));"
        "float e=hash31(i+vec3(0,0,1));float g=hash31(i+vec3(1,0,1));float h=hash31(i+vec3(0,1,1));float j=hash31(i+vec3(1,1,1));"
        "return mix(mix(mix(a,b,f.x),mix(c,d,f.x),f.y),mix(mix(e,g,f.x),mix(h,j,f.x),f.y),f.z);}"
        "void main(){vec3 albedo=max(vColor.rgb,vec3(0.0));"
        "if(uLightingEnabled>0.5){"
        "float luminance=dot(albedo,vec3(0.2126,0.7152,0.0722));"
        "float chroma=max(max(albedo.r,albedo.g),albedo.b)-min(min(albedo.r,albedo.g),albedo.b);"
        "vec3 N=normalize(vNormal);"
        "float asphalt=(1.0-smoothstep(0.19,0.34,luminance))*(1.0-smoothstep(0.07,0.16,chroma));"
        "float vegetation=smoothstep(0.025,0.11,albedo.g-max(albedo.r,albedo.b));"
        "float glass=smoothstep(0.20,0.31,albedo.g)*smoothstep(0.015,0.075,albedo.b-albedo.g)*(1.0-smoothstep(0.11,0.24,albedo.b-albedo.g))*(1.0-smoothstep(0.31,0.48,luminance));"
        "float verticalSurface=1.0-smoothstep(0.18,0.55,abs(N.y));"
        "float wall=verticalSurface*smoothstep(0.42,0.56,luminance)*(1.0-smoothstep(0.09,0.22,chroma));"
        "vec2 wallUV=abs(N.x)>abs(N.z)?vWorldPosition.zy:vWorldPosition.xy;"
        "float plaster=0.5;float asphaltPatch=0.5;float foliageGrain=0.5;float surfaceHeight=0.0;"
        "if(wall>0.01){"
        "vec2 wallUV=abs(N.x)>abs(N.z)?vWorldPosition.zy:vWorldPosition.xy;"
        "float panelU=fract(wallUV.x/6.0);float panelV=fract(vWorldPosition.y/3.05);"
        "float jointU=1.0-smoothstep(0.0,0.022,min(panelU,1.0-panelU));"
        "float jointV=1.0-smoothstep(0.0,0.018,min(panelV,1.0-panelV));"
        "plaster=valueNoise(vWorldPosition*vec3(0.82,1.45,0.82));"
        "albedo*=1.0+(plaster-0.5)*0.105-jointU*0.045-jointV*0.055;"
        "surfaceHeight+=(plaster-0.5)*0.035;}"
        "if(asphalt>0.01){"
        "asphaltPatch=valueNoise(vWorldPosition*vec3(0.34,0.80,0.34));"
        "albedo*=1.0+(asphaltPatch-0.5)*0.075;"
        "surfaceHeight+=(asphaltPatch-0.5)*0.016;}"
        "if(vegetation>0.01){"
        "foliageGrain=hash31(floor(vWorldPosition*vec3(15.0,13.0,15.0)));"
        "albedo*=1.0+(foliageGrain-0.5)*0.13;}"
        "float characterSurface=(1.0-wall)*(1.0-asphalt)*(1.0-vegetation)*(1.0-glass);"
        "float skinMask=smoothstep(0.045,0.17,albedo.r-albedo.b)*smoothstep(0.015,0.13,albedo.g-albedo.b)*"
        "(1.0-smoothstep(0.32,0.53,luminance))*characterSurface;"
        "float hairMask=(1.0-smoothstep(0.10,0.30,luminance))*smoothstep(0.005,0.035,chroma)*"
        "characterSurface*(1.0-skinMask);"
        "float fabricMask=characterSurface*(1.0-skinMask)*(1.0-hairMask);"
        "float skinPores=valueNoise(vWorldPosition*vec3(58.0,76.0,58.0));"
        "float fabricWeave=0.5+0.5*sin(vWorldPosition.x*92.0)*sin(vWorldPosition.y*118.0);"
        "float hairFibres=0.5+0.5*sin((vWorldPosition.x*0.82+vWorldPosition.z*0.46+vWorldPosition.y*0.28)*185.0);"
        "albedo*=1.0+(skinPores-0.5)*0.040*skinMask+(fabricWeave-0.5)*0.032*fabricMask+"
        "(hairFibres-0.5)*0.052*hairMask;"
        "surfaceHeight+=(skinPores-0.5)*0.0045*skinMask+(fabricWeave-0.5)*0.003*fabricMask;"
        "if(wall>0.01||asphalt>0.01||vegetation>0.01){"
        "float broadGrain=hash31(floor(vWorldPosition*vec3(8.0,19.0,8.0)));"
        "float fineGrain=hash31(floor(vWorldPosition*vec3(43.0,71.0,43.0)));"
        "float grainStrength=0.025+0.060*asphalt+0.028*vegetation;"
        "albedo*=1.0+(broadGrain-0.5)*grainStrength*2.0+(fineGrain-0.5)*0.025;}"
        "vec3 dpdx=dFdx(vWorldPosition);vec3 dpdy=dFdy(vWorldPosition);"
        "vec3 r1=cross(dpdy,N);vec3 r2=cross(N,dpdx);float det=dot(dpdx,r1);"
        "vec3 surfaceGradient=(sign(det)*(dFdx(surfaceHeight)*r1+dFdy(surfaceHeight)*r2))/max(abs(det),0.00001);"
        "N=normalize(N-surfaceGradient*0.78);"
        "vec3 V=normalize(uCameraPosition-vWorldPosition);"
        "vec3 L=normalize(uSunDirection);vec3 H=normalize(L+V);"
        "float diffuse=max(dot(N,L),0.0);float hemisphere=clamp(0.5+0.5*N.y,0.0,1.0);"
        "float roughness=clamp(mix(0.91,0.24,glass)+wall*(plaster-0.5)*0.12+asphalt*(asphaltPatch-0.5)*0.08-"
        "uEnvironment.z*asphalt*0.56-skinMask*0.14-hairMask*0.28+fabricMask*0.025,0.12,0.98);"
        "float specularPower=mix(6.0,84.0,1.0-roughness);"
        "float specular=pow(max(dot(N,H),0.0),specularPower)*(0.018+0.22*glass+0.018*asphalt+"
        "skinMask*0.028+hairMask*0.042);"
        "float shadow=1.0;"
        "if(uShadowsEnabled>0.5){vec3 sc=vShadowPosition.xyz/max(vShadowPosition.w,0.00001);sc=sc*0.5+0.5;"
        "if(sc.x>0.002&&sc.x<0.998&&sc.y>0.002&&sc.y<0.998&&sc.z>0.0&&sc.z<1.0){"
        "vec2 texel=(1.0+uEnvironment.y*1.5+uEnvironment.w*1.2)/vec2(textureSize(uShadowMap,0));float bias=max(0.00055,0.0028*(1.0-diffuse));"
        "float litCenter=smoothstep(sc.z-bias-0.0008,sc.z-bias+0.0008,texture(uShadowMap,sc.xy).r);"
        "float litLeft=smoothstep(sc.z-bias-0.0008,sc.z-bias+0.0008,texture(uShadowMap,sc.xy-vec2(texel.x,0.0)).r);"
        "float litRight=smoothstep(sc.z-bias-0.0008,sc.z-bias+0.0008,texture(uShadowMap,sc.xy+vec2(texel.x,0.0)).r);"
        "float litUp=smoothstep(sc.z-bias-0.0008,sc.z-bias+0.0008,texture(uShadowMap,sc.xy+vec2(0.0,texel.y)).r);"
        "float litDown=smoothstep(sc.z-bias-0.0008,sc.z-bias+0.0008,texture(uShadowMap,sc.xy-vec2(0.0,texel.y)).r);"
        "shadow=litCenter*0.40+(litLeft+litRight+litUp+litDown)*0.15;}}"
        "vec3 ambient=uAmbientColor*mix(0.62,1.0,hemisphere)+"
        "mix(vec3(0.025,0.020,0.016),uSkyHorizon*0.11,hemisphere);"
        "float wetSpec=asphalt*uEnvironment.z*0.34;"
        "vec3 lit=albedo*(ambient+uSunColor*diffuse*mix(0.38,1.0,shadow))+vec3(specular+wetSpec*pow(max(dot(N,H),0.0),28.0))*mix(0.50,1.0,shadow);"
        "float skinBacklight=pow(max(dot(-N,L),0.0),2.0);"
        "lit+=albedo*vec3(1.0,0.42,0.27)*skinMask*skinBacklight*0.055;"
        "vec3 reflectedDirection=reflect(-V,N);"
        "float waterRipple=sin(vWorldPosition.x*0.43+vWorldPosition.z*0.31+uAtmosphere.w*6.2831)*0.025*uAtmosphere.z;"
        "reflectedDirection=normalize(reflectedDirection+vec3(uAtmosphere.x,waterRipple,uAtmosphere.y)*0.035);"
        "vec3 skyReflection=mix(uSkyHorizon,uSkyZenith,smoothstep(0.05,0.95,0.5+0.5*reflectedDirection.y));"
        "float wetReflection=asphalt*uEnvironment.z*(0.035+0.10*max(reflectedDirection.y,0.0));"
        "lit+=skyReflection*wetReflection*0.42;"
        "vec3 localLighting=vec3(0.0);"
        "for(int i=0;i<8;++i){vec4 source=uLocalLights[i];if(source.w>0.001){"
        "vec3 toLight=source.xyz-vWorldPosition;float d2=max(dot(toLight,toLight),0.01);"
        "vec3 localDirection=toLight*inversesqrt(d2);"
        "float attenuation=source.w/(1.0+0.055*d2+0.002*d2*d2);"
        "float localDiffuse=max(dot(N,localDirection),0.0);"
        "vec3 localHalf=normalize(localDirection+V);"
        "float localSpec=pow(max(dot(N,localHalf),0.0),24.0);"
        "localLighting+=albedo*vec3(1.0,0.72,0.43)*localDiffuse*attenuation*0.90;"
        "localLighting+=vec3(1.0,0.76,0.52)*localSpec*attenuation*0.16;}}"
        "lit+=localLighting;"
        "float fresnel=pow(1.0-max(dot(N,V),0.0),5.0)*glass;"
        "lit+=vec3(0.018,0.040,0.060)*fresnel;"
        "float warmSurface=smoothstep(0.10,0.28,albedo.r-albedo.b)*smoothstep(0.08,0.24,albedo.g-albedo.b);"
        "float night=1.0-uEnvironment.x;"
        "float litWindow=glass*night*(0.28+0.72*step(0.38,hash31(floor(vWorldPosition*vec3(0.38,0.75,0.38)))));"
        "float warmLamp=smoothstep(0.62,0.84,albedo.r)*smoothstep(0.50,0.78,albedo.g)*(1.0-smoothstep(0.68,0.88,albedo.b));"
        "lit+=vec3(1.0,0.58,0.28)*litWindow*0.92;"
        "lit+=vec3(1.0,0.72,0.42)*warmLamp*night*1.25;"
        "lit+=albedo*warmSurface*0.045;albedo=lit;}"
        "float fog=1.0-exp(-vFogDepth*uFogDensity*(1.0+uEnvironment.y*0.55));"
        "vec3 grade=pow(max(albedo,vec3(0.0)),vec3(0.94));"
        "grade=(grade-vec3(0.5))*1.08+vec3(0.5);"
        "float elevation=clamp(0.52+vViewHeight/max(vFogDepth,1.0)*1.65,0.0,1.0);"
        "vec3 sky=mix(uSkyHorizon,uSkyZenith,smoothstep(0.05,0.94,elevation));"
        "sky=mix(sky,uFogColor,uEnvironment.y*0.36+uEnvironment.w*0.12);"
        "float finalLuminance=dot(grade,vec3(0.2126,0.7152,0.0722));"
        "grade=mix(vec3(finalLuminance),grade,1.06);"
        "outColor=vec4(mix(grade,sky,clamp(fog,0.0,1.0)),vColor.a); }\n";
    glClearColor(0.55f,0.72f,0.82f,1.0f);
    gpu_chunks_.reserve(25);
    dynamic_boxes_.reserve(256);
    // Dynamic humanoids contain mostly tapered 720-vertex parts; reserve to that
    // realistic upper bound rather than the old 960-vertex-per-box worst case.
    // Keep spare dynamic vertex memory small; the batch grows only when needed.
    dynamic_vertices_.reserve(128U*576U*10U);
    hud_vertices_.reserve(36000U);
    control_vertices_.reserve(16000U);
    GLuint v=compile(GL_VERTEX_SHADER,vs);
    if(!v){__android_log_print(ANDROID_LOG_ERROR,"GlobalEngine","Vertex shader compilation failed");return false;}
    GLuint f=compile(GL_FRAGMENT_SHADER,fs);
    if(!f){
        // Keep a deliberately simple GLES 3 fallback for drivers that reject optional fog/color grading.
        static constexpr char fallback_fs[]=
            "#version 300 es\nprecision mediump float;in vec4 vColor;"
            "out vec4 outColor;void main(){outColor=vColor;}\n";
        __android_log_print(ANDROID_LOG_WARN,"GlobalEngine","Using simple fragment shader fallback");
        f=compile(GL_FRAGMENT_SHADER,fallback_fs);
    }
    if(!f){glDeleteShader(v);__android_log_print(ANDROID_LOG_ERROR,"GlobalEngine","No usable fragment shader");return false;}
    program_=glCreateProgram();
    if(!program_){glDeleteShader(v);glDeleteShader(f);return false;}
    glAttachShader(program_,v);glAttachShader(program_,f);
    glLinkProgram(program_);glDeleteShader(v);glDeleteShader(f);
    GLint linked=0;glGetProgramiv(program_,GL_LINK_STATUS,&linked);
    if(linked!=GL_TRUE){
        GLint log_size=0;glGetProgramiv(program_,GL_INFO_LOG_LENGTH,&log_size);
        std::string link_log(static_cast<std::size_t>(std::max(1,log_size)),'\0');
        glGetProgramInfoLog(program_,log_size,nullptr,link_log.data());
        __android_log_print(ANDROID_LOG_ERROR,"GlobalEngine","Program link failed: %s",link_log.c_str());
        glDeleteProgram(program_);program_=0;return false;
    }
    // Optional full-screen reconstruction pass. If a mobile driver rejects it,
    // the renderer retains the ordinary GLES linear blit as a safe fallback.
    static constexpr char upscale_vs[]=
        "#version 300 es\n"
        "out vec2 vUV;"
        "void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));"
        "vUV=p;gl_Position=vec4(p*2.0-1.0,0.0,1.0); }\n";
    static constexpr char upscale_fs[]=
        "#version 300 es\nprecision highp float;in vec2 vUV;"
        "uniform sampler2D uSceneTexture;uniform vec2 uTexelSize;uniform float uSharpness;"
        "out vec4 outColor;"
        "void main(){vec2 uv=clamp(vUV,uTexelSize*0.5,vec2(1.0)-uTexelSize*0.5);"
        "vec3 c=texture(uSceneTexture,uv).rgb;"
        "vec3 n=texture(uSceneTexture,uv+vec2(0.0,uTexelSize.y)).rgb;"
        "vec3 s=texture(uSceneTexture,uv-vec2(0.0,uTexelSize.y)).rgb;"
        "vec3 e=texture(uSceneTexture,uv+vec2(uTexelSize.x,0.0)).rgb;"
        "vec3 w=texture(uSceneTexture,uv-vec2(uTexelSize.x,0.0)).rgb;"
        "vec3 low=min(c,min(min(n,s),min(e,w)));"
        "vec3 high=max(c,max(max(n,s),max(e,w)));"
        "vec3 sharpened=c+(c-(n+s+e+w)*0.25)*uSharpness;"
        "sharpened=clamp(sharpened,low-vec3(0.02),high+vec3(0.02));"
        "outColor=vec4(sharpened,1.0);}\n";
    const GLuint upscale_v=compile(GL_VERTEX_SHADER,upscale_vs);
    const GLuint upscale_f=compile(GL_FRAGMENT_SHADER,upscale_fs);
    if(upscale_v&&upscale_f){
        upscale_program_=glCreateProgram();
        if(upscale_program_){
            glAttachShader(upscale_program_,upscale_v);
            glAttachShader(upscale_program_,upscale_f);
            glLinkProgram(upscale_program_);
            GLint upscale_linked=0;
            glGetProgramiv(upscale_program_,GL_LINK_STATUS,&upscale_linked);
            if(upscale_linked!=GL_TRUE){
                GLint log_size=0;
                glGetProgramiv(upscale_program_,GL_INFO_LOG_LENGTH,&log_size);
                std::string log(static_cast<std::size_t>(std::max(1,log_size)),'\0');
                glGetProgramInfoLog(upscale_program_,log_size,nullptr,log.data());
                __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
                    "Sharp upscale pass unavailable: %s",log.c_str());
                glDeleteProgram(upscale_program_);
                upscale_program_=0;
            }
        }
    }
    if(upscale_v)glDeleteShader(upscale_v);
    if(upscale_f)glDeleteShader(upscale_f);
    if(upscale_program_){
        upscale_scene_location_=glGetUniformLocation(upscale_program_,"uSceneTexture");
        upscale_texel_size_location_=glGetUniformLocation(upscale_program_,"uTexelSize");
        upscale_sharpness_location_=glGetUniformLocation(upscale_program_,"uSharpness");
        __android_log_print(ANDROID_LOG_INFO,"GlobalEngine","Edge-preserving upscale pass ready");
    }

    mvp_location_=glGetUniformLocation(program_,"uMVP");
    view_location_=glGetUniformLocation(program_,"uView");
    light_mvp_location_=glGetUniformLocation(program_,"uLightMVP");
    lighting_location_=glGetUniformLocation(program_,"uLightingEnabled");
    camera_position_location_=glGetUniformLocation(program_,"uCameraPosition");
    sun_direction_location_=glGetUniformLocation(program_,"uSunDirection");
    sun_color_location_=glGetUniformLocation(program_,"uSunColor");
    ambient_color_location_=glGetUniformLocation(program_,"uAmbientColor");
    fog_color_location_=glGetUniformLocation(program_,"uFogColor");
    sky_zenith_location_=glGetUniformLocation(program_,"uSkyZenith");
    sky_horizon_location_=glGetUniformLocation(program_,"uSkyHorizon");
    environment_location_=glGetUniformLocation(program_,"uEnvironment");
    atmosphere_location_=glGetUniformLocation(program_,"uAtmosphere");
    fog_density_location_=glGetUniformLocation(program_,"uFogDensity");
    local_lights_location_=glGetUniformLocation(program_,"uLocalLights[0]");
    shadow_map_location_=glGetUniformLocation(program_,"uShadowMap");
    shadows_enabled_location_=glGetUniformLocation(program_,"uShadowsEnabled");

    static constexpr char shadow_vs[]=
        "#version 300 es\n"
        "layout(location=0) in vec3 aPosition;layout(location=2) in vec4 aColor;"
        "uniform mat4 uShadowMVP;uniform vec4 uAtmosphere;out float vAlpha;"
        "void main(){float foliage=smoothstep(0.07,0.15,aColor.g-aColor.r)*smoothstep(0.24,0.32,aColor.g)*(1.0-smoothstep(0.30,0.45,aColor.r));"
        "float sway=sin(aPosition.x*0.43+aPosition.z*0.37+uAtmosphere.w*6.2831853);"
        "float amplitude=min(0.075,uAtmosphere.z*0.0065);"
        "vec3 position=aPosition+vec3(uAtmosphere.x*sway*amplitude*foliage,0.0,"
        "uAtmosphere.y*sway*amplitude*0.55*foliage);"
        "gl_Position=uShadowMVP*vec4(position,1.0);vAlpha=aColor.a;}\n";
    static constexpr char shadow_fs[]=
        "#version 300 es\nprecision highp float;in float vAlpha;"
        "void main(){if(vAlpha<0.99)discard;}\n";
    const GLuint shadow_v=compile(GL_VERTEX_SHADER,shadow_vs);
    const GLuint shadow_f=compile(GL_FRAGMENT_SHADER,shadow_fs);
    if(shadow_v&&shadow_f){
        shadow_program_=glCreateProgram();
        if(shadow_program_){
            glAttachShader(shadow_program_,shadow_v);
            glAttachShader(shadow_program_,shadow_f);
            glLinkProgram(shadow_program_);
            GLint shadow_linked=0;
            glGetProgramiv(shadow_program_,GL_LINK_STATUS,&shadow_linked);
            if(shadow_linked!=GL_TRUE){
                GLint log_size=0;
                glGetProgramiv(shadow_program_,GL_INFO_LOG_LENGTH,&log_size);
                std::string log(static_cast<std::size_t>(std::max(1,log_size)),'\0');
                glGetProgramInfoLog(shadow_program_,log_size,nullptr,log.data());
                __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
                    "Shadow program unavailable: %s",log.c_str());
                glDeleteProgram(shadow_program_);
                shadow_program_=0;
            }
        }
    }
    if(shadow_v)glDeleteShader(shadow_v);
    if(shadow_f)glDeleteShader(shadow_f);
    if(shadow_program_){
        shadow_mvp_location_=glGetUniformLocation(shadow_program_,"uShadowMVP");
        shadow_atmosphere_location_=glGetUniformLocation(shadow_program_,"uAtmosphere");
    }

    glGenBuffers(1,&dynamic_vertex_buffer_);
    glGenBuffers(1,&hud_vertex_buffer_);
    glGenBuffers(1,&control_vertex_buffer_);
    gpu_chunks_.reserve(25U);
    dynamic_boxes_.reserve(640U);

    if(shadow_program_&&shadow_mvp_location_>=0&&shadow_atmosphere_location_>=0&&
       light_mvp_location_>=0&&shadow_map_location_>=0&&shadows_enabled_location_>=0){
        glGenTextures(1,&shadow_depth_texture_);
        glBindTexture(GL_TEXTURE_2D,shadow_depth_texture_);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,shadow_map_size_,shadow_map_size_,0,
            GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_NONE);
        glGenFramebuffers(1,&shadow_framebuffer_);
        glBindFramebuffer(GL_FRAMEBUFFER,shadow_framebuffer_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,
            shadow_depth_texture_,0);
        const GLenum no_color_buffers=GL_NONE;
        glDrawBuffers(1,&no_color_buffers);
        glReadBuffer(GL_NONE);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
            __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
                "Shadow map framebuffer unavailable; using unshadowed lighting");
            glDeleteFramebuffers(1,&shadow_framebuffer_);
            glDeleteTextures(1,&shadow_depth_texture_);
            shadow_framebuffer_=0;
            shadow_depth_texture_=0;
        }else{
            __android_log_print(ANDROID_LOG_INFO,"GlobalEngine",
                "Directional shadow map ready: %dx%d",shadow_map_size_,shadow_map_size_);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
    }else{
        __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
            "Directional shadows disabled before framebuffer: program=%u uniforms=%d/%d/%d/%d",
            shadow_program_,shadow_mvp_location_,light_mvp_location_,
            shadow_map_location_,shadows_enabled_location_);
    }
    // Shadow mapping is optional on mobile GPUs. Drain setup errors and keep the
    // regular renderer usable when the depth target cannot be allocated.
    if(shadow_framebuffer_==0||shadow_depth_texture_==0){
        __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
            "Directional shadows inactive; contact shadows remain enabled");
        GLenum optional_error=GL_NO_ERROR;
        while((optional_error=glGetError())!=GL_NO_ERROR){
            __android_log_print(ANDROID_LOG_WARN,"GlobalEngine",
                "Ignoring optional shadow setup error: 0x%x",static_cast<unsigned>(optional_error));
        }
    }
    glEnable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    const GLenum error=glGetError();
    if(dynamic_vertex_buffer_==0||hud_vertex_buffer_==0||control_vertex_buffer_==0||
       mvp_location_<0||view_location_<0||error!=GL_NO_ERROR){
        __android_log_print(ANDROID_LOG_ERROR,"GlobalEngine",
            "Renderer resource setup failed: buffers=%u/%u/%u uniforms=%d/%d glError=0x%x",
            dynamic_vertex_buffer_,hud_vertex_buffer_,control_vertex_buffer_,
            mvp_location_,view_location_,static_cast<unsigned>(error));
        return false;
    }
    __android_log_print(ANDROID_LOG_INFO,"GlobalEngine","GLES renderer initialized successfully");
    return true;
}
void GlesRenderer::resize(int w,int h){
    destroy_scene_target();
    width_=w>0?w:1;height_=h>0?h:1;glViewport(0,0,width_,height_);
    hud_cached_width_=0;hud_cached_height_=0;
}
void GlesRenderer::upload_chunk(const WorldChunk&src,GpuChunk&dst,bool high_detail){
    dst.x=src.x;dst.z=src.z;
    const std::vector<Box>&boxes=high_detail?src.high_detail_boxes:src.low_detail_boxes;
    GLuint&buffer=high_detail?dst.high_buffer:dst.low_buffer;
    GLsizei&count=high_detail?dst.high_count:dst.low_count;
    std::vector<float>vertices;
    std::size_t required_vertices=0;
    for(const Box&box:boxes)required_vertices+=geometry_vertex_count(box,high_detail);
    vertices.reserve(required_vertices*10U);
    for(const Box&b:boxes)append_box(vertices,b,high_detail);
    if(!buffer)glGenBuffers(1,&buffer);
    if(!buffer){count=0;return;}
    glBindBuffer(GL_ARRAY_BUFFER,buffer);
    glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(vertices.size()*sizeof(float)),
        vertices.data(),GL_STATIC_DRAW);
    count=static_cast<GLsizei>(vertices.size()/10U);
}
void GlesRenderer::draw_hud(const CityWorld&world,const CameraState&camera){
    const int distance=std::max(0,static_cast<int>(world.mission_distance()+0.5f));
    const bool complete=world.mission_completed();
    const int stage=static_cast<int>(world.mission_stage());
    const int time_minute=static_cast<int>(world.environment().time_of_day_hours*60.0f);
    const int weather=static_cast<int>(world.environment().weather);
    const int vehicle_speed=static_cast<int>(world.vehicle_speed_kph()+0.5f);
    const int wanted=static_cast<int>(world.wanted_level());
    const int police_distance=std::max(0,static_cast<int>(world.police_distance()+0.5f));
    const bool in_vehicle=world.player_in_vehicle(),police=world.police_active();
    const bool arrested=world.police_arrested_recently();
    const int combat_hits=static_cast<int>(world.combat_hit_count());
    const int measured_fps=static_cast<int>(adaptive_quality_.frames_per_second()+0.5f);
    const int fps_bucket=measured_fps>0?((measured_fps+2)/5)*5:0;
    const int quality_level=adaptive_quality_.level();
    const int resolution_percent=static_cast<int>(current_render_scale_*100.0f+0.5f);
    const char* combat_status=world.combat_feedback();
    const char* prompt=world.interaction_prompt();
    std::uint32_t prompt_hash=2166136261U;
    for(const char*ch=prompt;*ch!='\0';++ch){
        prompt_hash^=static_cast<std::uint32_t>(static_cast<unsigned char>(*ch));
        prompt_hash*=16777619U;
    }
    for(const char*ch=combat_status;*ch!='\0';++ch){
        prompt_hash^=static_cast<std::uint32_t>(static_cast<unsigned char>(*ch));
        prompt_hash*=16777619U;
    }
    const float cinematic_time=world.cinematic_time();
    const int cinematic_phase=!world.cinematic_active()?-1:
        (cinematic_time<2.2f?0:(cinematic_time<4.5f?1:(cinematic_time<6.8f?2:3)));
    if(hud_cached_width_!=width_||hud_cached_height_!=height_||
       hud_cached_distance_!=distance||hud_cached_complete_!=complete||hud_cached_stage_!=stage||
       hud_cached_story_beat_!=static_cast<int>(world.story_beat())||
       hud_cached_minute_!=time_minute||hud_cached_weather_!=weather||
       hud_cached_cinematic_phase_!=cinematic_phase||
       hud_cached_dialogue_event_!=static_cast<int>(world.voice_event_id())||
       hud_cached_vehicle_speed_!=vehicle_speed||hud_cached_wanted_!=wanted||
       hud_cached_police_distance_!=police_distance||hud_cached_in_vehicle_!=in_vehicle||
       hud_cached_police_!=police||hud_cached_prompt_hash_!=prompt_hash||
       hud_cached_combat_hits_!=combat_hits||hud_cached_arrest_!=arrested||
       hud_cached_fps_!=fps_bucket||hud_cached_quality_level_!=quality_level||
       hud_cached_resolution_percent_!=resolution_percent||
       hud_cached_camera_mode_!=(camera.settings_open?2:(camera.first_person?1:0))){
        hud_vertices_.clear();
        hud_vertices_.reserve(36000);
        auto add_vertex=[&](float px,float py,const Color&color){
            const float x=2.0f*px/static_cast<float>(width_)-1.0f;
            const float y=1.0f-2.0f*py/static_cast<float>(height_);
            hud_vertices_.insert(hud_vertices_.end(),{x,y,0.0f,0.0f,0.0f,1.0f,color.r,color.g,color.b,color.a});
        };
        auto rect=[&](float x,float y,float w,float h,const Color&color){
            add_vertex(x,y,color);add_vertex(x+w,y,color);add_vertex(x+w,y+h,color);
            add_vertex(x,y,color);add_vertex(x+w,y+h,color);add_vertex(x,y+h,color);
        };
        const float panel_width=std::min(static_cast<float>(width_-24),520.0f);
        const float panel_height=in_vehicle?292.0f:258.0f;
        const float scale=std::max(1.0f,std::min(2.2f,
            std::min(static_cast<float>(width_)/560.0f,static_cast<float>(height_)/340.0f)));
        if(world.cinematic_active()){
            rect(0,0,static_cast<float>(width_),24.0f,{0.005f,0.008f,0.012f,0.88f});
            rect(0,static_cast<float>(height_)-24.0f,static_cast<float>(width_),24.0f,
                {0.005f,0.008f,0.012f,0.88f});
        }
        rect(12,12,panel_width,panel_height,{0.025f,0.055f,0.075f,0.90f});
        rect(12,12,5,panel_height,complete?Color{0.20f,0.86f,0.36f,1}:Color{0.05f,0.76f,0.92f,1});
        const Color white{0.91f,0.95f,0.96f,1};
        const Color muted{0.60f,0.76f,0.81f,1};
        auto draw_text=[&](const char*text,float x,float y,const Color&color){
            for(const char*ch=text;*ch!='\0';++ch){
                if(*ch==' '){x+=6.0f*scale;continue;}
                int index=-1;
                if(*ch>='A'&&*ch<='Z')index=static_cast<int>(*ch-'A');
                else if(*ch>='0'&&*ch<='9')index=26+static_cast<int>(*ch-'0');
                if(index>=0){
                    for(int row=0;row<7;++row)for(int col=0;col<5;++col){
                        if((kFont[index][row]&(1U<<static_cast<unsigned>(4-col)))!=0U)
                            rect(x+static_cast<float>(col)*scale,y+static_cast<float>(row)*scale,
                                scale*0.82f,scale*0.82f,color);
                    }
                }
                x+=6.0f*scale;
            }
        };
        char distance_line[32]{};
        std::snprintf(distance_line,sizeof(distance_line),"DISTANCIA %03d M",distance);
        draw_text("GLOBAL CITY CAPITULO 01",27,24,white);
        if(stage==0){
            draw_text("BUSCA COCHE AZUL",27,51,white);
            draw_text(distance_line,27,78,white);
        }else if(stage==1){
            draw_text("PAQUETE RECOGIDO",27,51,white);
            draw_text("VE A LA ENTREGA",27,78,white);
        }else if(stage==2){
            draw_text("ENTREGA REALIZADA",27,51,white);
            draw_text("ESPERA LA RESPUESTA",27,78,white);
        }else if(stage==3){
            draw_text("ENCUENTRA A MARA",27,51,white);
            draw_text(distance_line,27,78,white);
        }else if(stage==4){
            draw_text("RECUPERA LA CAJA NEGRA",27,51,white);
            draw_text(distance_line,27,78,white);
        }else if(stage==5){
            draw_text("LLEGA AL REFUGIO",27,51,white);
            draw_text(distance_line,27,78,white);
        }else if(stage==6){
            draw_text("BUSCA EL TRANSMISOR",27,51,white);
            draw_text(distance_line,27,78,white);
        }else{
            draw_text("CAPITULO 01 COMPLETADO",27,51,white);
            draw_text("RUTA TERMINADA",27,78,white);
        }
        draw_text(world.story_caption(),27,105,muted);
        draw_text(world.mission_instruction(),27,132,white);
        draw_text("JOYSTICK IZQ  CAMARA DER",27,159,muted);
        const int hour_value=(time_minute/60)%24;
        const int minute_value=time_minute%60;
        char environment_line[48]{};
        const int temperature=static_cast<int>(world.environment().temperature_c+0.5f);
        std::snprintf(environment_line,sizeof(environment_line),"HORA %02d %02d %s %02d C",
            hour_value,minute_value,world.weather_name(),temperature);
        draw_text(environment_line,27,188,muted);
        if(world.dialogue_active())draw_text(world.dialogue_caption(),27,214,white);
        else draw_text(world.interaction_prompt(),27,214,white);
        if(in_vehicle){
            char speed_line[40]{};
            std::snprintf(speed_line,sizeof(speed_line),"VELOCIDAD %03d KMH",vehicle_speed);
            draw_text(speed_line,27,241,white);
            char wanted_line[52]{};
            if(police)std::snprintf(wanted_line,sizeof(wanted_line),"BUSCADO %d/3 POLICIA %03d M",wanted,police_distance);
            else std::snprintf(wanted_line,sizeof(wanted_line),"BUSCADO %d/3",wanted);
            draw_text(wanted_line,27,267,wanted>0?Color{1.0f,0.66f,0.28f,1}:muted);
        }else{
            draw_text(*combat_status?combat_status:"PUÑO: BOTON NARANJA  SPACE",27,241,
                *combat_status?Color{1.0f,0.76f,0.30f,1}:muted);
        }
        if(arrested)draw_text("POLICIA: TE HAN DETENIDO",27,267,Color{1.0f,0.55f,0.30f,1});
        if(camera.settings_open){
            const float panel_w=std::min(420.0f,static_cast<float>(width_)-32.0f);
            const float panel_h=350.0f;
            const float panel_x=(static_cast<float>(width_)-panel_w)*0.5f;
            const float panel_y=(static_cast<float>(height_)-panel_h)*0.5f;
            rect(panel_x,panel_y,panel_w,panel_h,{0.012f,0.028f,0.040f,0.97f});
            rect(panel_x,panel_y,panel_w,5.0f,{0.05f,0.76f,0.92f,1.0f});
            draw_text("CONFIGURACION",panel_x+22.0f,panel_y+24.0f,white);
            draw_text("MODO DE CAMARA",panel_x+22.0f,panel_y+58.0f,muted);
            const VirtualButtonLayout first=virtual_first_person_button_layout(width_,height_);
            const VirtualButtonLayout third=virtual_third_person_button_layout(width_,height_);
            rect(panel_x+18.0f,first.center_y-first.radius*0.48f,panel_w-36.0f,first.radius*0.96f,
                camera.first_person?Color{0.05f,0.38f,0.42f,1.0f}:Color{0.10f,0.15f,0.18f,1.0f});
            rect(panel_x+18.0f,third.center_y-third.radius*0.48f,panel_w-36.0f,third.radius*0.96f,
                !camera.first_person?Color{0.05f,0.38f,0.42f,1.0f}:Color{0.10f,0.15f,0.18f,1.0f});
            draw_text("PRIMERA PERSONA",panel_x+32.0f,first.center_y-3.5f*scale,white);
            draw_text("TERCERA PERSONA",panel_x+32.0f,third.center_y-3.5f*scale,white);
            draw_text("GUARDADO AUTOMATICO · SIN ZOOM",panel_x+22.0f,panel_y+panel_h-22.0f,muted);
        }
        char performance_line[48]{};
        std::snprintf(performance_line,sizeof(performance_line),"FPS %02d Q %d RES %03d",
            fps_bucket,quality_level,resolution_percent);
        const float performance_y=12.0f+panel_height+6.0f;
        rect(12.0f,performance_y,190.0f,23.0f,{0.025f,0.055f,0.075f,0.88f});
        draw_text(performance_line,20.0f,performance_y+7.0f,muted);
        hud_cached_width_=width_;hud_cached_height_=height_;
        hud_cached_distance_=distance;hud_cached_complete_=complete;hud_cached_stage_=stage;
        hud_cached_story_beat_=static_cast<int>(world.story_beat());
        hud_cached_minute_=time_minute;hud_cached_weather_=weather;
        hud_cached_cinematic_phase_=cinematic_phase;
        hud_cached_dialogue_event_=static_cast<int>(world.voice_event_id());
        hud_cached_vehicle_speed_=vehicle_speed;hud_cached_wanted_=wanted;
        hud_cached_police_distance_=police_distance;hud_cached_in_vehicle_=in_vehicle;
        hud_cached_police_=police;
        hud_cached_combat_hits_=combat_hits;hud_cached_arrest_=arrested;
        hud_cached_fps_=fps_bucket;hud_cached_quality_level_=quality_level;
        hud_cached_resolution_percent_=resolution_percent;
         hud_cached_camera_mode_=camera.settings_open?2:(camera.first_person?1:0);
        hud_cached_prompt_hash_=prompt_hash;
        hud_vertex_count_=static_cast<GLsizei>(hud_vertices_.size()/10U);
        glBindBuffer(GL_ARRAY_BUFFER,hud_vertex_buffer_);
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(hud_vertices_.size()*sizeof(float)),
            hud_vertices_.data(),GL_STATIC_DRAW);
    }
    const Mat4 hud_matrix=identity();
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glUseProgram(program_);
    glUniformMatrix4fv(mvp_location_,1,GL_FALSE,hud_matrix.v.data());
    glUniformMatrix4fv(view_location_,1,GL_FALSE,hud_matrix.v.data());
    glUniform1f(lighting_location_,0.0f);
    glBindBuffer(GL_ARRAY_BUFFER,hud_vertex_buffer_);attributes();
    if(hud_vertex_count_>0)glDrawArrays(GL_TRIANGLES,0,hud_vertex_count_);

    // Fixed-position virtual stick on the left; right half remains a free-look drag area.
    control_vertices_.clear();
    control_vertices_.reserve(16000U);
    auto add_control_vertex=[&](float px,float py,const Color&color){
        const float x=2.0f*px/static_cast<float>(width_)-1.0f;
        const float y=1.0f-2.0f*py/static_cast<float>(height_);
        control_vertices_.insert(control_vertices_.end(),{x,y,0.0f,0.0f,0.0f,1.0f,color.r,color.g,color.b,color.a});
    };
    auto disk=[&](float cx,float cy,float radius,const Color&color){
        constexpr int segments=32;
        for(int i=0;i<segments;++i){
            const float a0=6.28318530718f*static_cast<float>(i)/segments;
            const float a1=6.28318530718f*static_cast<float>(i+1)/segments;
            add_control_vertex(cx,cy,color);
            add_control_vertex(cx+std::cos(a0)*radius,cy+std::sin(a0)*radius,color);
            add_control_vertex(cx+std::cos(a1)*radius,cy+std::sin(a1)*radius,color);
        }
    };
    auto control_rect=[&](float x,float y,float w,float h,const Color&color){
        add_control_vertex(x,y,color);add_control_vertex(x+w,y,color);add_control_vertex(x+w,y+h,color);
        add_control_vertex(x,y,color);add_control_vertex(x+w,y+h,color);add_control_vertex(x,y+h,color);
    };
    // Compact top-down minimap: road grid, building blocks, player and current objective.
    if(width_>=700&&height_>=360){
        const float map_size=std::max(86.0f,std::min(118.0f,static_cast<float>(height_)*0.22f));
        const float map_x=static_cast<float>(width_)-map_size-14.0f,map_y=14.0f;
        const float inset=5.0f,map_left=map_x+inset,map_top=map_y+inset;
        const float map_inner=map_size-inset*2.0f,map_cx=map_x+map_size*0.5f,map_cy=map_y+map_size*0.5f;
        const float map_scale=map_inner/96.0f;
        const Vec3 position=world.render_player_position();
        control_rect(map_x-2.0f,map_y-2.0f,map_size+4.0f,map_size+4.0f,{0.72f,0.84f,0.84f,0.26f});
        control_rect(map_x,map_y,map_size,map_size,{0.025f,0.055f,0.065f,0.92f});
        control_rect(map_left,map_top,map_inner,map_inner,{0.16f,0.25f,0.18f,0.98f});
        auto clipped_map_rect=[&](float x,float y,float w,float h,const Color&color){
            const float left=std::max(map_left,x),top=std::max(map_top,y);
            const float right=std::min(map_left+map_inner,x+w),bottom=std::min(map_top+map_inner,y+h);
            if(right>left&&bottom>top)control_rect(left,top,right-left,bottom-top,color);
        };
        const int base_x=static_cast<int>(std::floor(position.x/32.0f));
        const int base_z=static_cast<int>(std::floor(position.z/32.0f));
        for(int ix=-3;ix<=3;++ix)for(int iz=-3;iz<=3;++iz){
            const float building_x=(static_cast<float>(base_x+ix)*32.0f)+16.0f;
            const float building_z=(static_cast<float>(base_z+iz)*32.0f)+16.0f;
            const float px=map_cx+(building_x-position.x)*map_scale;
            const float py=map_cy+(building_z-position.z)*map_scale;
            const Color block=((ix+iz)&1)==0?Color{0.31f,0.38f,0.27f,1}:Color{0.36f,0.39f,0.28f,1};
            clipped_map_rect(px-4.5f*map_scale,py-4.5f*map_scale,
                9.0f*map_scale,9.0f*map_scale,block);
        }
        const Color road_color{0.23f,0.27f,0.29f,1};
        for(int i=-3;i<=3;++i){
            const float road_x=static_cast<float>(base_x+i)*32.0f;
            const float road_z=static_cast<float>(base_z+i)*32.0f;
            const float px=map_cx+(road_x-position.x)*map_scale;
            const float py=map_cy+(road_z-position.z)*map_scale;
            clipped_map_rect(px-4.0f*map_scale,map_top,8.0f*map_scale,map_inner,road_color);
            clipped_map_rect(map_left,py-4.0f*map_scale,map_inner,8.0f*map_scale,road_color);
        }
        const Vec3&objective=world.mission_target();
        float target_dx=(objective.x-position.x)*map_scale;
        float target_dz=(objective.z-position.z)*map_scale;
        const float edge=map_inner*0.5f-6.0f;
        const float max_component=std::max(std::abs(target_dx),std::abs(target_dz));
        if(max_component>edge){const float factor=edge/max_component;target_dx*=factor;target_dz*=factor;}
        const Color objective_color=world.mission_completed()?Color{0.22f,0.92f,0.40f,1}:Color{0.08f,0.88f,1.0f,1};
        disk(map_cx+target_dx,map_cy+target_dz,4.1f,objective_color);
        disk(map_cx,map_cy,4.2f,{0.94f,0.97f,0.98f,1});
        disk(map_cx,map_cy,2.3f,{0.12f,0.42f,0.95f,1});
        if(world.police_active()){
            const Vec3&police_pos=world.police_position();
            float police_x=(police_pos.x-position.x)*map_scale;
            float police_z=(police_pos.z-position.z)*map_scale;
            const float police_edge=map_inner*0.5f-6.0f;
            const float police_max=std::max(std::abs(police_x),std::abs(police_z));
            if(police_max>police_edge){const float factor=police_edge/police_max;police_x*=factor;police_z*=factor;}
            disk(map_cx+police_x,map_cy+police_z,3.1f,{0.98f,0.13f,0.10f,1});
        }
    }
    const VirtualStickLayout stick=virtual_stick_layout(width_,height_);
    const float base_x=stick.center_x;
    const float base_y=stick.center_y;
    const float radius=stick.radius;
    const float active=camera.joystick_active?1.0f:0.0f;
    // Large fixed-base pad with a bright rim, recessed track and raised thumb cap.
    disk(base_x,base_y+radius*0.055f,radius*1.14f,{0.005f,0.018f,0.026f,0.25f});
    disk(base_x,base_y,radius*1.06f,{0.53f,0.76f,0.82f,0.16f+0.12f*active});
    disk(base_x,base_y,radius*0.96f,{0.012f,0.045f,0.060f,0.64f});
    disk(base_x,base_y,radius*0.77f,{0.14f,0.31f,0.37f,0.40f});
    disk(base_x,base_y,radius*0.58f,{0.055f,0.13f,0.17f,0.22f});
    const float knob_x=base_x+camera.stick_knob_x*radius*0.66f;
    const float knob_y=base_y+camera.stick_knob_y*radius*0.66f;
    disk(knob_x,knob_y+radius*0.045f,radius*0.45f,{0.0f,0.015f,0.022f,0.36f});
    disk(knob_x,knob_y,radius*0.405f,{0.70f,0.88f,0.92f,0.74f+0.18f*active});
    disk(knob_x,knob_y-radius*0.035f,radius*0.31f,{0.24f,0.47f,0.53f,0.72f});
    disk(knob_x-radius*0.06f,knob_y-radius*0.095f,radius*0.075f,{0.88f,0.96f,0.98f,0.52f});
    // A small camera hint on the right: drag anywhere on that half to orbit.
    const float cam_x=static_cast<float>(width_)*0.84f,cam_y=static_cast<float>(height_)*0.79f;
    disk(cam_x,cam_y,13.0f,{0.025f,0.07f,0.09f,0.20f});
    disk(cam_x,cam_y,5.0f,{0.78f,0.91f,0.94f,0.38f});
    // Separate context-action and melee buttons so one finger never triggers both.
    const VirtualButtonLayout settings_button=virtual_settings_button_layout(width_,height_);
    disk(settings_button.center_x,settings_button.center_y,settings_button.radius*1.08f,
        {0.005f,0.018f,0.026f,0.34f});
    disk(settings_button.center_x,settings_button.center_y,settings_button.radius*0.94f,
        camera.settings_open?Color{0.05f,0.55f,0.62f,0.94f}:Color{0.035f,0.11f,0.14f,0.80f});
    control_rect(settings_button.center_x-settings_button.radius*0.40f,
        settings_button.center_y-settings_button.radius*0.20f,settings_button.radius*0.80f,2.5f,
        {0.86f,0.95f,0.96f,0.95f});
    control_rect(settings_button.center_x-settings_button.radius*0.40f,
        settings_button.center_y,settings_button.radius*0.80f,2.5f,{0.86f,0.95f,0.96f,0.95f});
    control_rect(settings_button.center_x-settings_button.radius*0.40f,
        settings_button.center_y+settings_button.radius*0.20f,settings_button.radius*0.80f,2.5f,
        {0.86f,0.95f,0.96f,0.95f});
    if(!camera.settings_open){
    const VirtualButtonLayout action_button=virtual_action_button_layout(width_,height_);
    const float action_x=action_button.center_x,action_y=action_button.center_y;
    const float action_radius=action_button.radius;
    disk(action_x,action_y+2.0f,action_radius*1.08f,{0.005f,0.018f,0.026f,0.30f});
    disk(action_x,action_y,action_radius*0.96f,{0.10f,0.34f,0.40f,0.78f});
    disk(action_x,action_y,action_radius*0.70f,{0.60f,0.84f,0.86f,0.80f});
    disk(action_x,action_y,action_radius*0.48f,{0.035f,0.10f,0.12f,0.92f});
    if(!world.player_in_vehicle()){
        const VirtualButtonLayout jump_button=virtual_jump_button_layout(width_,height_);
        const float jx=jump_button.center_x,jy=jump_button.center_y,jr=jump_button.radius;
        disk(jx,jy+2.0f,jr*1.10f,{0.005f,0.018f,0.026f,0.34f});
        disk(jx,jy,jr*0.98f,{0.17f,0.48f,0.31f,0.82f});
        disk(jx,jy,jr*0.70f,{0.72f,0.91f,0.75f,0.88f});
        control_rect(jx-jr*0.31f,jy-jr*0.10f,jr*0.18f,jr*0.35f,{0.035f,0.18f,0.10f,0.95f});
        control_rect(jx+jr*0.13f,jy-jr*0.10f,jr*0.18f,jr*0.35f,{0.035f,0.18f,0.10f,0.95f});
        control_rect(jx-jr*0.21f,jy-jr*0.25f,jr*0.42f,jr*0.15f,{0.035f,0.18f,0.10f,0.95f});
        const VirtualButtonLayout combat_button=virtual_combat_button_layout(width_,height_);
        const float cx=combat_button.center_x,cy=combat_button.center_y,cr=combat_button.radius;
        const Color combat_color=world.player_combat_ready()?Color{0.96f,0.43f,0.12f,0.88f}:
            Color{0.38f,0.24f,0.18f,0.72f};
        disk(cx,cy+2.0f,cr*1.10f,{0.005f,0.018f,0.026f,0.34f});
        disk(cx,cy,cr*0.98f,combat_color);
        disk(cx,cy,cr*0.72f,{0.20f,0.075f,0.035f,0.90f});
        control_rect(cx-cr*0.42f,cy-cr*0.16f,cr*0.22f,cr*0.42f,{1.0f,0.89f,0.76f,0.94f});
        control_rect(cx-cr*0.17f,cy-cr*0.27f,cr*0.22f,cr*0.52f,{1.0f,0.89f,0.76f,0.94f});
        control_rect(cx+cr*0.08f,cy-cr*0.23f,cr*0.22f,cr*0.48f,{1.0f,0.89f,0.76f,0.94f});
    }
    }
    glBindBuffer(GL_ARRAY_BUFFER,control_vertex_buffer_);
    glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(control_vertices_.size()*sizeof(float)),
        control_vertices_.data(),GL_STREAM_DRAW);
    attributes();
    if(!control_vertices_.empty())
        glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(control_vertices_.size()/10U));
    glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
}
void GlesRenderer::render(const CityWorld&world,const CameraState&camera){
    if(!program_||!dynamic_vertex_buffer_||!hud_vertex_buffer_)return;
    const float desired_scale=AdaptiveQualityController::resolution_scale(adaptive_quality_.level());
    int render_width=width_,render_height=height_;
    bool scene_target_active=false;
    if(desired_scale<0.999f&&scene_scaling_supported_){
        render_width=std::max(2,static_cast<int>(static_cast<float>(width_)*desired_scale))&~1;
        render_height=std::max(2,static_cast<int>(static_cast<float>(height_)*desired_scale))&~1;
        scene_target_active=ensure_scene_target(render_width,render_height);
    }
    if(scene_target_active){
        glBindFramebuffer(GL_FRAMEBUFFER,scene_framebuffer_);
        glViewport(0,0,render_width,render_height);
        current_render_scale_=desired_scale;
    }else{
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,width_,height_);
        current_render_scale_=1.0f;
    }
    const Vec3 player=world.render_player_position();
    Vec3 target{player.x,1.0f+player.y*0.62f,player.z};
    Vec3 eye{};
    if(camera.first_person&&!world.player_in_vehicle()){
        eye={player.x-std::sin(camera.yaw)*0.24f,player.y+1.62f,
             player.z-std::cos(camera.yaw)*0.24f};
        target={eye.x-std::sin(camera.yaw)*12.0f,
                eye.y+std::sin(camera.pitch-0.46f)*12.0f,
                eye.z-std::cos(camera.yaw)*12.0f};
    }else{
        const float horizontal=camera.distance*std::cos(camera.pitch);
        eye={target.x+std::sin(camera.yaw)*horizontal,
            target.y+std::sin(camera.pitch)*camera.distance,
            target.z+std::cos(camera.yaw)*horizontal};
    }
    if(!camera.first_person||world.player_in_vehicle()){
        const Vec3 arm=eye-target;
        const float desired=std::sqrt(arm.x*arm.x+arm.y*arm.y+arm.z*arm.z);
        if(desired>1.0e-4f){
            const Vec3 direction{arm.x/desired,arm.y/desired,arm.z/desired};
            float safe_distance=desired;
            const auto&camera_chunks=world.active_chunks();
            for(const WorldChunk&chunk:camera_chunks){
                const float dx=chunk.center_x-target.x,dz=chunk.center_z-target.z;
                const float reach=desired+chunk.bounds_radius;
                if(dx*dx+dz*dz>reach*reach)continue;
                for(const Box&box:chunk.collision_boxes){
                    const CameraObstacleAabb obstacle{
                        box.center.x-box.half_extent.x,box.center.x+box.half_extent.x,
                        box.center.y-box.half_extent.y,box.center.y+box.half_extent.y,
                        box.center.z-box.half_extent.z,box.center.z+box.half_extent.z};
                    safe_distance=clip_camera_arm(target.x,target.y,target.z,
                        direction.x,direction.y,direction.z,safe_distance,obstacle);
                }
            }
            eye=target+direction*safe_distance;
        }
    }
    const Mat4 view=look_at(eye,target);
    const Mat4 vp=multiply(perspective(.92f,static_cast<float>(width_)/static_cast<float>(height_),.1f,360.0f),view);
    const auto planes=extract_planes(vp);
    const auto&chunks=world.active_chunks();
    // Chunk streaming evicts CPU sectors; mirror that eviction in the GPU cache so
    // long drives through the 6144x6144 world cannot accumulate stale VBOs.
    for(auto it=gpu_chunks_.begin();it!=gpu_chunks_.end();){
        const bool resident=std::any_of(chunks.begin(),chunks.end(),[&](const WorldChunk&chunk){
            return chunk.x==it->x&&chunk.z==it->z;
        });
        if(!resident){
            if(it->high_buffer)glDeleteBuffers(1,&it->high_buffer);
            if(it->low_buffer)glDeleteBuffers(1,&it->low_buffer);
            it=gpu_chunks_.erase(it);
        }else ++it;
    }
    // Each sector keeps only the LOD currently selected by distance. This avoids
    // retaining two full VBO copies for all 25 resident chunks on mobile GPUs.
    auto keep_active_lod=[&](GpuChunk&gpu,bool high_lod){
        GLuint&stale_buffer=high_lod?gpu.low_buffer:gpu.high_buffer;
        GLsizei&stale_count=high_lod?gpu.low_count:gpu.high_count;
        if(stale_buffer){
            glDeleteBuffers(1,&stale_buffer);
            stale_buffer=0;
            stale_count=0;
        }
    };

    // Build dynamic geometry once. The shadow shader reads alpha from this same
    // VBO and discards transparent contact decals, avoiding a duplicate shadow VBO.
    world.gather_dynamic_draw_boxes(dynamic_boxes_);
    dynamic_vertices_.clear();
    std::size_t required_vertices=0;
    for(const Box&box:dynamic_boxes_)required_vertices+=geometry_vertex_count(box);
    const std::size_t required=required_vertices*10U;
    if(dynamic_vertices_.capacity()<required)dynamic_vertices_.reserve(required);
    for(const Box&box:dynamic_boxes_)append_box(dynamic_vertices_,box);
    glBindBuffer(GL_ARRAY_BUFFER,dynamic_vertex_buffer_);
    const std::size_t dynamic_bytes=dynamic_vertices_.size()*sizeof(float);
    if(dynamic_bytes>0U){
        // Orphan the previous frame's storage before streaming the new character/car
        // batch. This avoids waiting on a VBO still consumed by the shadow/color passes.
        if(dynamic_buffer_capacity_bytes_<dynamic_bytes){
            std::size_t grown=std::max(dynamic_bytes,
                dynamic_buffer_capacity_bytes_==0U?65536U:dynamic_buffer_capacity_bytes_*2U);
            dynamic_buffer_capacity_bytes_=grown;
        }
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(dynamic_buffer_capacity_bytes_),
            nullptr,GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER,0,static_cast<GLsizeiptr>(dynamic_bytes),
            dynamic_vertices_.data());
    }

    const EnvironmentState& environment=world.environment();
    constexpr float pi=3.14159265358979323846f;
    const float hour=environment.time_of_day_hours;
    const float azimuth=environment.sun_azimuth_radians;
    const float solar_angle=(hour-6.0f)*(pi/12.0f);
    const float sun_elevation=std::sin(solar_angle);
    const Vec3 light_direction=normalize({std::cos(azimuth)*0.72f,
        std::max(0.10f,sun_elevation),std::sin(azimuth)*0.72f});
    const float dawn=std::max(0.0f,1.0f-std::abs(hour-6.5f)/2.2f);
    const float dusk=std::max(0.0f,1.0f-std::abs(hour-18.5f)/2.2f);
    const float warm_horizon=std::max(dawn,dusk);
    const float sun_strength=environment.daylight*(1.0f-environment.cloud_cover*0.62f);
    const float lightning=environment.lightning_flash;
    const Vec3 sun_color{
        sun_strength*(1.0f+warm_horizon*0.18f)+lightning*0.58f,
        sun_strength*(0.94f-warm_horizon*0.16f)+lightning*0.70f,
        sun_strength*(0.84f-warm_horizon*0.30f)+lightning*0.96f};
    const float day=environment.daylight;
    const Vec3 ambient_color{0.025f+day*0.235f+lightning*0.42f,
        0.038f+day*0.270f+lightning*0.51f,
        0.078f+day*0.285f+lightning*0.72f};
    Vec3 sky_zenith{0.012f+day*0.24f+lightning*0.34f,
        0.020f+day*0.43f+lightning*0.46f,
        0.055f+day*0.60f+lightning*0.66f};
    Vec3 sky_horizon{0.025f+day*0.55f+warm_horizon*0.20f+lightning*0.48f,
        0.035f+day*0.66f+warm_horizon*0.12f+lightning*0.58f,
        0.085f+day*0.70f-warm_horizon*0.10f+lightning*0.76f};
    const float weather_gray=environment.cloud_cover*0.42f+environment.rain_intensity*0.30f;
    sky_zenith={sky_zenith.x*(1.0f-weather_gray)+0.18f*weather_gray,
        sky_zenith.y*(1.0f-weather_gray)+0.21f*weather_gray,
        sky_zenith.z*(1.0f-weather_gray)+0.24f*weather_gray};
    const Vec3 fog_color{0.025f+day*0.62f+weather_gray*0.15f+lightning*0.42f,
        0.040f+day*0.68f+weather_gray*0.16f+lightning*0.52f,
        0.085f+day*0.70f+weather_gray*0.18f+lightning*0.70f};
    glClearColor(sky_horizon.x,sky_horizon.y,sky_horizon.z,1.0f);
    const Vec3 light_eye=target+light_direction*120.0f;
    const Mat4 light_view=look_at(light_eye,target);
    const Mat4 light_projection=orthographic(-72.0f,72.0f,-72.0f,72.0f,1.0f,240.0f);
    const Mat4 light_mvp=multiply(light_projection,light_view);
    const bool shadows_active=adaptive_shadows_enabled_&&environment.daylight>0.10f&&
        shadow_framebuffer_!=0&&shadow_depth_texture_!=0&&shadow_program_!=0&&dynamic_vertex_buffer_!=0&&
        light_mvp_location_>=0&&shadow_atmosphere_location_>=0&&
        shadow_map_location_>=0&&shadows_enabled_location_>=0;

    // Directional depth pass. Chunks are uploaded lazily and share their LOD buffers
    // with the color pass; only nearby sectors contribute to the 1536px shadow map.
    if(shadows_active){
        glBindFramebuffer(GL_FRAMEBUFFER,shadow_framebuffer_);
        glViewport(0,0,shadow_map_size_,shadow_map_size_);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.5f,2.5f);
        glClearDepthf(1.0f);
        glClear(GL_DEPTH_BUFFER_BIT);
        glUseProgram(shadow_program_);
        glUniformMatrix4fv(shadow_mvp_location_,1,GL_FALSE,light_mvp.v.data());
        glUniform4f(shadow_atmosphere_location_,environment.wind_direction_x,
            environment.wind_direction_z,environment.wind_speed_mps,environment.cloud_drift);
        auto shadow_attributes=[](){
            constexpr GLsizei stride=static_cast<GLsizei>(10U*sizeof(float));
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,nullptr);
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,stride,
                reinterpret_cast<const void*>(6U*sizeof(float)));
        };
        for(const WorldChunk&chunk:chunks){
            const float dx=chunk.center_x-player.x,dz=chunk.center_z-player.z;
            const float distance_sq=dx*dx+dz*dz;
            if(distance_sq>shadow_distance_*shadow_distance_)continue;
            auto it=std::find_if(gpu_chunks_.begin(),gpu_chunks_.end(),
                [&](const GpuChunk&g){return g.x==chunk.x&&g.z==chunk.z;});
            if(it==gpu_chunks_.end()){
                gpu_chunks_.push_back({});
                it=std::prev(gpu_chunks_.end());
                it->x=chunk.x;it->z=chunk.z;
            }
            const bool high_lod=distance_sq<high_detail_distance_*high_detail_distance_;
            keep_active_lod(*it,high_lod);
            GLuint&buffer=high_lod?it->high_buffer:it->low_buffer;
            GLsizei&count=high_lod?it->high_count:it->low_count;
            if(buffer==0)upload_chunk(chunk,*it,high_lod);
            if(count<=0)continue;
            glBindBuffer(GL_ARRAY_BUFFER,buffer);
            shadow_attributes();
            glDrawArrays(GL_TRIANGLES,0,count);
        }
        const GLsizei dynamic_shadow_count=static_cast<GLsizei>(dynamic_vertices_.size()/10U);
        if(dynamic_shadow_count>0){
            glBindBuffer(GL_ARRAY_BUFFER,dynamic_vertex_buffer_);
            shadow_attributes();
            glDrawArrays(GL_TRIANGLES,0,dynamic_shadow_count);
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER,scene_target_active?scene_framebuffer_:0);
        glViewport(0,0,render_width,render_height);
        glEnable(GL_BLEND);
    }

    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glUseProgram(program_);
    glUniformMatrix4fv(mvp_location_,1,GL_FALSE,vp.v.data());
    glUniformMatrix4fv(view_location_,1,GL_FALSE,view.v.data());
    if(light_mvp_location_>=0)
        glUniformMatrix4fv(light_mvp_location_,1,GL_FALSE,light_mvp.v.data());
    glUniform1f(lighting_location_,1.0f);
    glUniform3f(camera_position_location_,eye.x,eye.y,eye.z);
    if(sun_direction_location_>=0)
        glUniform3f(sun_direction_location_,light_direction.x,light_direction.y,light_direction.z);
    if(sun_color_location_>=0)
        glUniform3f(sun_color_location_,sun_color.x,sun_color.y,sun_color.z);
    if(ambient_color_location_>=0)
        glUniform3f(ambient_color_location_,ambient_color.x,ambient_color.y,ambient_color.z);
    if(fog_color_location_>=0)
        glUniform3f(fog_color_location_,fog_color.x,fog_color.y,fog_color.z);
    if(sky_zenith_location_>=0)
        glUniform3f(sky_zenith_location_,sky_zenith.x,sky_zenith.y,sky_zenith.z);
    if(sky_horizon_location_>=0)
        glUniform3f(sky_horizon_location_,sky_horizon.x,sky_horizon.y,sky_horizon.z);
    if(environment_location_>=0)
        glUniform4f(environment_location_,environment.daylight,environment.cloud_cover,
            environment.wetness,environment.rain_intensity);
    if(atmosphere_location_>=0)
        glUniform4f(atmosphere_location_,environment.wind_direction_x,
            environment.wind_direction_z,environment.wind_speed_mps,environment.cloud_drift);
    if(fog_density_location_>=0)
        glUniform1f(fog_density_location_,environment.fog_density*0.14f);
    if(local_lights_location_>=0){
        struct LocalLight {float distance_squared;Vec3 position;float strength;};
        std::array<LocalLight,8> nearest{};
        for(LocalLight&candidate:nearest){candidate.distance_squared=1.0e12f;candidate.strength=0.0f;}
        const float night_factor=(1.0f-environment.daylight)*(1.0f-environment.daylight);
        auto consider_light=[&](const Vec3&position,float strength){
            const float dx=position.x-player.x,dz=position.z-player.z;
            const float distance_squared=dx*dx+dz*dz;
            if(distance_squared>94.0f*94.0f)return;
            std::size_t farthest=0;
            for(std::size_t i=1;i<local_light_limit_;++i)
                if(nearest[i].distance_squared>nearest[farthest].distance_squared)farthest=i;
            if(distance_squared<nearest[farthest].distance_squared)
                nearest[farthest]={distance_squared,position,strength};
        };
        if(night_factor>0.04f){
            for(const WorldChunk&chunk:chunks){
                const float chunk_dx=chunk.center_x-player.x,chunk_dz=chunk.center_z-player.z;
                if(chunk_dx*chunk_dx+chunk_dz*chunk_dz>92.0f*92.0f)continue;
                for(const Box&box:chunk.high_detail_boxes){
                    const bool street_lamp=std::abs(box.center.y-3.92f)<0.002f&&
                        std::abs(box.half_extent.x-0.13f)<0.002f&&
                        std::abs(box.half_extent.y-0.27f)<0.002f&&
                        std::abs(box.color.r-0.91f)<0.002f&&std::abs(box.color.g-0.82f)<0.002f;
                    const bool room_lamp=box.shape==GeometryShape::Ellipsoid&&
                        std::abs(box.center.y-2.20f)<0.002f&&
                        std::abs(box.color.r-0.96f)<0.002f&&std::abs(box.color.g-0.70f)<0.002f;
                    if(street_lamp)consider_light(box.center,2.8f);
                    else if(room_lamp)consider_light(box.center,2.3f);
                }
            }
            // Vehicle headlamps are dynamic lights, so cars illuminate road
            // surfaces and nearby facades when the sun has gone down.
            if(environment.daylight<0.38f){
                for(const Box&box:dynamic_boxes_){
                    const bool headlamp=box.center.y>0.55f&&box.center.y<1.05f&&
                        box.half_extent.x<0.22f&&box.half_extent.z<0.22f&&
                        box.color.r>0.90f&&box.color.g>0.80f&&box.color.b<0.76f;
                    if(headlamp)consider_light(box.center,4.2f);
                }
            }
        }
        std::array<float,32> local_light_data{};
        for(std::size_t i=0;i<local_light_limit_;++i){
            if(nearest[i].distance_squared>=1.0e11f)continue;
            local_light_data[i*4U]=nearest[i].position.x;
            local_light_data[i*4U+1U]=nearest[i].position.y;
            local_light_data[i*4U+2U]=nearest[i].position.z;
            local_light_data[i*4U+3U]=night_factor*nearest[i].strength;
        }
        glUniform4fv(local_lights_location_,8,local_light_data.data());
    }
    if(shadows_enabled_location_>=0)
        glUniform1f(shadows_enabled_location_,shadows_active?1.0f:0.0f);
    if(shadow_map_location_>=0){
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,shadows_active?shadow_depth_texture_:0);
        glUniform1i(shadow_map_location_,0);
    }

    // Color pass: camera-frustum culling and existing high/low detail selection.
    for(const WorldChunk&chunk:chunks){
        const float dx=chunk.center_x-player.x,dz=chunk.center_z-player.z;
        const float distance_sq=dx*dx+dz*dz;
        if(distance_sq>render_distance_*render_distance_||
           !sphere_visible(planes,chunk.center_x,8.0f,chunk.center_z,chunk.bounds_radius))continue;
        auto it=std::find_if(gpu_chunks_.begin(),gpu_chunks_.end(),
            [&](const GpuChunk&g){return g.x==chunk.x&&g.z==chunk.z;});
        if(it==gpu_chunks_.end()){
            gpu_chunks_.push_back({});
            it=std::prev(gpu_chunks_.end());
            it->x=chunk.x;it->z=chunk.z;
        }
        const bool high_lod=distance_sq<high_detail_distance_*high_detail_distance_;
        keep_active_lod(*it,high_lod);
        GLuint&buffer=high_lod?it->high_buffer:it->low_buffer;
        GLsizei&count=high_lod?it->high_count:it->low_count;
        if(buffer==0)upload_chunk(chunk,*it,high_lod);
        glBindBuffer(GL_ARRAY_BUFFER,buffer);
        attributes();
        if(count>0)glDrawArrays(GL_TRIANGLES,0,count);
    }

    glBindBuffer(GL_ARRAY_BUFFER,dynamic_vertex_buffer_);
    attributes();
    const GLsizei dynamic_count=static_cast<GLsizei>(dynamic_vertices_.size()/10U);
    if(dynamic_count>0)glDrawArrays(GL_TRIANGLES,0,dynamic_count);
    if(scene_target_active){
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,width_,height_);
        if(upscale_program_&&upscale_scene_location_>=0&&
           upscale_texel_size_location_>=0&&upscale_sharpness_location_>=0){
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glUseProgram(upscale_program_);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D,scene_color_texture_);
            glUniform1i(upscale_scene_location_,0);
            glUniform2f(upscale_texel_size_location_,
                1.0f/static_cast<float>(render_width),1.0f/static_cast<float>(render_height));
            const float sharpness=0.20f+(1.0f-current_render_scale_)*1.25f;
            glUniform1f(upscale_sharpness_location_,sharpness);
            glDrawArrays(GL_TRIANGLES,0,3);
            glBindTexture(GL_TEXTURE_2D,0);
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_BLEND);
        }else{
            glBindFramebuffer(GL_READ_FRAMEBUFFER,scene_framebuffer_);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
            glBlitFramebuffer(0,0,render_width,render_height,0,0,width_,height_,
                GL_COLOR_BUFFER_BIT,GL_LINEAR);
            glBindFramebuffer(GL_FRAMEBUFFER,0);
        }
        glViewport(0,0,width_,height_);
    }
    draw_hud(world,camera);
}
void GlesRenderer::shutdown(){
    destroy_scene_target();
    for(GpuChunk&c:gpu_chunks_){
        if(c.high_buffer)glDeleteBuffers(1,&c.high_buffer);
        if(c.low_buffer)glDeleteBuffers(1,&c.low_buffer);
    }
    gpu_chunks_.clear();
    if(dynamic_vertex_buffer_)glDeleteBuffers(1,&dynamic_vertex_buffer_);
    if(hud_vertex_buffer_)glDeleteBuffers(1,&hud_vertex_buffer_);
    if(control_vertex_buffer_)glDeleteBuffers(1,&control_vertex_buffer_);
    if(shadow_framebuffer_)glDeleteFramebuffers(1,&shadow_framebuffer_);
    if(shadow_depth_texture_)glDeleteTextures(1,&shadow_depth_texture_);
    if(program_)glDeleteProgram(program_);
    if(shadow_program_)glDeleteProgram(shadow_program_);
    if(upscale_program_)glDeleteProgram(upscale_program_);
    dynamic_vertex_buffer_=0;hud_vertex_buffer_=0;control_vertex_buffer_=0;
    shadow_framebuffer_=0;shadow_depth_texture_=0;program_=0;shadow_program_=0;upscale_program_=0;
    upscale_scene_location_=-1;upscale_texel_size_location_=-1;upscale_sharpness_location_=-1;
    mvp_location_=-1;view_location_=-1;light_mvp_location_=-1;
    lighting_location_=-1;camera_position_location_=-1;
    sun_direction_location_=-1;sun_color_location_=-1;ambient_color_location_=-1;
    fog_color_location_=-1;sky_zenith_location_=-1;sky_horizon_location_=-1;
    environment_location_=-1;atmosphere_location_=-1;fog_density_location_=-1;local_lights_location_=-1;shadow_mvp_location_=-1;hud_cached_cinematic_phase_=-1;hud_cached_dialogue_event_=-1;
    shadow_atmosphere_location_=-1;shadow_map_location_=-1;shadows_enabled_location_=-1;dynamic_boxes_.clear();
    dynamic_vertices_.clear();hud_vertices_.clear();
    control_vertices_.clear();dynamic_buffer_capacity_bytes_=0;hud_vertex_count_=0;
    hud_cached_width_=0;hud_cached_height_=0;hud_cached_distance_=-1;hud_cached_stage_=-1;
    hud_cached_minute_=-1;hud_cached_weather_=-1;
    hud_cached_fps_=-1;hud_cached_quality_level_=-1;hud_cached_resolution_percent_=-1;
    scene_scaling_supported_=true;current_render_scale_=1.0f;
    adaptive_quality_=AdaptiveQualityController{};
}
} // namespace global_engine::platform
