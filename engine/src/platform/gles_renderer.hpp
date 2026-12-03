#pragma once
#include "global_engine/world.hpp"
#include "global_engine/adaptive_quality.hpp"
#include <GLES3/gl3.h>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace global_engine::platform {
struct CameraState {
    float yaw{-1.45f}; float pitch{0.46f}; float distance{14.0f};
    float target_yaw{-1.45f}; float target_pitch{0.46f};
    bool first_person{false};
    bool settings_open{false};
    float joystick_x{0.0f},joystick_y{0.0f},move_x{0.0f},move_y{0.0f};
    float stick_knob_x{0.0f},stick_knob_y{0.0f},stick_magnitude{0.0f};
    bool joystick_active{false};
};
class GlesRenderer {
public:
    bool initialize();
    void resize(int width,int height);
    void render(const CityWorld&world,const CameraState&camera);
    void record_frame_time(float frame_ms) noexcept;
    void shutdown();
private:
    struct GpuChunk {
        int x{0},z{0}; GLuint high_buffer{0},low_buffer{0};
        GLsizei high_count{0},low_count{0};
    };
    void upload_chunk(const WorldChunk&source,GpuChunk&target,bool high_detail);
    void draw_hud(const CityWorld&world,const CameraState&camera);
    void apply_adaptive_quality() noexcept;
    bool ensure_scene_target(int width,int height);
    void destroy_scene_target() noexcept;
    GLuint program_{0},shadow_program_{0},upscale_program_{0};
    GLuint dynamic_vertex_buffer_{0},hud_vertex_buffer_{0},control_vertex_buffer_{0};
    GLint upscale_scene_location_{-1},upscale_texel_size_location_{-1},upscale_sharpness_location_{-1};
    GLuint shadow_framebuffer_{0},shadow_depth_texture_{0};
    GLuint scene_framebuffer_{0},scene_color_texture_{0},scene_depth_buffer_{0};
    GLint mvp_location_{-1},view_location_{-1},light_mvp_location_{-1};
    GLint lighting_location_{-1},camera_position_location_{-1};
    GLint sun_direction_location_{-1},sun_color_location_{-1},ambient_color_location_{-1};
    GLint fog_color_location_{-1},sky_zenith_location_{-1},sky_horizon_location_{-1};
    GLint environment_location_{-1},atmosphere_location_{-1},fog_density_location_{-1},local_lights_location_{-1};
    GLint shadow_mvp_location_{-1},shadow_atmosphere_location_{-1},shadow_map_location_{-1},shadows_enabled_location_{-1};
    int width_{1},height_{1};
    int hud_cached_width_{0},hud_cached_height_{0},hud_cached_distance_{-1},hud_cached_stage_{-1};
    int hud_cached_camera_mode_{-1};
    int hud_cached_story_beat_{-1},hud_cached_minute_{-1},hud_cached_weather_{-1},hud_cached_cinematic_phase_{-1};
    int hud_cached_dialogue_event_{-1};
    int hud_cached_vehicle_speed_{-1},hud_cached_wanted_{-1},hud_cached_police_distance_{-1};
    int hud_cached_fps_{-1},hud_cached_quality_level_{-1},hud_cached_resolution_percent_{-1};
    bool hud_cached_in_vehicle_{false},hud_cached_police_{false};
    int hud_cached_combat_hits_{-1};
    bool hud_cached_arrest_{false};
    std::uint32_t hud_cached_prompt_hash_{0};
    GLsizei shadow_map_size_{1536};
    float render_distance_{205.0f},shadow_distance_{145.0f},high_detail_distance_{105.0f};
    float base_render_distance_{205.0f},base_shadow_distance_{145.0f},base_high_detail_distance_{105.0f};
    std::size_t local_light_limit_{8U},base_local_light_limit_{8U};
    bool adaptive_shadows_enabled_{true},scene_scaling_supported_{true};
    int scene_target_width_{0},scene_target_height_{0};
    float current_render_scale_{1.0f};
    AdaptiveQualityController adaptive_quality_{};
    bool hud_cached_complete_{false};
    GLsizei hud_vertex_count_{0};
    std::vector<GpuChunk> gpu_chunks_;
    std::vector<Box> dynamic_boxes_;
    std::vector<float> dynamic_vertices_;
    std::size_t dynamic_buffer_capacity_bytes_{0};
    std::vector<float> hud_vertices_;
    std::vector<float> control_vertices_;
};
} // namespace global_engine::platform
