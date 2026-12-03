#pragma once
#include <cstdint>

namespace global_engine {
enum class AnimationClip : std::uint8_t { Idle, Walk, Run, Jump, Land, Sit, Work, Shop, Sleep, Talk, Punch };
struct HumanoidPose {
    float body_bob{0.0f};
    float body_roll{0.0f}, pelvis_sway{0.0f};
    float torso_pitch{0.0f}, torso_twist{0.0f};
    float head_pitch{0.0f};
    float left_hip_swing{0.0f}, right_hip_swing{0.0f};
    float left_foot_lift{0.0f}, right_foot_lift{0.0f};
    float left_foot_slide{0.0f}, right_foot_slide{0.0f};
    float left_arm_swing{0.0f}, right_arm_swing{0.0f};
    float left_arm_bend{0.0f}, right_arm_bend{0.0f};
    float left_elbow_bend{0.0f}, right_elbow_bend{0.0f};
    float left_knee_bend{0.0f}, right_knee_bend{0.0f};
    float left_foot_pitch{0.0f}, right_foot_pitch{0.0f};
    float torso_lean{0.0f};
    float head_yaw{0.0f};
};
// Shared low-cost pose driver. Renderers may skin a mesh from these joint channels;
// the current GLES renderer consumes them to articulate procedural limb segments.
HumanoidPose evaluate_humanoid_pose(AnimationClip clip,float phase,float intensity) noexcept;
void apply_humanoid_acceleration(HumanoidPose& pose,float longitudinal_acceleration) noexcept;
HumanoidPose blend_humanoid_pose(const HumanoidPose&from,const HumanoidPose&to,float blend) noexcept;
} // namespace global_engine
