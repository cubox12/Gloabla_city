#include "global_engine/animation.hpp"
#include <algorithm>
#include <cmath>

namespace global_engine {
HumanoidPose evaluate_humanoid_pose(AnimationClip clip,float phase,float intensity) noexcept {
    constexpr float pi=3.14159265358979323846f;
    const float amount=std::max(0.0f,std::min(1.0f,intensity));
    const float cycle=std::sin(phase);
    HumanoidPose pose{};
    switch(clip){
        case AnimationClip::Walk:
        case AnimationClip::Run:{
            const float run=clip==AnimationClip::Run?1.65f:1.0f;
            const float amplitude=(clip==AnimationClip::Run?0.29f:0.19f)*run*amount;
            pose.left_hip_swing=cycle*amplitude;
            pose.right_hip_swing=-pose.left_hip_swing;
            pose.head_yaw=0.035f*std::sin(phase*0.38f);
            pose.left_foot_lift=std::max(0.0f,cycle)*(clip==AnimationClip::Run?0.15f:0.085f)*amount;
            pose.right_foot_lift=std::max(0.0f,-cycle)*(clip==AnimationClip::Run?0.15f:0.085f)*amount;
            pose.left_arm_swing=-cycle*0.15f*amount;
            pose.right_arm_swing=-pose.left_arm_swing;
            pose.left_knee_bend=pose.left_foot_lift*0.8f;
            pose.right_knee_bend=pose.right_foot_lift*0.8f;
            pose.body_bob=0.025f*amount*(0.5f+0.5f*std::sin(phase*2.0f));
            pose.torso_lean=clip==AnimationClip::Run?0.13f*amount:0.025f*amount;
            break;
        }
        case AnimationClip::Sit:
            pose.left_hip_swing=pose.right_hip_swing=0.28f;
            pose.left_knee_bend=pose.right_knee_bend=0.30f;
            pose.left_arm_swing=0.05f*std::sin(phase*0.7f);
            pose.right_arm_swing=-0.05f*std::sin(phase*0.7f);
            pose.torso_lean=0.035f*std::sin(phase*0.5f);
            pose.body_bob=0.008f*std::sin(phase*1.4f);
            pose.head_yaw=0.13f*std::sin(phase*0.42f);
            break;
        case AnimationClip::Work:
            pose.left_arm_swing=0.08f*std::sin(phase*2.6f);
            pose.right_arm_swing=0.12f*std::sin(phase*2.6f+pi*0.5f);
            pose.torso_lean=0.045f;
            pose.body_bob=0.006f*std::sin(phase*2.6f);
            pose.head_yaw=0.045f*std::sin(phase*0.55f);
            break;
        case AnimationClip::Shop:
            pose.left_arm_swing=0.10f+0.08f*std::sin(phase*1.7f);
            pose.right_arm_swing=-0.10f+0.08f*std::sin(phase*1.7f+pi);
            pose.body_bob=0.009f*std::sin(phase*1.7f);
            pose.head_yaw=0.16f*std::sin(phase*0.48f);
            break;
        case AnimationClip::Sleep:
            pose.left_arm_swing=0.035f*std::sin(phase*0.22f);
            pose.right_arm_swing=-pose.left_arm_swing;
            pose.body_bob=0.012f*std::sin(phase*0.22f);
            pose.head_yaw=0.025f*std::sin(phase*0.18f);
            break;
        case AnimationClip::Talk:
            pose.left_arm_swing=0.065f*std::sin(phase*2.0f+0.4f);
            pose.right_arm_swing=0.075f+0.095f*std::sin(phase*1.7f+0.8f);
            pose.torso_lean=0.025f+0.025f*std::sin(phase*1.25f);
            pose.body_bob=0.006f*std::sin(phase*2.5f);
            pose.head_yaw=0.18f*std::sin(phase*0.62f);
            break;
        case AnimationClip::Punch:{
            const float strike=std::sin(std::max(0.0f,std::min(pi,phase)));
            pose.right_arm_swing=-0.18f+0.88f*strike*amount;
            pose.left_arm_swing=0.12f*strike*amount;
            pose.torso_lean=0.12f*strike*amount;
            pose.body_bob=0.018f*strike*amount;
            break;
        }
        default:
            pose.left_arm_swing=0.012f*std::sin(phase*0.8f);
            pose.right_arm_swing=-pose.left_arm_swing;
            pose.body_bob=0.009f*std::sin(phase*0.8f);
            pose.head_yaw=0.095f*std::sin(phase*0.34f);
            break;
    }
    return pose;
}
} // namespace global_engine
