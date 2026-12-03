#include "global_engine/world.hpp"
#include "global_engine/navigation.hpp"
#include "global_engine/animation.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <array>
#include <utility>

namespace global_engine {
namespace {
constexpr float kChunkSize=64.0f;
constexpr float kWorldHalfSize=3072.0f;
constexpr float kPlayerRadius=0.36f;
constexpr float kPlayerHeight=1.8f;
constexpr float kWalkSpeed=3.8f;
constexpr float kRunSpeed=7.2f;
constexpr float kAcceleration=18.0f;
constexpr float kBraking=24.0f;
constexpr float kRunBlendThreshold=4.85f;
constexpr float kJumpImpulse=7.0f;
constexpr float kGravity=18.5f;
constexpr int kChunkRadius=2;
constexpr int kChunksPerAxis=96;
constexpr float kMissionCompleteRadius=4.25f;
constexpr std::size_t kDynamicBoxCount=1024;
float clamp_input(float v) noexcept { return std::max(-1.0f,std::min(1.0f,v)); }
bool overlap(float a0,float a1,float b0,float b1) noexcept { return a0<b1&&a1>b0; }
std::uint32_t hash_cell(int x,int z,int salt) noexcept {
    std::uint32_t h=static_cast<std::uint32_t>(x)*0x8da6b343U;
    h^=static_cast<std::uint32_t>(z)*0xd8163841U;
    h^=static_cast<std::uint32_t>(salt)*0xcb1ab31fU;
    h^=h>>13U;h*=0x85ebca6bU;h^=h>>16U;return h;
}
float unit_random(std::uint32_t h) noexcept { return static_cast<float>(h&0x00ffffffU)/16777215.0f; }

int district_for_chunk(int cx,int cz) noexcept {
    // Macro-zones are spatially coherent: they remain recognizable as the player
    // crosses chunk boundaries instead of changing facade style every few metres.
    if(std::abs(cx)<=2&&std::abs(cz)<=2)return 0;       // downtown
    if(cx>=4&&std::abs(cz)<=8)return 1;                 // industrial east
    if(cx<=-4&&std::abs(cz)<=8)return 2;                // old quarter west
    if(cz>=4)return 3;                                  // residential south
    if(cz<=-4)return 4;                                 // market / north avenue
    return 5;                                           // outer mixed district
}

void append_humanoid(std::vector<Box>& out,const Vec3& p,Color shirt,Color pants,
                      const Vec3& forward,float phase,float intensity,bool detailed_face=false,
                      Color skin={0.72f,0.52f,0.39f,1.0f},
                      Color hair={0.075f,0.065f,0.055f,1.0f},int outfit_style=0,
                      float body_height=1.0f,float body_width=1.0f,
                      AnimationClip clip=AnimationClip::Walk,bool low_detail_mesh=false,
                      float turn_amount=0.0f,bool protagonist=false,float run_blend=-1.0f,
                      float longitudinal_acceleration=0.0f) {
    const std::size_t first_part=out.size();
    const Color shoes{0.055f,0.062f,0.072f,1.0f};
    const float forward_length=std::sqrt(forward.x*forward.x+forward.z*forward.z);
    const Vec3 f=forward_length>1.0e-4f?
        Vec3{forward.x/forward_length,0.0f,forward.z/forward_length}:Vec3{0.0f,0.0f,-1.0f};
    const Vec3 right{f.z,0.0f,-f.x};
    HumanoidPose pose=evaluate_humanoid_pose(clip,phase,intensity);
    if(run_blend>=0.0f&&(clip==AnimationClip::Walk||clip==AnimationClip::Run)){
        const HumanoidPose walk=evaluate_humanoid_pose(AnimationClip::Walk,phase,intensity);
        const HumanoidPose run=evaluate_humanoid_pose(AnimationClip::Run,phase,intensity);
        pose=blend_humanoid_pose(walk,run,run_blend);
    }
    if(protagonist&&(clip==AnimationClip::Idle||clip==AnimationClip::Walk||clip==AnimationClip::Run))
        apply_humanoid_acceleration(pose,longitudinal_acceleration);
    const float turn=std::max(-1.0f,std::min(1.0f,
        std::isfinite(turn_amount)?turn_amount:0.0f));
    const bool turning_run=clip==AnimationClip::Run;
    const float turn_run_blend=run_blend>=0.0f?
        std::max(0.0f,std::min(1.0f,run_blend)):(turning_run?1.0f:0.0f);
    pose.body_roll+=turn*(0.060f+0.035f*turn_run_blend);
    pose.torso_twist+=turn*(0.090f+0.035f*turn_run_blend);
    pose.torso_lean+=std::abs(turn)*(0.014f+0.010f*turn_run_blend);
    pose.left_arm_swing-=turn*(0.030f+0.015f*turn_run_blend);
    pose.right_arm_swing+=turn*(0.030f+0.015f*turn_run_blend);
    pose.head_yaw-=turn*0.050f;
    const float swing=pose.left_hip_swing;
    const float opposite=pose.right_hip_swing;
    const float left_lift=pose.left_foot_lift;
    const float right_lift=pose.right_foot_lift;
    const float bob=pose.body_bob;

    auto ellipsoid=[&](const Vec3&center,const Vec3&half,const Color&color,
                       float yaw=0.0f,float pitch=0.0f){
        Box part{center,half,color,false};
        part.shape=GeometryShape::Ellipsoid;
        part.yaw=yaw;
        part.pitch=pitch;
        out.push_back(part);
    };
    auto segment=[&](const Vec3&a,const Vec3&b,float radius,const Color&color){
        const Vec3 delta=b-a;
        const float horizontal=std::sqrt(delta.x*delta.x+delta.z*delta.z);
        const float length=std::sqrt(horizontal*horizontal+delta.y*delta.y);
        if(length<1.0e-4f)return;
        const Vec3 center=(a+b)*0.5f;
        Box part{center,{radius,length*0.5f+radius*0.35f,radius*0.88f},color,false};
        part.shape=low_detail_mesh?GeometryShape::Cylinder:GeometryShape::TaperedLimb;
        part.yaw=std::atan2(delta.x,delta.z);
        part.pitch=std::atan2(horizontal,delta.y);
        out.push_back(part);
    };
    auto softbox=[&](const Vec3&center,const Vec3&half,const Color&color,float yaw){
        Box part{center,half,color,false};
        part.shape=GeometryShape::SoftBox;
        part.yaw=yaw;
        out.push_back(part);
    };

    if(low_detail_mesh){
        // Far pedestrians keep their outfit colors and moving silhouette, but use
        // a compact body/head and four low-cost cylinder limbs instead of face,
        // hair, hand, shoe and accessory meshes.
        const float body_yaw=std::atan2(f.x,f.z);
        const float head_yaw=body_yaw+pose.head_yaw;
        out.push_back({{p.x,0.98f+pose.body_bob,p.z},
            {0.20f,0.13f,0.14f},pants,false});
        Box torso{{p.x+f.x*pose.torso_lean+right.x*pose.body_roll*0.055f,1.29f+pose.body_bob,
            p.z+f.z*pose.torso_lean+right.z*pose.body_roll*0.055f},{0.245f,0.31f,0.16f},shirt,false};
        torso.shape=GeometryShape::SoftBox;
        torso.yaw=body_yaw+pose.torso_twist;
        torso.pitch=pose.torso_pitch;
        out.push_back(torso);
        Box head{{p.x,1.77f+pose.body_bob,p.z},{0.13f,0.17f,0.12f},skin,false};
        head.shape=GeometryShape::SoftBox;
        head.yaw=head_yaw;
        head.pitch=pose.head_pitch;
        out.push_back(head);
        Box hair_cap{{p.x-f.x*0.025f,1.91f+pose.body_bob,p.z-f.z*0.025f},
            {0.135f,0.055f,0.125f},hair,false};
        hair_cap.shape=GeometryShape::Box;
        out.push_back(hair_cap);
        const Vec3 left_shoulder=p+right*(-0.26f)+Vec3{0,1.45f+pose.body_bob,0};
        const Vec3 right_shoulder=p+right*0.26f+Vec3{0,1.45f+pose.body_bob,0};
        const Vec3 left_wrist=p+right*(-0.32f)+f*(pose.left_arm_swing*1.35f+
            pose.left_elbow_bend*0.10f)+Vec3{0,0.88f+pose.body_bob+
            pose.left_elbow_bend*0.045f,0};
        const Vec3 right_wrist=p+right*0.32f+f*(pose.right_arm_swing*1.35f+
            pose.right_elbow_bend*0.10f)+Vec3{0,0.88f+pose.body_bob+
            pose.right_elbow_bend*0.045f,0};
        segment(left_shoulder,left_wrist,0.072f,shirt);
        segment(right_shoulder,right_wrist,0.072f,shirt);
        const Vec3 left_hip=p+right*(-0.12f-pose.pelvis_sway*0.12f)+f*(pose.left_hip_swing*0.18f)+
            Vec3{0,0.92f+pose.body_bob,0};
        const Vec3 right_hip=p+right*(0.12f-pose.pelvis_sway*0.12f)+f*(pose.right_hip_swing*0.18f)+
            Vec3{0,0.92f+pose.body_bob,0};
        const Vec3 left_ankle=p+right*(-0.13f)+
            f*(pose.left_foot_slide+pose.left_hip_swing*0.18f)+Vec3{0,0.17f,0};
        const Vec3 right_ankle=p+right*0.13f+
            f*(pose.right_foot_slide+pose.right_hip_swing*0.18f)+Vec3{0,0.17f,0};
        segment(left_hip,left_ankle,0.092f,pants);
        segment(right_hip,right_ankle,0.092f,pants);
        for(std::size_t i=first_part;i<out.size();++i){
            Box&part=out[i];
            part.center.x=p.x+(part.center.x-p.x)*body_width;
            part.center.y=p.y+(part.center.y-p.y)*body_height;
            part.center.z=p.z+(part.center.z-p.z)*body_width;
            part.half_extent.x*=body_width;
            part.half_extent.y*=body_height;
            part.half_extent.z*=body_width;
        }
        return;
    }

    // Pelvis, chest, neck, head and hair create a readable human silhouette.
    ellipsoid({p.x,0.99f+bob,p.z},{0.215f,0.16f,0.145f},pants);
    const float body_yaw=std::atan2(f.x,f.z);
    const float head_yaw=body_yaw+pose.head_yaw;
    Box torso{{p.x+f.x*pose.torso_lean+right.x*pose.body_roll*0.055f,1.30f+bob,
        p.z+f.z*pose.torso_lean+right.z*pose.body_roll*0.055f},{0.255f,0.315f,0.165f},shirt,false};
    torso.shape=GeometryShape::TaperedTorso;
    torso.yaw=body_yaw+pose.torso_twist;
    torso.pitch=pose.torso_pitch;
    out.push_back(torso);
    // Rounded deltoids soften the gap between chest and upper arms.
    ellipsoid(p+right*(-0.22f)+Vec3{0,1.47f+bob,0},{0.13f,0.13f,0.145f},shirt,body_yaw);
    ellipsoid(p+right*0.22f+Vec3{0,1.47f+bob,0},{0.13f,0.13f,0.145f},shirt,body_yaw);
    ellipsoid({p.x,1.60f+bob,p.z},{0.085f,0.105f,0.085f},skin);
    Box head{{p.x,1.78f+bob,p.z},{0.145f,0.18f,0.13f},skin,false};
    head.shape=GeometryShape::TaperedHead;
    head.yaw=head_yaw;
    head.pitch=pose.head_pitch;
    out.push_back(head);
    // Hairstyles use different silhouettes, not only different hair colors.
    if(outfit_style%6==5){
        ellipsoid(p-f*0.050f+Vec3{0,1.80f+bob,0},{0.145f,0.17f,0.12f},hair);
        ellipsoid(p+right*(-0.125f)-f*0.018f+Vec3{0,1.65f+bob,0},
            {0.055f,0.22f,0.075f},hair);
        ellipsoid(p+right*0.125f-f*0.018f+Vec3{0,1.65f+bob,0},
            {0.055f,0.22f,0.075f},hair);
        ellipsoid(p-f*0.12f+Vec3{0,1.60f+bob,0},{0.095f,0.19f,0.09f},hair);
    }else{
        ellipsoid(p-f*0.045f+Vec3{0,1.79f+bob,0},{0.139f,0.145f,0.112f},hair);
        ellipsoid({p.x,1.91f+bob,p.z},{0.148f,0.075f,0.134f},hair);
        if(outfit_style%5==2){
            ellipsoid(p-f*0.13f+Vec3{0,1.69f+bob,0},{0.075f,0.12f,0.08f},hair);
        }else if(outfit_style%5==4){
            ellipsoid(p-f*0.02f+Vec3{0,2.00f+bob,0},{0.075f,0.065f,0.07f},hair);
        }
    }
    ellipsoid({p.x,1.535f+bob,p.z},{0.105f,0.055f,0.105f},shirt);
    if(detailed_face){
        // The protagonist and pedestrians share compact facial detail.
        const Color eye_white{0.91f,0.88f,0.78f,1.0f};
        const Color iris{0.22f,0.15f,0.10f,1.0f};
        const Color pupil{0.025f,0.022f,0.020f,1.0f};
        const float face_yaw=head_yaw;
        for(float side:{-1.0f,1.0f}){
            const Vec3 eye_center=p+f*0.112f+right*(side*0.052f)+Vec3{0,1.805f+bob,0};
            ellipsoid(eye_center,{0.031f,0.025f,0.016f},eye_white,face_yaw);
            ellipsoid(eye_center+f*0.014f,{0.015f,0.017f,0.010f},iris,face_yaw);
            ellipsoid(eye_center+f*0.022f,{0.007f,0.010f,0.006f},pupil,face_yaw);
            if(protagonist)
                ellipsoid(eye_center+f*0.029f+Vec3{0,0.008f,0},
                    {0.0045f,0.005f,0.0035f},{0.98f,0.97f,0.89f,1},face_yaw);
            ellipsoid(p+f*0.108f+right*(side*0.053f)+Vec3{0,1.846f+bob,0},
                {0.039f,0.010f,0.014f},hair,face_yaw);
            ellipsoid(p+right*(side*0.145f)+Vec3{0,1.78f+bob,0},
                {0.035f,0.060f,0.043f},skin,face_yaw);
        }
        ellipsoid(p+f*0.142f+Vec3{0,1.755f+bob,0},
            {0.027f,0.038f,0.033f},skin,face_yaw);
        ellipsoid(p+f*0.126f+Vec3{0,1.704f+bob,0},
            {0.038f,0.009f,0.011f},{0.24f,0.075f,0.065f,1},face_yaw);
    }else{
        // Mid/far pedestrians keep a compact readable face without the 12-ellipsoid
        // close-up eye set. This visual LOD saves VBO vertices but retains expression.
        const float face_yaw=head_yaw;
        const Color eye_white{0.78f,0.76f,0.68f,1.0f};
        const Color dark_iris{0.085f,0.062f,0.045f,1.0f};
        for(float side:{-1.0f,1.0f}){
            Box eye{p+f*0.112f+right*(side*0.052f)+Vec3{0,1.805f+bob,0},
                {0.029f,0.022f,0.014f},eye_white,false};
            eye.yaw=face_yaw;out.push_back(eye);
            Box pupil{eye.center+f*0.014f,{0.008f,0.010f,0.006f},dark_iris,false};
            pupil.yaw=face_yaw;out.push_back(pupil);
        }
        Box nose{p+f*0.142f+Vec3{0,1.755f+bob,0},{0.020f,0.030f,0.024f},skin,false};
        nose.yaw=face_yaw;out.push_back(nose);
        Box mouth{p+f*0.126f+Vec3{0,1.704f+bob,0},{0.030f,0.007f,0.009f},
            {0.24f,0.075f,0.065f,1.0f},false};
        mouth.yaw=face_yaw;out.push_back(mouth);
    }

    // Arms are two tapered-looking articulated segments with hands.
    const float arm_left=pose.left_arm_swing;
    const float arm_right=pose.right_arm_swing;
    const Vec3 left_shoulder=p+right*(-0.275f)+Vec3{0,1.46f+bob,0};
    const Vec3 left_elbow=p+right*(-0.335f)+f*(arm_left+pose.left_arm_bend*0.10f)+
        Vec3{0,1.12f+bob,0};
    const Vec3 left_wrist=p+right*(-0.36f)+f*(arm_left*1.32f+
        pose.left_arm_bend*0.22f+pose.left_elbow_bend*0.13f)+
        Vec3{0,0.89f+bob+pose.left_arm_bend*0.10f+
        pose.left_elbow_bend*0.055f,0};
    const Vec3 right_shoulder=p+right*0.275f+Vec3{0,1.46f+bob,0};
    const Vec3 right_elbow=p+right*0.335f+f*(arm_right+pose.right_arm_bend*0.10f)+
        Vec3{0,1.12f+bob,0};
    const Vec3 right_wrist=p+right*0.36f+f*(arm_right*1.32f+
        pose.right_arm_bend*0.22f+pose.right_elbow_bend*0.13f)+
        Vec3{0,0.89f+bob+pose.right_arm_bend*0.10f+
        pose.right_elbow_bend*0.055f,0};
    segment(left_shoulder,left_elbow,0.092f,shirt);
    segment(left_elbow,left_wrist,0.073f,shirt);
    ellipsoid(left_wrist,{0.072f,0.085f,0.068f},skin);
    segment(right_shoulder,right_elbow,0.092f,shirt);
    segment(right_elbow,right_wrist,0.073f,shirt);
    ellipsoid(right_wrist,{0.072f,0.085f,0.068f},skin);

    // Small silhouette accessories distinguish people without adding texture atlases
    // or a costly skeletal rig; each style has a deliberately tiny mesh budget.
    const Color leather{0.18f,0.105f,0.055f,1};
    const Color trim{0.72f,0.58f,0.32f,1};
    switch(outfit_style%6){
        case 0: { // courier / messenger bag
            segment(p+right*(-0.19f)+Vec3{0,1.53f+bob,0},
                    p+right*0.18f+f*0.10f+Vec3{0,1.02f+bob,0},0.026f,leather);
            softbox(p+right*0.22f+f*0.035f+Vec3{0,1.02f+bob,0},
                {0.13f,0.17f,0.095f},leather,body_yaw);
            break;
        }
        case 1: { // cap and short brim
            ellipsoid(p+Vec3{0,1.96f+bob,0},{0.151f,0.055f,0.137f},
                {0.12f,0.15f,0.17f,1});
            softbox(p+f*0.105f+Vec3{0,1.925f+bob,0},
                {0.145f,0.025f,0.09f},{0.12f,0.15f,0.17f,1},body_yaw);
            break;
        }
        case 2: { // compact backpack with two shoulder straps
            softbox(p-f*0.19f+Vec3{0,1.25f+bob,0},
                {0.18f,0.245f,0.105f},{0.16f,0.12f,0.095f,1},body_yaw);
            segment(p+right*(-0.18f)-f*0.13f+Vec3{0,1.48f+bob,0},
                    p+right*(-0.13f)-f*0.13f+Vec3{0,1.05f+bob,0},0.027f,leather);
            segment(p+right*0.18f-f*0.13f+Vec3{0,1.48f+bob,0},
                    p+right*0.13f-f*0.13f+Vec3{0,1.05f+bob,0},0.027f,leather);
            break;
        }
        case 3: { // reflective work jacket with two chest pockets
            softbox(p+f*0.169f+Vec3{0,1.40f+bob,0},
                {0.215f,0.032f,0.018f},{0.86f,0.68f,0.19f,1},body_yaw);
            for(float side:{-1.0f,1.0f})
                softbox(p+f*0.17f+right*(side*0.115f)+Vec3{0,1.22f+bob,0},
                    {0.067f,0.075f,0.018f},trim,body_yaw);
            break;
        }
        case 4: { // watch and shirt patch
            softbox(left_wrist+Vec3{0,0.018f,0},
                {0.075f,0.025f,0.071f},{0.08f,0.10f,0.12f,1},body_yaw);
            softbox(p+f*0.17f+right*(-0.15f)+Vec3{0,1.43f+bob,0},
                {0.045f,0.065f,0.018f},{0.30f,0.35f,0.32f,1},body_yaw);
            break;
        }
        default: { // Mara: tailored burgundy coat, scarf and earpiece
            const Color coat{0.30f,0.075f,0.105f,1};
            softbox(p+f*0.16f+right*(-0.12f)+Vec3{0,1.27f+bob,0},
                {0.11f,0.24f,0.035f},coat,body_yaw);
            softbox(p+f*0.16f+right*0.12f+Vec3{0,1.27f+bob,0},
                {0.11f,0.24f,0.035f},coat,body_yaw);
            softbox(p+f*0.18f+Vec3{0,1.59f+bob,0},
                {0.12f,0.06f,0.035f},{0.78f,0.53f,0.30f,1},body_yaw);
            ellipsoid(p+right*0.15f+Vec3{0,1.78f+bob,0},
                {0.025f,0.035f,0.026f},{0.08f,0.12f,0.14f,1});
            break;
        }
    }

    if(protagonist){
        const Color seam{0.055f,0.20f,0.37f,1.0f};
        const Color highlight{0.29f,0.48f,0.68f,1.0f};
        // Layered collar, stitched placket and small buttons on Nico's shirt.
        softbox(p+f*0.157f+right*(-0.074f)+Vec3{0,1.535f+bob,0},
            {0.070f,0.050f,0.022f},highlight,body_yaw);
        softbox(p+f*0.157f+right*0.074f+Vec3{0,1.535f+bob,0},
            {0.070f,0.050f,0.022f},highlight,body_yaw);
        softbox(p+f*0.171f+Vec3{0,1.305f+bob,0},
            {0.018f,0.205f,0.012f},seam,body_yaw);
        for(float button_y:{1.43f,1.32f,1.21f})
            ellipsoid(p+f*0.187f+Vec3{0,button_y+bob,0},
                {0.009f,0.009f,0.006f},{0.70f,0.76f,0.79f,1},body_yaw);
        // Belt edge, buckle and pocket seams break up the trouser silhouette.
        softbox(p+f*0.137f+Vec3{0,0.985f+bob,0},
            {0.19f,0.026f,0.014f},{0.055f,0.075f,0.10f,1},body_yaw);
        softbox(p+f*0.155f+Vec3{0,0.985f+bob,0},
            {0.038f,0.030f,0.012f},{0.67f,0.56f,0.32f,1},body_yaw);
        for(float side:{-1.0f,1.0f})
            softbox(p+right*(side*0.105f)+f*0.127f+Vec3{0,0.825f+bob,0},
                {0.055f,0.009f,0.010f},{0.075f,0.095f,0.12f,1},body_yaw);
    }
    // Separate thighs and shins animate around the hip and knee, not as rigid blocks.
    const Vec3 left_hip=p+right*(-0.12f-pose.pelvis_sway*0.12f)+f*(swing*0.18f)+Vec3{0,0.94f+bob,0};
    const Vec3 left_knee=p+right*(-0.13f)+
        f*(swing+pose.left_knee_bend*0.105f)+
        Vec3{0,0.52f+left_lift*0.30f+pose.left_knee_bend*0.18f,0};
    const Vec3 left_ankle=p+right*(-0.13f)+
        f*(pose.left_foot_slide+swing*0.18f+pose.left_knee_bend*0.035f)+
        Vec3{0,0.17f+left_lift,0};
    const Vec3 right_hip=p+right*(0.12f-pose.pelvis_sway*0.12f)+f*(opposite*0.18f)+Vec3{0,0.94f+bob,0};
    const Vec3 right_knee=p+right*0.13f+
        f*(opposite+pose.right_knee_bend*0.105f)+
        Vec3{0,0.52f+right_lift*0.30f+pose.right_knee_bend*0.18f,0};
    const Vec3 right_ankle=p+right*0.13f+
        f*(pose.right_foot_slide+opposite*0.18f+pose.right_knee_bend*0.035f)+
        Vec3{0,0.17f+right_lift,0};
    segment(left_hip,left_knee,0.125f,pants);
    segment(left_knee,left_ankle,0.088f,pants);
    segment(right_hip,right_knee,0.125f,pants);
    segment(right_knee,right_ankle,0.088f,pants);
    const float foot_yaw=std::atan2(f.x,f.z);
    ellipsoid(left_ankle+f*0.055f+Vec3{0,-0.065f,0},{0.135f,0.072f,0.205f},
        shoes,foot_yaw,pose.left_foot_pitch);
    ellipsoid(right_ankle+f*0.055f+Vec3{0,-0.065f,0},{0.135f,0.072f,0.205f},
        shoes,foot_yaw,pose.right_foot_pitch);
    // Keep a common rig-like procedural layout but vary each person's proportions.
    for(std::size_t i=first_part;i<out.size();++i){
        Box&part=out[i];
        part.center.x=p.x+(part.center.x-p.x)*body_width;
        part.center.y=p.y+(part.center.y-p.y)*body_height;
        part.center.z=p.z+(part.center.z-p.z)*body_width;
        part.half_extent.x*=body_width;
        part.half_extent.y*=body_height;
        part.half_extent.z*=body_width;
    }
}
} // namespace

Vec3 Vec3::operator+(const Vec3&r)const noexcept{return{x+r.x,y+r.y,z+r.z};}
Vec3 Vec3::operator-(const Vec3&r)const noexcept{return{x-r.x,y-r.y,z-r.z};}
Vec3 Vec3::operator*(float s)const noexcept{return{x*s,y*s,z*s};}

CityWorld::CityWorld(){reset();}

const char* CityWorld::weather_name() const noexcept {
    switch(environment_.weather){
        case WeatherKind::Cloudy:return "NUBLADO";
        case WeatherKind::Rain:return "LLUVIA";
        case WeatherKind::Storm:return "TORMENTA";
        case WeatherKind::Fog:return "NIEBLA";
        default:return "DESPEJADO";
    }
}

void CityWorld::update_environment(float dt) noexcept {
    // One complete in-game day lasts 45 real minutes.
    constexpr float hours_per_second=24.0f/2700.0f;
    constexpr float pi=3.14159265358979323846f;
    environment_.time_of_day_hours=std::fmod(environment_.time_of_day_hours+
        dt*hours_per_second,24.0f);
    const float hour=environment_.time_of_day_hours;
    const float solar_angle=(hour-6.0f)*(pi/12.0f);
    const float solar=std::max(0.0f,std::sin(solar_angle));
    // Smooth solar disk transitions keep dawn and dusk from snapping between values.
    const float solar_blend=solar*solar*(3.0f-2.0f*solar);
    environment_.daylight=std::max(0.0f,std::min(1.0f,solar_blend));
    environment_.sun_azimuth_radians=hour*(2.0f*pi/24.0f);
    environment_.cloud_drift=std::fmod(environment_.cloud_drift+
        dt*(0.18f+environment_.wind_speed_mps*0.07f),1.0f);

    // Weather fronts have different dwell times; all changes are blended rather
    // than switching rain/fog abruptly. The fixed sequence makes tests repeatable.
    static constexpr float weather_durations[5]={240.0f,180.0f,240.0f,120.0f,180.0f};
    weather_timer_+=dt;
    if(weather_timer_>=weather_durations[weather_sequence_%5U]){
        weather_timer_=0.0f;
        weather_sequence_=(weather_sequence_+1U)%5U;
        environment_.weather=static_cast<WeatherKind>(weather_sequence_);
    }
    float target_cloud=0.0f,target_rain=0.0f,target_fog=0.0045f;
    float target_wind=1.6f,target_humidity=0.40f;
    switch(environment_.weather){
        case WeatherKind::Cloudy:
            target_cloud=0.58f;target_fog=0.0065f;target_wind=3.4f;target_humidity=0.58f;break;
        case WeatherKind::Rain:
            target_cloud=0.78f;target_rain=0.62f;target_fog=0.010f;
            target_wind=5.0f;target_humidity=0.82f;break;
        case WeatherKind::Storm:
            target_cloud=0.96f;target_rain=0.95f;target_fog=0.018f;
            target_wind=10.5f;target_humidity=0.96f;break;
        case WeatherKind::Fog:
            target_cloud=0.70f;target_fog=0.032f;target_wind=0.7f;target_humidity=0.99f;break;
        default:break;
    }
    const float blend=std::min(1.0f,dt*0.38f);
    environment_.cloud_cover+=(target_cloud-environment_.cloud_cover)*blend;
    environment_.rain_intensity+=(target_rain-environment_.rain_intensity)*blend;
    environment_.fog_density+=(target_fog-environment_.fog_density)*blend;
    environment_.humidity+=(target_humidity-environment_.humidity)*std::min(1.0f,dt*0.18f);
    const float weather_phase=static_cast<float>(weather_sequence_)*1.7f;
    const float gust_wave=0.5f+0.5f*std::sin(npc_elapsed_*0.73f+weather_phase);
    environment_.wind_speed_mps+=(target_wind*(0.78f+0.44f*gust_wave)-
        environment_.wind_speed_mps)*std::min(1.0f,dt*0.32f);
    const float wind_angle=0.62f+0.34f*std::sin(npc_elapsed_*0.021f)+
        0.18f*std::sin(npc_elapsed_*0.007f);
    environment_.wind_direction_x=std::cos(wind_angle);
    environment_.wind_direction_z=std::sin(wind_angle);
    environment_.rain_gust=environment_.rain_intensity*(0.70f+0.30f*gust_wave);
    const float solar_heat=environment_.daylight*9.2f;
    environment_.temperature_c=std::max(12.0f,std::min(34.0f,
        18.5f+solar_heat-environment_.rain_intensity*3.8f-
        environment_.cloud_cover*1.4f));
    const float wet_gain=environment_.rain_gust*0.36f*dt;
    const float dry_loss=(1.0f-environment_.rain_intensity)*
        (0.006f+environment_.daylight*0.008f)*dt;
    environment_.wetness=std::max(0.0f,std::min(1.0f,
        environment_.wetness+wet_gain-dry_loss));
    environment_.visibility_m=std::max(45.0f,1200.0f-
        environment_.fog_density*25000.0f-environment_.rain_intensity*280.0f);
    environment_.lightning_flash=0.0f;
    environment_.thunder_intensity=0.0f;
    if(environment_.weather==WeatherKind::Storm){
        const float pulse=std::fmod(weather_timer_,11.0f);
        const float primary=std::max(0.0f,1.0f-std::abs(pulse-6.0f)/0.22f);
        const float secondary=std::max(0.0f,1.0f-std::abs(pulse-6.42f)/0.13f);
        environment_.lightning_flash=std::max(primary,secondary*0.58f);
        // Thunder follows the flash with a short delayed intensity envelope.
        const float thunder_delay=pulse-6.75f;
        environment_.thunder_intensity=thunder_delay>0.0f?
            std::exp(-thunder_delay*1.65f)*0.85f:0.0f;
    }
}

WorldChunk CityWorld::generate_chunk(int cx,int cz)const{
    WorldChunk chunk;chunk.x=cx;chunk.z=cz;
    const int district=district_for_chunk(cx,cz);
    chunk.district_style=static_cast<std::uint8_t>(district);
    // Reserve for the worst facade/window pattern plus road markings and street furniture.
    chunk.high_detail_boxes.reserve(1024);
    chunk.low_detail_boxes.reserve(256);
    chunk.collision_boxes.reserve(512);
    chunk.interiors.reserve(4);
    const float ox=static_cast<float>(cx)*kChunkSize,oz=static_cast<float>(cz)*kChunkSize;
    chunk.center_x=ox+kChunkSize*0.5f;chunk.center_z=oz+kChunkSize*0.5f;
    auto add=[&](const Box& b,bool low){
        chunk.high_detail_boxes.push_back(b);
        if(low)chunk.low_detail_boxes.push_back(b);
    };

    // Each macro-district gets its own ground tone; the street grid is a guide,
    // not a repeated green tile pasted under every building.
    const Color ground_colors[]={{0.29f,0.32f,0.34f,1},{0.30f,0.29f,0.25f,1},
        {0.39f,0.32f,0.27f,1},{0.25f,0.38f,0.27f,1},{0.35f,0.34f,0.29f,1},
        {0.34f,0.39f,0.31f,1}};
    const Color asphalt=district==2?Color{0.19f,0.18f,0.17f,1}:
        (district==1?Color{0.13f,0.15f,0.16f,1}:Color{0.16f,0.18f,0.19f,1});
    // Roads remain connected, but paving and street furniture reflect the district.
    add({{chunk.center_x,-0.18f,chunk.center_z},{32,0.18f,32},ground_colors[district],false},true);
    for(int lane=0;lane<2;++lane){
        const float x=ox+static_cast<float>(lane)*32.0f;
        const float z=oz+static_cast<float>(lane)*32.0f;
        add({{x,0.015f,chunk.center_z},{4.0f,0.035f,32},asphalt,false},true);
        add({{chunk.center_x,0.015f,z},{32,0.035f,4.0f},asphalt,false},true);
        for(float side:{-1.0f,1.0f}){
            add({{x+side*5.2f,0.055f,chunk.center_z},{1.0f,0.07f,32},{0.62f,0.62f,0.57f,1},false},true);
            add({{chunk.center_x,0.055f,z+side*5.2f},{32,0.07f,1.0f},{0.62f,0.62f,0.57f,1},false},true);
        }
        const Color lane_paint{0.84f,0.76f,0.47f,1};
        for(int mark=0;mark<8;++mark){
            const float offset=4.0f+static_cast<float>(mark)*8.0f;
            add({{x,0.075f,oz+offset+1.7f},{0.12f,0.035f,1.7f},lane_paint,false},true);
            add({{ox+offset+1.7f,0.075f,z},{1.7f,0.035f,0.12f},lane_paint,false},true);
        }
    }

    // High-contrast zebra crossings at each procedural avenue intersection.
    // They are part of the low-detail mesh too, so road readability survives LOD changes.
    const Color crosswalk_paint{0.88f,0.90f,0.88f,1};
    for(int ix=0;ix<2;++ix)for(int iz=0;iz<2;++iz){
        const float intersection_x=ox+static_cast<float>(ix)*32.0f;
        const float intersection_z=oz+static_cast<float>(iz)*32.0f;
        for(float side:{-1.0f,1.0f}){
            for(int stripe=0;stripe<5;++stripe){
                const float offset=(static_cast<float>(stripe)-2.0f)*0.72f;
                add({{intersection_x+offset,0.062f,intersection_z+side*5.2f},
                    {0.27f,0.012f,3.25f},crosswalk_paint,false},true);
                add({{intersection_x+side*5.2f,0.062f,intersection_z+offset},
                    {3.25f,0.012f,0.27f},crosswalk_paint,false},true);
            }
        }
    }

    // Hash-placed road hardware and patch repairs add deterministic local variation.
    for(int lane=0;lane<2;++lane){
        const float road_x=ox+static_cast<float>(lane)*32.0f;
        const float road_z=oz+static_cast<float>(lane)*32.0f;
        const float along_z=oz+32.0f+unit_random(hash_cell(cx,cz,0x711+lane*7))*38.0f-19.0f;
        const float along_x=ox+32.0f+unit_random(hash_cell(cx,cz,0x733+lane*11))*38.0f-19.0f;
        Box cover_x{{road_x+((lane&1)?1.55f:-1.55f),0.082f,along_z},
            {0.22f,0.018f,0.22f},{0.22f,0.25f,0.27f,1.0f},false};
        cover_x.shape=GeometryShape::Cylinder;add(cover_x,true);
        Box cover_z{{along_x,0.082f,road_z+((lane&1)?1.55f:-1.55f)},
            {0.22f,0.018f,0.22f},{0.22f,0.25f,0.27f,1.0f},false};
        cover_z.shape=GeometryShape::Cylinder;add(cover_z,true);
        Box repair_x{{road_x-1.8f,0.060f,along_z+3.4f},
            {0.46f,0.012f,0.28f},{0.135f,0.15f,0.16f,1.0f},false};
        repair_x.shape=GeometryShape::SoftBox;add(repair_x,true);
        Box repair_z{{along_x+3.4f,0.060f,road_z-1.8f},
            {0.28f,0.012f,0.46f},{0.135f,0.15f,0.16f,1.0f},false};
        repair_z.shape=GeometryShape::SoftBox;add(repair_z,true);
    }

    const Color facades[6][5]={
        {{0.52f,0.60f,0.66f,1},{0.39f,0.48f,0.55f,1},{0.68f,0.65f,0.58f,1},{0.34f,0.43f,0.50f,1},{0.57f,0.61f,0.64f,1}},
        {{0.39f,0.43f,0.41f,1},{0.48f,0.46f,0.39f,1},{0.32f,0.38f,0.39f,1},{0.55f,0.50f,0.41f,1},{0.38f,0.35f,0.31f,1}},
        {{0.72f,0.52f,0.39f,1},{0.58f,0.39f,0.29f,1},{0.78f,0.65f,0.49f,1},{0.47f,0.53f,0.49f,1},{0.67f,0.59f,0.49f,1}},
        {{0.56f,0.61f,0.49f,1},{0.73f,0.66f,0.52f,1},{0.47f,0.58f,0.55f,1},{0.74f,0.57f,0.48f,1},{0.47f,0.52f,0.60f,1}},
        {{0.70f,0.56f,0.41f,1},{0.49f,0.59f,0.61f,1},{0.65f,0.63f,0.54f,1},{0.42f,0.50f,0.58f,1},{0.66f,0.48f,0.37f,1}},
        {{0.68f,0.58f,0.45f,1},{0.47f,0.56f,0.55f,1},{0.74f,0.65f,0.52f,1},{0.45f,0.52f,0.61f,1},{0.62f,0.48f,0.38f,1}}
    };
    const Color facade_accents[6][4]={
        {{0.18f,0.35f,0.48f,1},{0.23f,0.29f,0.35f,1},{0.55f,0.39f,0.20f,1},{0.25f,0.40f,0.48f,1}},
        {{0.73f,0.39f,0.16f,1},{0.20f,0.27f,0.27f,1},{0.61f,0.50f,0.30f,1},{0.36f,0.42f,0.40f,1}},
        {{0.61f,0.24f,0.17f,1},{0.16f,0.34f,0.36f,1},{0.67f,0.46f,0.23f,1},{0.31f,0.38f,0.28f,1}},
        {{0.42f,0.27f,0.19f,1},{0.19f,0.37f,0.30f,1},{0.68f,0.52f,0.25f,1},{0.30f,0.41f,0.44f,1}},
        {{0.50f,0.24f,0.18f,1},{0.19f,0.34f,0.42f,1},{0.71f,0.48f,0.20f,1},{0.25f,0.35f,0.27f,1}},
        {{0.44f,0.21f,0.16f,1},{0.12f,0.31f,0.36f,1},{0.58f,0.37f,0.16f,1},{0.20f,0.31f,0.23f,1}}
    };
    const Color bark{0.28f,0.18f,0.12f,1};
    const Color leaf_a{0.13f,0.31f,0.18f,1};
    const Color leaf_b{0.19f,0.39f,0.22f,1};

    // Planting strips are aligned with the outer edge of the sidewalk, not the facade.
    // The full canopy envelope stays outside both the carriageway and every building footprint.
    const std::array<Vec3,4> tree_positions{{
        {ox+5.9f,0.0f,oz+24.0f},{ox+24.0f,0.0f,oz+5.9f},
        {ox+58.1f,0.0f,oz+40.0f},{ox+40.0f,0.0f,oz+58.1f}}};
    for(const Vec3&tree:tree_positions){
        Box trunk{{tree.x,1.0f,tree.z},{0.13f,1.0f,0.13f},bark,false};
        trunk.shape=GeometryShape::Cylinder;
        add(trunk,true);
        // Two low-poly branches break the straight-pole silhouette without
        // expanding the canopy into the road or adjacent building footprints.
        for(float side:{-1.0f,1.0f}){
            Box branch{{tree.x+side*0.25f,1.95f,tree.z},{0.065f,0.57f,0.065f},bark,false};
            branch.shape=GeometryShape::Cylinder;
            branch.yaw=side*1.5707963f;
            branch.pitch=0.72f;
            add(branch,true);
        }
        Box crown{{tree.x,2.68f,tree.z},{0.86f,0.88f,0.86f},leaf_a,false};
        crown.shape=GeometryShape::Foliage;
        add(crown,true);
        for(float side:{-1.0f,1.0f}){
            Box foliage{{tree.x+side*0.34f,2.53f,tree.z+side*0.10f},
                {0.55f,0.58f,0.56f},leaf_b,false};
            foliage.shape=GeometryShape::Foliage;
            add(foliage,true);
        }
        Box outer_foliage{{tree.x+0.24f,2.34f,tree.z-0.31f},
            {0.48f,0.51f,0.49f},leaf_b,false};
        outer_foliage.shape=GeometryShape::Foliage;
        add(outer_foliage,true);
    }

    // A compact public bench adds a human-scale landmark to otherwise empty verges.
    // A small number of chunks receive a bus shelter with glazing, a bench,
    // a route marker and a planter. The hash keeps the street furniture stable.
    if((hash_cell(cx,cz,0xB055U)%7U)==0U){
        const float stop_x=ox+6.65f,stop_z=oz+44.0f;
        const Color metal{0.12f,0.17f,0.19f,1};
        Box canopy{{stop_x,2.55f,stop_z},{1.18f,0.10f,1.62f},
            {0.16f,0.22f,0.25f,1},false};
        canopy.shape=GeometryShape::SoftBox;add(canopy,true);
        for(float side:{-1.0f,1.0f}){
            Box support{{stop_x+side*1.02f,1.28f,stop_z-1.42f},
                {0.055f,1.28f,0.055f},metal,false};
            support.shape=GeometryShape::Cylinder;add(support,true);
            Box rear{{stop_x+side*1.02f,1.28f,stop_z+1.42f},
                {0.055f,1.28f,0.055f},metal,false};
            rear.shape=GeometryShape::Cylinder;add(rear,true);
        }
        add({{stop_x,1.28f,stop_z+1.40f},{0.91f,1.05f,0.035f},
            {0.24f,0.39f,0.43f,0.42f},false},true);
        add({{stop_x,0.62f,stop_z-0.10f},{0.80f,0.075f,0.30f},
            {0.37f,0.24f,0.15f,1},false},true);
        Box route_post{{stop_x+1.35f,1.55f,stop_z-0.82f},
            {0.045f,1.55f,0.045f},metal,false};
        route_post.shape=GeometryShape::Cylinder;add(route_post,true);
        add({{stop_x+1.35f,2.72f,stop_z-0.82f},{0.40f,0.34f,0.075f},
            {0.10f,0.38f,0.47f,1},false},true);
        Box planter{{stop_x-1.35f,0.25f,stop_z+1.55f},
            {0.38f,0.25f,0.36f},{0.36f,0.23f,0.15f,1},false};
        planter.shape=GeometryShape::SoftBox;add(planter,true);
        Box greenery{{stop_x-1.35f,0.66f,stop_z+1.55f},
            {0.32f,0.24f,0.30f},{0.15f,0.34f,0.18f,1},false};
        greenery.shape=GeometryShape::Foliage;add(greenery,true);
    }

    const Color bench_wood{0.39f,0.22f,0.12f,1};
    const Color bench_metal{0.14f,0.17f,0.18f,1};
    const float bench_x=ox+6.65f,bench_z=oz+11.0f;
    add({{bench_x,0.62f,bench_z},{0.92f,0.10f,0.30f},bench_wood,false},true);
    Box street_bin{{ox+6.15f,0.52f,oz+14.3f},{0.25f,0.52f,0.25f},
        {0.20f,0.24f,0.25f,1},false};
    street_bin.shape=GeometryShape::Cylinder;
    add(street_bin,true);
    add({{ox+6.15f,1.06f,oz+14.3f},{0.29f,0.06f,0.29f},
        {0.10f,0.13f,0.15f,1},false},false);
    add({{ox+6.15f,0.69f,oz+14.03f},{0.11f,0.10f,0.018f},
        {0.28f,0.48f,0.34f,1},false},false);
    add({{bench_x,1.00f,bench_z+0.23f},{0.92f,0.38f,0.09f},bench_wood,false},true);
    for(float side:{-0.70f,0.70f})
        add({{bench_x+side,0.31f,bench_z},{0.075f,0.31f,0.075f},bench_metal,false},true);

    auto add_street_lamps=[&](float lot_x,float lot_z){
        for(int side=-1;side<=1;side+=2){
            const float tx=lot_x+static_cast<float>(side)*10.8f;
            const float tz=lot_z;
            Box pole{{tx,2.05f,tz},{0.075f,2.05f,0.075f},{0.26f,0.28f,0.29f,1},false};
            pole.shape=GeometryShape::Cylinder;add(pole,false);
            Box arm{{tx+static_cast<float>(side)*0.66f,4.02f,tz},
                {0.075f,0.68f,0.075f},{0.26f,0.28f,0.29f,1},false};
            arm.shape=GeometryShape::Cylinder;arm.yaw=1.5707963f;arm.pitch=1.5707963f;
            add(arm,false);
            add({{tx+static_cast<float>(side)*1.25f,3.92f,tz},
                {0.13f,0.27f,0.31f},{0.91f,0.82f,0.62f,1},false},false);
        }
    };

    for(int bx=0;bx<2;++bx)for(int bz=0;bz<2;++bz){
        const int gx=cx*2+bx,gz=cz*2+bz;
        const std::uint32_t seed=hash_cell(gx,gz,17);
        const float lot_jitter_x=(unit_random(seed^0x88U)-0.5f)*6.4f;
        const float lot_jitter_z=(unit_random(seed^0x55U)-0.5f)*6.4f;
        const float x=ox+16.0f+static_cast<float>(bx)*32.0f+lot_jitter_x;
        const float z=oz+16.0f+static_cast<float>(bz)*32.0f+lot_jitter_z;
        const std::uint32_t lot_variant=hash_cell(gx,gz,0x51);
        const bool courtyard=(district==3&&bx==0&&bz==1&&
            ((lot_variant%7U)==0U||(cx==1&&cz==5)));
        const bool loading_yard=(district==1&&bx==1&&bz==0&&
            ((lot_variant%6U)==0U||(cx==6&&cz==-3))&&!(cx==4&&cz==-3));
        const bool market_square=(district==4&&bx==0&&bz==0&&
            ((lot_variant%9U)==0U||(cx==0&&cz==-5)));
        if(courtyard){
            // Not every residential block is a building: this parcel becomes a
            // shared courtyard with a fountain, planted beds and a clear walkway.
            add({{x,0.065f,z},{6.2f,0.065f,6.2f},{0.54f,0.52f,0.43f,1},false},true);
            add({{x,0.14f,z},{0.75f,0.025f,5.2f},{0.73f,0.68f,0.55f,1},false},true);
            Box basin{{x,0.30f,z},{1.18f,0.24f,1.18f},{0.43f,0.45f,0.42f,1},false};
            basin.shape=GeometryShape::Cylinder;add(basin,true);
            Box water{{x,0.55f,z},{0.82f,0.035f,0.82f},{0.13f,0.39f,0.52f,1},false};
            water.shape=GeometryShape::Cylinder;add(water,true);
            for(float side:{-1.0f,1.0f}){
                add({{x+side*4.0f,0.36f,z+3.8f},{0.78f,0.28f,0.70f},
                    {0.34f,0.19f,0.12f,1},false},true);
                Box shrub{{x+side*4.0f,0.94f,z+3.8f},{0.65f,0.62f,0.62f},
                    {0.15f,0.37f,0.21f,1},false};
                shrub.shape=GeometryShape::Foliage;add(shrub,true);
            }
            add({{x-3.8f,0.52f,z-3.5f},{1.1f,0.12f,0.30f},
                {0.36f,0.22f,0.13f,1},false},true);
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        if(loading_yard){
            // Loading yards replace a standard shop block with a wider service apron.
            add({{x,0.055f,z},{6.5f,0.055f,6.5f},{0.38f,0.40f,0.39f,1},false},true);
            for(int container=0;container<2;++container){
                const float cx_box=x+(container==0?-2.35f:2.35f);
                const Color container_color=container==0?
                    Color{0.20f,0.34f,0.39f,1}:Color{0.48f,0.28f,0.17f,1};
                Box freight{{cx_box,1.45f,z},{1.85f,1.40f,1.75f},container_color,false};
                freight.shape=GeometryShape::SoftBox;add(freight,true);
                for(int rib=0;rib<5;++rib)
                    add({{cx_box-1.42f+static_cast<float>(rib)*0.71f,1.45f,z-1.77f},
                        {0.035f,1.14f,0.025f},{0.67f,0.65f,0.57f,1},false},false);
            }
            add({{x,3.05f,z+2.1f},{5.3f,0.10f,0.12f},{0.20f,0.23f,0.24f,1},false},true);
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        if(market_square){
            // A market parcel becomes stalls and open walking space instead of a
            // fourth generic facade; the central market has a larger canopy landmark.
            add({{x,0.055f,z},{6.4f,0.055f,6.4f},{0.48f,0.43f,0.34f,1},false},true);
            add({{x,1.04f,z-1.8f},{2.65f,0.72f,0.55f},
                {0.34f,0.22f,0.14f,1},false},true);
            add({{x,2.0f,z-1.8f},{3.0f,0.10f,0.78f},
                {0.70f,0.31f,0.18f,1},false},true);
            for(int stripe=0;stripe<5;++stripe)
                add({{x-2.4f+static_cast<float>(stripe)*1.2f,2.02f,z-2.4f},
                    {0.13f,0.11f,0.48f},{0.88f,0.79f,0.65f,1},false},false);
            for(float side:{-1.0f,1.0f}){
                Box post{{x+side*2.4f,1.05f,z-1.8f},{0.075f,1.05f,0.075f},
                    {0.27f,0.23f,0.18f,1},false};
                post.shape=GeometryShape::Cylinder;add(post,true);
            }
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        const unsigned lot_roll=static_cast<unsigned>(lot_variant%100U);
        const bool pocket_park=(district==2||district==3||district==5)&&lot_roll<10U;
        if(pocket_park){
            add({{x,0.055f,z},{6.0f,0.055f,6.0f},{0.22f,0.34f,0.20f,1},false},true);
            add({{x,0.075f,z},{0.72f,0.025f,5.6f},{0.69f,0.63f,0.48f,1},false},true);
            add({{x,0.078f,z},{5.6f,0.025f,0.72f},{0.69f,0.63f,0.48f,1},false},true);
            Box planter_a{{x-3.5f,0.22f,z-3.5f},{1.15f,0.20f,1.05f},{0.39f,0.26f,0.16f,1},false};
            planter_a.shape=GeometryShape::SoftBox;add(planter_a,true);
            Box planter_b{{x+3.5f,0.22f,z+3.5f},{1.15f,0.20f,1.05f},{0.39f,0.26f,0.16f,1},false};
            planter_b.shape=GeometryShape::SoftBox;add(planter_b,true);
            for(int tree=0;tree<3;++tree){
                const float tx=x+static_cast<float>(tree-1)*3.15f;
                const float tz=z+(tree==1?3.8f:-3.8f);
                Box trunk{{tx,1.05f,tz},{0.12f,1.05f,0.12f},bark,false};
                trunk.shape=GeometryShape::Cylinder;add(trunk,true);
                Box crown{{tx,2.62f,tz},{0.83f,0.88f,0.81f},
                    tree==1?leaf_b:leaf_a,false};
                crown.shape=GeometryShape::Foliage;add(crown,true);
                Box crown_side{{tx+0.42f,2.42f,tz+0.20f},{0.49f,0.57f,0.50f},leaf_b,false};
                crown_side.shape=GeometryShape::Foliage;add(crown_side,true);
            }
            add({{x-3.7f,0.62f,z+1.6f},{0.82f,0.10f,0.27f},bench_wood,false},true);
            add({{x-3.7f,0.98f,z+1.82f},{0.82f,0.34f,0.075f},bench_wood,false},true);
            Box bin{{x+3.6f,0.52f,z-1.5f},{0.22f,0.52f,0.22f},
                {0.17f,0.23f,0.24f,1},false};bin.shape=GeometryShape::Cylinder;add(bin,true);
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        const bool parking_lot=(district==0||district==1||district==4)&&
            lot_roll>=9U&&lot_roll<18U;
        if(parking_lot){
            add({{x,0.055f,z},{6.3f,0.055f,6.3f},
                district==1?Color{0.20f,0.22f,0.22f,1}:Color{0.17f,0.19f,0.20f,1},false},true);
            for(int stripe=0;stripe<6;++stripe){
                const float sx=x-4.9f+static_cast<float>(stripe)*1.96f;
                add({{sx,0.118f,z},{0.035f,0.018f,5.3f},{0.78f,0.76f,0.65f,1},false},true);
            }
            for(int parked=0;parked<3;++parked){
                const float px=x+static_cast<float>(parked-1)*3.55f;
                const Color car_color=parked==0?Color{0.55f,0.16f,0.13f,1}:
                    (parked==1?Color{0.64f,0.65f,0.61f,1}:Color{0.13f,0.28f,0.39f,1});
                Box parked_body{{px,0.62f,z-1.1f},{1.02f,0.42f,1.82f},car_color,false};
                parked_body.shape=GeometryShape::SoftBox;add(parked_body,true);
                Box parked_glass{{px,1.12f,z-1.14f},{0.72f,0.20f,0.90f},
                    {0.11f,0.23f,0.29f,1},false};parked_glass.shape=GeometryShape::SoftBox;add(parked_glass,true);
                for(float side:{-1.0f,1.0f})
                    add({{px+side*0.96f,0.38f,z-2.25f},{0.26f,0.17f,0.29f},
                        {0.035f,0.04f,0.045f,1},false},true);
            }
            add({{x,0.18f,z+4.6f},{5.8f,0.12f,0.22f},{0.25f,0.26f,0.25f,1},false},true);
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        const bool construction_site=(district==0||district==1||district==5)&&
            lot_roll>=18U&&lot_roll<26U;
        if(construction_site){
            add({{x,0.045f,z},{6.2f,0.045f,6.2f},{0.32f,0.30f,0.24f,1},false},true);
            for(int fence=0;fence<7;++fence){
                const float offset=-5.4f+static_cast<float>(fence)*1.8f;
                Box front{{x+offset,0.82f,z-5.7f},{0.045f,0.82f,0.045f},
                    {0.83f,0.42f,0.10f,1},false};front.shape=GeometryShape::Cylinder;add(front,true);
                add({{x+offset,1.08f,z-5.7f},{0.90f,0.055f,0.045f},
                    {0.83f,0.42f,0.10f,1},false},true);
                Box back{{x+offset,0.82f,z+5.7f},{0.045f,0.82f,0.045f},
                    {0.83f,0.42f,0.10f,1},false};back.shape=GeometryShape::Cylinder;add(back,true);
            }
            for(int floor=0;floor<3;++floor){
                const float y=1.7f+static_cast<float>(floor)*2.6f;
                add({{x,y,z},{4.2f,0.12f,3.8f},{0.43f,0.44f,0.41f,1},false},true);
                for(float side:{-1.0f,1.0f}){
                    Box scaffold{{x+side*4.0f,y+1.0f,z-3.5f},{0.07f,1.0f,0.07f},
                        {0.45f,0.39f,0.27f,1},false};scaffold.shape=GeometryShape::Cylinder;add(scaffold,true);
                }
            }
            Box crane_pole{{x-4.5f,5.4f,z+3.9f},{0.16f,5.4f,0.16f},
                {0.78f,0.59f,0.20f,1},false};crane_pole.shape=GeometryShape::Cylinder;add(crane_pole,true);
            Box crane_arm{{x-1.2f,10.8f,z+3.9f},{3.5f,0.12f,0.12f},
                {0.78f,0.59f,0.20f,1},false};crane_arm.shape=GeometryShape::Cylinder;
            crane_arm.yaw=1.5707963f;crane_arm.pitch=1.5707963f;add(crane_arm,true);
            Box crane_cable{{x+1.4f,8.9f,z+3.9f},{0.035f,1.8f,0.035f},
                {0.18f,0.19f,0.19f,1},false};crane_cable.shape=GeometryShape::Cylinder;add(crane_cable,true);
            ++chunk.building_count;
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        const bool row_houses=(district==2||district==3||district==5)&&
            lot_roll>=26U&&lot_roll<46U;
        if(row_houses){
            for(int unit=0;unit<3;++unit){
                const float ux=x+(static_cast<float>(unit)-1.0f)*3.45f;
                const float uh=7.0f+unit_random(seed^static_cast<std::uint32_t>(unit*0x91+13))*5.0f;
                const Color home_color=facades[district][(seed+static_cast<std::uint32_t>(unit))%5U];
                Box home{{ux,uh*0.5f,z},{1.52f,uh*0.5f,5.35f},home_color,true};
                chunk.collision_boxes.push_back(home);
                Box shell=home;shell.solid=false;shell.shape=GeometryShape::SoftBox;add(shell,true);
                add({{ux,1.15f,z-5.39f},{0.54f,1.02f,0.08f},
                    {0.18f,0.25f,0.28f,1},false},true);
                add({{ux-0.88f,2.35f,z-5.40f},{0.42f,0.48f,0.055f},
                    {0.13f,0.31f,0.38f,1},false},true);
                add({{ux+0.88f,2.35f,z-5.40f},{0.42f,0.48f,0.055f},
                    {0.13f,0.31f,0.38f,1},false},true);
                add({{ux,uh*0.65f,z-5.42f},{1.45f,0.07f,0.16f},
                    facade_accents[district][unit%4],false},true);
                Box roof{{ux,uh+0.16f,z},{1.61f,0.16f,5.43f},
                    {0.33f,0.35f,0.34f,1},false};roof.shape=GeometryShape::SoftBox;add(roof,true);
                Box balcony{{ux,3.85f,z-5.8f},{0.86f,0.08f,0.34f},
                    {0.33f,0.34f,0.32f,1},false};balcony.shape=GeometryShape::SoftBox;add(balcony,true);
                ++chunk.building_count;
            }
            add({{x,0.06f,z+6.3f},{5.8f,0.06f,0.42f},{0.42f,0.38f,0.31f,1},false},true);
            continue;
        }
        const bool service_garage=(district==1||district==4||district==5)&&
            lot_roll>=46U&&lot_roll<57U;
        if(service_garage){
            add({{x,0.05f,z},{6.1f,0.05f,6.1f},{0.34f,0.35f,0.34f,1},false},true);
            Box shop{{x,2.25f,z+1.0f},{4.6f,2.2f,4.6f},
                facades[district][seed%5U],true};
            chunk.collision_boxes.push_back(shop);shop.solid=false;shop.shape=GeometryShape::SoftBox;add(shop,true);
            for(int bay=0;bay<2;++bay){
                const float bx_door=x+(bay==0?-2.25f:2.25f);
                add({{bx_door,1.48f,z-3.66f},{1.75f,1.32f,0.075f},
                    {0.13f,0.16f,0.17f,1},false},true);
                for(int slat=0;slat<5;++slat)
                    add({{bx_door,0.55f+static_cast<float>(slat)*0.43f,z-3.75f},
                        {1.65f,0.025f,0.04f},{0.42f,0.45f,0.44f,1},false},false);
            }
            add({{x,4.65f,z-2.4f},{5.0f,0.18f,1.1f},{0.72f,0.29f,0.14f,1},false},true);
            for(float side:{-1.0f,1.0f}){
                Box tank{{x+side*5.1f,1.05f,z+1.6f},{0.38f,1.05f,0.38f},
                    {0.46f,0.50f,0.48f,1},false};tank.shape=GeometryShape::Cylinder;add(tank,true);
            }
            ++chunk.building_count;
            add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
            continue;
        }
        const float width_roll=unit_random(seed^0x71U);
        const float depth_roll=unit_random(seed^0x39U);
        float w=(district==1?6.6f:5.6f)+width_roll*(district==1?2.0f:2.3f);
        float d=(district==1?6.8f:5.5f)+depth_roll*(district==1?1.9f:2.4f);
        const unsigned massing=(seed>>17U)&3U;
        if(massing==0U){w*=0.78f;d*=1.10f;}
        else if(massing==1U){w*=1.12f;d*=0.82f;}
        else if(massing==2U){w*=0.91f;d*=1.12f;}
        const float height_roll=unit_random(seed^0x9abcU);
        float h=10.0f+height_roll*18.0f;
        switch(district){
            case 0:h=18.0f+height_roll*30.0f;break;
            case 1:h=6.5f+height_roll*12.5f;break;
            case 2:h=6.5f+height_roll*13.5f;break;
            case 3:h=7.5f+height_roll*17.0f;break;
            case 4:h=10.0f+height_roll*20.0f;break;
            default:break;
        }
        const int floor_count=std::max(2,static_cast<int>(std::round(h/3.05f)));
        h=static_cast<float>(floor_count)*3.05f;
        const unsigned style=(seed^(static_cast<unsigned>(district)*0x35U))&3U;
        const Color facade=facades[district][seed%5U];
        const Color base_color{facade.r*0.88f,facade.g*0.88f,facade.b*0.88f,1};
        const Color trim{0.82f,0.79f,0.72f,1};
        const Color glass{0.18f,0.34f,0.43f,1};
        const Color warm_glass{0.52f,0.40f,0.25f,1};

        // The podium is a real ground-floor room. Furnished buildings use perimeter
        // collision walls with a clear 2.9 m doorway; non-furnished buildings remain solid.
        const Box building{{x,h*0.5f,z},{w,h*0.5f,d},facade,true};
        const float podium_height=district==0?4.2f:(district==1?2.8f:(district==2?2.45f:3.2f));
        const bool furnished=(seed%4U)!=0U;
        const float opening_half=1.45f;
        const float wing_half=(w-opening_half)*0.5f;
        InteriorKind room_kind=InteriorKind::Shop;
        const unsigned use_roll=(seed>>11U)%10U;
        if(district==3||((district!=1)&&use_roll<2U))room_kind=InteriorKind::Home;
        else if(district==1||(district==0&&use_roll<7U))room_kind=InteriorKind::Workplace;
        if(!furnished){
            chunk.collision_boxes.push_back(building);
        }else{
            const Color wall_color=base_color;
            chunk.collision_boxes.push_back({{x-(w-0.16f),podium_height*0.5f,z},
                {0.16f,podium_height*0.5f,d},wall_color,true});
            chunk.collision_boxes.push_back({{x+(w-0.16f),podium_height*0.5f,z},
                {0.16f,podium_height*0.5f,d},wall_color,true});
            chunk.collision_boxes.push_back({{x,podium_height*0.5f,z+d-0.16f},
                {w,podium_height*0.5f,0.16f},wall_color,true});
            for(float side:{-1.0f,1.0f})
                chunk.collision_boxes.push_back({{x+side*(opening_half+wing_half),
                    podium_height*0.5f,z-d+0.03f},{wing_half,podium_height*0.5f,0.14f},
                    wall_color,true});
            BuildingInterior room;
            room.center={x,0.0f,z};
            room.entrance={x,0.0f,z-d-1.0f};
            room.inside={x,0.0f,z-d+2.15f};
            room.half_width=w-0.25f;
            room.half_depth=d-0.25f;
            room.kind=room_kind;
            chunk.interiors.push_back(room);
        }
        ++chunk.building_count;
        if(furnished){
            // The open entrance is usable by the player and pedestrian agents.
            add({{x,podium_height*0.5f,z+d-0.16f},{w,podium_height*0.5f,0.16f},
                base_color,false},true);
            for(float side:{-1.0f,1.0f})
                add({{x+side*(w-0.16f),podium_height*0.5f,z},{0.16f,podium_height*0.5f,d},
                    base_color,false},true);
            for(float side:{-1.0f,1.0f})
                add({{x+side*(opening_half+wing_half),podium_height*0.5f,z-d+0.03f},
                    {wing_half,podium_height*0.5f,0.14f},base_color,false},true);
            add({{x, podium_height-0.15f,z-d+0.03f},{opening_half,0.15f,0.14f},
                trim,false},true);
            for(float side:{-1.0f,1.0f})
                add({{x+side*opening_half, podium_height*0.5f,z-d+0.03f},
                    {0.10f,podium_height*0.5f,0.14f},trim,false},true);
        }else{
            Box podium{{x,podium_height*0.5f,z},{w,podium_height*0.5f,d},base_color,false};
            podium.shape=GeometryShape::SoftBox;
            add(podium,true);
        }

        const float upper_height=std::max(2.0f,h-podium_height);
        const float upper_w=w-((style&1U)?0.72f:0.42f);
        const float upper_d=d-((style&2U)?0.72f:0.42f);
        const float upper_x=x+((style&1U)?0.22f:-0.10f);
        const float upper_z=z+((style&2U)?0.22f:-0.10f);
        Box tower{{upper_x,podium_height+upper_height*0.5f,upper_z},
            {upper_w,upper_height*0.5f,upper_d},facade,false};
        tower.shape=GeometryShape::SoftBox;
        add(tower,true);
        Box roof_cap{{upper_x,h+0.14f,upper_z},{upper_w+0.16f,0.14f,upper_d+0.16f},
            {0.34f,0.37f,0.37f,1},false};
        roof_cap.shape=GeometryShape::SoftBox;
        add(roof_cap,true);
        // Low parapet walls give each roof a finished architectural edge and hide
        // the flat top silhouette without adding large high-poly roof objects.
        const Color parapet_color{0.40f,0.43f,0.43f,1};
        add({{upper_x,h+0.47f,upper_z-upper_d},{upper_w,0.18f,0.065f},parapet_color,false},true);
        add({{upper_x,h+0.47f,upper_z+upper_d},{upper_w,0.18f,0.065f},parapet_color,false},true);
        add({{upper_x-upper_w,h+0.47f,upper_z},{0.065f,0.18f,upper_d},parapet_color,false},true);
        add({{upper_x+upper_w,h+0.47f,upper_z},{0.065f,0.18f,upper_d},parapet_color,false},true);
        if(massing==0U){
            Box water_tank{{upper_x+upper_w*0.42f,h+0.95f,upper_z-upper_d*0.36f},
                {0.68f,0.72f,0.68f},{0.44f,0.49f,0.49f,1},false};
            water_tank.shape=GeometryShape::Cylinder;add(water_tank,true);
            add({{water_tank.center.x,h+1.72f,water_tank.center.z},{0.72f,0.06f,0.72f},
                {0.27f,0.31f,0.32f,1},false},true);
        }else if(massing==1U){
            for(float side:{-1.0f,1.0f}){
                Box hvac{{upper_x+side*upper_w*0.48f,h+0.68f,upper_z+upper_d*0.34f},
                    {0.72f,0.40f,0.62f},{0.42f,0.46f,0.46f,1},false};
                hvac.shape=GeometryShape::SoftBox;add(hvac,true);
            }
        }else if(massing==2U){
            for(int panel=0;panel<3;++panel){
                Box solar{{upper_x-1.2f+static_cast<float>(panel)*1.2f,h+0.35f,upper_z+upper_d*0.30f},
                    {0.50f,0.045f,0.82f},{0.075f,0.15f,0.20f,1},false};
                solar.shape=GeometryShape::SoftBox;solar.pitch=-0.12f;add(solar,true);
            }
            Box satellite{{upper_x-upper_w*0.45f,h+0.80f,upper_z-upper_d*0.35f},
                {0.60f,0.12f,0.60f},{0.70f,0.72f,0.70f,1},false};
            satellite.shape=GeometryShape::Ellipsoid;add(satellite,true);
        }else{
            Box antenna{{upper_x+upper_w*0.35f,h+0.88f,upper_z-upper_d*0.36f},
                {0.055f,0.82f,0.055f},{0.29f,0.32f,0.34f,1},false};
            antenna.shape=GeometryShape::Cylinder;add(antenna,true);
            Box dish{{antenna.center.x,h+1.62f,antenna.center.z+0.22f},
                {0.36f,0.07f,0.36f},{0.70f,0.72f,0.70f,1},false};
            dish.shape=GeometryShape::Ellipsoid;add(dish,true);
        }

        // Clean corner lines and a restrained floor belt break up the large facade planes.
        for(float sx:{-1.0f,1.0f})for(float sz:{-1.0f,1.0f})
            add({{upper_x+sx*(upper_w-0.12f),podium_height+upper_height*0.5f,
                    upper_z+sz*(upper_d-0.12f)},
                {0.075f,upper_height*0.5f,0.075f},trim,false},false);
        for(float band=6.4f;band<h-1.0f;band+=7.2f){
            add({{upper_x,band,upper_z-upper_d-0.035f},{upper_w,0.055f,0.045f},
                base_color,false},false);
            add({{upper_x,band,upper_z+upper_d+0.035f},{upper_w,0.055f,0.045f},
                base_color,false},false);
        }
        // Slim colored facade fins give each building a recognizable rhythm.
        const Color accent=facade_accents[district][(seed>>5U)&3U];
        for(float side:{-1.0f,1.0f})
            add({{upper_x+side*(upper_w-0.22f),podium_height+upper_height*0.52f,
                    upper_z-upper_d-0.075f},
                {0.13f,upper_height*0.34f,0.055f},accent,false},false);

        // Furnished ground-floor shops expose a framed opening; non-furnished
        // parcels keep glass panes and a closed facade.
        if(!furnished){
            add({{x,1.55f,z-d-0.055f},{0.62f,0.86f,0.055f},glass,false},false);
            add({{x-1.38f,1.62f,z-d-0.055f},{0.62f,0.76f,0.055f},glass,false},false);
            add({{x+1.38f,1.62f,z-d-0.055f},{0.62f,0.76f,0.055f},glass,false},false);
        }else{
            // Furniture is authored per room use, leaving a clear walking lane from
            // the entrance to the back half of the room.
            const float room_front=z-d+0.30f;
            add({{x,1.54f,z-d+2.35f},{1.24f,0.73f,0.018f},
                {0.055f,0.070f,0.074f,1},false},false);
            if(room_kind==InteriorKind::Home){
                Box bed{{x-1.15f,0.38f,room_front+2.15f},{0.86f,0.30f,1.02f},
                    {0.42f,0.36f,0.31f,1},false};bed.shape=GeometryShape::SoftBox;add(bed,false);
                add({{x-1.15f,0.70f,room_front+2.88f},{0.76f,0.10f,0.24f},
                    {0.80f,0.77f,0.69f,1},false},false);
                Box sofa{{x+1.45f,0.48f,room_front+2.25f},{0.78f,0.38f,0.42f},
                    {0.25f,0.33f,0.31f,1},false};sofa.shape=GeometryShape::SoftBox;add(sofa,false);
                add({{x+0.30f,0.48f,room_front+1.75f},{0.48f,0.34f,0.42f},
                    {0.38f,0.25f,0.16f,1},false},false);
                add({{x+0.30f,0.86f,room_front+1.75f},{0.53f,0.06f,0.46f},
                    {0.48f,0.34f,0.22f,1},false},false);
            }else if(room_kind==InteriorKind::Workplace){
                add({{x,0.82f,room_front+2.10f},{0.95f,0.09f,0.48f},
                    {0.36f,0.25f,0.16f,1},false},false);
                add({{x,1.35f,room_front+2.38f},{0.34f,0.25f,0.035f},
                    {0.10f,0.17f,0.18f,1},false},false);
                add({{x-0.95f,0.52f,room_front+2.10f},{0.26f,0.48f,0.26f},
                    {0.15f,0.20f,0.22f,1},false},false);
                Box file_cabinet{{x+1.55f,0.95f,room_front+2.55f},{0.28f,0.82f,0.30f},
                    {0.30f,0.34f,0.34f,1},false};file_cabinet.shape=GeometryShape::SoftBox;add(file_cabinet,false);
            }else{
                add({{x,1.08f,room_front+1.02f},{0.72f,0.075f,0.35f},
                    {0.40f,0.25f,0.14f,1},false},false);
                add({{x-0.98f,1.70f,room_front+1.55f},{0.12f,0.43f,0.38f},
                    {0.46f,0.31f,0.18f,1},false},false);
                add({{x+0.80f,1.32f,room_front+0.82f},{0.24f,0.22f,0.30f},
                    {0.17f,0.31f,0.32f,1},false},false);
                Box stool{{x+0.30f,0.82f,room_front+0.44f},{0.13f,0.06f,0.12f},
                    {0.28f,0.20f,0.13f,1},false};
                stool.shape=GeometryShape::SoftBox;add(stool,false);
            }
            // A shallow ceiling soffit and warm fixture make the room read as an
            // enclosed interior while leaving the doorway completely open.
            add({{x,podium_height-0.12f,z},{w-0.16f,0.10f,d-0.16f},
                {0.24f,0.25f,0.24f,1},false},true);
            Box interior_light{{x+0.42f,podium_height-0.34f,room_front+1.80f},
                {0.07f,0.08f,0.05f},{0.96f,0.70f,0.34f,1},false};
            interior_light.shape=GeometryShape::Ellipsoid;add(interior_light,false);
        }
        const Color sign_colors[]={{0.48f,0.19f,0.14f,1},{0.12f,0.29f,0.34f,1},
            {0.56f,0.39f,0.20f,1},{0.22f,0.34f,0.25f,1}};
        const Color shop_color=sign_colors[(seed>>3U)%4U];
        add({{x,3.30f,z-d-0.10f},{1.14f,0.19f,0.09f},shop_color,false},false);
        add({{x,2.82f,z-d-0.42f},{1.48f,0.09f,0.43f},shop_color,false},false);
        for(int stripe=0;stripe<4;++stripe){
            const float stripe_x=x+(static_cast<float>(stripe)-1.5f)*0.72f;
            add({{stripe_x,2.83f,z-d-0.44f},{0.18f,0.095f,0.44f},
                {0.82f,0.78f,0.68f,1},false},false);
        }
        // District-specific ground floors stop every block from reading as the
        // same generic shop: shutters, old-town cornices and residential planters.
        if(district==1){
            const Color shutter{0.19f,0.23f,0.24f,1};
            add({{x,1.42f,z-d-0.16f},{2.45f,1.02f,0.065f},shutter,false},false);
            add({{x,2.52f,z-d-0.20f},{2.62f,0.09f,0.10f},{0.80f,0.47f,0.18f,1},false},false);
            Box exhaust{{x+w*0.55f,h+0.68f,z+d*0.42f},{0.22f,0.64f,0.22f},
                {0.31f,0.36f,0.36f,1},false};
            exhaust.shape=GeometryShape::Cylinder;add(exhaust,false);
        }else if(district==2){
            add({{x,3.82f,z-d-0.13f},{w+0.08f,0.095f,0.09f},
                {0.86f,0.74f,0.57f,1},false},false);
            add({{x,2.70f,z-d-0.53f},{1.72f,0.12f,0.42f},
                {0.59f,0.24f,0.16f,1},false},false);
            add({{x,2.43f,z-d-0.55f},{1.58f,0.045f,0.38f},
                {0.83f,0.72f,0.58f,1},false},false);
        }else if(district==3){
            add({{x,0.47f,z-d-0.18f},{1.12f,0.20f,0.24f},
                {0.24f,0.35f,0.23f,1},false},false);
            for(float side:{-1.0f,1.0f})
                add({{x+side*1.02f,0.43f,z-d-0.18f},{0.06f,0.16f,0.24f},
                    {0.46f,0.29f,0.18f,1},false},false);
        }else if(district==4){
            add({{x,2.92f,z-d-0.60f},{1.82f,0.16f,0.48f},
                {0.75f,0.45f,0.18f,1},false},false);
            for(int stripe=0;stripe<5;++stripe)
                add({{x-1.42f+static_cast<float>(stripe)*0.71f,2.93f,z-d-0.63f},
                    {0.12f,0.17f,0.49f},{0.88f,0.80f,0.65f,1},false},false);
        }else if(district==0){
            add({{x,5.12f,z-d-0.12f},{w-0.12f,0.075f,0.06f},
                {0.70f,0.75f,0.78f,1},false},false);
        }

        // Recessed windows use one compact pane per opening to keep the mobile mesh budget small.
        const int floors=std::max(2,std::min(8,static_cast<int>((h-podium_height)/3.05f)));
        const int window_columns=(style&1U)!=0U?3:2;
        for(int floor=0;floor<floors;++floor){
            const float y=4.9f+static_cast<float>(floor)*3.05f;
            if(y>h-0.8f)continue;
            const float front_z=upper_z-upper_d-0.045f;
            const float back_z=upper_z+upper_d+0.045f;
            // Three bays across selected frontages; side facades use a compact two-bay
            // or single-centre layout so added detail does not inflate the chunk budget.
            for(int col=0;col<window_columns;++col){
                const float offset=window_columns==3?
                    (static_cast<float>(col)-1.0f)*0.66f:
                    (static_cast<float>(col)-0.5f)*0.92f;
                const float wx=upper_x+offset*upper_w;
                const bool warm=(hash_cell(gx+col,gz+floor,91)&7U)==0U;
                const Color pane=warm?warm_glass:glass;
                // One tinted pane per facade replaces the previous four-piece
                // frame+glass stack. It keeps the window read at street distance
                // while halving the vertex-heavy repeated facade geometry.
                add({{wx,y,front_z-0.025f},{0.70f,0.79f,0.04f},pane,false},false);
                add({{wx,y,back_z+0.025f},{0.70f,0.79f,0.04f},pane,false},false);
            }
            const int side_columns=window_columns==3?1:2;
            for(int col=0;col<side_columns;++col){
                const float offset=side_columns==1?0.0f:(static_cast<float>(col)-0.5f)*0.92f;
                const float wz=upper_z+offset*upper_d;
                const bool warm=(hash_cell(gx+col,gz+floor,117)&7U)==0U;
                const Color pane=warm?warm_glass:glass;
                const float left_x=upper_x-upper_w-0.045f;
                const float right_x=upper_x+upper_w+0.045f;
                add({{left_x-0.025f,y,wz},{0.04f,0.79f,0.70f},pane,false},false);
                add({{right_x+0.025f,y,wz},{0.04f,0.79f,0.70f},pane,false},false);
            }
        }
        // Selected floors get projecting balconies with a slab, glass rail and metal cap.
        for(int floor=1;floor<floors;floor+=2){
            const float y=4.25f+static_cast<float>(floor)*3.05f;
            if(y>h-1.3f)continue;
            const float balcony_x=upper_x+((floor&2)?0.62f:-0.62f);
            add({{balcony_x,y,upper_z-upper_d-0.25f},{0.88f,0.075f,0.40f},
                {0.58f,0.58f,0.55f,1},false},false);
            add({{balcony_x,y+0.36f,upper_z-upper_d-0.59f},{0.82f,0.24f,0.045f},
                {0.30f,0.43f,0.47f,1},false},false);
            add({{balcony_x,y+0.62f,upper_z-upper_d-0.59f},{0.86f,0.035f,0.055f},
                trim,false},false);
            for(float side:{-1.0f,1.0f})
                add({{balcony_x+side*0.84f,y+0.34f,upper_z-upper_d-0.39f},
                    {0.035f,0.23f,0.22f},trim,false},false);
        }

        // Roof equipment is smaller and less decorative: HVAC and an occasional water tank.
        const Color rooftop{0.34f,0.38f,0.39f,1};
        add({{upper_x-upper_w*0.45f,h+0.46f,upper_z},{0.58f,0.18f,0.48f},rooftop,false},false);
        if((seed&1U)==0U){
            Box tank{{upper_x+upper_w*0.34f,h+0.76f,upper_z-upper_d*0.28f},
                {0.47f,0.59f,0.47f},{0.43f,0.49f,0.49f,1},false};
            tank.shape=GeometryShape::Ellipsoid;
            add(tank,false);
        }

        add_street_lamps(ox+16.0f+static_cast<float>(bx)*32.0f,
                oz+16.0f+static_cast<float>(bz)*32.0f);
    }
    // Named skyline landmarks make the city legible from a distance.
    // They are anchored to deterministic lots, so streamed reloads are identical.
    if(cx==0&&cz==0){
        const std::uint32_t seed=hash_cell(0,0,17);
        const float x=ox+16.0f+(unit_random(seed^0x88U)-0.5f)*2.8f;
        const float z=oz+16.0f+(unit_random(seed^0x55U)-0.5f)*2.8f;
        const float roof=21.0f+unit_random(seed^0x9abcU)*27.0f;
        Box mast{{x,roof+1.25f,z},{0.18f,1.25f,0.18f},
            {0.12f,0.55f,0.76f,1},false};
        mast.shape=GeometryShape::Cylinder;add(mast,true);
        add({{x,roof+2.35f,z},{0.62f,0.055f,0.055f},
            {0.12f,0.55f,0.76f,1},false},true);
        add({{x,roof+2.80f,z},{0.38f,0.045f,0.045f},
            {0.90f,0.73f,0.34f,1},false},true);
        add({{x+0.46f,roof+0.55f,z},{0.16f,0.34f,0.16f},
            {0.90f,0.30f,0.18f,1},false},true);
    }
    if(cx==5&&cz==-3){
        const std::uint32_t seed=hash_cell(10,-6,17);
        const float x=ox+16.0f+(unit_random(seed^0x88U)-0.5f)*2.8f;
        const float z=oz+16.0f+(unit_random(seed^0x55U)-0.5f)*2.8f;
        const float roof=7.5f+unit_random(seed^0x9abcU)*10.5f;
        for(float side:{-1.0f,1.0f}){
            Box stack{{x+side*2.1f,roof+2.5f,z+2.0f},{0.42f,2.5f,0.42f},
                {0.27f,0.31f,0.31f,1},false};
            stack.shape=GeometryShape::Cylinder;add(stack,true);
            add({{x+side*2.1f,roof+4.65f,z+2.0f},{0.46f,0.16f,0.46f},
                {0.70f,0.28f,0.16f,1},false},true);
            add({{x+side*2.1f,roof+0.35f,z+2.0f},{0.49f,0.14f,0.49f},
                {0.20f,0.23f,0.24f,1},false},true);
        }
        // Small pipe bridge connects the two exhaust stacks.
        add({{x,roof+4.25f,z+2.0f},{2.1f,0.10f,0.10f},
            {0.37f,0.42f,0.42f,1},false},true);
    }
    if(cx==-5&&cz==-2){
        const std::uint32_t seed=hash_cell(-10,-4,17);
        const float x=ox+16.0f+(unit_random(seed^0x88U)-0.5f)*2.8f;
        const float z=oz+16.0f+(unit_random(seed^0x55U)-0.5f)*2.8f;
        const float roof=7.0f+unit_random(seed^0x9abcU)*12.0f;
        Box bell_tower{{x+2.1f,roof+2.05f,z},{1.05f,2.05f,1.05f},
            {0.76f,0.64f,0.48f,1},false};
        bell_tower.shape=GeometryShape::SoftBox;add(bell_tower,true);
        Box clock_face{{x+2.1f,roof+2.75f,z-1.08f},{0.37f,0.37f,0.055f},
            {0.88f,0.82f,0.66f,1},false};
        clock_face.shape=GeometryShape::Ellipsoid;add(clock_face,true);
        add({{x+2.1f,roof+4.35f,z},{0.06f,0.52f,0.06f},
            {0.65f,0.22f,0.15f,1},false},true);
        add({{x+2.1f,roof+4.38f,z},{0.34f,0.055f,0.055f},
            {0.65f,0.22f,0.15f,1},false},true);
    }
    if(cx==0&&cz==-5){
        const float market_x=ox+16.0f,market_z=oz+16.0f;
        const Color canopy{0.69f,0.31f,0.18f,1};
        add({{market_x,4.10f,market_z-8.2f},{5.4f,0.12f,0.85f},canopy,false},true);
        for(int stripe=0;stripe<9;++stripe){
            const float stripe_x=market_x-4.8f+static_cast<float>(stripe)*1.2f;
            add({{stripe_x,4.12f,market_z-8.95f},{0.15f,0.13f,0.72f},
                {0.89f,0.79f,0.64f,1},false},true);
        }
        add({{market_x,5.15f,market_z-8.1f},{4.2f,0.48f,0.16f},
            {0.16f,0.27f,0.29f,1},false},true);
    }
    if(cx==2&&cz==4){
        const std::uint32_t seed=hash_cell(5,9,17);
        const float x=ox+48.0f+(unit_random(seed^0x88U)-0.5f)*2.8f;
        const float z=oz+48.0f+(unit_random(seed^0x55U)-0.5f)*2.8f;
        const float roof=9.0f+unit_random(seed^0x9abcU)*15.0f;
        // Residential rooftop garden with a simple pergola and planted troughs.
        const Color wood{0.34f,0.23f,0.15f,1};
        for(float side:{-1.0f,1.0f}){
            add({{x+side*2.0f,roof+1.15f,z},{0.09f,1.15f,0.09f},wood,false},true);
            add({{x+side*2.0f,roof+2.3f,z},{0.12f,0.08f,0.12f},wood,false},true);
            Box planter{{x+side*2.4f,roof+0.35f,z+0.6f},{0.68f,0.32f,0.42f},
                {0.30f,0.18f,0.11f,1},false};
            planter.shape=GeometryShape::SoftBox;add(planter,true);
            Box plants{{x+side*2.4f,roof+0.88f,z+0.6f},{0.58f,0.34f,0.35f},
                {0.18f,0.40f,0.24f,1},false};
            plants.shape=GeometryShape::Foliage;add(plants,true);
        }
        add({{x,roof+2.3f,z},{2.0f,0.08f,0.08f},wood,false},true);
    }

    if(cx==2&&cz==-1){
        // Mission landmark: a green-lit service shutter on the old district corner.
        const Color frame{0.12f,0.16f,0.15f,1};
        const Color shutter{0.16f,0.25f,0.21f,1};
        const Color green_light{0.18f,0.74f,0.40f,1};
        const float door_x=176.0f,door_z=-54.55f;
        add({{door_x,1.12f,door_z},{1.02f,1.08f,0.055f},shutter,false},true);
        add({{door_x-1.12f,1.12f,door_z-0.08f},{0.12f,1.16f,0.10f},frame,false},true);
        add({{door_x+1.12f,1.12f,door_z-0.08f},{0.12f,1.16f,0.10f},frame,false},true);
        add({{door_x,2.27f,door_z-0.08f},{1.23f,0.10f,0.10f},frame,false},true);
        for(int slat=0;slat<6;++slat)
            add({{door_x,0.44f+static_cast<float>(slat)*0.25f,door_z-0.13f},
                {0.94f,0.018f,0.018f},{0.28f,0.36f,0.31f,1},false},true);
        add({{door_x,2.52f,door_z-0.47f},{1.55f,0.10f,0.62f},
            {0.10f,0.13f,0.12f,1},false},true);
        add({{door_x,2.72f,door_z-0.62f},{0.64f,0.10f,0.045f},
            green_light,false},true);
        add({{door_x,0.20f,door_z-0.53f},{1.16f,0.12f,0.48f},
            {0.33f,0.38f,0.32f,1},false},true);
        add({{door_x-0.98f,2.91f,door_z-0.10f},{0.10f,0.16f,0.10f},
            {0.92f,0.70f,0.34f,1},false},true);
    }
    return chunk;
}

void CityWorld::reset(){
    player_position_={};player_velocity_={};player_facing_={0.0f,0.0f,-1.0f};
    player_animation_phase_=0.0f;player_longitudinal_acceleration_=0.0f;
    player_turn_amount_=0.0f;player_vertical_velocity_=0.0f;
    player_land_timer_=0.0f;player_air_time_=0.0f;player_on_ground_=true;player_running_=false;
    npc_elapsed_=0.0f;intro_elapsed_=0.0f;
    player_action_timer_=0.0f;player_action_=PlayerAction::None;
    player_home_={};has_player_home_=false;
    ambient_npcs_={};crowd_pedestrians_={};
    story_beat_=0;story_line_timer_=0.0f;package_delivered_=false;
    voice_event_id_=0;dialogue_line_id_=0;dialogue_phase_=0;dialogue_npc_index_=0;
    voice_speaker_id_=0;dialogue_timer_=0.0f;dialogue_cooldown_=0.0f;
    environment_={};
    environment_.time_of_day_hours=8.0f;
    environment_.weather=WeatherKind::Clear;
    environment_.daylight=0.5f;
    weather_timer_=0.0f;weather_sequence_=0;
    vehicle_position_={96.0f,0.0f,-6.0f};
    player_vehicle_position_=vehicle_position_;player_vehicle_color_={0.06f,0.25f,0.54f,1.0f};
    player_vehicle_heading_=0.0f;player_vehicle_speed_=0.0f;player_vehicle_health_=1.0f;
    player_vehicle_exists_=false;player_vehicle_occupied_=false;player_vehicle_stolen_=false;
    parked_mission_car_available_=true;wanted_level_=0;police_escape_timer_=0.0f;
    police_siren_phase_=0.0f;police_distance_=0.0f;police_position_={};
    police_forward_={1.0f,0.0f,0.0f};police_heading_=0.0f;police_speed_=0.0f;
    police_contact_timer_=0.0f;police_arrest_feedback_timer_=0.0f;police_active_=false;
    combat_cooldown_=0.0f;combat_feedback_timer_=0.0f;combat_hit_flash_timer_=0.0f;
    combat_swing_timer_=0.0f;combat_swing_phase_=0.0f;
    combat_hit_count_=0;combat_last_attack_hit_=false;combat_effect_position_={};
    mission_target_=vehicle_position_;
    mission_distance_=std::sqrt(mission_target_.x*mission_target_.x+
        mission_target_.z*mission_target_.z);
    mission_state_=MissionState::InProgress;
    mission_stage_=MissionStage::FindVehicle;
    active_chunks_.clear();active_chunks_.reserve(25);
    stream_center_initialized_=false;stream_center_x_=0;stream_center_z_=0;
    active_building_count_=0;streaming_stats_={};
    streaming_stats_.world_chunks_per_axis=kChunksPerAxis;
    streaming_stats_.active_radius=kChunkRadius;
    sync_chunks();
    assign_player_home();
    initialize_ambient_npcs();
    initialize_traffic_vehicles();
    render_interpolation_=1.0f;
    capture_render_previous_state();
}
void CityWorld::capture_render_previous_state() noexcept {
    previous_player_position_=player_position_;
    previous_player_facing_=player_facing_;
    previous_player_animation_phase_=player_animation_phase_;
    previous_player_vehicle_position_=player_vehicle_position_;
    previous_player_vehicle_heading_=player_vehicle_heading_;
    previous_police_position_=police_position_;
    previous_police_heading_=police_heading_;
    for(std::size_t i=0;i<ambient_npcs_.size();++i){
        previous_ambient_positions_[i]=ambient_npcs_[i].position;
        previous_ambient_facings_[i]=ambient_npcs_[i].facing;
        previous_ambient_animation_phases_[i]=ambient_npcs_[i].animation_phase;
    }
    for(std::size_t i=0;i<crowd_pedestrians_.size();++i){
        previous_crowd_positions_[i]=crowd_pedestrians_[i].position;
        previous_crowd_facings_[i]=crowd_pedestrians_[i].facing;
        previous_crowd_animation_phases_[i]=crowd_pedestrians_[i].animation_phase;
    }
    for(std::size_t i=0;i<traffic_vehicles_.size();++i){
        previous_traffic_positions_[i]=traffic_vehicles_[i].position;
        previous_traffic_forwards_[i]=traffic_vehicles_[i].forward;
    }
}
Vec3 CityWorld::interpolate_render_position(const Vec3&previous,const Vec3&current,
                                             float max_distance_squared)const noexcept {
    const Vec3 delta=current-previous;
    const float distance_squared=delta.x*delta.x+delta.y*delta.y+delta.z*delta.z;
    if(distance_squared>max_distance_squared)return current;
    return previous+delta*render_interpolation_;
}
Vec3 CityWorld::interpolate_render_direction(const Vec3&previous,const Vec3&current)const noexcept {
    Vec3 direction=previous+(current-previous)*render_interpolation_;
    float length=std::sqrt(direction.x*direction.x+direction.z*direction.z);
    if(length<1.0e-5f)direction=current;
    length=std::sqrt(direction.x*direction.x+direction.z*direction.z);
    if(length>1.0e-5f){direction.x/=length;direction.z/=length;}
    direction.y=0.0f;
    return direction;
}
void CityWorld::sync_chunks(){
    const int pcx=static_cast<int>(std::floor(player_position_.x/kChunkSize));
    const int pcz=static_cast<int>(std::floor(player_position_.z/kChunkSize));
    if(stream_center_initialized_&&pcx==stream_center_x_&&pcz==stream_center_z_)return;
    stream_center_x_=pcx;stream_center_z_=pcz;stream_center_initialized_=true;
    bool changed=false;
    auto keep=[&](const WorldChunk& c){
        return std::abs(c.x-pcx)<=kChunkRadius&&std::abs(c.z-pcz)<=kChunkRadius;
    };
    for(auto it=active_chunks_.begin();it!=active_chunks_.end();){
        if(!keep(*it)){active_building_count_-=it->building_count;
            streaming_stats_.resident_boxes-=it->high_detail_boxes.size();
            it=active_chunks_.erase(it);++streaming_stats_.evicted_chunks;changed=true;
        }else ++it;
    }
    for(int x=pcx-kChunkRadius;x<=pcx+kChunkRadius;++x){
        for(int z=pcz-kChunkRadius;z<=pcz+kChunkRadius;++z){
            if(x<-(kChunksPerAxis/2)||x>=(kChunksPerAxis/2)||
               z<-(kChunksPerAxis/2)||z>=(kChunksPerAxis/2))continue;
            const bool found=std::any_of(active_chunks_.begin(),active_chunks_.end(),
                [x,z](const WorldChunk& c){return c.x==x&&c.z==z;});
            if(!found){
                WorldChunk chunk=generate_chunk(x,z);
                active_building_count_+=chunk.building_count;
                streaming_stats_.resident_boxes+=chunk.high_detail_boxes.size();
                active_chunks_.push_back(std::move(chunk));
                ++streaming_stats_.generated_chunks;changed=true;
            }
        }
    }
    streaming_stats_.active_chunks=active_chunks_.size();
    if(changed){++static_geometry_revision_;if(static_geometry_revision_==0)++static_geometry_revision_;}
}
void CityWorld::assign_player_home() noexcept {
    float best=1.0e30f;
    bool found=false;
    for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
        if(room.kind!=InteriorKind::Home)continue;
        const float dx=room.entrance.x-player_position_.x;
        const float dz=room.entrance.z-player_position_.z;
        const float distance=dx*dx+dz*dz;
        if(distance<best){best=distance;player_home_=room;found=true;}
    }
    if(!found){
        // Early map seeds can have no nearby residence; use the nearest legal room
        // as Nico's starter apartment instead of leaving him without an address.
        for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
            const float dx=room.entrance.x-player_position_.x;
            const float dz=room.entrance.z-player_position_.z;
            const float distance=dx*dx+dz*dz;
            if(distance<best){best=distance;player_home_=room;found=true;}
        }
    }
    has_player_home_=found;
}
void CityWorld::initialize_ambient_npcs() noexcept {
    const float road_x=std::round(player_position_.x/32.0f)*32.0f;
    const float road_z=std::round(player_position_.z/32.0f)*32.0f;
    auto set_route=[&](std::size_t index,const Vec3&position,const Vec3&start,
                       const Vec3&end,float speed,int direction,float pause){
        AmbientNpc& npc=ambient_npcs_[index];
        npc.position=position;npc.route_start=start;npc.route_end=end;
        npc.speed=speed;npc.direction=direction;npc.pause_timer=pause;
        npc.animation_phase=static_cast<float>(index)*1.37f;
        static constexpr float schedule_offsets[8]={-0.14f,0.0f,0.11f,-0.18f,0.16f,-0.07f,0.13f,-0.04f};
        npc.routine_offset_hours=schedule_offsets[index];
        npc.speed_variation=0.92f+0.025f*static_cast<float>(index%7U);
        npc.object_use=NpcObjectUse::None;
        static constexpr float curiosity[8]={0.82f,0.45f,0.66f,0.31f,0.92f,0.56f,0.74f,0.38f};
        static constexpr float sociability[8]={0.42f,0.65f,0.80f,0.52f,0.78f,0.92f,0.35f,0.58f};
        static constexpr float patience[8]={0.65f,0.74f,0.38f,0.82f,0.46f,0.58f,0.77f,0.52f};
        static constexpr float caution[8]={0.33f,0.72f,0.48f,0.86f,0.25f,0.39f,0.67f,0.54f};
        npc.curiosity=curiosity[index];npc.sociability=sociability[index];
        npc.patience=patience[index];npc.caution=caution[index];
        npc.greeted_player=false;
        npc.activity=NpcActivity::Commuting;
        npc.routine_pause=2.5f+static_cast<float>(index)*0.8f;
        npc.sheltering=false;npc.inside_building=false;npc.exiting_building=false;
        npc.nav_points.clear();npc.nav_count=0;npc.nav_index=0;npc.building_visits=0;
        npc.routine_initialized=false;
        const Vec3 target=direction>0?end:start;
        const Vec3 delta=target-position;
        const float length=std::sqrt(delta.x*delta.x+delta.z*delta.z);
        npc.facing=length>1.0e-4f?Vec3{delta.x/length,0.0f,delta.z/length}:Vec3{0,0,1};
        npc.walking=pause<=0.0f;npc.watching=false;
    };
    set_route(0,{road_x+5.2f,0,road_z-18.0f},{road_x+5.2f,0,road_z-25.0f},
        {road_x+5.2f,0,road_z-8.0f},1.18f,1,0.0f);
    set_route(1,{road_x-5.2f,0,road_z+18.0f},{road_x-5.2f,0,road_z+8.0f},
        {road_x-5.2f,0,road_z+25.0f},1.05f,-1,0.45f);
    set_route(2,{road_x+18.0f,0,road_z+5.2f},{road_x+8.0f,0,road_z+5.2f},
        {road_x+25.0f,0,road_z+5.2f},1.32f,-1,0.9f);
    set_route(3,{road_x-18.0f,0,road_z-5.2f},{road_x-25.0f,0,road_z-5.2f},
        {road_x-8.0f,0,road_z-5.2f},0.92f,1,1.25f);
    set_route(4,{road_x+37.2f,0,road_z+2.0f},{road_x+37.2f,0,road_z-12.0f},
        {road_x+37.2f,0,road_z+14.0f},1.12f,-1,0.3f);
    set_route(5,{road_x-37.2f,0,road_z+1.5f},{road_x-37.2f,0,road_z-12.0f},
        {road_x-37.2f,0,road_z+14.0f},1.04f,1,0.6f);
    set_route(6,{road_x+2.0f,0,road_z-37.2f},{road_x-12.0f,0,road_z-37.2f},
        {road_x+14.0f,0,road_z-37.2f},1.22f,-1,0.2f);
    set_route(7,{road_x-2.0f,0,road_z+37.2f},{road_x-14.0f,0,road_z+37.2f},
        {road_x+12.0f,0,road_z+37.2f},0.98f,1,0.8f);

    auto nearest_interior=[&](const Vec3&from,InteriorKind kind,BuildingInterior&result){
        float best=1.0e30f;bool found=false;
        for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
            if(room.kind!=kind)continue;
            const float dx=room.entrance.x-from.x,dz=room.entrance.z-from.z;
            const float distance=dx*dx+dz*dz;
            if(distance<best){best=distance;result=room;found=true;}
        }
        return found;
    };
    auto nearest_any=[&](const Vec3&from,BuildingInterior&result){
        float best=1.0e30f;bool found=false;
        for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
            const float dx=room.entrance.x-from.x,dz=room.entrance.z-from.z;
            const float distance=dx*dx+dz*dz;
            if(distance<best){best=distance;result=room;found=true;}
        }
        return found;
    };
    for(AmbientNpc&npc:ambient_npcs_){
        npc.has_home=nearest_interior(npc.position,InteriorKind::Home,npc.home);
        npc.has_workplace=nearest_interior(npc.position,InteriorKind::Workplace,npc.workplace);
        npc.has_shop=nearest_interior(npc.position,InteriorKind::Shop,npc.shop);
        BuildingInterior fallback;
        if(nearest_any(npc.position,fallback)){
            if(!npc.has_home)npc.home=fallback;
            if(!npc.has_workplace)npc.workplace=fallback;
            if(!npc.has_shop)npc.shop=fallback;
        }else{
            npc.home={};npc.workplace={};npc.shop={};
        }
    }
    npc_anchor_position_=player_position_;
    initialize_crowd_pedestrians();
}
void CityWorld::initialize_crowd_pedestrians() noexcept {
    const float road_x=std::round(player_position_.x/32.0f)*32.0f;
    const float road_z=std::round(player_position_.z/32.0f)*32.0f;
    static constexpr Color shirts[8]={
        {0.18f,0.32f,0.42f,1},{0.49f,0.22f,0.16f,1},
        {0.27f,0.37f,0.23f,1},{0.48f,0.40f,0.27f,1},
        {0.20f,0.25f,0.31f,1},{0.44f,0.29f,0.35f,1},
        {0.36f,0.39f,0.40f,1},{0.58f,0.48f,0.34f,1}};
    static constexpr Color pants[8]={
        {0.12f,0.15f,0.18f,1},{0.25f,0.22f,0.18f,1},
        {0.17f,0.20f,0.19f,1},{0.28f,0.25f,0.21f,1},
        {0.14f,0.16f,0.20f,1},{0.20f,0.18f,0.21f,1},
        {0.23f,0.24f,0.22f,1},{0.16f,0.17f,0.16f,1}};
    static constexpr Color skins[8]={
        {0.72f,0.52f,0.39f,1},{0.48f,0.32f,0.23f,1},
        {0.83f,0.65f,0.51f,1},{0.61f,0.42f,0.31f,1},
        {0.76f,0.57f,0.43f,1},{0.56f,0.37f,0.28f,1},
        {0.88f,0.70f,0.56f,1},{0.39f,0.27f,0.21f,1}};
    static constexpr Color hairs[8]={
        {0.055f,0.045f,0.040f,1},{0.16f,0.085f,0.035f,1},
        {0.10f,0.075f,0.055f,1},{0.22f,0.17f,0.12f,1},
        {0.035f,0.030f,0.028f,1},{0.12f,0.08f,0.055f,1},
        {0.29f,0.20f,0.12f,1},{0.07f,0.055f,0.045f,1}};
    for(std::size_t index=0;index<crowd_pedestrians_.size();++index){
        CrowdPedestrian&ped=crowd_pedestrians_[index];
        const bool along_z=index<12U;
        const std::size_t route_index=index%12U;
        const int street=static_cast<int>(route_index/4U)-1;
        const float side=((route_index/2U)%2U)==0U?-1.0f:1.0f;
        const std::uint32_t seed=hash_cell(
            static_cast<int>(std::floor(player_position_.x/32.0f)),
            static_cast<int>(std::floor(player_position_.z/32.0f)),
            static_cast<int>(0xC000U+index*37U));
        ped.active=true;
        ped.direction=(seed&1U)==0U?1:-1;
        ped.speed=0.82f+unit_random(seed^0x17U)*0.72f;
        ped.animation_phase=unit_random(seed^0x91U)*6.2831853f;
        ped.pause_timer=unit_random(seed^0xA3U)*0.45f;
        ped.outfit_style=static_cast<std::uint8_t>(index%6U);
        const std::size_t palette=(seed>>8U)%8U;
        ped.shirt=shirts[palette];ped.pants=pants[palette];
        ped.skin=skins[palette];ped.hair=hairs[palette];
        ped.body_height=0.91f+unit_random(seed^0x55U)*0.19f;
        ped.body_width=0.91f+unit_random(seed^0x71U)*0.17f;
        if(along_z){
            const float lane_x=road_x+static_cast<float>(street)*32.0f+side*5.2f;
            ped.route_start={lane_x,0.0f,road_z-47.0f};
            ped.route_end={lane_x,0.0f,road_z+47.0f};
            const float along=-37.0f+unit_random(seed^0xA7U)*74.0f;
            ped.position={lane_x,0.0f,road_z+along};
        }else{
            const float lane_z=road_z+static_cast<float>(street)*32.0f+side*5.2f;
            ped.route_start={road_x-47.0f,0.0f,lane_z};
            ped.route_end={road_x+47.0f,0.0f,lane_z};
            const float along=-37.0f+unit_random(seed^0xA7U)*74.0f;
            ped.position={road_x+along,0.0f,lane_z};
        }
        const Vec3&target=ped.direction>0?ped.route_end:ped.route_start;
        const float dx=target.x-ped.position.x,dz=target.z-ped.position.z;
        const float distance=std::sqrt(dx*dx+dz*dz);
        ped.facing=distance>1.0e-4f?Vec3{dx/distance,0.0f,dz/distance}:Vec3{0,0,1};
    }
}
void CityWorld::update_crowd_pedestrians(float dt) noexcept {
    for(CrowdPedestrian&ped:crowd_pedestrians_){
        if(!ped.active)continue;
        if(ped.pause_timer>0.0f){
            ped.pause_timer=std::max(0.0f,ped.pause_timer-dt);
            continue;
        }
        const Vec3&target=ped.direction>0?ped.route_end:ped.route_start;
        const float dx=target.x-ped.position.x,dz=target.z-ped.position.z;
        const float distance=std::sqrt(dx*dx+dz*dz);
        if(distance<0.34f){
            ped.position=target;
            ped.direction=-ped.direction;
            ped.pause_timer=0.30f+static_cast<float>(ped.outfit_style)*0.055f;
            continue;
        }
        ped.facing={dx/distance,0.0f,dz/distance};
        const float step=std::min(ped.speed*dt,distance);
        ped.position.x+=ped.facing.x*step;
        ped.position.z+=ped.facing.z*step;
        if(step>0.015f)
            ped.animation_phase+=step*(6.28318530718f/2.20f);
    }
}
void CityWorld::update_ambient_npcs(float dt) noexcept {
    auto push_waypoint=[](AmbientNpc&npc,const Vec3&point){
        if(npc.nav_points.size()<256U)npc.nav_points.push_back(point);
        npc.nav_count=npc.nav_points.size();
    };
    auto begin_trip=[&](AmbientNpc&npc,const BuildingInterior&destination){
        npc.nav_points.clear();npc.nav_count=0;npc.nav_index=0;
        npc.destination_interior=destination;
        npc.exiting_building=npc.inside_building;
        npc.object_use=NpcObjectUse::None;

        // Build a local navigation field from the streamed city. Each furnished
        // ground floor becomes one obstacle with a single legal doorway crossing;
        // closed buildings remain solid obstacles.
        std::vector<NavigationObstacle> obstacles;
        std::vector<NavigationPortal> portals;
        obstacles.reserve(160U);portals.reserve(64U);
        for(const WorldChunk&chunk:active_chunks_){
            for(const BuildingInterior&room:chunk.interiors){
                const float min_x=room.center.x-room.half_width;
                const float max_x=room.center.x+room.half_width;
                const float min_z=room.center.z-room.half_depth;
                const float max_z=room.center.z+room.half_depth;
                const std::int32_t portal_index=static_cast<std::int32_t>(portals.size());
                portals.push_back({room.center.x,min_z,1.45f});
                obstacles.push_back({min_x,max_x,min_z,max_z,portal_index});
            }
            for(const Box&building:chunk.collision_boxes){
                if(building.half_extent.x<2.5f||building.half_extent.z<2.5f)continue;
                const bool represented_by_room=std::any_of(chunk.interiors.begin(),
                    chunk.interiors.end(),[&](const BuildingInterior&room){
                        return std::abs(room.center.x-building.center.x)<0.2f&&
                               std::abs(room.center.z-building.center.z)<0.2f;
                    });
                if(represented_by_room)continue;
                obstacles.push_back({building.center.x-building.half_extent.x,
                    building.center.x+building.half_extent.x,
                    building.center.z-building.half_extent.z,
                    building.center.z+building.half_extent.z,-1});
            }
        }
        std::vector<Vec3> solved_path;
        if(CityNavigation::find_path(npc.position,destination.inside,obstacles,portals,
                                     solved_path,2.0f,65536U)){
            npc.nav_points=std::move(solved_path);
            npc.nav_count=npc.nav_points.size();
            npc.nav_index=npc.nav_count>1U?1U:0U;
            return;
        }

        // Conservative fallback for a temporarily incomplete streamed nav field.
        Vec3 origin=npc.position;
        if(npc.inside_building){
            push_waypoint(npc,npc.current_interior.entrance);
            origin=npc.current_interior.entrance;
        }
        const float start_road_x=std::round(origin.x/32.0f)*32.0f;
        const float start_road_z=std::round(origin.z/32.0f)*32.0f;
        const float start_side_x=origin.x>=start_road_x?5.2f:-5.2f;
        const float start_side_z=origin.z>=start_road_z?5.2f:-5.2f;
        const Vec3 start_sidewalk{start_road_x+start_side_x,0.0f,start_road_z+start_side_z};
        push_waypoint(npc,start_sidewalk);
        const float target_road_x=std::round(destination.entrance.x/32.0f)*32.0f;
        const float target_road_z=std::round(destination.entrance.z/32.0f)*32.0f;
        const float target_side_x=destination.entrance.x>=target_road_x?5.2f:-5.2f;
        const float target_side_z=destination.entrance.z>=target_road_z?5.2f:-5.2f;
        const float target_walk_x=target_road_x+target_side_x;
        const float target_walk_z=target_road_z+target_side_z;
        push_waypoint(npc,{target_walk_x,0.0f,start_sidewalk.z});
        push_waypoint(npc,{target_walk_x,0.0f,target_walk_z});
        push_waypoint(npc,{destination.entrance.x,0.0f,target_walk_z});
        push_waypoint(npc,destination.entrance);
        push_waypoint(npc,destination.inside);
    };
    for(std::size_t index=0;index<ambient_npcs_.size();++index){
        AmbientNpc&npc=ambient_npcs_[index];
        const float local_hour=std::fmod(environment_.time_of_day_hours+
            npc.routine_offset_hours+24.0f,24.0f);
        NpcActivity scheduled=NpcActivity::Resting;
        switch(index){
            case 0:
                scheduled=((local_hour>=6.0f&&local_hour<9.0f)||(local_hour>=17.0f&&local_hour<20.0f))?
                    NpcActivity::Commuting:(local_hour>=9.0f&&local_hour<17.0f?
                    NpcActivity::Working:NpcActivity::Resting);
                break;
            case 1:
                scheduled=(local_hour>=7.0f&&local_hour<18.0f)?NpcActivity::Working:
                    ((local_hour>=5.0f&&local_hour<7.0f)||(local_hour>=18.0f&&local_hour<20.0f)?
                    NpcActivity::Commuting:NpcActivity::Resting);
                break;
            case 2:
                scheduled=(local_hour>=6.0f&&local_hour<12.0f)?NpcActivity::Working:
                    ((local_hour>=12.0f&&local_hour<13.0f)?NpcActivity::Shopping:
                    (local_hour>=13.0f&&local_hour<14.0f?NpcActivity::Working:
                    (local_hour>=14.0f&&local_hour<15.0f?NpcActivity::Socializing:
                    (local_hour>=15.0f&&local_hour<19.0f?NpcActivity::Working:NpcActivity::Resting))));
                break;
            case 3:
                scheduled=(local_hour>=7.0f&&local_hour<9.0f)?NpcActivity::Commuting:
                    ((local_hour>=9.0f&&local_hour<12.0f)?NpcActivity::Working:
                    ((local_hour>=12.0f&&local_hour<13.0f)?NpcActivity::Shopping:
                    ((local_hour>=13.0f&&local_hour<17.0f)?NpcActivity::Working:
                    ((local_hour>=17.0f&&local_hour<21.0f)?NpcActivity::Socializing:NpcActivity::Resting))));
                break;
            case 4:
                scheduled=(local_hour>=7.0f&&local_hour<9.0f)?NpcActivity::Commuting:
                    ((local_hour>=9.0f&&local_hour<12.0f)?NpcActivity::Working:
                    ((local_hour>=12.0f&&local_hour<13.0f)?NpcActivity::Shopping:
                    ((local_hour>=13.0f&&local_hour<15.0f)?NpcActivity::Working:
                    ((local_hour>=15.0f&&local_hour<20.0f)?NpcActivity::Socializing:NpcActivity::Resting))));
                break;
            case 5:
                scheduled=(local_hour>=6.0f&&local_hour<14.0f)?NpcActivity::Working:
                    ((local_hour>=14.0f&&local_hour<17.0f)?NpcActivity::Socializing:NpcActivity::Resting);
                break;
            case 6:
                scheduled=(local_hour>=6.0f&&local_hour<8.0f)?NpcActivity::Commuting:
                    ((local_hour>=8.0f&&local_hour<16.0f)?NpcActivity::Working:
                    ((local_hour>=16.0f&&local_hour<21.0f)?NpcActivity::Socializing:NpcActivity::Resting));
                break;
            default:
                scheduled=(local_hour>=7.0f&&local_hour<9.0f)?NpcActivity::Shopping:
                    ((local_hour>=9.0f&&local_hour<18.0f)?NpcActivity::Working:
                    ((local_hour>=18.0f&&local_hour<22.0f)?NpcActivity::Socializing:NpcActivity::Resting));
                break;
        }
        const bool seek_shelter=environment_.rain_intensity>0.48f&&
            (index==1U||index==3U||index==4U);
        if(seek_shelter)scheduled=NpcActivity::Sheltering;
        const BuildingInterior*destination=&npc.workplace;
        if(scheduled==NpcActivity::Resting||
           (scheduled==NpcActivity::Commuting&&local_hour>=16.0f))destination=&npc.home;
        else if(scheduled==NpcActivity::Shopping||scheduled==NpcActivity::Socializing||
                scheduled==NpcActivity::Sheltering)destination=&npc.shop;
        const bool schedule_changed=!npc.routine_initialized||npc.activity!=scheduled;
        const bool destination_changed=npc.routine_initialized&&
            (std::abs(npc.destination_interior.entrance.x-destination->entrance.x)>0.1f||
             std::abs(npc.destination_interior.entrance.z-destination->entrance.z)>0.1f);
        if(schedule_changed||destination_changed){
            npc.activity=scheduled;npc.sheltering=seek_shelter;
            if(destination->half_width>0.0f&&destination->half_depth>0.0f)
                begin_trip(npc,*destination);
            npc.routine_initialized=true;
        }
        if(!npc.walking)
            npc.animation_phase+=dt*(0.32f+npc.curiosity*0.34f)*npc.speed_variation;
        const float dx=player_position_.x-npc.position.x;
        const float dz=player_position_.z-npc.position.z;
        const float distance_squared=dx*dx+dz*dz;
        const float player_notice_radius=5.6f+npc.curiosity*2.8f;

        if(npc.panic_timer>0.0f){
            npc.panic_timer=std::max(0.0f,npc.panic_timer-dt);
            npc.watching=false;npc.walking=true;npc.facing=npc.panic_direction;
            Vec3 forward=npc.panic_direction;
            float forward_length=std::sqrt(forward.x*forward.x+forward.z*forward.z);
            if(forward_length<1.0e-3f){
                forward=npc.facing;
                forward_length=std::sqrt(forward.x*forward.x+forward.z*forward.z);
            }
            if(forward_length<1.0e-3f){forward={1.0f,0.0f,0.0f};forward_length=1.0f;}
            forward=forward*(1.0f/forward_length);
            const float escape_step=3.25f*dt;
            Vec3 escape=npc.position+forward*escape_step;
            if(!collides_with_building(escape)){
                npc.position=escape;
                npc.animation_phase+=escape_step*(6.28318530718f/1.85f);
            }
            else{
                // Look ahead far enough to find an actual open sidewalk exit. The
                // current point can be inside the collision margin of a wall, so a
                // tiny one-frame probe would incorrectly reject every direction.
                const Vec3 side{-forward.z,0.0f,forward.x};
                Vec3 route_axis=npc.route_end-npc.route_start;
                const float route_length=std::sqrt(route_axis.x*route_axis.x+route_axis.z*route_axis.z);
                if(route_length>1.0e-3f)route_axis=route_axis*(1.0f/route_length);
                else route_axis=side;
                const Vec3 alternatives[10]={forward,side,side*(-1.0f),forward*(-1.0f),
                    (forward+side)*0.70710678f,(forward-side)*0.70710678f,
                    (forward*(-1.0f)+side)*0.70710678f,
                    (forward*(-1.0f)-side)*0.70710678f,route_axis,route_axis*(-1.0f)};
                for(const Vec3&direction:alternatives){
                    const Vec3 clearance_probe=npc.position+direction*1.15f;
                    if(!collides_with_building(clearance_probe)){
                        npc.position=npc.position+direction*(2.4f*dt);break;
                    }
                }
            }
            if(npc.panic_timer<=0.0f){
                npc.routine_initialized=false;npc.nav_points.clear();
                npc.nav_count=0;npc.nav_index=0;
            }
            continue;
        }

        // Lightweight perception and memory: pedestrians notice the player,
        // their current destination, nearby traffic, weather and other residents.
        NpcFocus next_focus=NpcFocus::None;
        std::size_t peer_index=ambient_npcs_.size();
        const float social_radius=3.1f+npc.sociability*3.0f;
        float peer_distance_squared=social_radius*social_radius;
        if(!npc.inside_building&&scheduled==NpcActivity::Socializing){
            for(std::size_t other=0;other<ambient_npcs_.size();++other){
                if(other==index)continue;
                const AmbientNpc&peer=ambient_npcs_[other];
                if(peer.inside_building)continue;
                const float px=peer.position.x-npc.position.x;
                const float pz=peer.position.z-npc.position.z;
                const float pd=px*px+pz*pz;
                if(pd<peer_distance_squared){peer_distance_squared=pd;peer_index=other;}
            }
        }
        bool traffic_near=false,parked_vehicle_near=false,mission_object_near=false;
        if(!npc.inside_building){
            for(const TrafficVehicle&vehicle:traffic_vehicles_){
                const float vx=vehicle.position.x-npc.position.x;
                const float vz=vehicle.position.z-npc.position.z;
                if(vx*vx+vz*vz<5.8f*5.8f){traffic_near=true;break;}
            }
            const float car_dx=vehicle_position_.x-npc.position.x;
            const float car_dz=vehicle_position_.z-npc.position.z;
            parked_vehicle_near=car_dx*car_dx+car_dz*car_dz<6.0f*6.0f;
            if(mission_stage_!=MissionStage::FindVehicle&&
               mission_stage_!=MissionStage::Completed){
                const float object_dx=mission_target_.x-npc.position.x;
                const float object_dz=mission_target_.z-npc.position.z;
                mission_object_near=object_dx*object_dx+object_dz*object_dz<6.0f*6.0f;
            }
        }
        if(seek_shelter)next_focus=NpcFocus::Weather;
        else if(!npc.inside_building&&distance_squared<player_notice_radius*player_notice_radius)
            next_focus=NpcFocus::Player;
        else if(peer_index<ambient_npcs_.size())next_focus=NpcFocus::Peer;
        else if(mission_object_near)next_focus=NpcFocus::MissionObject;
        else if(parked_vehicle_near)next_focus=NpcFocus::Vehicle;
        else if(traffic_near)next_focus=NpcFocus::Traffic;
        else if(npc.inside_building){
            next_focus=npc.current_interior.kind==InteriorKind::Home?NpcFocus::Home:
                (npc.current_interior.kind==InteriorKind::Workplace?NpcFocus::Work:NpcFocus::Shop);
        }else if(scheduled==NpcActivity::Shopping||scheduled==NpcActivity::Socializing||
                 scheduled==NpcActivity::Sheltering)next_focus=NpcFocus::Shop;
        else if(scheduled==NpcActivity::Resting||
                (scheduled==NpcActivity::Commuting&&local_hour>=16.0f))next_focus=NpcFocus::Home;
        else next_focus=NpcFocus::Work;

        if(next_focus!=npc.focus){
            npc.focus=next_focus;
            const std::size_t slot=static_cast<std::size_t>(next_focus);
            if(slot<npc.memory_observations.size()&&
               npc.memory_observations[slot]<65535U)++npc.memory_observations[slot];
        }
        if(!npc.inside_building&&distance_squared<8.0f*8.0f)
            npc.player_affinity=std::min(1.0f,npc.player_affinity+
                dt*(0.0010f+npc.sociability*0.0018f+npc.curiosity*0.0005f));
        if(peer_index<ambient_npcs_.size()){
            AmbientNpc&peer=ambient_npcs_[peer_index];
            const float bond=std::min(1.0f,npc.relationships[peer_index]+
                dt*(0.0028f+npc.sociability*0.0062f));
            npc.relationships[peer_index]=bond;
            peer.relationships[index]=std::max(peer.relationships[index],bond);
            const float pd=std::sqrt(std::max(peer_distance_squared,1.0e-5f));
            npc.facing={(peer.position.x-npc.position.x)/pd,0.0f,
                (peer.position.z-npc.position.z)/pd};
        }
        if(!npc.inside_building&&distance_squared<player_notice_radius*player_notice_radius){
            npc.watching=true;
            if(distance_squared>1.0e-5f){
                const float distance=std::sqrt(distance_squared);
                npc.facing={dx/distance,0.0f,dz/distance};
                if(distance<2.10f+(1.0f-npc.caution)*0.72f){
                    const float step=std::min((0.45f+npc.caution*0.35f)*dt,0.035f);
                    npc.position.x-=npc.facing.x*step;
                    npc.position.z-=npc.facing.z*step;
                }
            }
            npc.walking=false;
            continue;
        }
        npc.watching=false;
        if(npc.nav_index<npc.nav_count){
            const Vec3 target=npc.nav_points[npc.nav_index];
            const float tx=target.x-npc.position.x,tz=target.z-npc.position.z;
            const float distance=std::sqrt(tx*tx+tz*tz);
            if(distance<0.34f){
                npc.position=target;
                ++npc.nav_index;
                if(npc.exiting_building){
                    const float room_dx=std::abs(npc.position.x-npc.current_interior.center.x);
                    const float room_dz=npc.position.z-npc.current_interior.center.z;
                    const bool still_inside=room_dx<npc.current_interior.half_width-0.15f&&
                        room_dz>-npc.current_interior.half_depth+0.15f&&
                        room_dz<npc.current_interior.half_depth-0.15f;
                    if(!still_inside){npc.inside_building=false;npc.exiting_building=false;
                        npc.object_use=NpcObjectUse::None;}
                }
                if(npc.nav_index>=npc.nav_count){
                    npc.inside_building=true;
                    npc.current_interior=npc.destination_interior;
                    npc.object_use=npc.current_interior.kind==InteriorKind::Workplace?NpcObjectUse::Desk:
                        (npc.current_interior.kind==InteriorKind::Shop?NpcObjectUse::Counter:NpcObjectUse::Bed);
                    ++npc.building_visits;
                    npc.nav_points.clear();npc.nav_count=0;npc.nav_index=0;npc.walking=false;
                }
                continue;
            }
            float speed=npc.speed*npc.speed_variation*(0.90f+0.20f*npc.patience);
            if(npc.activity==NpcActivity::Commuting)speed*=1.30f;
            else if(npc.activity==NpcActivity::Working)speed*=0.86f;
            else if(npc.activity==NpcActivity::Shopping)speed*=0.82f;
            else if(npc.activity==NpcActivity::Socializing)speed*=0.76f;
            if(environment_.rain_intensity>0.25f)speed*=0.82f;
            const float step=std::min(speed*dt,distance);
            npc.facing={tx/distance,0.0f,tz/distance};
            Vec3 candidate=npc.position+npc.facing*step;
            if(!npc.inside_building&&collides_with_building(candidate)){
                const Vec3 x_slide{candidate.x,npc.position.y,npc.position.z};
                const Vec3 z_slide{npc.position.x,npc.position.y,candidate.z};
                if(!collides_with_building(x_slide))candidate=x_slide;
                else if(!collides_with_building(z_slide))candidate=z_slide;
                else{npc.walking=false;continue;}
            }
            npc.position=candidate;npc.walking=step>0.0f;
            continue;
        }
        npc.walking=false;
    }
}
void CityWorld::initialize_traffic_vehicles() noexcept {
    const float road_x=std::round(player_position_.x/32.0f)*32.0f;
    const float road_z=std::round(player_position_.z/32.0f)*32.0f;
    auto set_route=[&](std::size_t index,const Vec3&position,const Vec3&start,
                       const Vec3&end,float speed,int direction,bool along_z,Color color,bool utility_van){
        TrafficVehicle& vehicle=traffic_vehicles_[index];
        vehicle.position=position;vehicle.route_start=start;vehicle.route_end=end;
        vehicle.cruise_speed=speed;vehicle.current_speed=speed*0.78f;
        vehicle.direction=direction;vehicle.along_z=along_z;
        vehicle.color=color;vehicle.pause_timer=0.0f;vehicle.braking=false;
        vehicle.utility_van=utility_van;vehicle.active=true;
        const Vec3 target=direction>0?end:start;
        const Vec3 delta=target-position;
        const float length=std::sqrt(delta.x*delta.x+delta.z*delta.z);
        vehicle.forward=length>1.0e-4f?
            Vec3{delta.x/length,0.0f,delta.z/length}:Vec3{0,0,1};
    };
    // Three compact cars circulate on separate lanes, outside the player's starting point.
    set_route(0,{road_x-2.35f,0,road_z-36.0f},
        {road_x-2.35f,0,road_z-50.0f},{road_x-2.35f,0,road_z+50.0f},
        4.25f,1,true,{0.68f,0.17f,0.12f,1},false);
    set_route(1,{road_x+2.35f,0,road_z+36.0f},
        {road_x+2.35f,0,road_z-50.0f},{road_x+2.35f,0,road_z+50.0f},
        3.65f,-1,true,{0.13f,0.31f,0.48f,1},false);
    set_route(2,{road_x+36.0f,0,road_z-2.35f},
        {road_x-50.0f,0,road_z-2.35f},{road_x+50.0f,0,road_z-2.35f},
        3.95f,-1,false,{0.66f,0.52f,0.16f,1},false);
    set_route(3,{road_x-29.65f,0,road_z-34.0f},
        {road_x-29.65f,0,road_z-50.0f},{road_x-29.65f,0,road_z+50.0f},
        3.25f,1,true,{0.20f,0.39f,0.24f,1},true);
    set_route(4,{road_x+34.0f,0,road_z+29.65f},
        {road_x-50.0f,0,road_z+29.65f},{road_x+50.0f,0,road_z+29.65f},
        4.55f,1,false,{0.45f,0.46f,0.43f,1},false);
    set_route(5,{road_x-34.0f,0,road_z-29.65f},
        {road_x-50.0f,0,road_z-29.65f},{road_x+50.0f,0,road_z-29.65f},
        3.70f,-1,false,{0.20f,0.29f,0.42f,1},false);
    traffic_anchor_position_=player_position_;
}
void CityWorld::update_traffic_vehicles(float dt) noexcept {
    for(std::size_t i=0;i<traffic_vehicles_.size();++i){
        TrafficVehicle& vehicle=traffic_vehicles_[i];
        if(!vehicle.active)continue;
        const Vec3 target=vehicle.direction>0?vehicle.route_end:vehicle.route_start;
        const float tx=target.x-vehicle.position.x,tz=target.z-vehicle.position.z;
        const float route_distance=std::sqrt(tx*tx+tz*tz);
        if(route_distance<0.38f){
            vehicle.position=target;
            vehicle.direction=-vehicle.direction;
            vehicle.pause_timer=0.45f;
            vehicle.current_speed=0.0f;
        }
        const Vec3 next_target=vehicle.direction>0?vehicle.route_end:vehicle.route_start;
        const float nx=next_target.x-vehicle.position.x,nz=next_target.z-vehicle.position.z;
        const float distance=std::sqrt(nx*nx+nz*nz);
        if(distance>1.0e-4f)
            vehicle.forward={nx/distance,0.0f,nz/distance};
        bool should_brake=false;
        const Vec3 right{vehicle.forward.z,0.0f,-vehicle.forward.x};
        const float stopping_distance=5.0f+
            vehicle.current_speed*vehicle.current_speed/(2.0f*4.8f);
        auto hazard_in_lane=[&](const Vec3&hazard,float max_ahead,float half_lane){
            const float dx=hazard.x-vehicle.position.x;
            const float dz=hazard.z-vehicle.position.z;
            const float ahead=dx*vehicle.forward.x+dz*vehicle.forward.z;
            const float lateral=std::abs(dx*right.x+dz*right.z);
            return ahead>0.45f&&ahead<max_ahead&&lateral<half_lane;
        };
        if(hazard_in_lane(player_position_,stopping_distance,2.5f))
            should_brake=true;
        for(const AmbientNpc& npc:ambient_npcs_){
            if(hazard_in_lane(npc.position,stopping_distance+1.5f,1.35f)){
                should_brake=true;
                break;
            }
        }
        if(!should_brake){
            for(const CrowdPedestrian&ped:crowd_pedestrians_){
                if(ped.active&&hazard_in_lane(ped.position,stopping_distance+1.5f,1.25f)){
                    should_brake=true;
                    break;
                }
            }
        }
        for(std::size_t other=0;other<traffic_vehicles_.size();++other){
            if(other==i)continue;
            const TrafficVehicle& lead=traffic_vehicles_[other];
            if(!lead.active||!hazard_in_lane(lead.position,
                stopping_distance+std::max(2.0f,vehicle.current_speed*0.85f),2.35f))
                continue;
            const float relative_speed=vehicle.current_speed-lead.current_speed;
            if(relative_speed>0.15f||
               (lead.current_speed<0.25f&&vehicle.current_speed>0.25f)){
                should_brake=true;
                break;
            }
        }
        vehicle.braking=should_brake;
        if(vehicle.pause_timer>0.0f){
            vehicle.pause_timer=std::max(0.0f,vehicle.pause_timer-dt);
            vehicle.current_speed=std::max(0.0f,vehicle.current_speed-4.5f*dt);
            continue;
        }
        const float desired_speed=vehicle.braking?0.0f:vehicle.cruise_speed;
        const float acceleration=vehicle.braking?4.8f:2.4f;
        const float change=acceleration*dt;
        vehicle.current_speed+=std::max(-change,std::min(change,desired_speed-vehicle.current_speed));
        if(vehicle.current_speed<0.035f)vehicle.current_speed=0.0f;
        const float step=std::min(vehicle.current_speed*dt,distance);
        vehicle.position.x+=vehicle.forward.x*step;
        vehicle.position.z+=vehicle.forward.z*step;
    }
}
void CityWorld::update_player_vehicle(float dt,const InputState&input) noexcept {
    if(!player_vehicle_occupied_)return;
    const float steer=clamp_input(input.move_x);
    const float throttle=clamp_input(-input.move_z);
    if(throttle>0.05f){
        const float acceleration=player_vehicle_speed_<0.0f?15.0f:8.2f;
        player_vehicle_speed_=std::min(28.0f,player_vehicle_speed_+throttle*acceleration*dt);
    }else if(throttle< -0.05f){
        if(player_vehicle_speed_>0.55f)
            player_vehicle_speed_=std::max(0.0f,player_vehicle_speed_-13.0f*(-throttle)*dt);
        else player_vehicle_speed_=std::max(-7.0f,player_vehicle_speed_+throttle*5.0f*dt);
    }else{
        const float drag=1.05f*dt;
        if(player_vehicle_speed_>0.0f)player_vehicle_speed_=std::max(0.0f,player_vehicle_speed_-drag);
        else player_vehicle_speed_=std::min(0.0f,player_vehicle_speed_+drag);
    }
    const float speed_factor=std::max(0.22f,std::min(1.0f,std::abs(player_vehicle_speed_)/8.0f));
    player_vehicle_heading_+=steer*1.75f*speed_factor*dt*(player_vehicle_speed_>=0.0f?1.0f:-1.0f);
    constexpr float pi=3.14159265358979323846f;
    if(player_vehicle_heading_>pi)player_vehicle_heading_-=2.0f*pi;
    if(player_vehicle_heading_<-pi)player_vehicle_heading_+=2.0f*pi;
    const Vec3 forward{std::cos(player_vehicle_heading_),0.0f,std::sin(player_vehicle_heading_)};
    const Vec3 right{-forward.z,0.0f,forward.x};
    Vec3 next=player_vehicle_position_+forward*(player_vehicle_speed_*dt);
    auto blocked=[&](const Vec3&center){
        return collides_with_building(center)||
            collides_with_building(center+forward*1.42f)||
            collides_with_building(center-forward*1.42f)||
            collides_with_building(center+right*0.78f)||
            collides_with_building(center-right*0.78f);
    };
    bool hit=blocked(next);
    if(parked_mission_car_available_){
        const float dx=vehicle_position_.x-next.x,dz=vehicle_position_.z-next.z;
        if(dx*dx+dz*dz<3.65f*3.65f)hit=true;
    }
    for(const TrafficVehicle&traffic:traffic_vehicles_){
        if(!traffic.active)continue;
        const float dx=traffic.position.x-next.x,dz=traffic.position.z-next.z;
        if(dx*dx+dz*dz<3.45f*3.45f){hit=true;break;}
    }
    if(!hit){
        for(const AmbientNpc&npc:ambient_npcs_){
            if(npc.inside_building)continue;
            const float dx=npc.position.x-next.x,dz=npc.position.z-next.z;
            if(dx*dx+dz*dz<2.1f*2.1f){hit=true;break;}
        }
    }
    if(hit){
        player_vehicle_speed_=-player_vehicle_speed_*0.16f;
        player_vehicle_health_=std::max(0.0f,player_vehicle_health_-0.035f);
    }else player_vehicle_position_=next;
    player_position_=player_vehicle_position_;
    player_facing_=forward;
    player_velocity_=forward*player_vehicle_speed_;
}

void CityWorld::update_police(float dt) noexcept {
    if(wanted_level_==0U){police_active_=false;police_speed_=0.0f;police_distance_=0.0f;return;}
    const Vec3 target=player_vehicle_occupied_?player_vehicle_position_:player_position_;
    if(!police_active_){
        const Vec3 forward=player_vehicle_occupied_?
            Vec3{std::cos(player_vehicle_heading_),0.0f,std::sin(player_vehicle_heading_)}:player_facing_;
        const Vec3 right{-forward.z,0.0f,forward.x};
        const float spawn_distance=player_vehicle_occupied_?44.0f:30.0f;
        police_position_=target-forward*spawn_distance+right*5.2f;
        if(collides_with_building(police_position_)){
            const float road_x=std::round(target.x/32.0f)*32.0f;
            const float road_z=std::round(target.z/32.0f)*32.0f;
            police_position_={road_x+5.2f,0.0f,road_z-(player_vehicle_occupied_?38.0f:27.0f)};
        }
        police_heading_=std::atan2(target.z-police_position_.z,target.x-police_position_.x);
        police_forward_={std::cos(police_heading_),0.0f,std::sin(police_heading_)};
        police_speed_=0.0f;police_active_=true;
    }
    const float dx=target.x-police_position_.x,dz=target.z-police_position_.z;
    police_distance_=std::sqrt(dx*dx+dz*dz);
    if(police_distance_>118.0f)police_escape_timer_+=dt;
    else police_escape_timer_=0.0f;
    if(police_escape_timer_>=18.0f){
        if(wanted_level_>0U)--wanted_level_;
        police_escape_timer_=0.0f;police_active_=false;police_speed_=0.0f;
        return;
    }
    const float escalation=static_cast<float>(wanted_level_>0U?wanted_level_-1U:0U);
    const float desired_heading=std::atan2(dz,dx);
    float angle_delta=desired_heading-police_heading_;
    constexpr float pi=3.14159265358979323846f;
    while(angle_delta>pi)angle_delta-=2.0f*pi;
    while(angle_delta< -pi)angle_delta+=2.0f*pi;
    const float max_turn=(0.82f+escalation*0.12f+police_speed_*0.035f)*dt;
    police_heading_+=std::max(-max_turn,std::min(max_turn,angle_delta));
    police_forward_={std::cos(police_heading_),0.0f,std::sin(police_heading_)};
    const bool on_foot=!player_vehicle_occupied_;
    const float max_speed=15.5f+escalation*2.7f;
    const float foot_intercept_speed=std::max(0.0f,
        std::min(max_speed,(police_distance_-2.4f)*1.65f));
    const float desired_speed=on_foot?foot_intercept_speed:
        (police_distance_>7.0f?max_speed:2.0f);
    const float accel=desired_speed>police_speed_?3.8f+escalation*0.8f:7.2f+escalation;
    police_speed_+=std::max(-accel*dt,std::min(accel*dt,desired_speed-police_speed_));
    Vec3 next=police_position_+police_forward_*(police_speed_*dt);
    if(collides_with_building(next)){
        const Vec3 side{-police_forward_.z,0.0f,police_forward_.x};
        const Vec3 sidestep_a=next+side*3.4f,sidestep_b=next-side*3.4f;
        if(!collides_with_building(sidestep_a))next=sidestep_a;
        else if(!collides_with_building(sidestep_b))next=sidestep_b;
        else police_speed_=std::max(0.0f,police_speed_-6.0f*dt);
    }
    if(!collides_with_building(next))police_position_=next;
    const float new_dx=target.x-police_position_.x,new_dz=target.z-police_position_.z;
    police_distance_=std::sqrt(new_dx*new_dx+new_dz*new_dz);
    if(player_vehicle_occupied_&&police_distance_<4.6f&&std::abs(player_vehicle_speed_)<3.0f)
        player_vehicle_speed_*=std::max(0.0f,1.0f-0.32f*dt);
    if(on_foot&&police_distance_<4.6f)police_contact_timer_+=dt;
    else police_contact_timer_=std::max(0.0f,police_contact_timer_-dt*0.45f);
    if(police_contact_timer_>=1.35f){
        wanted_level_=0U;police_active_=false;police_speed_=0.0f;
        police_distance_=0.0f;police_contact_timer_=0.0f;
        police_arrest_feedback_timer_=2.8f;
    }
    police_siren_phase_+=dt*(police_distance_<55.0f?1.8f+escalation*0.35f:1.1f+escalation*0.25f);
}

const char* CityWorld::story_caption() const noexcept {
    if(cinematic_active()){
        if(intro_elapsed_<2.2f)return "NICO: OTRA MANANA EN EL BARRIO.";
        if(intro_elapsed_<4.5f)return "RADIO: SE OYEN SIRENAS EN LA AVENIDA.";
        if(intro_elapsed_<6.8f)return "NICO: PRIMERO TENGO QUE SALIR DE CASA.";
        return "RADIO: EL COCHE AZUL TE ESTA ESPERANDO.";
    }
    switch(story_beat_){
        case 1:return "CONTACTO: AUTO AZUL. RECOGE.";
        case 2:return "RADIO: NO ABRAS EL PAQUETE.";
        case 3:return "MARA: PUERTA VERDE. DEJALO.";
        case 4:return "MARA: JUNTO A LA PERSIANA.";
        case 5:return "NICO: SOBRE ENTREGADO. PAGUEN.";
        case 6:return "MARA: ESE SOBRE NO ERA PARA MI.";
        case 7:return "RADIO: NICO, SAL DE AHI.";
        case 8:return "RADIO: SENAL PERDIDA.";
        case 9:return "MARA: PASO VIEJO. VEN SOLO.";
        case 10:return "MARA: EL SOBRE ERA UN CEBO.";
        case 11:return "TAVO: NO DEBERIAS ESTAR AQUI.";
        case 12:return "RADIO: CIERRAN EL DISTRITO.";
        case 13:return "MARA: EL REFUGIO ESTA AL FINAL.";
        case 14:return "MARA: FALTA EL TRANSMISOR.";
        case 15:return "NICO: UNA ULTIMA PARADA.";
        case 16:return "NICO: AHORA SI, NOS VAMOS.";
        default:return "NICO: DEBO DOS MESES DE RENTA.";
    }
}
const char* CityWorld::dialogue_caption() const noexcept {
    static constexpr const char* lines[]={
        "BUENOS DIAS, NICO. TODO TRANQUILO?",
        "HOLA. CUIDADO CON EL TRAFICO DE LA AVENIDA.",
        "PARECE QUE VA A LLOVER. BUSCA REFUGIO.",
        "QUE TAL, VECINO? VAS AL CENTRO?",
        "HOLA. SOLO TENGO QUE TERMINAR UN ENCARGO.",
        "GRACIAS POR AVISAR. NOS VEMOS LUEGO.",
        "EL AUTO AZUL SIGUE JUNTO AL TALLER.",
        "NO PIERDAS DE VISTA EL PAQUETE. DEBE LLEGAR A TIEMPO.",
        "MARA NO HA CONTESTADO LA RADIO. ALGO PASA.",
        "SI VAS A VER A MARA, TEN CUIDADO.",
        "ESCUCHE RUIDOS EXTRAÑOS CERCA DEL ALMACEN.",
        "LLEVA ESA EVIDENCIA DIRECTO AL REFUGIO.",
        "EN EL MERCADO TE ESPERA UNA RADIO.",
        "SI, LO TENGO. GRACIAS POR AVISAR.",
        "ENTENDIDO. SEGUIRE CON CUIDADO.",
        "TODO ESTA TRANQUILO AHORA. GRACIAS."
    };
    return dialogue_phase_==0U?"":lines[dialogue_line_id_%16U];
}

const char* CityWorld::combat_feedback() const noexcept {
    if(combat_feedback_timer_<=0.0f)return "";
    return combat_last_attack_hit_?"GOLPE CONECTADO":"GOLPE AL AIRE";
}

bool CityWorld::attack() noexcept {
    if(!player_combat_ready())return false;
    combat_cooldown_=0.48f;combat_feedback_timer_=1.10f;
    combat_hit_flash_timer_=0.20f;combat_swing_timer_=0.34f;combat_swing_phase_=0.0f;
    combat_last_attack_hit_=false;
    const float facing_length=std::sqrt(player_facing_.x*player_facing_.x+
        player_facing_.z*player_facing_.z);
    const Vec3 forward=facing_length>1.0e-4f?
        Vec3{player_facing_.x/facing_length,0.0f,player_facing_.z/facing_length}:
        Vec3{0.0f,0.0f,-1.0f};
    std::size_t nearest=ambient_npcs_.size();
    float nearest_squared=2.75f*2.75f;
    for(std::size_t i=0;i<ambient_npcs_.size();++i){
        const AmbientNpc&npc=ambient_npcs_[i];
        if(npc.inside_building||npc.panic_timer>0.0f)continue;
        const float dx=npc.position.x-player_position_.x;
        const float dz=npc.position.z-player_position_.z;
        const float distance_squared=dx*dx+dz*dz;
        if(distance_squared>=nearest_squared||distance_squared<1.0e-5f)continue;
        const float distance=std::sqrt(distance_squared);
        const float facing_dot=(dx*forward.x+dz*forward.z)/distance;
        if(facing_dot< -0.20f)continue;
        nearest_squared=distance_squared;nearest=i;
    }
    if(nearest>=ambient_npcs_.size()){
        combat_effect_position_=player_position_+forward*1.25f+Vec3{0.0f,1.05f,0.0f};
        return true;
    }
    AmbientNpc&target=ambient_npcs_[nearest];
    const float dx=target.position.x-player_position_.x;
    const float dz=target.position.z-player_position_.z;
    const float distance=std::sqrt(std::max(nearest_squared,1.0e-5f));
    target.panic_direction={dx/distance,0.0f,dz/distance};
    target.panic_timer=4.5f;target.nav_points.clear();
    target.nav_count=0;target.nav_index=0;target.walking=true;target.watching=false;
    target.object_use=NpcObjectUse::None;target.focus=NpcFocus::Player;
    combat_effect_position_=target.position+Vec3{0.0f,1.12f,0.0f};
    combat_last_attack_hit_=true;
    if(combat_hit_count_<255U)++combat_hit_count_;
    wanted_level_=std::min<std::uint8_t>(3U,static_cast<std::uint8_t>(wanted_level_+1U));
    police_active_=false;police_escape_timer_=0.0f;police_contact_timer_=0.0f;
    return true;
}

bool CityWorld::interact() noexcept {
    if(cinematic_active()||dialogue_phase_!=0U)return false;
    if(player_vehicle_occupied_){
        const Vec3 forward{std::cos(player_vehicle_heading_),0.0f,std::sin(player_vehicle_heading_)};
        const Vec3 right{-forward.z,0.0f,forward.x};
        Vec3 exit_position=player_vehicle_position_+right*2.35f;
        if(collides_with_building(exit_position))exit_position=player_vehicle_position_-right*2.35f;
        if(collides_with_building(exit_position))return false;
        player_vehicle_occupied_=false;player_position_=exit_position;
        player_velocity_={};player_vehicle_speed_=0.0f;sync_chunks();return true;
    }
    if(player_inside_interior()){
        for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
            const float dx=std::abs(player_position_.x-room.center.x);
            const float dz=std::abs(player_position_.z-room.center.z);
            if(dx>=room.half_width-0.45f||dz>=room.half_depth-0.45f)continue;
            if(room.kind==InteriorKind::Workplace)player_action_=PlayerAction::Working;
            else if(room.kind==InteriorKind::Shop)player_action_=PlayerAction::Shopping;
            else player_action_=(environment_.time_of_day_hours>=21.0f||
                environment_.time_of_day_hours<6.0f)?PlayerAction::Sleeping:PlayerAction::Resting;
            player_action_timer_=5.0f;player_velocity_={};return true;
        }
    }
    const BuildingInterior*door=nullptr;
    float door_distance=2.8f*2.8f;
    for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
        const float dx=room.entrance.x-player_position_.x;
        const float dz=room.entrance.z-player_position_.z;
        const float d=dx*dx+dz*dz;
        if(d<door_distance){door_distance=d;door=&room;}
    }
    if(door){
        player_position_=door->inside;player_velocity_={};player_action_=PlayerAction::None;
        player_action_timer_=0.0f;sync_chunks();return true;
    }
    auto enter_player_car=[&](){
        player_vehicle_occupied_=true;player_position_=player_vehicle_position_;
        player_velocity_={};player_action_=PlayerAction::None;player_action_timer_=0.0f;
        player_facing_={std::cos(player_vehicle_heading_),0.0f,std::sin(player_vehicle_heading_)};
        sync_chunks();return true;
    };
    if(player_vehicle_exists_){
        const float dx=player_vehicle_position_.x-player_position_.x;
        const float dz=player_vehicle_position_.z-player_position_.z;
        if(dx*dx+dz*dz<6.0f*6.0f)return enter_player_car();
    }
    if(parked_mission_car_available_){
        const float dx=vehicle_position_.x-player_position_.x;
        const float dz=vehicle_position_.z-player_position_.z;
        if(dx*dx+dz*dz<6.0f*6.0f){
            player_vehicle_position_=vehicle_position_;player_vehicle_heading_=0.0f;
            player_vehicle_color_={0.06f,0.25f,0.54f,1.0f};
            player_vehicle_exists_=true;player_vehicle_stolen_=false;
            parked_mission_car_available_=false;player_vehicle_health_=1.0f;
            return enter_player_car();
        }
    }
    std::size_t nearest_car=traffic_vehicles_.size();
    float nearest_car_squared=5.6f*5.6f;
    for(std::size_t i=0;i<traffic_vehicles_.size();++i){
        const TrafficVehicle&car=traffic_vehicles_[i];if(!car.active)continue;
        const float dx=car.position.x-player_position_.x,dz=car.position.z-player_position_.z;
        const float distance=dx*dx+dz*dz;
        if(distance<nearest_car_squared){nearest_car_squared=distance;nearest_car=i;}
    }
    if(nearest_car<traffic_vehicles_.size()){
        TrafficVehicle&car=traffic_vehicles_[nearest_car];
        player_vehicle_position_=car.position;
        player_vehicle_heading_=std::atan2(car.forward.z,car.forward.x);
        player_vehicle_color_=car.color;player_vehicle_health_=1.0f;
        player_vehicle_exists_=true;player_vehicle_occupied_=true;player_vehicle_stolen_=true;
        car.active=false;player_vehicle_speed_=std::max(0.0f,car.current_speed*0.45f);
        wanted_level_=std::min<std::uint8_t>(3U,static_cast<std::uint8_t>(wanted_level_+1U));
        police_active_=false;police_escape_timer_=0.0f;
        player_position_=player_vehicle_position_;player_velocity_={};
        player_action_=PlayerAction::None;player_action_timer_=0.0f;sync_chunks();return true;
    }
    std::size_t nearest=ambient_npcs_.size();
    float nearest_squared=5.8f*5.8f;
    for(std::size_t i=0;i<ambient_npcs_.size();++i){
        AmbientNpc&npc=ambient_npcs_[i];if(npc.inside_building)continue;
        const float dx=npc.position.x-player_position_.x;
        const float dz=npc.position.z-player_position_.z;
        const float d=dx*dx+dz*dz;
        if(d<nearest_squared){nearest_squared=d;nearest=i;}
    }
    if(nearest<ambient_npcs_.size()){
        AmbientNpc&npc=ambient_npcs_[nearest];
        npc.greeted_player=true;npc.watching=true;npc.walking=false;
        const float dx=player_position_.x-npc.position.x;
        const float dz=player_position_.z-npc.position.z;
        const float length=std::sqrt(std::max(nearest_squared,1.0e-5f));
        npc.facing={dx/length,0.0f,dz/length};
        dialogue_npc_index_=nearest;dialogue_phase_=1U;dialogue_timer_=3.8f;
        dialogue_cooldown_=26.0f;
        switch(mission_stage_){
            case MissionStage::FindVehicle:dialogue_line_id_=6U;break;
            case MissionStage::DeliverPackage:dialogue_line_id_=7U;break;
            case MissionStage::DeliveryAftermath:dialogue_line_id_=8U;break;
            case MissionStage::MeetMara:dialogue_line_id_=9U;break;
            case MissionStage::RecoverEvidence:dialogue_line_id_=10U;break;
            case MissionStage::ReachSafehouse:dialogue_line_id_=11U;break;
            case MissionStage::ReachMarket:dialogue_line_id_=12U;break;
            default:
                if(environment_.rain_intensity>0.25f)dialogue_line_id_=2U;
                else if(npc.sociability>0.70f)dialogue_line_id_=3U;
                else if(npc.curiosity>0.70f)dialogue_line_id_=1U;
                else dialogue_line_id_=0U;
                break;
        }
        voice_speaker_id_=static_cast<int>(nearest);++voice_event_id_;
        player_action_=PlayerAction::None;player_action_timer_=0.0f;
        return true;
    }
    float best=2.2f*2.2f;bool found=false;
    for(const WorldChunk&chunk:active_chunks_){
        const float bx=static_cast<float>(chunk.x)*kChunkSize+6.65f;
        const float bz=static_cast<float>(chunk.z)*kChunkSize+11.0f;
        const float dx=bx-player_position_.x,dz=bz-player_position_.z;
        if(dx*dx+dz*dz<best){best=dx*dx+dz*dz;found=true;}
    }
    if(found){
        player_action_=PlayerAction::Sitting;player_action_timer_=6.0f;
        player_velocity_={};return true;
    }
    return false;
}
const char* CityWorld::interaction_prompt() const noexcept {
    if(cinematic_active())return "ESPERA A QUE TERMINE LA INTRO";
    if(player_vehicle_occupied_)return "SALIR DEL COCHE";
    if(dialogue_phase_!=0U)return "CONVERSANDO CON UN VECINO";
    if(player_inside_interior())return "USAR MOBILIARIO";
    for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
        const float dx=room.entrance.x-player_position_.x;
        const float dz=room.entrance.z-player_position_.z;
        if(dx*dx+dz*dz<2.8f*2.8f)return "ENTRAR AL EDIFICIO";
    }
    if(player_vehicle_exists_){
        const float dx=player_vehicle_position_.x-player_position_.x;
        const float dz=player_vehicle_position_.z-player_position_.z;
        if(dx*dx+dz*dz<6.0f*6.0f)return "SUBIR AL COCHE";
    }
    if(parked_mission_car_available_){
        const float dx=vehicle_position_.x-player_position_.x,dz=vehicle_position_.z-player_position_.z;
        if(dx*dx+dz*dz<6.0f*6.0f)return "SUBIR AL COCHE";
    }
    for(const TrafficVehicle&car:traffic_vehicles_){
        if(!car.active)continue;
        const float dx=car.position.x-player_position_.x,dz=car.position.z-player_position_.z;
        if(dx*dx+dz*dz<5.6f*5.6f)return "ROBAR COCHE";
    }
    for(const AmbientNpc&npc:ambient_npcs_){
        if(npc.inside_building)continue;
        const float dx=npc.position.x-player_position_.x;
        const float dz=npc.position.z-player_position_.z;
        if(dx*dx+dz*dz<5.8f*5.8f)return "HABLAR CON VECINO";
    }
    for(const WorldChunk&chunk:active_chunks_){
        const float bx=static_cast<float>(chunk.x)*kChunkSize+6.65f;
        const float bz=static_cast<float>(chunk.z)*kChunkSize+11.0f;
        const float dx=bx-player_position_.x,dz=bz-player_position_.z;
        if(dx*dx+dz*dz<2.2f*2.2f)return "SENTARSE EN BANCA";
    }
    return "EXPLORA EL BARRIO";
}
const char* CityWorld::mission_instruction() const noexcept {
    switch(mission_stage_){
        case MissionStage::FindVehicle:return "AUTO AZUL: RECOGE EL SOBRE.";
        case MissionStage::DeliverPackage:
            return mission_distance_<=9.0f?"JUNTO A LA PERSIANA METALICA.":"PUERTA VERDE: DEJA EL PAQUETE.";
        case MissionStage::DeliveryAftermath:return "ESPERA. ALGO NO CUADRA.";
        case MissionStage::MeetMara:return "PASO VIEJO: ENCUENTRA A MARA.";
        case MissionStage::RecoverEvidence:return "ALMACEN: RECUPERA LA CAJA NEGRA.";
        case MissionStage::ReachSafehouse:return "REFUGIO: LLEGA A LA CASA SEGURA.";
        case MissionStage::ReachMarket:return "MERCADO: RECUPERA EL TRANSMISOR.";
        default:return "CAPITULO 01 COMPLETADO.";
    }
}

bool CityWorld::collides_with_building(const Vec3&p)const noexcept{
    // Only the current and adjacent chunks can intersect a player-sized body.
    // The city streaming window may contain 100 buildings, but collision work
    // normally drops to the 4-36 footprints around the player.
    const int pcx=static_cast<int>(std::floor(p.x/kChunkSize));
    const int pcz=static_cast<int>(std::floor(p.z/kChunkSize));
    for(const WorldChunk& c:active_chunks_){
        if(std::abs(c.x-pcx)>1||std::abs(c.z-pcz)>1)continue;
        for(const Box& b:c.collision_boxes){
        if(!overlap(p.x-kPlayerRadius,p.x+kPlayerRadius,b.center.x-b.half_extent.x,b.center.x+b.half_extent.x))continue;
        if(!overlap(p.z-kPlayerRadius,p.z+kPlayerRadius,b.center.z-b.half_extent.z,b.center.z+b.half_extent.z))continue;
        if(overlap(p.y,p.y+kPlayerHeight,b.center.y-b.half_extent.y,b.center.y+b.half_extent.y))return true;
        }
    }
    return false;
}
void CityWorld::update(float delta,const InputState&input){
    capture_render_previous_state();
    const float dt=std::max(0.0f,std::min(delta,0.05f));npc_elapsed_+=dt;
    combat_cooldown_=std::max(0.0f,combat_cooldown_-dt);
    combat_feedback_timer_=std::max(0.0f,combat_feedback_timer_-dt);
    combat_hit_flash_timer_=std::max(0.0f,combat_hit_flash_timer_-dt);
    if(combat_swing_timer_>0.0f){
        combat_swing_timer_=std::max(0.0f,combat_swing_timer_-dt);
        combat_swing_phase_+=dt*12.0f;
    }
    police_arrest_feedback_timer_=std::max(0.0f,police_arrest_feedback_timer_-dt);
    update_environment(dt);
    player_land_timer_=std::max(0.0f,player_land_timer_-dt);
    if(player_vehicle_occupied_){
        player_position_.y=0.0f;player_vertical_velocity_=0.0f;
        player_on_ground_=true;player_land_timer_=0.0f;player_air_time_=0.0f;
    }else if(!player_on_ground_){
        player_air_time_+=dt;
        player_vertical_velocity_-=kGravity*dt;
        player_position_.y+=player_vertical_velocity_*dt;
        if(player_position_.y<=0.0f){
            player_position_.y=0.0f;player_vertical_velocity_=0.0f;
            player_on_ground_=true;player_land_timer_=0.24f;player_air_time_=0.0f;
        }
    }
    if(player_action_timer_>0.0f){
        if(std::abs(input.move_x)+std::abs(input.move_z)>0.12f){
            player_action_timer_=0.0f;player_action_=PlayerAction::None;
        }else{
            player_action_timer_=std::max(0.0f,player_action_timer_-dt);
            if(player_action_timer_<=0.0f)player_action_=PlayerAction::None;
        }
    }
    // Any deliberate movement input dismisses the opening sequence immediately;
    if(cinematic_active()&&std::abs(input.move_x)+std::abs(input.move_z)>0.12f)
        intro_elapsed_=9.0f;
    float ix=cinematic_active()?0.0f:clamp_input(input.move_x);
    float iz=cinematic_active()?0.0f:clamp_input(input.move_z);
    const float len=std::sqrt(ix*ix+iz*iz);if(len>1.0f){ix/=len;iz/=len;}
    const float air_control=player_on_ground_?1.0f:0.62f;
    const float target_speed=len>0.12f?(input.sprint?kRunSpeed:kWalkSpeed)*len*air_control:0.0f;
    const Vec3 desired_velocity=len>0.12f?Vec3{ix/len*target_speed,0.0f,iz/len*target_speed}:Vec3{};
    const Vec3 velocity_before_response=player_velocity_;
    const Vec3 velocity_delta=desired_velocity-player_velocity_;
    const float delta_length=std::sqrt(velocity_delta.x*velocity_delta.x+velocity_delta.z*velocity_delta.z);
    const float current_speed=std::sqrt(player_velocity_.x*player_velocity_.x+player_velocity_.z*player_velocity_.z);
    const float velocity_dot=player_velocity_.x*desired_velocity.x+player_velocity_.z*desired_velocity.z;
    const bool braking=target_speed+0.05f<current_speed||(current_speed>0.20f&&velocity_dot<0.0f);
    const float max_change=(braking?kBraking:kAcceleration*(player_on_ground_?1.0f:0.48f))*dt;
    if(delta_length<=max_change||delta_length<1.0e-5f)player_velocity_=desired_velocity;
    else player_velocity_=player_velocity_+velocity_delta*(max_change/delta_length);
    if(player_vehicle_occupied_)update_player_vehicle(dt,{ix,iz});
    else{
        Vec3 next=player_position_;
        next.x=std::max(-kWorldHalfSize+kPlayerRadius,std::min(kWorldHalfSize-kPlayerRadius,next.x+player_velocity_.x*dt));
        if(!collides_with_building(next))player_position_.x=next.x;else player_velocity_.x=0;
        next=player_position_;
        next.z=std::max(-kWorldHalfSize+kPlayerRadius,std::min(kWorldHalfSize-kPlayerRadius,next.z+player_velocity_.z*dt));
        if(!collides_with_building(next))player_position_.z=next.z;else player_velocity_.z=0;
    }
    if(!player_vehicle_occupied_&&dt>1.0e-4f){
        float reference_x=player_velocity_.x,reference_z=player_velocity_.z;
        float reference_speed=std::sqrt(reference_x*reference_x+reference_z*reference_z);
        if(reference_speed<0.18f){
            reference_x=velocity_before_response.x;
            reference_z=velocity_before_response.z;
            reference_speed=std::sqrt(reference_x*reference_x+reference_z*reference_z);
        }
        float measured_acceleration=0.0f;
        if(reference_speed>=0.18f){
            const float acceleration_x=(player_velocity_.x-velocity_before_response.x)/dt;
            const float acceleration_z=(player_velocity_.z-velocity_before_response.z)/dt;
            measured_acceleration=(acceleration_x*reference_x+acceleration_z*reference_z)/reference_speed;
        }
        const float target_acceleration=std::max(-kBraking,
            std::min(kAcceleration,measured_acceleration));
        const float response=1.0f-std::exp(-dt*10.0f);
        player_longitudinal_acceleration_+=(target_acceleration-
            player_longitudinal_acceleration_)*response;
    }else{
        player_longitudinal_acceleration_*=std::exp(-dt*10.0f);
    }
    sync_chunks();
    const float anchor_dx=player_position_.x-npc_anchor_position_.x;
    const float anchor_dz=player_position_.z-npc_anchor_position_.z;
    if(anchor_dx*anchor_dx+anchor_dz*anchor_dz>70.0f*70.0f)
        initialize_ambient_npcs();
    update_ambient_npcs(dt);
    update_crowd_pedestrians(dt);
    bool near_vehicle_for_interaction=player_vehicle_occupied_;
    auto check_near_vehicle=[&](const Vec3&position,float radius){
        const float dx=position.x-player_position_.x,dz=position.z-player_position_.z;
        if(dx*dx+dz*dz<radius*radius)near_vehicle_for_interaction=true;
    };
    if(player_vehicle_exists_)check_near_vehicle(player_vehicle_position_,6.0f);
    if(parked_mission_car_available_)check_near_vehicle(vehicle_position_,6.0f);
    for(const TrafficVehicle&car:traffic_vehicles_)
        if(car.active)check_near_vehicle(car.position,5.6f);
    if(dialogue_phase_!=0U&&(player_inside_interior()||player_action_active()||
        player_vehicle_occupied_||near_vehicle_for_interaction)){
        dialogue_phase_=0U;dialogue_timer_=0.0f;
        ++voice_event_id_; // End a street conversation when an indoor action begins.
    }
    if(dialogue_cooldown_>0.0f)dialogue_cooldown_=std::max(0.0f,dialogue_cooldown_-dt);
    if(dialogue_phase_!=0U){
        dialogue_timer_-=dt;
        if(dialogue_timer_<=0.0f){
            if(dialogue_phase_==1U){
                dialogue_phase_=2U;
                switch(mission_stage_){
                    case MissionStage::FindVehicle:dialogue_line_id_=13U;break;
                    case MissionStage::MeetMara:
                    case MissionStage::RecoverEvidence:dialogue_line_id_=14U;break;
                    default:dialogue_line_id_=15U;break;
                }
                voice_speaker_id_=8;
                ++voice_event_id_;
                dialogue_timer_=3.4f;
            }else{
                dialogue_phase_=0U;dialogue_timer_=0.0f;
                ++voice_event_id_; // Refresh HUD so the caption disappears.
            }
        }
    }else if(!cinematic_active()&&!player_inside_interior()&&
             !player_action_active()&&!player_vehicle_occupied_&&!near_vehicle_for_interaction&&dialogue_cooldown_<=0.0f){
        std::size_t nearest=ambient_npcs_.size();
        float nearest_distance=5.8f*5.8f;
        for(std::size_t i=0;i<ambient_npcs_.size();++i){
            const AmbientNpc&npc=ambient_npcs_[i];
            if(npc.inside_building||npc.greeted_player)continue;
            const float dx=npc.position.x-player_position_.x;
            const float dz=npc.position.z-player_position_.z;
            const float distance=dx*dx+dz*dz;
            if(distance<nearest_distance){nearest_distance=distance;nearest=i;}
        }
        if(nearest<ambient_npcs_.size()){
            AmbientNpc&npc=ambient_npcs_[nearest];
            npc.greeted_player=true;npc.watching=true;npc.walking=false;
            const float dx=player_position_.x-npc.position.x;
            const float dz=player_position_.z-npc.position.z;
            const float distance=std::sqrt(std::max(dx*dx+dz*dz,1.0e-5f));
            npc.facing={dx/distance,0.0f,dz/distance};
            dialogue_npc_index_=nearest;dialogue_phase_=1U;dialogue_timer_=3.8f;
            dialogue_cooldown_=26.0f;
            switch(mission_stage_){
                case MissionStage::FindVehicle:dialogue_line_id_=6U;break;
                case MissionStage::DeliverPackage:dialogue_line_id_=7U;break;
                case MissionStage::DeliveryAftermath:dialogue_line_id_=8U;break;
                case MissionStage::MeetMara:dialogue_line_id_=9U;break;
                case MissionStage::RecoverEvidence:dialogue_line_id_=10U;break;
                case MissionStage::ReachSafehouse:dialogue_line_id_=11U;break;
                case MissionStage::ReachMarket:dialogue_line_id_=12U;break;
                default:
                    if(environment_.rain_intensity>0.25f)dialogue_line_id_=2U;
                    else if(npc.sociability>0.70f)dialogue_line_id_=3U;
                    else if(npc.curiosity>0.70f)dialogue_line_id_=1U;
                    else dialogue_line_id_=0U;
                    break;
            }
            voice_speaker_id_=static_cast<int>(nearest);
            ++voice_event_id_;
        }
    }
    const float traffic_anchor_dx=player_position_.x-traffic_anchor_position_.x;
    const float traffic_anchor_dz=player_position_.z-traffic_anchor_position_.z;
    if(traffic_anchor_dx*traffic_anchor_dx+traffic_anchor_dz*traffic_anchor_dz>90.0f*90.0f)
        initialize_traffic_vehicles();
    update_traffic_vehicles(dt);
    update_police(dt);
    const float player_speed=std::sqrt(player_velocity_.x*player_velocity_.x+
        player_velocity_.z*player_velocity_.z);
    player_running_=!player_vehicle_occupied_&&player_speed>kRunBlendThreshold;
    const float run_blend=std::max(0.0f,std::min(1.0f,
        (player_speed-kRunBlendThreshold)/(kRunSpeed-kRunBlendThreshold)));
    if(!player_vehicle_occupied_&&player_speed>0.10f){
        constexpr float pi=3.14159265358979323846f;
        const float desired_heading=std::atan2(player_velocity_.x,player_velocity_.z);
        float current_heading=std::atan2(player_facing_.x,player_facing_.z);
        float angle_delta=desired_heading-current_heading;
        while(angle_delta>pi)angle_delta-=2.0f*pi;
        while(angle_delta< -pi)angle_delta+=2.0f*pi;
        player_turn_amount_=std::max(-1.0f,std::min(1.0f,angle_delta*1.6f));
        const float max_turn=(11.0f+(7.6f-11.0f)*run_blend)*dt;
        current_heading+=std::max(-max_turn,std::min(max_turn,angle_delta));
        player_facing_={std::sin(current_heading),0.0f,std::cos(current_heading)};
        // A gait cycle advances with distance, not elapsed time. This prevents
        // the legs from skating when acceleration/braking leaves the player
        // moving too slowly to complete a meaningful step.
        if(player_speed>0.42f){
            const float stride_length=2.15f+0.60f*run_blend;
            player_animation_phase_+=player_speed*dt*(6.28318530718f/stride_length);
        }
    }else{
        player_turn_amount_+=std::max(-dt*4.0f,std::min(dt*4.0f,-player_turn_amount_));
        player_animation_phase_+=dt*0.72f;
    }
    intro_elapsed_=std::min(9.0f,intro_elapsed_+dt);
    if(mission_stage_==MissionStage::FindVehicle&&story_beat_==0&&intro_elapsed_>=4.0f){
        story_beat_=1;
        story_line_timer_=0.0f;
    }
    float mdx=player_position_.x-mission_target_.x;
    float mdz=player_position_.z-mission_target_.z;
    mission_distance_=std::sqrt(mdx*mdx+mdz*mdz);
    if(mission_stage_==MissionStage::FindVehicle&&mission_distance_<=kMissionCompleteRadius){
        mission_stage_=MissionStage::DeliverPackage;
        story_beat_=2;story_line_timer_=0.0f;
        mission_target_={176.0f,0.0f,-59.0f};
    }else if(mission_stage_==MissionStage::DeliverPackage&&mission_distance_<=kMissionCompleteRadius){
        mission_stage_=MissionStage::DeliveryAftermath;
        package_delivered_=true;
        story_beat_=5;story_line_timer_=0.0f;
    }else if(mission_stage_==MissionStage::MeetMara&&mission_distance_<=kMissionCompleteRadius){
        mission_stage_=MissionStage::RecoverEvidence;
        mission_target_={288.0f,0.0f,-192.0f};
        story_beat_=10;story_line_timer_=0.0f;
    }else if(mission_stage_==MissionStage::RecoverEvidence&&mission_distance_<=kMissionCompleteRadius){
        mission_stage_=MissionStage::ReachSafehouse;
        mission_target_={128.0f,0.0f,256.0f};
        story_beat_=12;story_line_timer_=0.0f;
    }else if(mission_stage_==MissionStage::ReachSafehouse&&mission_distance_<=kMissionCompleteRadius){
        mission_stage_=MissionStage::ReachMarket;
        mission_target_={32.0f,0.0f,-320.0f};
        story_beat_=14;story_line_timer_=0.0f;
    }else if(mission_stage_==MissionStage::ReachMarket&&mission_distance_<=kMissionCompleteRadius){
        mission_stage_=MissionStage::Completed;
        mission_state_=MissionState::Completed;
        story_beat_=16;story_line_timer_=0.0f;
    }
    // Timed radio exchanges move the story forward without skipping objectives.
    if((story_beat_>=5&&story_beat_<=7)||story_beat_==8||story_beat_==12||story_beat_==14){
        story_line_timer_+=dt;
        if(story_line_timer_>=3.7f){
            story_line_timer_=0.0f;
            if(story_beat_==8){
                mission_stage_=MissionStage::MeetMara;
                mission_target_={-256.0f,0.0f,-96.0f};
                story_beat_=9;
            }else{
                ++story_beat_;
            }
        }
    }
    mdx=player_position_.x-mission_target_.x;
    mdz=player_position_.z-mission_target_.z;
    mission_distance_=std::sqrt(mdx*mdx+mdz*mdz);
    // Evaluate this after recomputing distance for a newly selected objective.
    if(mission_stage_==MissionStage::RecoverEvidence&&story_beat_==10&&mission_distance_<=22.0f){
        story_beat_=11;
        story_line_timer_=0.0f;
    }
}
void CityWorld::append_dynamic_draw_boxes(std::vector<Box>&out)const{
    const Vec3 player_draw_position=interpolate_render_position(
        previous_player_position_,player_position_,1.0f);
    const Vec3 player_draw_facing=interpolate_render_direction(previous_player_facing_,player_facing_);
    auto blend_phase=[&](float previous,float current){
        constexpr float tau=6.28318530718f,pi=3.14159265359f;
        float delta=current-previous;
        while(delta>pi)delta-=tau;
        while(delta< -pi)delta+=tau;
        return previous+delta*render_interpolation_;
    };
    const float player_draw_phase=blend_phase(previous_player_animation_phase_,player_animation_phase_);
    const float player_speed=std::sqrt(player_velocity_.x*player_velocity_.x+
        player_velocity_.z*player_velocity_.z);
    const float player_run_blend=std::max(0.0f,std::min(1.0f,
        (player_speed-kRunBlendThreshold)/(kRunSpeed-kRunBlendThreshold)));
    // Soft contact shadows ground the characters and parked vehicle without a shadow-map pass.
    // These translucent flattened ellipsoids are cheap enough for the Adreno 610 target.
    auto contact_shadow=[&](const Vec3&position,float radius_x,float radius_z,float alpha){
        Box shadow{{position.x,0.045f,position.z},{radius_x,0.022f,radius_z},
            {0.018f,0.025f,0.030f,alpha},false};
        shadow.shape=GeometryShape::Ellipsoid;
        out.push_back(shadow);
    };
    if(!player_vehicle_occupied_)contact_shadow(player_draw_position,0.43f,0.34f,0.34f);
    AnimationClip player_clip=player_running_?AnimationClip::Run:
        (player_speed>0.10f?AnimationClip::Walk:AnimationClip::Idle);
    if(dialogue_phase_==2U)player_clip=AnimationClip::Talk;
    if(player_action_timer_>0.0f&&player_speed<0.10f&&dialogue_phase_==0U){
        switch(player_action_){
            case PlayerAction::Sitting:case PlayerAction::Resting:player_clip=AnimationClip::Sit;break;
            case PlayerAction::Working:player_clip=AnimationClip::Work;break;
            case PlayerAction::Shopping:player_clip=AnimationClip::Shop;break;
            case PlayerAction::Sleeping:player_clip=AnimationClip::Sleep;break;
            default:break;
        }
    }
    if(!player_on_ground_)player_clip=AnimationClip::Jump;
    else if(player_land_timer_>0.0f)player_clip=AnimationClip::Land;
    if(combat_swing_timer_>0.0f&&player_on_ground_)player_clip=AnimationClip::Punch;
    float player_pose_phase=combat_swing_timer_>0.0f?combat_swing_phase_:player_draw_phase;
    float player_pose_intensity=std::min(1.0f,player_speed/kWalkSpeed);
    if(player_clip==AnimationClip::Jump){
        player_pose_phase=player_air_time_;player_pose_intensity=1.0f;
    }else if(player_clip==AnimationClip::Land){
        player_pose_phase=0.24f-player_land_timer_;player_pose_intensity=1.0f;
    }
    if(!player_vehicle_occupied_){
        append_humanoid(out,player_draw_position,{0.12f,0.35f,0.62f,1},{0.12f,0.15f,0.19f,1},
            player_draw_facing,player_pose_phase,
            player_pose_intensity,true,
            {0.72f,0.52f,0.39f,1},{0.055f,0.045f,0.040f,1},0,1.0f,1.0f,
            player_clip,false,player_turn_amount_,true,player_run_blend,
            player_longitudinal_acceleration_);
    }
    if(combat_hit_flash_timer_>0.0f){
        const float strength=std::min(1.0f,combat_hit_flash_timer_/0.20f);
        Box spark{combat_effect_position_,{0.20f+0.16f*strength,0.18f,0.12f},
            {1.0f,0.72f,0.22f,0.92f*strength},false};
        spark.shape=GeometryShape::Ellipsoid;out.push_back(spark);
        Box glint{combat_effect_position_+Vec3{0.0f,0.18f,0.0f},
            {0.055f,0.22f,0.055f},{1.0f,0.92f,0.60f,0.86f*strength},false};
        glint.shape=GeometryShape::Ellipsoid;out.push_back(glint);
    }
    // Nico's assigned address is a persistent world landmark. A mailbox, house
    // number and doormat let the player recognize it even when other chunks stream.
    if(has_player_home_){
        const float hx=player_home_.entrance.x,hz=player_home_.entrance.z;
        const float dx=hx-player_draw_position.x,dz=hz-player_draw_position.z;
        if(dx*dx+dz*dz<48.0f*48.0f){
            Box mailbox{{hx+1.82f,0.66f,hz-0.10f},{0.24f,0.43f,0.18f},
                {0.10f,0.24f,0.36f,1},false};mailbox.shape=GeometryShape::SoftBox;
            out.push_back(mailbox);
            out.push_back({{hx+1.82f,0.97f,hz-0.10f},{0.27f,0.035f,0.21f},
                {0.72f,0.74f,0.70f,1},false});
            Box number_plate{{hx-1.72f,1.58f,hz-0.08f},{0.27f,0.20f,0.035f},
                {0.07f,0.10f,0.12f,1},false};
            number_plate.shape=GeometryShape::SoftBox;out.push_back(number_plate);
            Box doormat{{player_home_.inside.x,0.045f,player_home_.inside.z-0.25f},
                {0.72f,0.025f,0.40f},{0.31f,0.21f,0.13f,1},false};
            doormat.shape=GeometryShape::SoftBox;out.push_back(doormat);
        }
    }
    auto draw_parcel=[&](const Vec3&position,bool placed){
        const Color cardboard{0.61f,0.39f,0.20f,1};
        const Color tape{0.83f,0.69f,0.43f,1};
        Box carton{position,{0.28f,0.22f,0.24f},cardboard,false};
        carton.shape=GeometryShape::SoftBox;
        out.push_back(carton);
        out.push_back({{position.x,position.y+0.225f,position.z},
            {0.045f,0.012f,0.245f},tape,false});
        out.push_back({{position.x+0.286f,position.y+0.025f,position.z},
            {0.009f,0.075f,0.11f},{0.88f,0.84f,0.73f,1},false});
        (void)placed;
    };
    if(mission_stage_==MissionStage::DeliverPackage&&!player_vehicle_occupied_)
        draw_parcel(player_draw_position+Vec3{0.30f,1.18f,-0.18f},false);
    const std::array<Color,8> npc_skin{{
        {0.72f,0.52f,0.39f,1},{0.48f,0.32f,0.23f,1},{0.83f,0.65f,0.51f,1},
        {0.61f,0.42f,0.31f,1},{0.76f,0.57f,0.43f,1},{0.56f,0.37f,0.28f,1},
        {0.88f,0.70f,0.56f,1},{0.39f,0.27f,0.21f,1}}};
    const std::array<Color,8> npc_hair{{
        {0.055f,0.045f,0.040f,1},{0.16f,0.085f,0.035f,1},{0.10f,0.075f,0.055f,1},
        {0.22f,0.17f,0.12f,1},{0.035f,0.030f,0.028f,1},{0.12f,0.08f,0.055f,1},
        {0.29f,0.20f,0.12f,1},{0.07f,0.055f,0.045f,1}}};
    const std::array<Color,8> npc_shirts{{
        {0.42f,0.20f,0.14f,1},{0.14f,0.25f,0.34f,1},{0.38f,0.40f,0.32f,1},
        {0.42f,0.39f,0.34f,1},{0.22f,0.25f,0.29f,1},{0.21f,0.34f,0.27f,1},
        {0.45f,0.29f,0.17f,1},{0.19f,0.24f,0.31f,1}}};
    const std::array<Color,8> npc_pants{{
        {0.14f,0.16f,0.18f,1},{0.26f,0.24f,0.20f,1},{0.20f,0.23f,0.25f,1},
        {0.32f,0.27f,0.22f,1},{0.16f,0.16f,0.17f,1},{0.16f,0.18f,0.17f,1},
        {0.26f,0.20f,0.15f,1},{0.13f,0.17f,0.21f,1}}};
    const std::array<float,8> npc_height{{1.00f,0.94f,1.08f,0.97f,1.02f,1.04f,0.91f,1.11f}};
    const std::array<float,8> npc_width{{0.92f,1.05f,1.10f,0.95f,0.98f,1.03f,0.90f,1.08f}};
    std::size_t detailed_npc=ambient_npcs_.size();
    float nearest_npc_distance=1.0e30f;
    for(std::size_t i=0;i<ambient_npcs_.size();++i){
        const Vec3 npc_position=interpolate_render_position(
            previous_ambient_positions_[i],ambient_npcs_[i].position,4.0f);
        const float dx=npc_position.x-player_draw_position.x;
        const float dz=npc_position.z-player_draw_position.z;
        const float distance=dx*dx+dz*dz;
        if(distance<nearest_npc_distance){nearest_npc_distance=distance;detailed_npc=i;}
    }
    for(std::size_t i=0;i<ambient_npcs_.size();++i){
        const AmbientNpc& npc=ambient_npcs_[i];
        const Vec3 npc_draw_position=interpolate_render_position(
            previous_ambient_positions_[i],npc.position,4.0f);
        const Vec3 npc_draw_facing=interpolate_render_direction(
            previous_ambient_facings_[i],npc.facing);
        const float npc_draw_phase=blend_phase(
            previous_ambient_animation_phases_[i],npc.animation_phase);
        const float npc_dx=npc_draw_position.x-player_draw_position.x;
        const float npc_dz=npc_draw_position.z-player_draw_position.z;
        const float npc_distance_squared=npc_dx*npc_dx+npc_dz*npc_dz;
        if(npc_distance_squared>110.0f*110.0f)continue;
        const Color shirt=npc.panic_timer>0.0f?Color{0.72f,0.31f,0.12f,1}:npc_shirts[i];
        const Color pants=npc_pants[i];
        if(npc_distance_squared<58.0f*58.0f)
            contact_shadow(npc_draw_position,0.42f,0.33f,0.27f);
        const float intensity=npc.watching?0.14f:(npc.walking?0.82f:0.05f);
        AnimationClip npc_clip=AnimationClip::Idle;
        if(npc.panic_timer>0.0f)npc_clip=AnimationClip::Run;
        else if(npc.walking)npc_clip=npc.activity==NpcActivity::Commuting?
            AnimationClip::Run:AnimationClip::Walk;
        else if(npc.activity==NpcActivity::Working)npc_clip=AnimationClip::Work;
        else if(npc.activity==NpcActivity::Shopping)npc_clip=AnimationClip::Shop;
        else if(npc.activity==NpcActivity::Socializing)npc_clip=AnimationClip::Sit;
        else if(npc.activity==NpcActivity::Resting)
            npc_clip=(environment_.time_of_day_hours>=22.0f||
                environment_.time_of_day_hours<6.0f)?AnimationClip::Sleep:AnimationClip::Sit;
        if(dialogue_phase_==1U&&dialogue_npc_index_==i)npc_clip=AnimationClip::Talk;
        const bool detailed_face=i==detailed_npc&&npc_distance_squared<34.0f*34.0f;
        const bool low_detail_mesh=npc_distance_squared>42.0f*42.0f;
        append_humanoid(out,npc_draw_position,shirt,pants,npc_draw_facing,
            npc_draw_phase,intensity,detailed_face,npc_skin[i],npc_hair[i],
            static_cast<int>((i+1U)%5U),npc_height[i],npc_width[i],npc_clip,low_detail_mesh);
        if(npc_distance_squared<64.0f*64.0f&&
           (npc.object_use==NpcObjectUse::Desk||npc.object_use==NpcObjectUse::Counter)){
            const Vec3 right{npc_draw_facing.z,0.0f,-npc_draw_facing.x};
            const Vec3 hand=npc_draw_position+right*0.27f+npc_draw_facing*0.22f+Vec3{0,0.95f,0};
            const Color prop_color=npc.object_use==NpcObjectUse::Desk?
                Color{0.16f,0.22f,0.27f,1}:Color{0.55f,0.32f,0.16f,1};
            Box prop{hand,{0.13f,0.035f,0.095f},prop_color,false};
            prop.shape=GeometryShape::SoftBox;
            prop.yaw=std::atan2(npc_draw_facing.x,npc_draw_facing.z);
            out.push_back(prop);
            if(npc.object_use==NpcObjectUse::Desk)
                out.push_back({hand+Vec3{0,0.045f,0},{0.095f,0.008f,0.065f},
                    {0.78f,0.82f,0.77f,1},false});
        }
        if(npc_distance_squared<70.0f*70.0f&&environment_.rain_intensity>0.42f&&npc.sheltering){
            const Vec3 umbrella{npc_draw_position.x,npc_draw_position.y+2.28f,npc_draw_position.z};
            Box canopy{umbrella,{0.72f,0.12f,0.72f},{0.12f,0.20f,0.27f,1},false};
            canopy.shape=GeometryShape::Ellipsoid;out.push_back(canopy);
            Box handle{{umbrella.x,umbrella.y-0.43f,umbrella.z},{0.028f,0.42f,0.028f},
                {0.12f,0.13f,0.14f,1},false};
            handle.shape=GeometryShape::Cylinder;out.push_back(handle);
        }
        if(i==4U&&npc_distance_squared<55.0f*55.0f){
            // One pedestrian checks a phone while walking, grounding the street crowd.
            const Vec3 right{npc_draw_facing.z,0.0f,-npc_draw_facing.x};
            const Vec3 phone=npc_draw_position+right*0.36f+Vec3{0,0.96f,0}+npc_draw_facing*0.08f;
            Box handset{phone,{0.043f,0.085f,0.025f},{0.035f,0.045f,0.052f,1},false};
            handset.yaw=std::atan2(npc_draw_facing.x,npc_draw_facing.z);
            out.push_back(handset);
            Box screen{phone+npc_draw_facing*0.027f,{0.030f,0.061f,0.008f},
                {0.20f,0.62f,0.70f,1},false};
            screen.yaw=handset.yaw;
            out.push_back(screen);
        }
    }

    // Background pedestrians have cheap sidewalk loops: no A* routing or
    // relationship graph, but they remain moving and animated characters.
    for(std::size_t i=0;i<crowd_pedestrians_.size();++i){
        const CrowdPedestrian&ped=crowd_pedestrians_[i];
        if(!ped.active)continue;
        const Vec3 ped_draw_position=interpolate_render_position(
            previous_crowd_positions_[i],ped.position,4.0f);
        const Vec3 ped_draw_facing=interpolate_render_direction(
            previous_crowd_facings_[i],ped.facing);
        const float ped_draw_phase=blend_phase(
            previous_crowd_animation_phases_[i],ped.animation_phase);
        const float dx=ped_draw_position.x-player_draw_position.x;
        const float dz=ped_draw_position.z-player_draw_position.z;
        const float distance_squared=dx*dx+dz*dz;
        if(distance_squared>112.0f*112.0f)continue;
        if(distance_squared<28.0f*28.0f)
            contact_shadow(ped_draw_position,0.39f,0.30f,0.18f);
        const AnimationClip clip=ped.pause_timer>0.0f?AnimationClip::Idle:AnimationClip::Walk;
        // Background walkers keep the compact mesh at every distance; their
        // moving pose and palette remain unique, while resident characters own
        // the full articulated close-up detail budget.
        append_humanoid(out,ped_draw_position,ped.shirt,ped.pants,ped_draw_facing,
            ped_draw_phase,ped.pause_timer>0.0f?0.08f:0.74f,
            false,ped.skin,ped.hair,static_cast<int>(ped.outfit_style),
            ped.body_height,ped.body_width,clip,true);
    }

    if(environment_.rain_intensity>0.20f){
        // Deterministic rain streaks stay near the player instead of covering the whole world.
        const float time=npc_elapsed_;
        for(int i=0;i<34;++i){
            const float fi=static_cast<float>(i);
            const float drift=environment_.wind_speed_mps*0.16f;
            const float x=std::fmod(fi*7.13f+time*(5.7f+environment_.wind_direction_x*drift),28.0f)-14.0f;
            const float z=std::fmod(fi*11.71f+time*(8.9f+environment_.wind_direction_z*drift),28.0f)-14.0f;
            const float y=1.4f+std::fmod(fi*2.37f+time*(15.0f+environment_.rain_gust*4.0f),8.0f);
            Box drop{{player_draw_position.x+x,y,player_draw_position.z+z},
                {0.012f,0.26f+environment_.rain_gust*0.08f,0.012f},
                {0.48f,0.64f,0.78f,0.18f+environment_.rain_gust*0.22f},false};
            drop.yaw=0.12f+environment_.wind_direction_x*environment_.wind_speed_mps*0.025f;
            drop.pitch=0.10f+environment_.wind_direction_z*environment_.wind_speed_mps*0.018f;
            out.push_back(drop);
        }
    }

    // Story characters and mission props appear only during the matching objective.
    // Their geometry is streamed through the same dynamic VBO as the ambient crowd.
    if(mission_stage_==MissionStage::MeetMara){
        const Vec3 mara{mission_target_.x+5.2f,0.0f,mission_target_.z};
        const float dx=player_draw_position.x-mara.x,dz=player_draw_position.z-mara.z;
        const float distance=std::sqrt(dx*dx+dz*dz);
        const Vec3 facing=distance>1.0e-3f?Vec3{dx/distance,0.0f,dz/distance}:Vec3{0,0,1};
        contact_shadow(mara,0.43f,0.34f,0.30f);
        append_humanoid(out,mara,{0.46f,0.15f,0.19f,1},{0.13f,0.15f,0.18f,1},
            facing,npc_elapsed_*0.8f,0.04f,true,{0.64f,0.43f,0.32f,1},
            {0.045f,0.034f,0.028f,1},5,1.0f,0.94f);
    }else if(mission_stage_==MissionStage::RecoverEvidence){
        const Vec3 guard{mission_target_.x-5.2f,0.0f,mission_target_.z};
        const float guard_dx=player_draw_position.x-guard.x;
        const float guard_dz=player_draw_position.z-guard.z;
        const float guard_distance=std::sqrt(guard_dx*guard_dx+guard_dz*guard_dz);
        if(guard_distance<22.0f){
            const Vec3 guard_facing=guard_distance>1.0e-3f?
                Vec3{guard_dx/guard_distance,0.0f,guard_dz/guard_distance}:Vec3{0,0,1};
            contact_shadow(guard,0.43f,0.34f,0.30f);
            append_humanoid(out,guard,{0.10f,0.29f,0.34f,1},{0.12f,0.15f,0.17f,1},
                guard_facing,npc_elapsed_*0.55f,0.04f,true,{0.50f,0.35f,0.26f,1},
                {0.035f,0.030f,0.025f,1},3,1.04f,1.10f);
        }
        const Vec3 case_pos=mission_target_+Vec3{1.35f,0.30f,0.45f};
        Box case_body{case_pos,{0.56f,0.30f,0.36f},{0.055f,0.075f,0.085f,1},false};
        case_body.shape=GeometryShape::SoftBox;out.push_back(case_body);
        out.push_back({case_pos+Vec3{0,0.18f,0},{0.46f,0.035f,0.025f},
            {0.12f,0.72f,0.77f,1},false});
        out.push_back({case_pos+Vec3{0.0f,0.0f,0.38f},{0.15f,0.07f,0.025f},
            {0.66f,0.71f,0.69f,1},false});
    }else if(mission_stage_==MissionStage::ReachSafehouse||
             mission_stage_==MissionStage::ReachMarket||mission_stage_==MissionStage::Completed){
        // The evidence case remains visible on Nico after the warehouse objective.
        const Vec3 case_pos=player_draw_position-player_draw_facing*0.22f+Vec3{0,1.22f,0};
        Box carried_case{case_pos,{0.20f,0.22f,0.095f},{0.055f,0.075f,0.085f,1},false};
        carried_case.shape=GeometryShape::SoftBox;
        carried_case.yaw=std::atan2(player_draw_facing.x,player_draw_facing.z);
        out.push_back(carried_case);
        Box case_strap{case_pos+Vec3{0,0.22f,0},{0.22f,0.025f,0.035f},
            {0.50f,0.39f,0.20f,1},false};
        case_strap.yaw=carried_case.yaw;
        out.push_back(case_strap);
        if(mission_stage_==MissionStage::ReachSafehouse){
            const Vec3 entry=mission_target_+Vec3{5.3f,0.0f,0.0f};
            out.push_back({entry+Vec3{0,1.05f,0},{0.78f,1.0f,0.10f},
                {0.07f,0.13f,0.12f,1},false});
            out.push_back({entry+Vec3{0,1.05f,-0.115f},{0.64f,0.86f,0.035f},
                {0.12f,0.28f,0.24f,1},false});
            out.push_back({entry+Vec3{0,2.20f,-0.12f},{0.15f,0.14f,0.13f},
                {0.92f,0.67f,0.29f,1},false});
        }else if(mission_stage_==MissionStage::ReachMarket){
            // Market transmitter: compact receiver, antenna and status lamp.
            const Vec3 radio=mission_target_+Vec3{0,0.52f,0};
            Box receiver{radio,{0.34f,0.30f,0.22f},{0.055f,0.075f,0.085f,1},false};
            receiver.shape=GeometryShape::SoftBox;out.push_back(receiver);
            Box antenna{{radio.x+0.20f,radio.y+0.50f,radio.z},{0.035f,0.25f,0.035f},
                {0.63f,0.68f,0.66f,1},false};
            antenna.shape=GeometryShape::Cylinder;out.push_back(antenna);
            Box lamp{{radio.x-0.20f,radio.y+0.14f,radio.z-0.225f},{0.06f,0.06f,0.025f},
                {0.18f,0.78f,0.68f,1},false};
            lamp.shape=GeometryShape::Ellipsoid;out.push_back(lamp);
        }else if(mission_stage_==MissionStage::Completed){
            // The transmitter remains visible as a small shoulder radio after pickup.
            const Vec3 right{player_draw_facing.z,0.0f,-player_draw_facing.x};
            const Vec3 radio=player_draw_position+right*0.22f+Vec3{0,1.36f,0};
            Box receiver{radio,{0.13f,0.16f,0.07f},{0.055f,0.075f,0.085f,1},false};
            receiver.shape=GeometryShape::SoftBox;out.push_back(receiver);
            out.push_back({radio+Vec3{0,0.18f,0},{0.025f,0.12f,0.025f},
                {0.63f,0.68f,0.66f,1},false});
        }
    }

    // Traffic uses compact, axis-aligned mesh parts and one shared silhouette.
    auto draw_traffic_car=[&](const TrafficVehicle& vehicle){
        const Vec3 forward=vehicle.forward;
        const Vec3 right{forward.z,0.0f,-forward.x};
        const bool along_x=std::abs(forward.x)>0.5f;
        const float yaw=std::atan2(-forward.z,forward.x);
        contact_shadow(vehicle.position,along_x?2.25f:0.98f,along_x?0.98f:2.25f,0.24f);
        auto part=[&](float longitudinal,float y,float lateral,float half_length,
                      float half_height,float half_width,const Color&color,
                      GeometryShape shape=GeometryShape::Box){
            Box box;
            box.center=vehicle.position+forward*longitudinal+Vec3{0,y,0}+right*lateral;
            box.half_extent=along_x?Vec3{half_length,half_height,half_width}:
                Vec3{half_width,half_height,half_length};
            box.color=color;box.shape=shape;
            if(shape==GeometryShape::Cylinder){box.yaw=yaw;box.pitch=1.5707963f;}
            out.push_back(box);
        };
        const Color rubber{0.035f,0.040f,0.046f,1};
        const Color glass{0.09f,0.22f,0.29f,1};
        const Color bumper{0.10f,0.12f,0.14f,1};
        const Color headlight{0.95f,0.86f,0.63f,1};
        const Color taillight{0.72f,0.07f,0.045f,1};
        const Color hub{0.43f,0.48f,0.50f,1};
        Box body;
        body.center=vehicle.position+Vec3{0,0.72f,0};
        body.half_extent=along_x?Vec3{2.05f,0.48f,0.91f}:Vec3{0.91f,0.48f,2.05f};
        body.color=vehicle.color;body.shape=GeometryShape::SoftBox;out.push_back(body);
        Box cabin;
        cabin.center=vehicle.position-forward*0.22f+Vec3{0,1.29f,0};
        cabin.half_extent=along_x?Vec3{1.12f,0.31f,0.76f}:Vec3{0.76f,0.31f,1.12f};
        cabin.color=vehicle.color;cabin.shape=GeometryShape::SoftBox;out.push_back(cabin);
        part(0.82f,1.34f,0,0.055f,0.22f,0.64f,glass);
        part(-1.10f,1.34f,0,0.055f,0.22f,0.64f,glass);
        for(float side:{-1.0f,1.0f}){
            part(-0.10f,1.34f,side*0.80f,0.61f,0.18f,0.045f,glass);
            part(0.17f,1.03f,side*0.94f,0.17f,0.035f,0.035f,
                {0.78f,0.80f,0.77f,1});
            part(2.00f,0.81f,side*0.58f,0.075f,0.12f,0.16f,headlight);
            part(-2.00f,0.82f,side*0.58f,0.075f,0.13f,0.15f,taillight);
        }
        part(2.02f,0.73f,0,0.055f,0.18f,0.43f,{0.028f,0.045f,0.055f,1});
        part(2.02f,0.45f,0,0.13f,0.12f,0.82f,bumper);
        part(-2.02f,0.45f,0,0.13f,0.12f,0.82f,bumper);
        for(float longitudinal:{-1.30f,1.30f})for(float side:{-1.0f,1.0f}){
            part(longitudinal,0.38f,side*0.91f,0.32f,0.16f,0.32f,rubber,GeometryShape::Cylinder);
            part(longitudinal,0.38f,side*1.075f,0.17f,0.055f,0.17f,hub,GeometryShape::Cylinder);
        }
    };
    for(std::size_t i=0;i<traffic_vehicles_.size();++i){
        const TrafficVehicle& vehicle=traffic_vehicles_[i];
        if(!vehicle.active)continue;
        TrafficVehicle draw_vehicle=vehicle;
        draw_vehicle.position=interpolate_render_position(
            previous_traffic_positions_[i],vehicle.position,144.0f);
        draw_vehicle.forward=interpolate_render_direction(
            previous_traffic_forwards_[i],vehicle.forward);
        draw_traffic_car(draw_vehicle);
    }
    auto draw_oriented_car=[&](const Vec3&position,float heading,const Color&paint,bool police){
        const Vec3 forward{std::cos(heading),0.0f,std::sin(heading)};
        const Vec3 right{-forward.z,0.0f,forward.x};
        const float yaw=-heading;
        const Color glass{0.10f,0.25f,0.32f,1},rubber{0.035f,0.040f,0.046f,1};
        auto part=[&](float longitudinal,float y,float lateral,float hx,float hy,float hz,
                      const Color&color,GeometryShape shape=GeometryShape::SoftBox,float pitch=0.0f){
            Box box{position+forward*longitudinal+Vec3{0,y,0}+right*lateral,
                {hx,hy,hz},color,false};box.shape=shape;box.yaw=yaw;box.pitch=pitch;out.push_back(box);
        };
        contact_shadow(position,2.25f,1.08f,0.32f);
        part(0.0f,0.72f,0.0f,2.08f,0.46f,0.94f,paint);
        part(-0.18f,1.32f,0.0f,1.12f,0.30f,0.78f,paint);
        part(0.80f,1.32f,0.0f,0.055f,0.22f,0.64f,glass);
        part(-1.08f,1.32f,0.0f,0.055f,0.22f,0.64f,glass);
        for(float side:{-1.0f,1.0f}){
            part(-0.05f,1.31f,side*0.80f,0.61f,0.18f,0.045f,glass);
            part(1.98f,0.80f,side*0.60f,0.075f,0.13f,0.16f,{0.95f,0.85f,0.61f,1});
            part(-1.98f,0.81f,side*0.60f,0.075f,0.13f,0.15f,{0.78f,0.07f,0.045f,1});
        }
        for(float longitudinal:{-1.30f,1.30f})for(float side:{-1.0f,1.0f}){
            part(longitudinal,0.38f,side*0.92f,0.32f,0.16f,0.30f,rubber,GeometryShape::Cylinder,1.5707963f);
            part(longitudinal,0.38f,side*1.08f,0.16f,0.05f,0.16f,{0.46f,0.50f,0.52f,1},GeometryShape::Cylinder,1.5707963f);
        }
        part(0.0f,0.46f,0.0f,2.18f,0.12f,0.98f,{0.10f,0.12f,0.14f,1});
        if(police){
            part(0.05f,0.91f,-0.955f,0.72f,0.10f,0.045f,{0.78f,0.82f,0.84f,1});
            part(0.05f,0.91f,0.955f,0.72f,0.10f,0.045f,{0.78f,0.82f,0.84f,1});
            part(-0.12f,1.70f,0.0f,0.37f,0.075f,0.23f,{0.07f,0.08f,0.09f,1});
            const float pulse=0.5f+0.5f*std::sin(police_siren_phase_*5.0f);
            part(-0.12f,1.80f,-0.17f,0.18f,0.085f,0.14f,
                {0.92f,0.04f+0.08f*pulse,0.035f,1},GeometryShape::Ellipsoid);
            part(-0.12f,1.80f,0.17f,0.18f,0.085f,0.14f,
                {0.035f,0.18f,0.98f,1},GeometryShape::Ellipsoid);
        }
    };
    if(parked_mission_car_available_)
        draw_oriented_car(vehicle_position_,0.0f,{0.06f,0.25f,0.54f,1},false);
    if(player_vehicle_exists_)
        draw_oriented_car(interpolate_render_position(previous_player_vehicle_position_,
            player_vehicle_position_,4.0f),
            blend_phase(previous_player_vehicle_heading_,player_vehicle_heading_),
            player_vehicle_color_,false);
    if(police_active_)
        draw_oriented_car(interpolate_render_position(previous_police_position_,
            police_position_,144.0f),
            blend_phase(previous_police_heading_,police_heading_),
            {0.055f,0.075f,0.10f,1},true);

    // All parked, player-owned and police cars use the shared oriented vehicle model above.

    // A low ground marker points to the green service door; the package remains
    // visible at the doorstep after delivery instead of disappearing from the scene.
    const bool delivered=mission_stage_==MissionStage::Completed;
    const Color beacon=delivered?Color{0.22f,0.74f,0.34f,1}:Color{0.10f,0.72f,0.54f,1};
    const float pulse=0.5f+0.5f*std::sin(npc_elapsed_*3.2f);
    const float door_x=mission_target_.x;
    const float door_z=mission_target_.z+3.75f;
    Box landing_pad{{door_x-0.18f,0.105f,door_z},{0.95f,0.025f,1.12f},
        {0.11f,0.22f,0.16f,1},false};
    landing_pad.shape=GeometryShape::SoftBox;
    out.push_back(landing_pad);
    Box locator{{door_x,2.56f+0.10f*pulse,door_z},{0.10f,0.13f,0.10f},beacon,false};
    locator.shape=GeometryShape::Ellipsoid;
    out.push_back(locator);
    if(package_delivered_)
        draw_parcel({175.68f,0.48f,-55.25f},true);
}
void CityWorld::gather_dynamic_draw_boxes(std::vector<Box>&out)const{
    out.clear();
    if(out.capacity()<kDynamicBoxCount)out.reserve(kDynamicBoxCount);
    append_dynamic_draw_boxes(out);
}
void CityWorld::gather_draw_boxes(std::vector<Box>&out)const{
    out.clear();
    const std::size_t required=streaming_stats_.resident_boxes+kDynamicBoxCount;
    if(out.capacity()<required)out.reserve(required);
    for(const WorldChunk&c:active_chunks_)
        out.insert(out.end(),c.high_detail_boxes.begin(),c.high_detail_boxes.end());
    append_dynamic_draw_boxes(out);
}
Vec3 CityWorld::render_player_position()const noexcept {
    return interpolate_render_position(previous_player_position_,player_position_,1.0f);
}
void CityWorld::set_render_interpolation(float alpha)noexcept {
    render_interpolation_=std::max(0.0f,std::min(1.0f,alpha));
}
float CityWorld::player_speed_mps()const noexcept {
    return std::sqrt(player_velocity_.x*player_velocity_.x+player_velocity_.z*player_velocity_.z);
}
bool CityWorld::jump() noexcept {
    if(player_vehicle_occupied_||!player_on_ground_||cinematic_active()||
       player_action_active()||dialogue_phase_!=0U)return false;
    player_on_ground_=false;player_vertical_velocity_=kJumpImpulse;
    player_land_timer_=0.0f;player_air_time_=0.0f;player_animation_phase_=0.0f;
    return true;
}
bool CityWorld::player_intersects_building()const noexcept{return collides_with_building(player_position_);}
bool CityWorld::player_inside_interior()const noexcept {
    for(const WorldChunk&chunk:active_chunks_)for(const BuildingInterior&room:chunk.interiors){
        const float dx=std::abs(player_position_.x-room.center.x);
        const float dz=player_position_.z-room.center.z;
        if(dx<room.half_width-0.45f&&dz>-room.half_depth+0.45f&&
           dz<room.half_depth-0.45f&&
           player_position_.z>room.center.z-room.half_depth+0.55f)return true;
    }
    return false;
}
std::size_t CityWorld::interior_count()const noexcept {
    std::size_t count=0;
    for(const WorldChunk&chunk:active_chunks_)count+=chunk.interiors.size();
    return count;
}
} // namespace global_engine
