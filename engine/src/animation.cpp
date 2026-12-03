#include "global_engine/animation.hpp"
#include <algorithm>
#include <cmath>

namespace global_engine {
namespace {
struct FootCycleSample { float slide{0.0f}, lift{0.0f}; };
FootCycleSample evaluate_foot_cycle(float phase,float stride,float stance_fraction,
                                    float lift_height,float amount) noexcept {
    constexpr float tau=6.2831853071795864769f;
    constexpr float pi=3.14159265358979323846f;
    float cycle=std::fmod(phase,tau);
    if(cycle<0.0f)cycle+=tau;
    const float normalized=cycle/tau;
    const float range=stride*stance_fraction*amount;
    if(normalized<stance_fraction){
        const float stance=normalized/stance_fraction;
        return {(0.5f-stance)*range,0.0f};
    }
    const float swing=(normalized-stance_fraction)/(1.0f-stance_fraction);
    const float swing_duration=1.0f-stance_fraction;
    const float m0=-stride*swing_duration*amount;
    const float m1=m0;
    const float u2=swing*swing,u3=u2*swing;
    const float h00=2.0f*u3-3.0f*u2+1.0f;
    const float h10=u3-2.0f*u2+swing;
    const float h01=-2.0f*u3+3.0f*u2;
    const float h11=u3-u2;
    const float slide=h00*(-0.5f*range)+h10*m0+
        h01*(0.5f*range)+h11*m1;
    const float lift_sine=std::sin(pi*swing);
    return {slide,lift_sine*lift_sine*lift_height*amount};
}
}
HumanoidPose evaluate_humanoid_pose(AnimationClip clip,float phase,float intensity) noexcept {
    constexpr float pi=3.14159265358979323846f;
    if(!std::isfinite(phase))phase=0.0f;
    const float amount=std::isfinite(intensity)?
        std::max(0.0f,std::min(1.0f,intensity)):0.0f;
    const float cycle=std::sin(phase);
    const float counter_cycle=std::cos(phase);
    HumanoidPose pose{};
    switch(clip){
        case AnimationClip::Walk:
        case AnimationClip::Run:{
            const bool running=clip==AnimationClip::Run;
            const float stride=running?0.47f:0.29f;
            const float lift=running?0.19f:0.105f;
            const float arm_stride=running?0.30f:0.17f;
            pose.left_hip_swing=cycle*stride*amount;
            pose.right_hip_swing=-pose.left_hip_swing;
            const float stance_fraction=running?0.54f:0.62f;
            const float foot_stride=running?2.75f:2.15f;
            const FootCycleSample left_foot=evaluate_foot_cycle(
                phase,foot_stride,stance_fraction,lift,amount);
            const FootCycleSample right_foot=evaluate_foot_cycle(
                phase+pi,foot_stride,stance_fraction,lift,amount);
            pose.left_foot_slide=left_foot.slide;
            pose.right_foot_slide=right_foot.slide;
            pose.left_foot_lift=left_foot.lift;
            pose.right_foot_lift=right_foot.lift;
            pose.left_knee_bend=0.035f*amount+pose.left_foot_lift*1.45f;
            pose.right_knee_bend=0.035f*amount+pose.right_foot_lift*1.45f;
            pose.left_arm_swing=-cycle*arm_stride*amount;
            pose.right_arm_swing=-pose.left_arm_swing;
            pose.left_arm_bend=(running?0.42f:0.10f)*amount;
            pose.right_arm_bend=pose.left_arm_bend;
            pose.left_elbow_bend=(running?0.72f:0.28f)*amount;
            pose.right_elbow_bend=pose.left_elbow_bend;
            pose.left_foot_pitch=-pose.left_foot_lift*1.8f+std::max(0.0f,-cycle)*0.045f;
            pose.right_foot_pitch=-pose.right_foot_lift*1.8f+std::max(0.0f,cycle)*0.045f;
            pose.body_bob=amount*(running?0.036f:0.020f)*
                (0.5f+0.5f*std::sin(phase*2.0f));
            pose.body_roll=counter_cycle*(running?0.032f:0.018f)*amount;
            pose.pelvis_sway=counter_cycle*(running?0.036f:0.024f)*amount;
            pose.torso_lean=(running?0.165f:0.030f)*amount;
            pose.torso_pitch=running?0.025f*amount:0.0f;
            pose.torso_twist=-cycle*(running?0.040f:0.022f)*amount;
            pose.head_pitch=running?0.025f*amount:0.008f*amount;
            pose.head_yaw=0.030f*std::sin(phase*0.38f)*amount;
            break;
        }
        case AnimationClip::Jump:{
            const float progress=std::max(0.0f,std::min(1.0f,phase/0.76f));
            const float tuck=std::sin(pi*progress);
            pose.left_hip_swing=-0.10f-0.055f*tuck;
            pose.right_hip_swing=-0.10f-0.055f*tuck;
            pose.left_foot_lift=pose.right_foot_lift=0.08f+0.045f*tuck;
            pose.left_knee_bend=pose.right_knee_bend=0.42f+0.22f*tuck;
            pose.left_arm_swing=pose.right_arm_swing=-0.24f-0.10f*tuck;
            pose.left_arm_bend=pose.right_arm_bend=0.18f+0.14f*tuck;
            pose.left_elbow_bend=pose.right_elbow_bend=0.43f+0.16f*tuck;
            pose.left_foot_pitch=pose.right_foot_pitch=-0.14f-0.05f*tuck;
            pose.body_bob=0.028f*std::sin(pi*progress);
            pose.body_roll=0.018f*std::sin(pi*progress*2.0f);
            pose.torso_lean=-0.052f+0.022f*progress;
            pose.torso_pitch=-0.025f+0.012f*progress;
            pose.head_pitch=-0.025f+0.012f*progress;
            break;
        }
        case AnimationClip::Land:{
            const float compression=std::exp(-phase*3.6f)*amount;
            pose.left_hip_swing=0.08f*compression;pose.right_hip_swing=0.08f*compression;
            pose.left_knee_bend=0.78f*compression;pose.right_knee_bend=0.78f*compression;
            pose.left_arm_swing=-0.20f*compression;pose.right_arm_swing=-0.20f*compression;
            pose.left_arm_bend=pose.right_arm_bend=0.12f*compression;
            pose.left_elbow_bend=pose.right_elbow_bend=0.30f*compression;
            pose.torso_lean=0.13f*compression;pose.torso_pitch=0.045f*compression;
            pose.body_bob=-0.055f*compression;
            pose.body_roll=0.025f*std::sin(phase*2.0f)*compression;
            pose.head_pitch=0.055f*compression;
            pose.left_foot_pitch=pose.right_foot_pitch=0.035f*compression;
            break;
        }
        case AnimationClip::Sit:
            pose.left_hip_swing=pose.right_hip_swing=0.28f;
            pose.left_knee_bend=pose.right_knee_bend=0.30f;
            pose.left_arm_swing=0.05f*std::sin(phase*0.7f);
            pose.right_arm_swing=-0.05f*std::sin(phase*0.7f);
            pose.torso_lean=0.035f*std::sin(phase*0.5f);
            pose.body_bob=0.008f*std::sin(phase*1.4f);
            pose.body_roll=0.012f*std::sin(phase*0.45f);
            pose.head_yaw=0.13f*std::sin(phase*0.42f);
            pose.head_pitch=0.015f*std::sin(phase*0.55f);
            break;
        case AnimationClip::Work:
            pose.left_arm_swing=0.08f*std::sin(phase*2.6f);
            pose.right_arm_swing=0.12f*std::sin(phase*2.6f+pi*0.5f);
            pose.left_arm_bend=pose.right_arm_bend=0.22f;
            pose.left_elbow_bend=pose.right_elbow_bend=0.62f;
            pose.torso_lean=0.045f;
            pose.torso_pitch=0.015f;
            pose.body_bob=0.006f*std::sin(phase*2.6f);
            pose.head_yaw=0.045f*std::sin(phase*0.55f);
            pose.head_pitch=0.025f;
            break;
        case AnimationClip::Shop:
            pose.left_arm_swing=0.10f+0.08f*std::sin(phase*1.7f);
            pose.right_arm_swing=-0.10f+0.08f*std::sin(phase*1.7f+pi);
            pose.left_arm_bend=pose.right_arm_bend=0.24f;
            pose.left_elbow_bend=pose.right_elbow_bend=0.68f;
            pose.body_bob=0.009f*std::sin(phase*1.7f);
            pose.body_roll=0.010f*std::sin(phase*0.7f);
            pose.head_yaw=0.16f*std::sin(phase*0.48f);
            pose.head_pitch=0.018f;
            break;
        case AnimationClip::Sleep:
            pose.left_arm_swing=0.035f*std::sin(phase*0.22f);
            pose.right_arm_swing=-pose.left_arm_swing;
            pose.body_bob=0.012f*std::sin(phase*0.22f);
            pose.torso_pitch=0.025f;
            pose.head_yaw=0.025f*std::sin(phase*0.18f);
            pose.head_pitch=0.035f;
            break;
        case AnimationClip::Talk:
            pose.left_arm_swing=0.065f*std::sin(phase*2.0f+0.4f);
            pose.right_arm_swing=0.075f+0.095f*std::sin(phase*1.7f+0.8f);
            pose.left_arm_bend=0.18f;
            pose.right_arm_bend=0.32f;
            pose.left_elbow_bend=0.48f;
            pose.right_elbow_bend=0.82f;
            pose.torso_lean=0.025f+0.025f*std::sin(phase*1.25f);
            pose.torso_twist=0.018f*std::sin(phase*1.1f);
            pose.body_bob=0.006f*std::sin(phase*2.5f);
            pose.head_yaw=0.18f*std::sin(phase*0.62f);
            pose.head_pitch=0.018f*std::sin(phase*1.3f);
            break;
        case AnimationClip::Punch:{
            const float strike=std::sin(std::max(0.0f,std::min(pi,phase)));
            pose.right_arm_swing=-0.18f+0.88f*strike*amount;
            pose.left_arm_swing=0.12f*strike*amount;
            pose.right_arm_bend=0.20f+0.28f*strike;
            pose.left_arm_bend=0.16f;
            pose.right_elbow_bend=0.18f+0.92f*strike;
            pose.left_elbow_bend=0.42f;
            pose.torso_lean=0.12f*strike*amount;
            pose.torso_twist=-0.10f*strike*amount;
            pose.body_roll=0.035f*strike*amount;
            pose.body_bob=0.018f*strike*amount;
            break;
        }
        default:
            pose.left_arm_swing=0.012f*std::sin(phase*0.8f);
            pose.right_arm_swing=-pose.left_arm_swing;
            pose.body_bob=0.009f*std::sin(phase*0.8f);
            pose.body_roll=0.010f*std::sin(phase*0.43f);
            pose.pelvis_sway=0.012f*std::sin(phase*0.31f);
            pose.torso_pitch=0.008f*std::sin(phase*0.7f);
            pose.head_yaw=0.095f*std::sin(phase*0.34f);
            pose.head_pitch=0.012f*std::sin(phase*0.27f);
            break;
    }
    return pose;
}
void apply_humanoid_acceleration(HumanoidPose& pose,float longitudinal_acceleration) noexcept {
    if(!std::isfinite(longitudinal_acceleration))return;
    const float load=std::max(-1.0f,std::min(1.0f,longitudinal_acceleration/18.0f));
    const float braking=std::max(0.0f,-load);
    pose.torso_lean-=load*0.055f;
    pose.torso_pitch-=load*0.032f;
    pose.head_pitch+=load*0.018f;
    pose.left_arm_swing+=load*0.028f;
    pose.right_arm_swing+=load*0.028f;
    pose.left_knee_bend+=braking*0.12f;
    pose.right_knee_bend+=braking*0.12f;
    pose.left_elbow_bend+=braking*0.07f;
    pose.right_elbow_bend+=braking*0.07f;
}
HumanoidPose blend_humanoid_pose(const HumanoidPose&from,const HumanoidPose&to,float blend) noexcept {
    const float t=std::isfinite(blend)?std::max(0.0f,std::min(1.0f,blend)):0.0f;
    const float inv=1.0f-t;
    HumanoidPose pose{};
#define GE_BLEND_POSE_FIELD(field) pose.field=from.field*inv+to.field*t
    GE_BLEND_POSE_FIELD(body_bob);GE_BLEND_POSE_FIELD(body_roll);GE_BLEND_POSE_FIELD(pelvis_sway);
    GE_BLEND_POSE_FIELD(torso_pitch);GE_BLEND_POSE_FIELD(torso_twist);GE_BLEND_POSE_FIELD(head_pitch);
    GE_BLEND_POSE_FIELD(left_hip_swing);GE_BLEND_POSE_FIELD(right_hip_swing);
    GE_BLEND_POSE_FIELD(left_foot_lift);GE_BLEND_POSE_FIELD(right_foot_lift);
    GE_BLEND_POSE_FIELD(left_foot_slide);GE_BLEND_POSE_FIELD(right_foot_slide);
    GE_BLEND_POSE_FIELD(left_arm_swing);GE_BLEND_POSE_FIELD(right_arm_swing);
    GE_BLEND_POSE_FIELD(left_arm_bend);GE_BLEND_POSE_FIELD(right_arm_bend);
    GE_BLEND_POSE_FIELD(left_elbow_bend);GE_BLEND_POSE_FIELD(right_elbow_bend);
    GE_BLEND_POSE_FIELD(left_knee_bend);GE_BLEND_POSE_FIELD(right_knee_bend);
    GE_BLEND_POSE_FIELD(left_foot_pitch);GE_BLEND_POSE_FIELD(right_foot_pitch);
    GE_BLEND_POSE_FIELD(torso_lean);GE_BLEND_POSE_FIELD(head_yaw);
#undef GE_BLEND_POSE_FIELD
    return pose;
}
} // namespace global_engine
