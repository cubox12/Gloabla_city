#include "global_engine/world.hpp"
#include "global_engine/navigation.hpp"
#include "global_engine/animation.hpp"
#include "global_engine/touch_controls.hpp"
#include "global_engine/keyboard_controls.hpp"
#include "global_engine/adaptive_quality.hpp"
#include "global_engine/fixed_step.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

int main(){
    using namespace global_engine;

    // Fixed-step simulation is refresh-rate independent and bounded after hitches.
    FixedStepClock fixed_clock;
    const FixedStepBatch half_tick_a=fixed_clock.advance(FixedStepClock::kStepSeconds*0.5f);
    assert(half_tick_a.steps==0U&&std::abs(half_tick_a.interpolation_alpha-0.5f)<1.0e-5f);
    const FixedStepBatch half_tick_b=fixed_clock.advance(FixedStepClock::kStepSeconds*0.5f);
    assert(half_tick_b.steps==1U&&half_tick_b.interpolation_alpha<1.0e-5f);
    const FixedStepBatch hitch=fixed_clock.advance(0.50f);
    assert(hitch.steps==FixedStepClock::kMaximumSteps);
    assert(hitch.dropped_seconds>0.40f&&hitch.interpolation_alpha<1.0f);
    const FixedStepBatch negative=fixed_clock.advance(-1.0f);
    assert(negative.steps==0U);
    const FixedStepBatch invalid=fixed_clock.advance(std::numeric_limits<float>::quiet_NaN());
    assert(invalid.steps==0U);
    fixed_clock.reset();
    const FixedStepBatch fixed_tick=fixed_clock.advance(FixedStepClock::kStepSeconds);
    assert(fixed_tick.steps==1U&&fixed_tick.interpolation_alpha<1.0e-5f);

    // Keyboard aliases and opposing keys remain independent on key-up.
    KeyboardControls keyboard;
    keyboard.set(KeyboardKey::A,true);
    keyboard.set(KeyboardKey::D,true);
    assert(keyboard.movement().move_x==0.0f);
    keyboard.set(KeyboardKey::A,false);
    assert(keyboard.movement().move_x==1.0f);
    keyboard.set(KeyboardKey::W,true);
    keyboard.set(KeyboardKey::Up,true);
    keyboard.set(KeyboardKey::W,false);
    assert(keyboard.movement().move_z==-1.0f);
    keyboard.set(KeyboardKey::Up,false);
    assert(keyboard.movement().move_z==0.0f);
    keyboard.set(KeyboardKey::S,true);
    keyboard.set(KeyboardKey::Down,true);
    keyboard.set(KeyboardKey::S,false);
    assert(keyboard.movement().move_z==1.0f);
    keyboard.set(KeyboardKey::ShiftLeft,true);
    keyboard.set(KeyboardKey::ShiftRight,true);
    keyboard.set(KeyboardKey::ShiftLeft,false);
    assert(keyboard.movement().sprint);
    keyboard.set(KeyboardKey::ShiftRight,false);
    assert(!keyboard.movement().sprint);
    keyboard.reset();
    const KeyboardMovement cleared_keyboard=keyboard.movement();
    assert(cleared_keyboard.move_x==0.0f&&cleared_keyboard.move_z==0.0f&&
           !cleared_keyboard.sprint);


    // Ignore one-off stalls, lower quality on sustained slow frames, and restore
    // it only after sustained headroom. These timings are deterministic inputs.
    AdaptiveQualityController quality;
    for(int i=0;i<60;++i)quality.record_frame_time(16.67f);
    assert(quality.level()==0);
    quality.record_frame_time(110.0f);
    for(int i=0;i<24;++i)quality.record_frame_time(16.67f);
    assert(quality.level()==0);
    for(int i=0;i<480;++i)quality.record_frame_time(33.33f);
    assert(quality.level()>=1&&quality.level()<=AdaptiveQualityController::kMaximumLevel);
    const int degraded_level=quality.level();
    assert(AdaptiveQualityController::kMaximumLevel==6);
    const float expected_scales[7]={1.00f,0.96f,0.92f,0.88f,0.84f,0.80f,0.76f};
    for(int tier=0;tier<=AdaptiveQualityController::kMaximumLevel;++tier)
        assert(std::abs(AdaptiveQualityController::resolution_scale(tier)-
            expected_scales[tier])<1.0e-6f);
    assert(AdaptiveQualityController::resolution_scale(-1)==1.0f);
    assert(AdaptiveQualityController::resolution_scale(99)==0.76f);
    for(int i=0;i<1500;++i)quality.record_frame_time(12.0f);
    assert(quality.level()<degraded_level);
    assert(quality.frames_per_second()>0.0f);

    // A stable 60 Hz frame cadence must be allowed to recover every quality tier.
    AdaptiveQualityController sixty_hz;
    for(int i=0;i<60;++i)sixty_hz.record_frame_time(16.67f);
    for(int i=0;i<300;++i)sixty_hz.record_frame_time(28.0f);
    const int sixty_hz_degraded=sixty_hz.level();
    assert(sixty_hz_degraded>0);
    for(int i=0;i<2400;++i)sixty_hz.record_frame_time(16.67f);
    assert(sixty_hz.level()<sixty_hz_degraded);

    // A route starting inside an enterable room must leave through its real door.
    const std::vector<NavigationObstacle> room_obstacles{{0.0f,10.0f,0.0f,10.0f,0}};
    const std::vector<NavigationPortal> room_portals{{5.0f,0.0f,1.45f}};
    std::vector<Vec3> door_path;
    assert(CityNavigation::find_path({5.0f,0.0f,5.0f},{5.0f,0.0f,-5.0f},
        room_obstacles,room_portals,door_path));
    assert(door_path.size()<=3U);

    // Long straight and diagonal trips collapse to their endpoints.
    std::vector<Vec3> straight_path,diagonal_path;
    assert(CityNavigation::find_path({0.0f,0.0f,0.0f},{30.0f,0.0f,0.0f},
        {},{},straight_path));
    assert(straight_path.size()==2U);
    assert(straight_path.front().x==0.0f&&straight_path.back().x==30.0f);
    assert(CityNavigation::find_path({0.0f,0.0f,0.0f},{30.0f,0.0f,30.0f},
        {},{},diagonal_path));
    assert(diagonal_path.size()==2U);
    bool crossed_front_door=false;
    for(std::size_t i=1;i<door_path.size();++i){
        const Vec3&a=door_path[i-1U];const Vec3&b=door_path[i];
        if((a.z>0.0f&&b.z<0.0f)||(a.z<0.0f&&b.z>0.0f)){
            const float t=(0.0f-a.z)/(b.z-a.z);
            const float crossing_x=a.x+(b.x-a.x)*t;
            crossed_front_door=crossed_front_door||std::abs(crossing_x-5.0f)<1.45f;
        }
    }
    assert(crossed_front_door);
    std::vector<Vec3> blocked_door_path;
    const std::vector<NavigationObstacle> closed_room{{0.0f,10.0f,0.0f,10.0f,-1}};
    assert(!CityNavigation::find_path({5.0f,0.0f,5.0f},{5.0f,0.0f,-5.0f},
        closed_room,{},blocked_door_path));

    // Malformed route inputs are rejected before float-to-integer grid conversion.
    std::vector<Vec3> invalid_route{{9.0f,0.0f,9.0f}};
    const float invalid_coordinate=std::numeric_limits<float>::quiet_NaN();
    assert(!CityNavigation::find_path({invalid_coordinate,0.0f,0.0f},{5.0f,0.0f,5.0f},
        {},{},invalid_route));
    assert(invalid_route.empty());
    const std::vector<NavigationObstacle> invalid_obstacle{{
        4.0f,2.0f,0.0f,3.0f,-1}};
    assert(!CityNavigation::find_path({0.0f,0.0f,0.0f},{20.0f,0.0f,20.0f},
        invalid_obstacle,{},invalid_route));
    assert(!CityNavigation::find_path({0.0f,0.0f,0.0f},{1.0e30f,0.0f,1.0e30f},
        {},{},invalid_route));

    // Irrelevant distant buildings must not affect a local doorway route.
    std::vector<NavigationObstacle> many_distant_obstacles;
    many_distant_obstacles.reserve(2048U);
    for(int i=0;i<2048;++i){
        const float offset=1000.0f+static_cast<float>(i)*4.0f;
        many_distant_obstacles.push_back({offset,offset+2.0f,offset,offset+2.0f,-1});
    }
    many_distant_obstacles.push_back(room_obstacles.front());
    std::vector<Vec3> indexed_door_path;
    assert(CityNavigation::find_path({5.0f,0.0f,5.0f},{5.0f,0.0f,-5.0f},
        many_distant_obstacles,room_portals,indexed_door_path));
    assert(indexed_door_path.size()==door_path.size());
    for(std::size_t i=0;i<door_path.size();++i){
        assert(std::abs(indexed_door_path[i].x-door_path[i].x)<1.0e-5f);
        assert(std::abs(indexed_door_path[i].z-door_path[i].z)<1.0e-5f);
    }

    // Non-finite animation inputs degrade to a neutral, finite pose.
    const float invalid_phase=std::numeric_limits<float>::quiet_NaN();
    const HumanoidPose invalid_phase_pose=evaluate_humanoid_pose(
        AnimationClip::Run,invalid_phase,1.0f);
    const HumanoidPose invalid_intensity_pose=evaluate_humanoid_pose(
        AnimationClip::Walk,1.2f,invalid_phase);
    const HumanoidPose zero_intensity_pose=evaluate_humanoid_pose(
        AnimationClip::Walk,1.2f,0.0f);
    const HumanoidPose invalid_blend_pose=blend_humanoid_pose(
        invalid_phase_pose,invalid_intensity_pose,invalid_phase);
    assert(std::isfinite(invalid_phase_pose.left_hip_swing));
    assert(std::isfinite(invalid_phase_pose.left_foot_lift));
    assert(std::isfinite(invalid_intensity_pose.body_bob));
    assert(std::abs(invalid_intensity_pose.head_yaw)<1.0e-6f);
    assert(std::abs(zero_intensity_pose.head_yaw)<1.0e-6f);
    assert(std::abs(invalid_blend_pose.left_hip_swing-
        invalid_phase_pose.left_hip_swing)<1.0e-6f);

    const HumanoidPose idle_a=evaluate_humanoid_pose(AnimationClip::Idle,0.0f,1.0f);
    const HumanoidPose idle_b=evaluate_humanoid_pose(AnimationClip::Idle,2.4f,1.0f);
    assert(std::abs(idle_a.head_yaw-idle_b.head_yaw)>0.02f);
    const HumanoidPose walk_pose=evaluate_humanoid_pose(AnimationClip::Walk,1.5707963f,1.0f);
    const HumanoidPose run_pose=evaluate_humanoid_pose(AnimationClip::Run,1.5707963f,1.0f);
    const HumanoidPose walk_swing=evaluate_humanoid_pose(AnimationClip::Walk,4.8f,1.0f);
    const HumanoidPose run_swing=evaluate_humanoid_pose(AnimationClip::Run,4.8f,1.0f);
    const HumanoidPose walk_contact=evaluate_humanoid_pose(AnimationClip::Walk,0.0f,1.0f);
    const HumanoidPose walk_stance=evaluate_humanoid_pose(AnimationClip::Walk,3.0f,1.0f);
    const HumanoidPose walk_repeat=evaluate_humanoid_pose(AnimationClip::Walk,4.8f+6.2831853f,1.0f);
    constexpr float gait_tau=6.28318530718f;
    constexpr float gait_epsilon=0.001f;
    const float stance_edge=gait_tau*0.62f;
    const float stance_edge_value=evaluate_humanoid_pose(
        AnimationClip::Walk,stance_edge,1.0f).left_foot_slide;
    const float stance_edge_before=(stance_edge_value-evaluate_humanoid_pose(
        AnimationClip::Walk,stance_edge-gait_epsilon,1.0f).left_foot_slide)/gait_epsilon;
    const float stance_edge_after=(evaluate_humanoid_pose(
        AnimationClip::Walk,stance_edge+gait_epsilon,1.0f).left_foot_slide-
        stance_edge_value)/gait_epsilon;
    const float cycle_edge_value=evaluate_humanoid_pose(
        AnimationClip::Walk,gait_tau,1.0f).left_foot_slide;
    const float cycle_edge_before=(cycle_edge_value-evaluate_humanoid_pose(
        AnimationClip::Walk,gait_tau-gait_epsilon,1.0f).left_foot_slide)/gait_epsilon;
    const float cycle_edge_after=(evaluate_humanoid_pose(
        AnimationClip::Walk,gait_tau+gait_epsilon,1.0f).left_foot_slide-
        cycle_edge_value)/gait_epsilon;
    const HumanoidPose jump_takeoff=evaluate_humanoid_pose(AnimationClip::Jump,0.0f,1.0f);
    const HumanoidPose jump_apex=evaluate_humanoid_pose(AnimationClip::Jump,0.38f,1.0f);
    const HumanoidPose jump_descent=evaluate_humanoid_pose(AnimationClip::Jump,0.70f,1.0f);
    const HumanoidPose land_pose=evaluate_humanoid_pose(AnimationClip::Land,0.2f,1.0f);
    const HumanoidPose blended_stride=blend_humanoid_pose(walk_pose,run_pose,0.5f);
    const HumanoidPose work_pose=evaluate_humanoid_pose(AnimationClip::Work,1.5707963f,1.0f);
    const HumanoidPose sit_pose=evaluate_humanoid_pose(AnimationClip::Sit,1.5707963f,1.0f);
    const HumanoidPose sleep_pose=evaluate_humanoid_pose(AnimationClip::Sleep,1.5707963f,1.0f);
    const HumanoidPose talk_pose=evaluate_humanoid_pose(AnimationClip::Talk,1.5707963f,1.0f);
    const HumanoidPose punch_pose=evaluate_humanoid_pose(AnimationClip::Punch,1.5707963f,1.0f);
    assert(run_pose.left_hip_swing>walk_pose.left_hip_swing);
    assert(run_pose.left_arm_bend>walk_pose.left_arm_bend);
    assert(run_pose.left_elbow_bend>walk_pose.left_elbow_bend);
    assert(talk_pose.right_elbow_bend>talk_pose.left_elbow_bend);
    assert(punch_pose.right_elbow_bend>punch_pose.left_elbow_bend);
    assert(run_pose.torso_lean>walk_pose.torso_lean);
    assert(std::abs(run_pose.right_foot_pitch)>std::abs(walk_pose.right_foot_pitch));
    assert(walk_contact.left_foot_lift==0.0f&&walk_stance.left_foot_lift==0.0f);
    assert(walk_swing.left_foot_lift>0.0f&&walk_swing.right_foot_lift==0.0f);
    assert(run_swing.left_foot_lift>walk_swing.left_foot_lift);
    assert(walk_contact.left_foot_slide>0.0f&&walk_stance.left_foot_slide<0.0f);
    assert(std::abs(walk_repeat.left_foot_slide-walk_swing.left_foot_slide)<1.0e-5f);
    assert(std::abs(walk_repeat.left_foot_lift-walk_swing.left_foot_lift)<1.0e-5f);
    assert(std::abs(stance_edge_before-stance_edge_after)<0.02f);
    assert(std::abs(cycle_edge_before-cycle_edge_after)<0.02f);
    assert(jump_apex.left_knee_bend>jump_takeoff.left_knee_bend);
    assert(jump_descent.left_knee_bend<jump_apex.left_knee_bend);
    assert(jump_apex.left_elbow_bend>jump_takeoff.left_elbow_bend);
    assert(jump_apex.left_foot_pitch<jump_takeoff.left_foot_pitch);
    assert(land_pose.left_foot_pitch>0.0f);
    assert(land_pose.left_knee_bend>walk_pose.left_knee_bend);
    assert(blended_stride.left_hip_swing>walk_pose.left_hip_swing&&
           blended_stride.left_hip_swing<run_pose.left_hip_swing);
    HumanoidPose accelerating_pose=walk_pose;
    HumanoidPose braking_pose=walk_pose;
    apply_humanoid_acceleration(accelerating_pose,18.0f);
    apply_humanoid_acceleration(braking_pose,-24.0f);
    assert(accelerating_pose.torso_lean<walk_pose.torso_lean);
    assert(braking_pose.torso_lean>walk_pose.torso_lean);
    assert(braking_pose.left_knee_bend>walk_pose.left_knee_bend);
    assert(braking_pose.right_elbow_bend>walk_pose.right_elbow_bend);
    const float invalid_acceleration=std::numeric_limits<float>::infinity();
    HumanoidPose finite_pose=walk_pose;
    apply_humanoid_acceleration(finite_pose,invalid_acceleration);
    assert(std::abs(finite_pose.torso_lean-walk_pose.torso_lean)<1.0e-6f);
    assert(work_pose.left_arm_swing!=0.0f&&work_pose.right_arm_swing!=0.0f);
    assert(sit_pose.left_knee_bend>0.0f&&sit_pose.right_knee_bend>0.0f);
    assert(sleep_pose.body_bob>0.0f);
    assert(talk_pose.right_arm_swing>0.0f&&talk_pose.torso_lean>0.0f);
    assert(punch_pose.right_arm_swing>0.0f&&punch_pose.torso_lean>0.0f);
    const VirtualStickLayout stick=virtual_stick_layout(2400,1080);
    assert(stick.radius>58.0f);
    assert(is_virtual_stick_touch(stick.center_x,stick.center_y,2400,1080));
    assert(!is_virtual_stick_touch(stick.center_x+stick.radius*2.0f,stick.center_y,2400,1080));
    const VirtualStickOutput idle=map_virtual_stick(stick.center_x,stick.center_y,stick);
    assert(std::abs(idle.move_x)<1.0e-6f&&std::abs(idle.move_z)<1.0e-6f);
    const VirtualStickOutput right=map_virtual_stick(stick.center_x+stick.radius,stick.center_y,stick);
    assert(right.move_x>0.99f&&std::abs(right.move_z)<1.0e-5f);
    const VirtualStickOutput up=map_virtual_stick(stick.center_x,stick.center_y-stick.radius,stick);
    assert(up.move_z< -0.99f&&std::abs(up.move_x)<1.0e-5f);
    const VirtualStickOutput down=map_virtual_stick(stick.center_x,stick.center_y+stick.radius,stick);
    assert(down.move_z>0.99f&&std::abs(down.move_x)<1.0e-5f);
    constexpr float camera_yaw=-1.45f;
    const WorldMovement forward=camera_relative_movement(0.0f,-1.0f,camera_yaw);
    const WorldMovement backward=camera_relative_movement(0.0f,1.0f,camera_yaw);
    const WorldMovement rightward=camera_relative_movement(1.0f,0.0f,camera_yaw);
    const WorldMovement leftward=camera_relative_movement(-1.0f,0.0f,camera_yaw);
    assert(std::abs(forward.move_x+std::sin(camera_yaw))<1.0e-5f);
    assert(std::abs(forward.move_z+std::cos(camera_yaw))<1.0e-5f);
    assert(std::abs(backward.move_x+forward.move_x)<1.0e-5f);
    assert(std::abs(backward.move_z+forward.move_z)<1.0e-5f);
    assert(std::abs(rightward.move_x-std::cos(camera_yaw))<1.0e-5f);
    assert(std::abs(rightward.move_z+std::sin(camera_yaw))<1.0e-5f);
    assert(std::abs(leftward.move_x+rightward.move_x)<1.0e-5f);
    assert(std::abs(leftward.move_z+rightward.move_z)<1.0e-5f);
    const float smoothed_wrap=smooth_camera_angle(3.10f,-3.10f,0.10f);
    assert(smoothed_wrap>3.10f&&smoothed_wrap<3.19f);
    assert(std::abs(smooth_camera_angle(0.0f,1.0f,0.0f)-0.0f)<1.0e-6f);
    const CameraObstacleAabb camera_wall{-2.0f,2.0f,-1.0f,4.0f,4.0f,5.0f};
    const float camera_clear=clip_camera_arm(0.0f,1.0f,0.0f,0.0f,0.0f,1.0f,
        14.0f,camera_wall);
    assert(camera_clear>3.4f&&camera_clear<3.7f);
    const CameraObstacleAabb camera_off_axis{3.0f,4.0f,-1.0f,4.0f,4.0f,5.0f};
    assert(std::abs(clip_camera_arm(0.0f,1.0f,0.0f,0.0f,0.0f,1.0f,
        14.0f,camera_off_axis)-14.0f)<1.0e-5f);
    const WorldMovement default_forward=camera_relative_movement(0.0f,-1.0f,0.0f);
    const WorldMovement default_right=camera_relative_movement(1.0f,0.0f,0.0f);
    assert(std::abs(default_forward.move_x)<1.0e-6f&&default_forward.move_z< -0.99f);
    assert(default_right.move_x>0.99f&&std::abs(default_right.move_z)<1.0e-6f);
    const VirtualStickOutput diagonal=map_virtual_stick(stick.center_x+stick.radius*2.0f,
        stick.center_y-stick.radius*2.0f,stick);
    assert(diagonal.magnitude<=1.0f&&std::abs(diagonal.move_x)<=1.0f&&std::abs(diagonal.move_z)<=1.0f);
    const VirtualStickOutput deadzone=map_virtual_stick(stick.center_x+stick.radius*0.05f,stick.center_y,stick);
    assert(std::abs(deadzone.move_x)<1.0e-6f);
    const VirtualButtonLayout action_button=virtual_action_button_layout(2400,1080);
    const VirtualButtonLayout combat_button=virtual_combat_button_layout(2400,1080);
    assert(action_button.center_x>combat_button.center_x);
    assert(is_virtual_button_touch(action_button.center_x,action_button.center_y,action_button));
    assert(is_virtual_button_touch(combat_button.center_x,combat_button.center_y,combat_button));
    assert(!is_virtual_button_touch(action_button.center_x,action_button.center_y,combat_button));
    const VirtualButtonLayout portrait_action=virtual_action_button_layout(720,1280);
    assert(portrait_action.center_x<720.0f&&portrait_action.center_y<1280.0f);
    // Camera settings controls remain reachable in portrait and landscape.
    const VirtualButtonLayout settings_landscape=virtual_settings_button_layout(2400,1080);
    const VirtualButtonLayout settings_portrait=virtual_settings_button_layout(720,1280);
    assert(settings_landscape.center_x<2400.0f&&settings_landscape.center_y<1080.0f);
    assert(settings_portrait.center_x<720.0f&&settings_portrait.center_y<1280.0f);
    const VirtualButtonLayout first_person=virtual_first_person_button_layout(720,1280);
    const VirtualButtonLayout third_person=virtual_third_person_button_layout(720,1280);
    assert(third_person.center_y>first_person.center_y);
    assert(!is_virtual_button_touch(first_person.center_x,first_person.center_y,third_person));
    assert(is_virtual_rect_touch(350.0f,first_person.center_y,first_person.center_x,
        first_person.center_y,300.0f,first_person.radius*0.48f));
    assert(!is_virtual_rect_touch(350.0f,third_person.center_y,first_person.center_x,
        first_person.center_y,300.0f,first_person.radius*0.48f));
    assert(is_virtual_button_touch(settings_portrait.center_x,settings_portrait.center_y,settings_portrait));
    const VirtualButtonLayout jump_button=virtual_jump_button_layout(720,1280);
    const VirtualButtonLayout portrait_combat=virtual_combat_button_layout(720,1280);
    assert(jump_button.center_x>0.0f&&jump_button.center_x<720.0f);
    assert(jump_button.center_y>0.0f&&jump_button.center_y<1280.0f);
    assert(!is_virtual_button_touch(jump_button.center_x,jump_button.center_y,portrait_action));
    assert(!is_virtual_button_touch(jump_button.center_x,jump_button.center_y,portrait_combat));
    assert(is_virtual_button_touch(jump_button.center_x,jump_button.center_y,jump_button,0.90f));

    CityWorld acceleration_world;
    for(int i=0;i<12;++i)acceleration_world.update(1.0f/60.0f,{0.0f,-1.0f,false});
    assert(acceleration_world.player_longitudinal_acceleration_mps2()>0.0f);
    for(int i=0;i<12;++i)acceleration_world.update(1.0f/60.0f,{0.0f,0.0f,false});
    assert(acceleration_world.player_longitudinal_acceleration_mps2()<0.0f);
    for(int i=0;i<120;++i)acceleration_world.update(1.0f/60.0f,{0.0f,0.0f,false});
    assert(std::abs(acceleration_world.player_longitudinal_acceleration_mps2())<0.1f);

    CityWorld world;
    assert(world.streaming_stats().active_chunks==25);
    assert(world.building_count()>80&&world.building_count()<=100);
    for(const WorldChunk& chunk:world.active_chunks())assert(chunk.district_style==0);
    assert(world.static_box_count()>1000);
    std::size_t furnished_displays=0;
    for(const WorldChunk& chunk:world.active_chunks())
        for(const Box& box:chunk.high_detail_boxes)
            if(std::abs(box.center.y-1.54f)<1.0e-5f&&
               std::abs(box.half_extent.z-0.018f)<1.0e-5f&&
               std::abs(box.color.r-0.055f)<1.0e-5f)++furnished_displays;
    assert(furnished_displays>=30);
    bool downtown_landmark=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==0&&chunk.z==0)
        for(const Box& box:chunk.high_detail_boxes)
            downtown_landmark=downtown_landmark||(std::abs(box.color.r-0.12f)<1.0e-5f&&
                std::abs(box.color.g-0.55f)<1.0e-5f&&std::abs(box.color.b-0.76f)<1.0e-5f);
    assert(downtown_landmark);
    assert(world.story_beat()==0);
    assert(std::string(world.story_caption()).find("NICO:")==0);
    assert(std::string(world.mission_instruction()).find("AUTO AZUL:")==0);
    CityWorld intro_world;
    for(int i=0;i<250;++i)intro_world.update(1.0f/60.0f,{0,0});
    assert(intro_world.story_beat()==1);
    assert(intro_world.cinematic_active());
    CityWorld cinematic_lock_world;
    for(int i=0;i<480;++i)cinematic_lock_world.update(1.0f/60.0f,{0,0});
    assert(cinematic_lock_world.cinematic_active());
    assert(std::abs(cinematic_lock_world.player_position().x)<1.0e-5f);
    assert(std::abs(cinematic_lock_world.player_position().z)<1.0e-5f);
    cinematic_lock_world.update(1.0f/60.0f,{0,-1.0f});
    assert(!cinematic_lock_world.cinematic_active());
    for(int i=0;i<120;++i)cinematic_lock_world.update(1.0f/60.0f,{0,-1.0f});
    assert(cinematic_lock_world.player_position().z< -0.5f);
    CityWorld interpolated_world;
    interpolated_world.update(1.0f/60.0f,{0.0f,-1.0f,false});
    const Vec3 interpolation_start=interpolated_world.player_position();
    interpolated_world.update(1.0f/60.0f,{0.0f,-1.0f,false});
    const Vec3 interpolation_end=interpolated_world.player_position();
    interpolated_world.set_render_interpolation(0.0f);
    const Vec3 interpolation_previous=interpolated_world.render_player_position();
    interpolated_world.set_render_interpolation(1.0f);
    const Vec3 interpolation_current=interpolated_world.render_player_position();
    interpolated_world.set_render_interpolation(0.5f);
    const Vec3 interpolation_middle=interpolated_world.render_player_position();
    assert(std::abs(interpolation_previous.z-interpolation_start.z)<1.0e-5f);
    assert(std::abs(interpolation_current.z-interpolation_end.z)<1.0e-5f);
    assert(interpolation_middle.z<interpolation_start.z&&
           interpolation_middle.z>interpolation_end.z);

    CityWorld walking_world,running_world;
    for(int i=0;i<120;++i){
        walking_world.update(1.0f/60.0f,{0.0f,-1.0f,false});
        running_world.update(1.0f/60.0f,{0.0f,-1.0f,true});
    }
    assert(!walking_world.player_running());
    assert(running_world.player_running());
    assert(running_world.player_speed_mps()>walking_world.player_speed_mps()*1.5f);
    const float sprint_speed=running_world.player_speed_mps();
    for(int i=0;i<24;++i)running_world.update(1.0f/60.0f,{0.0f,0.0f,false});
    assert(running_world.player_speed_mps()<sprint_speed);
    assert(!running_world.player_running());
    CityWorld jumping_world;
    jumping_world.update(1.0f/60.0f,{0.0f,-1.0f,true});
    assert(jumping_world.jump());
    assert(jumping_world.player_airborne());
    assert(!jumping_world.jump());
    for(int i=0;i<16;++i)jumping_world.update(1.0f/60.0f,{0.0f,-1.0f,true});
    assert(jumping_world.player_position().y>0.8f);
    assert(jumping_world.player_airborne());
    for(int i=0;i<60&&jumping_world.player_airborne();++i)
        jumping_world.update(1.0f/60.0f,{0.0f,0.0f,false});
    assert(!jumping_world.player_airborne());
    assert(std::abs(jumping_world.player_position().y)<1.0e-5f);
    assert(jumping_world.player_land_blend()>0.0f);
    assert(world.ambient_npc_count()==8);
    assert(world.streaming_stats().world_chunks_per_axis==96);
    assert(world.ambient_npc_curiosity(4)>world.ambient_npc_curiosity(3));
    assert(world.ambient_npc_sociability(5)>world.ambient_npc_sociability(6));
    assert(world.ambient_npc_patience(3)>world.ambient_npc_patience(2));
    assert(world.interior_count()>35);
    assert(world.has_player_home());
    assert(world.player_home().kind==InteriorKind::Home);
    assert(world.cinematic_active());
    CityWorld routine_world;
    routine_world.update(1.0f/60.0f,{0,0});
    assert(routine_world.ambient_npc_memory(1,NpcFocus::Work)>0U);
    assert(routine_world.ambient_npc_activity(0)==NpcActivity::Commuting);
    assert(routine_world.ambient_npc_activity(1)==NpcActivity::Working);
    assert(routine_world.ambient_npc_activity(2)==NpcActivity::Working);
    bool pedestrian_room_visit=false;
    bool npc_used_room_object=false;
    for(int i=0;i<5000;++i){
        routine_world.update(0.05f,{0,0});
        for(std::size_t npc=0;npc<routine_world.ambient_npc_count();++npc)
            npc_used_room_object=npc_used_room_object||
                routine_world.ambient_npc_object_use(npc)!=NpcObjectUse::None;
    }
    for(std::size_t npc=0;npc<routine_world.ambient_npc_count();++npc)
        pedestrian_room_visit=pedestrian_room_visit||
            routine_world.ambient_npc_building_visits(npc)>0;
    assert(pedestrian_room_visit&&npc_used_room_object);

    CityWorld interior_world;
    const BuildingInterior* nearest_room=nullptr;
    float nearest_room_distance=1.0e30f;
    for(const WorldChunk&chunk:interior_world.active_chunks())for(const BuildingInterior&room:chunk.interiors){
        const float dx=room.entrance.x-interior_world.player_position().x;
        const float dz=room.entrance.z-interior_world.player_position().z;
        const float distance=dx*dx+dz*dz;
        if(distance<nearest_room_distance){nearest_room_distance=distance;nearest_room=&room;}
    }
    assert(nearest_room!=nullptr);
    const Vec3 door=nearest_room->entrance;
    auto walk_to=[&](bool along_x,float destination){
        for(int step=0;step<6000;++step){
            const Vec3&position=interior_world.player_position();
            const float current=along_x?position.x:position.z;
            const float delta=destination-current;
            if(std::abs(delta)<0.45f)break;
            const float direction=delta>0.0f?1.0f:-1.0f;
            interior_world.update(1.0f/60.0f,along_x?InputState{direction,0.0f}:InputState{0.0f,direction});
        }
        for(int settle=0;settle<30;++settle)interior_world.update(1.0f/60.0f,{0,0});
    };
    walk_to(true,door.x);
    walk_to(false,door.z+3.0f);
    // A resident may greet Nico while he approaches; finish the existing exchange first.
    for(int settle=0;settle<700&&interior_world.dialogue_active();++settle)
        interior_world.update(1.0f/60.0f,{0,0});
    assert(interior_world.player_inside_interior());
    assert(!interior_world.player_intersects_building());
    assert(interior_world.interaction_prompt()==std::string("USAR MOBILIARIO"));
    assert(interior_world.interact());
    assert(interior_world.player_action_active());
    assert(interior_world.player_action()==PlayerAction::Working||
        interior_world.player_action()==PlayerAction::Shopping||
        interior_world.player_action()==PlayerAction::Resting||
        interior_world.player_action()==PlayerAction::Sleeping);
    CityWorld weather_world;
    const float starting_hour=weather_world.environment().time_of_day_hours;
    for(int i=0;i<8900;++i)weather_world.update(0.05f,{0,0});
    assert(weather_world.environment().time_of_day_hours>starting_hour+3.8f);
    assert(weather_world.environment().weather==WeatherKind::Rain);
    assert(weather_world.environment().rain_intensity>0.45f);
    assert(weather_world.environment().wetness>0.40f);
    assert(weather_world.environment().wind_speed_mps>3.0f);
    assert(weather_world.environment().humidity>0.65f);
    assert(weather_world.environment().visibility_m<1200.0f);
    assert(weather_world.ambient_npc_activity(1)==NpcActivity::Sheltering);
    assert(weather_world.ambient_npc_focus(1)==NpcFocus::Weather);
    assert(weather_world.ambient_npc_memory(1,NpcFocus::Weather)>0U);
    std::vector<Box> rainy_scene;
    weather_world.gather_dynamic_draw_boxes(rainy_scene);
    assert(rainy_scene.size()>=370);
    std::size_t shelter_umbrellas=0;
    for(const Box&part:rainy_scene)
        if(part.shape==GeometryShape::Ellipsoid&&
           std::abs(part.color.r-0.12f)<1.0e-5f&&
           std::abs(part.color.g-0.20f)<1.0e-5f&&
           std::abs(part.half_extent.x-0.72f)<1.0e-5f)++shelter_umbrellas;
    assert(shelter_umbrellas==3);
    CityWorld storm_world;
    for(int i=0;i<13320;++i)storm_world.update(0.05f,{0,0});
    assert(storm_world.environment().weather==WeatherKind::Storm);
    assert(storm_world.environment().lightning_flash>0.10f);
    CityWorld night_world;
    for(int i=0;i<38000;++i)night_world.update(0.05f,{0,0});
    assert(night_world.environment().time_of_day_hours<3.0f);
    assert(night_world.environment().daylight<0.10f);
    assert(std::string(night_world.weather_name()).size()>3);
    std::size_t benches=0;
    for(const WorldChunk&chunk:world.active_chunks())for(const Box&box:chunk.high_detail_boxes)
        if(std::abs(box.color.r-0.39f)<1.0e-5f&&std::abs(box.color.g-0.22f)<1.0e-5f&&
           std::abs(box.center.y-0.62f)<1.0e-5f)++benches;
    assert(benches==world.active_chunks().size());
    std::size_t street_bins=0;
    for(const WorldChunk&chunk:world.active_chunks())for(const Box&box:chunk.high_detail_boxes)
        if(box.shape==GeometryShape::Cylinder&&std::abs(box.center.y-0.52f)<1.0e-5f&&
           std::abs(box.color.r-0.20f)<1.0e-5f&&std::abs(box.color.g-0.24f)<1.0e-5f)
            ++street_bins;
    assert(street_bins==world.active_chunks().size());
    CityWorld ai_world;
    const Vec3 npc_start=ai_world.ambient_npc_position(0);
    for(int i=0;i<260;++i)ai_world.update(1.0f/60.0f,{0.27f,-0.96f});
    const Vec3 npc_after=ai_world.ambient_npc_position(0);
    assert(std::sqrt((npc_after.x-npc_start.x)*(npc_after.x-npc_start.x)+
        (npc_after.z-npc_start.z)*(npc_after.z-npc_start.z))>1.0f);
    assert(ai_world.ambient_npc_watching_player(0));
    assert(ai_world.ambient_npc_focus(0)==NpcFocus::Player);
    assert(ai_world.ambient_npc_player_affinity(0)>0.0f);
    assert(ai_world.ambient_npc_memory(0,NpcFocus::Player)>0U);
    CityWorld crowd_world;
    assert(crowd_world.ambient_npc_count()==8U);
    assert(crowd_world.crowd_pedestrian_count()==24U);
    const Vec3 crowd_start=crowd_world.crowd_pedestrian_position(0);
    for(int i=0;i<120;++i)crowd_world.update(1.0f/60.0f,{0,0});
    const Vec3 crowd_after=crowd_world.crowd_pedestrian_position(0);
    assert(std::sqrt((crowd_after.x-crowd_start.x)*(crowd_after.x-crowd_start.x)+
        (crowd_after.z-crowd_start.z)*(crowd_after.z-crowd_start.z))>0.5f);
    for(std::size_t i=0;i<crowd_world.crowd_pedestrian_count();++i){
        const Vec3&p=crowd_world.crowd_pedestrian_position(i);
        assert(std::isfinite(p.x)&&std::isfinite(p.z));
    }
    CityWorld traffic_world;
    assert(traffic_world.traffic_vehicle_count()==6);
    const Vec3 traffic_start=traffic_world.traffic_vehicle_position(0);
    for(int i=0;i<120;++i)traffic_world.update(1.0f/60.0f,{0,0});
    const Vec3 traffic_moved=traffic_world.traffic_vehicle_position(0);
    assert(traffic_moved.z>traffic_start.z+2.0f);
    bool traffic_yielded=false;
    for(int i=0;i<720&&!traffic_yielded;++i){
        traffic_world.update(1.0f/60.0f,{0,-1.0f});
        for(std::size_t car=0;car<traffic_world.traffic_vehicle_count();++car)
            traffic_yielded=traffic_yielded||traffic_world.traffic_vehicle_braking(car);
    }
    assert(traffic_yielded);

    // The mission car can be entered, driven with throttle/steering and exited.
    CityWorld driving_world;
    for(int step=0;step<1600;++step){
        const Vec3&position=driving_world.player_position();
        const float dx=96.0f-position.x,dz=-6.0f-position.z;
        const float distance=std::sqrt(dx*dx+dz*dz);
        if(distance<4.7f)break;
        driving_world.update(1.0f/60.0f,{dx/distance,dz/distance});
    }
    const Vec3 before_entry=driving_world.player_position();
    assert(std::sqrt((before_entry.x-96.0f)*(before_entry.x-96.0f)+
        (before_entry.z+6.0f)*(before_entry.z+6.0f))<5.0f);
    assert(driving_world.interaction_prompt()==std::string("SUBIR AL COCHE"));
    assert(driving_world.interact());
    assert(driving_world.player_in_vehicle());
    assert(driving_world.wanted_level()==0U);
    const Vec3 car_start=driving_world.player_position();
    for(int i=0;i<90;++i)driving_world.update(1.0f/60.0f,{0.0f,-1.0f});
    assert(driving_world.vehicle_speed_kph()>15.0f);
    assert(driving_world.player_position().x>car_start.x+1.0f);
    assert(driving_world.interaction_prompt()==std::string("SALIR DEL COCHE"));
    assert(driving_world.interact());
    assert(!driving_world.player_in_vehicle());

    // Catch a moving traffic car, steal it and trigger a basic patrol response.
    CityWorld theft_world;
    for(int step=0;step<1500;++step){
        const Vec3&position=theft_world.player_position();
        const Vec3&car=theft_world.traffic_vehicle_position(1);
        const float dx=car.x-position.x,dz=car.z-position.z;
        const float distance=std::sqrt(dx*dx+dz*dz);
        if(distance<5.0f)break;
        theft_world.update(1.0f/60.0f,{dx/distance,dz/distance});
    }
    const Vec3&theft_player=theft_world.player_position();
    const Vec3&theft_car=theft_world.traffic_vehicle_position(1);
    const float theft_dx=theft_car.x-theft_player.x,theft_dz=theft_car.z-theft_player.z;
    assert(theft_dx*theft_dx+theft_dz*theft_dz<5.6f*5.6f);
    assert(theft_world.interaction_prompt()==std::string("ROBAR COCHE"));
    assert(theft_world.interact());
    assert(theft_world.player_in_vehicle());
    assert(theft_world.player_vehicle_stolen());
    assert(theft_world.wanted_level()==1U);
    assert(!theft_world.traffic_vehicle_active(1));
    theft_world.update(1.0f/60.0f,{0.0f,0.0f});
    assert(theft_world.police_active());
    assert(theft_world.police_distance()>0.0f);

    // A melee hit is non-lethal, makes the nearby resident flee and raises wanted level.
    CityWorld combat_world;
    for(int step=0;step<1800;++step){
        const Vec3&player=combat_world.player_position();
        const Vec3&npc=combat_world.ambient_npc_position(0);
        const float dx=npc.x-player.x,dz=npc.z-player.z;
        const float distance=std::sqrt(dx*dx+dz*dz);
        if(distance<2.15f)break;
        combat_world.update(1.0f/60.0f,{dx/distance,dz/distance});
    }
    for(int settle=0;settle<600&&!combat_world.player_combat_ready();++settle)
        combat_world.update(1.0f/60.0f,{0,0});
    assert(combat_world.player_combat_ready());
    assert(combat_world.attack());
    assert(combat_world.combat_hit_count()==1U);
    assert(std::string(combat_world.combat_feedback())=="GOLPE CONECTADO");
    assert(combat_world.wanted_level()==1U);
    assert(combat_world.ambient_npc_panicking(0));
    const Vec3 panic_start=combat_world.ambient_npc_position(0);
    for(int i=0;i<120;++i)combat_world.update(1.0f/60.0f,{0,0});
    const Vec3 panic_after=combat_world.ambient_npc_position(0);
    assert(std::sqrt((panic_after.x-panic_start.x)*(panic_after.x-panic_start.x)+
        (panic_after.z-panic_start.z)*(panic_after.z-panic_start.z))>1.0f);
    bool police_arrested=false;
    for(int i=0;i<900&&!police_arrested;++i){
        combat_world.update(1.0f/60.0f,{0,0});
        police_arrested=combat_world.police_arrested_recently();
    }
    assert(police_arrested&&combat_world.wanted_level()==0U);
    assert(!combat_world.police_active());
    std::size_t roof_parapets=0;
    for(const WorldChunk&chunk:world.active_chunks())for(const Box&box:chunk.high_detail_boxes){
        if(std::abs(box.color.r-0.40f)<1.0e-5f&&std::abs(box.color.g-0.43f)<1.0e-5f&&
           std::abs(box.color.b-0.43f)<1.0e-5f)++roof_parapets;
    }
    assert(roof_parapets>0U&&roof_parapets<=world.building_count()*4U);
    std::size_t crosswalk_count=0;
    for(const WorldChunk&chunk:world.active_chunks()){
        for(const Box&box:chunk.high_detail_boxes){
            if(std::abs(box.color.r-0.88f)<1.0e-5f&&
               std::abs(box.color.g-0.90f)<1.0e-5f&&
               std::abs(box.color.b-0.88f)<1.0e-5f)++crosswalk_count;
        }
    }
    assert(crosswalk_count==world.active_chunks().size()*80U);
    for(const WorldChunk&chunk:world.active_chunks())
        for(const Box&box:chunk.high_detail_boxes)
            if(std::abs(box.color.r-0.88f)<1.0e-5f&&
               std::abs(box.color.g-0.90f)<1.0e-5f&&
               std::abs(box.color.b-0.88f)<1.0e-5f)
                assert(std::abs(box.center.y-0.062f)<1.0e-5f);
    std::size_t streetlamp_poles=0,window_panes=0;
    for(const WorldChunk&chunk:world.active_chunks()){
        for(const Box&box:chunk.high_detail_boxes){
            const bool lamp_pole=std::abs(box.center.y-2.05f)<1.0e-5f&&
                std::abs(box.half_extent.x-0.075f)<1.0e-5f&&
                std::abs(box.half_extent.z-0.075f)<1.0e-5f&&
                std::abs(box.color.r-0.26f)<1.0e-5f&&
                std::abs(box.color.g-0.28f)<1.0e-5f;
            if(!lamp_pole) {
                const bool cool_glass=std::abs(box.color.r-0.18f)<1.0e-5f&&
                    std::abs(box.color.g-0.34f)<1.0e-5f&&std::abs(box.color.b-0.43f)<1.0e-5f;
                const bool warm_glass=std::abs(box.color.r-0.52f)<1.0e-5f&&
                    std::abs(box.color.g-0.40f)<1.0e-5f&&std::abs(box.color.b-0.25f)<1.0e-5f;
                if(cool_glass||warm_glass)++window_panes;
                continue;
            }
            ++streetlamp_poles;
            const float road_x=std::round(box.center.x/32.0f)*32.0f;
            const float road_z=std::round(box.center.z/32.0f)*32.0f;
            assert(std::abs(box.center.x-road_x)>4.0f);
            assert(std::abs(box.center.z-road_z)>4.0f);
        }
    }
    assert(streetlamp_poles==world.active_chunks().size()*8U);
    assert(window_panes>0U);
    std::size_t tree_trunks=0,tree_crowns=0,tree_lobes=0;
    for(const WorldChunk&chunk:world.active_chunks()){
        for(const Box&box:chunk.high_detail_boxes){
            const bool tree_trunk=box.shape==GeometryShape::Cylinder&&
                std::abs(box.center.y-1.0f)<1.0e-5f&&
                std::abs(box.color.r-0.28f)<1.0e-5f&&
                std::abs(box.color.g-0.18f)<1.0e-5f;
            const bool leaf_a=box.shape==GeometryShape::Foliage&&
                std::abs(box.color.r-0.13f)<1.0e-5f&&
                std::abs(box.color.g-0.31f)<1.0e-5f;
            const bool leaf_b=box.shape==GeometryShape::Foliage&&
                std::abs(box.color.r-0.19f)<1.0e-5f&&
                std::abs(box.color.g-0.39f)<1.0e-5f;
            if(tree_trunk)++tree_trunks;
            if(leaf_a)++tree_crowns;
            if(leaf_b)++tree_lobes;
            if(!tree_trunk&&!leaf_a&&!leaf_b)continue;
            for(const Box&building:chunk.collision_boxes){
                const bool overlaps_x=std::abs(box.center.x-building.center.x)<
                    box.half_extent.x+building.half_extent.x;
                const bool overlaps_z=std::abs(box.center.z-building.center.z)<
                    box.half_extent.z+building.half_extent.z;
                const bool overlaps_y=box.center.y+box.half_extent.y>
                    building.center.y-building.half_extent.y;
                assert(!(overlaps_x&&overlaps_z&&overlaps_y));
            }
            const float road_x=std::round(box.center.x/32.0f)*32.0f;
            const float road_z=std::round(box.center.z/32.0f)*32.0f;
            const bool clear_vertical_road=std::abs(box.center.x-road_x)-box.half_extent.x>4.0f;
            const bool clear_horizontal_road=std::abs(box.center.z-road_z)-box.half_extent.z>4.0f;
            assert(clear_vertical_road&&clear_horizontal_road);
        }
    }
    assert(tree_trunks==world.active_chunks().size()*4U);
    assert(tree_crowns==world.active_chunks().size()*4U);
    assert(tree_lobes==world.active_chunks().size()*12U);
    assert(!world.player_intersects_building());
    assert(world.mission_state()==global_engine::MissionState::InProgress);
    assert(world.mission_stage()==global_engine::MissionStage::FindVehicle);
    assert(world.mission_distance()>96.0f&&world.mission_distance()<97.0f);
    const auto revision=world.static_geometry_revision();

    std::vector<global_engine::Box> dynamic;
    world.gather_dynamic_draw_boxes(dynamic);
    assert(dynamic.size()>400&&dynamic.size()<1400);
    std::size_t contact_shadows=0;
    for(const Box&part:dynamic){
        if(part.shape==GeometryShape::Ellipsoid&&part.center.y==0.045f&&
           part.half_extent.y==0.022f&&part.color.r<0.03f)++contact_shadows;
    }
    assert(contact_shadows>=14);
    std::size_t tapered_heads=0,tapered_torsos=0,tapered_limbs=0;
    float shortest_head=10.0f,tallest_head=0.0f;
    for(const Box&part:dynamic){
        if(part.shape==GeometryShape::TaperedHead){
            ++tapered_heads;
            shortest_head=std::min(shortest_head,part.half_extent.y);
            tallest_head=std::max(tallest_head,part.half_extent.y);
        }
        if(part.shape==GeometryShape::TaperedTorso)++tapered_torsos;
        if(part.shape==GeometryShape::TaperedLimb)++tapered_limbs;
    }
    assert(tallest_head-shortest_head>0.015f);
    assert(tapered_heads==9);
    assert(tapered_torsos==9);
    assert(tapered_limbs>=72&&tapered_limbs<=88);
    std::size_t smooth_character_parts=0;
    for(const Box&part:dynamic)
        if(part.shape==GeometryShape::Ellipsoid)++smooth_character_parts;
    assert(smooth_character_parts>=130);
    for(int i=0;i<120;++i)world.update(1.0f/60.0f,{1,0});
    assert(world.player_position().x>5.0f);
    assert(!world.player_intersects_building());
    assert(world.static_geometry_revision()==revision);

    for(int i=0;i<900;++i)world.update(1.0f/60.0f,{1,1});
    assert(world.streaming_stats().active_chunks<=25);
    assert(world.player_position().x<100.0f&&world.player_position().z<100.0f);

    // Reach the blue vehicle, collect the parcel, then follow the road to the delivery point.
    world.reset();
    for(int i=0;i<900&&world.mission_stage()==global_engine::MissionStage::FindVehicle;++i)
        world.update(1.0f/60.0f,{1.0f,-0.0625f,true});
    assert(world.mission_stage()==global_engine::MissionStage::DeliverPackage);
    assert(world.story_beat()==2);
    assert(!world.mission_completed());
    assert(world.mission_target().x==176.0f&&world.mission_target().z==-59.0f);
    std::vector<global_engine::Box> carrying;
    world.gather_dynamic_draw_boxes(carrying);
    // Distant pedestrians use compact meshes; the player and nearby actors remain.
    assert(carrying.size()>200&&carrying.size()<1400);
    for(int i=0;i<5000&&world.mission_stage()==global_engine::MissionStage::DeliverPackage;++i){
        const auto&p=world.player_position();
        if(p.z>-59.0f+1.0f)world.update(1.0f/60.0f,{0.0f,-1.0f});
        else world.update(1.0f/60.0f,{1.0f,0.0f});
    }
    assert(world.mission_stage()==global_engine::MissionStage::DeliveryAftermath);
    assert(!world.mission_completed());
    assert(world.story_beat()==5);
    assert(world.mission_target().x==176.0f&&world.mission_target().z==-59.0f);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==6);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==7);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==8);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==9);
    assert(world.mission_stage()==global_engine::MissionStage::MeetMara);
    assert(world.mission_target().x==-256.0f&&world.mission_target().z==-96.0f);
    std::vector<global_engine::Box> mara_scene;
    world.gather_dynamic_draw_boxes(mara_scene);
    bool mara_coat=false;
    for(const Box& part:mara_scene)
        mara_coat=mara_coat||(std::abs(part.color.r-0.30f)<1.0e-5f&&
            std::abs(part.color.g-0.075f)<1.0e-5f&&std::abs(part.color.b-0.105f)<1.0e-5f);
    assert(mara_coat&&mara_scene.size()<640);
    auto walk_axis=[&](bool along_x,float destination){
        for(int step=0;step<20000;++step){
            const Vec3& p=world.player_position();
            const float value=along_x?p.x:p.z;
            const float delta=destination-value;
            if(std::abs(delta)<=1.35f)break;
            const float direction=delta>0.0f?1.0f:-1.0f;
            world.update(1.0f/60.0f,along_x?InputState{direction,0.0f,true}:InputState{0.0f,direction,true});
        }
        // Let velocity settle before turning at an intersection.
        for(int step=0;step<30;++step)world.update(1.0f/60.0f,{0,0});
    };
    // Follow the road grid: west to the old quarter, then east into the warehouse district.
    walk_axis(false,-64.0f);
    walk_axis(true,-256.0f);
    walk_axis(false,-96.0f);
    bool found_old_quarter=false;
    for(const WorldChunk& chunk:world.active_chunks())
        found_old_quarter=found_old_quarter||(chunk.x==-4&&chunk.z==-2&&chunk.district_style==2);
    assert(found_old_quarter);
    bool old_clock_tower=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==-5&&chunk.z==-2)
        for(const Box& box:chunk.high_detail_boxes)
            old_clock_tower=old_clock_tower||(box.shape==GeometryShape::Ellipsoid&&
                std::abs(box.color.r-0.88f)<1.0e-5f&&std::abs(box.color.g-0.82f)<1.0e-5f);
    assert(old_clock_tower);
    assert(world.mission_stage()==global_engine::MissionStage::RecoverEvidence);
    assert(world.story_beat()==10);
    assert(world.mission_target().x==288.0f&&world.mission_target().z==-192.0f);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==10);
    walk_axis(true,288.0f);
    walk_axis(false,-174.0f);
    assert(world.story_beat()==11);
    std::vector<global_engine::Box> guard_scene;
    world.gather_dynamic_draw_boxes(guard_scene);
    bool guard_visible=false;
    for(const Box& part:guard_scene)
        guard_visible=guard_visible||(std::abs(part.color.r-0.10f)<1.0e-5f&&
            std::abs(part.color.g-0.29f)<1.0e-5f&&std::abs(part.color.b-0.34f)<1.0e-5f);
    assert(guard_visible&&guard_scene.size()<720);
    walk_axis(false,-192.0f);
    bool found_industrial=false;
    for(const WorldChunk& chunk:world.active_chunks())
        found_industrial=found_industrial||(chunk.x==4&&chunk.z==-3&&chunk.district_style==1);
    assert(found_industrial);
    bool factory_stacks=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==5&&chunk.z==-3)
        for(const Box& box:chunk.high_detail_boxes)
            factory_stacks=factory_stacks||(box.shape==GeometryShape::Cylinder&&
                std::abs(box.color.r-0.27f)<1.0e-5f&&std::abs(box.color.g-0.31f)<1.0e-5f);
    assert(factory_stacks);
    bool loading_yard=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==6&&chunk.z==-3)
        for(const Box& box:chunk.high_detail_boxes)
            loading_yard=loading_yard||(box.shape==GeometryShape::SoftBox&&
                std::abs(box.center.y-1.45f)<1.0e-5f&&
                std::abs(box.color.r-0.20f)<1.0e-5f&&std::abs(box.color.g-0.34f)<1.0e-5f);
    assert(loading_yard);
    assert(world.mission_stage()==global_engine::MissionStage::ReachSafehouse);
    assert(world.story_beat()==12);
    std::vector<global_engine::Box> evidence_scene;
    world.gather_dynamic_draw_boxes(evidence_scene);
    bool carried_evidence=false;
    for(const Box& part:evidence_scene)
        carried_evidence=carried_evidence||(part.shape==GeometryShape::SoftBox&&
            std::abs(part.color.r-0.055f)<1.0e-5f&&std::abs(part.half_extent.x-0.20f)<1.0e-5f);
    assert(carried_evidence&&evidence_scene.size()<640);
    assert(world.mission_target().x==128.0f&&world.mission_target().z==256.0f);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==13);
    walk_axis(false,256.0f);
    walk_axis(true,128.0f);
    assert(!world.mission_completed());
    assert(world.mission_stage()==global_engine::MissionStage::ReachMarket);
    assert(world.story_beat()==14);
    assert(world.mission_target().x==32.0f&&world.mission_target().z==-320.0f);
    bool found_residential=false;
    for(const WorldChunk& chunk:world.active_chunks())
        found_residential=found_residential||(chunk.x==2&&chunk.z==4&&chunk.district_style==3);
    assert(found_residential);
    bool rooftop_garden=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==2&&chunk.z==4)
        for(const Box& box:chunk.high_detail_boxes)
            rooftop_garden=rooftop_garden||(box.shape==GeometryShape::Foliage&&
                std::abs(box.color.r-0.18f)<1.0e-5f&&std::abs(box.color.g-0.40f)<1.0e-5f);
    assert(rooftop_garden);
    bool residential_courtyard=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==1&&chunk.z==5)
        for(const Box& box:chunk.high_detail_boxes)
            residential_courtyard=residential_courtyard||(box.shape==GeometryShape::Cylinder&&
                std::abs(box.color.r-0.13f)<1.0e-5f&&std::abs(box.color.g-0.39f)<1.0e-5f);
    assert(residential_courtyard);
    std::vector<global_engine::Box> radio_scene;
    world.gather_dynamic_draw_boxes(radio_scene);
    bool market_radio=false;
    for(const Box& part:radio_scene)
        market_radio=market_radio||(part.shape==GeometryShape::SoftBox&&
            std::abs(part.color.r-0.055f)<1.0e-5f&&std::abs(part.half_extent.x-0.34f)<1.0e-5f);
    assert(market_radio&&radio_scene.size()<640);
    for(int i=0;i<230;++i)world.update(1.0f/60.0f,{0,0});
    assert(world.story_beat()==15);
    walk_axis(false,-320.0f);
    walk_axis(true,32.0f);
    assert(world.mission_completed());
    assert(world.mission_stage()==global_engine::MissionStage::Completed);
    assert(world.story_beat()==16);
    bool found_market=false,market_canopy=false;
    for(const WorldChunk& chunk:world.active_chunks()){
        if(chunk.x==0&&chunk.z==-5){
            found_market=chunk.district_style==4;
            for(const Box& box:chunk.high_detail_boxes)
                market_canopy=market_canopy||(std::abs(box.color.r-0.69f)<1.0e-5f&&
                    std::abs(box.color.g-0.31f)<1.0e-5f&&std::abs(box.color.b-0.18f)<1.0e-5f);
        }
    }
    assert(found_market&&market_canopy);
    bool market_stall=false;
    for(const WorldChunk& chunk:world.active_chunks())if(chunk.x==0&&chunk.z==-5)
        for(const Box& box:chunk.high_detail_boxes)
            market_stall=market_stall||(std::abs(box.center.y-1.04f)<1.0e-5f&&
                std::abs(box.color.r-0.34f)<1.0e-5f&&std::abs(box.color.g-0.22f)<1.0e-5f);
    assert(market_stall);
    assert(world.mission_distance()<=4.25f);
    assert(!world.player_intersects_building());

    std::vector<global_engine::Box> all;
    world.gather_draw_boxes(all);
    std::vector<global_engine::Box> final_dynamic;
    world.gather_dynamic_draw_boxes(final_dynamic);
    assert(all.size()==world.static_box_count()+final_dynamic.size());
    CityWorld dialogue_world;
    for(int step=0;step<900&&dialogue_world.voice_event_id()==0U;++step){
        const Vec3&player=dialogue_world.player_position();
        const Vec3&npc=dialogue_world.ambient_npc_position(0);
        const float dx=npc.x-player.x,dz=npc.z-player.z;
        const float length=std::sqrt(dx*dx+dz*dz);
        const InputState toward_npc=length>0.1f?InputState{dx/length,dz/length}:InputState{};
        dialogue_world.update(0.05f,toward_npc);
    }
    assert(dialogue_world.voice_event_id()>0U&&dialogue_world.dialogue_active());
    assert(dialogue_world.voice_speaker_id()>=0&&dialogue_world.voice_speaker_id()<8);
    assert(std::string(dialogue_world.dialogue_caption()).size()>10U);
    assert(std::string(dialogue_world.dialogue_caption())=="EL AUTO AZUL SIGUE JUNTO AL TALLER.");
    const std::uint32_t greeting_event=dialogue_world.voice_event_id();
    for(int i=0;i<85;++i)dialogue_world.update(0.05f,{0,0});
    assert(dialogue_world.voice_event_id()>greeting_event);
    assert(dialogue_world.voice_speaker_id()==8&&dialogue_world.player_talking());
    for(int i=0;i<75;++i)dialogue_world.update(0.05f,{0,0});
    assert(!dialogue_world.dialogue_active());
    assert(dialogue_world.voice_event_id()>greeting_event+1U);

    std::cout<<"GLOBAL ENGINE CORE: PASS chunks="<<world.streaming_stats().active_chunks
        <<" buildings="<<world.building_count()<<" resident_boxes="<<world.static_box_count()
        <<" chapter=complete dynamic_boxes="<<dynamic.size()<<'\n';
    return 0;
}
