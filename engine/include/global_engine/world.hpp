#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace global_engine {
struct Vec3 {
    float x{0.0f}, y{0.0f}, z{0.0f};
    Vec3 operator+(const Vec3& rhs) const noexcept;
    Vec3 operator-(const Vec3& rhs) const noexcept;
    Vec3 operator*(float scalar) const noexcept;
};
struct Color { float r{1.0f}, g{1.0f}, b{1.0f}, a{1.0f}; };
enum class GeometryShape : std::uint8_t { Box, SoftBox, Ellipsoid, Cylinder, Foliage, TaperedHead, TaperedTorso, TaperedLimb };
struct Box {
    Vec3 center;
    Vec3 half_extent;
    Color color;
    bool solid{false};
    GeometryShape shape{GeometryShape::Box};
    float yaw{0.0f};
    float pitch{0.0f};
};
struct InputState { float move_x{0.0f}, move_z{0.0f}; bool sprint{false}; };

enum class MissionState : std::uint8_t { InProgress, Completed };
enum class WeatherKind : std::uint8_t { Clear, Cloudy, Rain, Storm, Fog };
enum class NpcActivity : std::uint8_t { Commuting, Working, Resting, Socializing, Sheltering, Shopping };
enum class InteriorKind : std::uint8_t { Home, Shop, Workplace };
enum class NpcFocus : std::uint8_t { None, Player, Home, Work, Shop, Weather, Traffic, Vehicle, MissionObject, Peer, Count };
enum class NpcObjectUse : std::uint8_t { None, Desk, Counter, Bed, Phone };
enum class PlayerAction : std::uint8_t { None, Sitting, Working, Shopping, Resting, Sleeping };

struct BuildingInterior {
    Vec3 center{};
    Vec3 entrance{};
    Vec3 inside{};
    float half_width{0.0f};
    float half_depth{0.0f};
    InteriorKind kind{InteriorKind::Shop};
};

struct EnvironmentState {
    float time_of_day_hours{8.0f};
    float daylight{0.866f};
    float cloud_cover{0.0f};
    float rain_intensity{0.0f};
    float fog_density{0.0045f};
    float wetness{0.0f};
    float lightning_flash{0.0f};
    float thunder_intensity{0.0f};
    float wind_direction_x{0.0f}, wind_direction_z{1.0f};
    float wind_speed_mps{1.8f};
    float rain_gust{0.0f};
    float humidity{0.42f};
    float temperature_c{24.0f};
    float visibility_m{1200.0f};
    float sun_azimuth_radians{0.0f};
    float cloud_drift{0.0f};
    WeatherKind weather{WeatherKind::Clear};
};
enum class MissionStage : std::uint8_t { FindVehicle, DeliverPackage, DeliveryAftermath, MeetMara, RecoverEvidence, ReachSafehouse, ReachMarket, Completed };

struct WorldChunk {
    int x{0}, z{0};
    std::uint8_t district_style{0};
    float center_x{0.0f}, center_z{0.0f}, bounds_radius{48.0f};
    std::vector<Box> high_detail_boxes;
    std::vector<Box> low_detail_boxes;
    std::vector<Box> collision_boxes;
    std::vector<BuildingInterior> interiors;
    std::size_t building_count{0};
};
struct StreamingStats {
    std::size_t active_chunks{0};
    std::size_t resident_boxes{0};
    std::uint64_t generated_chunks{0};
    std::uint64_t evicted_chunks{0};
    int world_chunks_per_axis{96};
    int active_radius{2};
};

class CityWorld {
public:
    CityWorld();
    void reset();
    void update(float delta_seconds, const InputState& input);
    const std::vector<WorldChunk>& active_chunks() const noexcept { return active_chunks_; }
    const StreamingStats& streaming_stats() const noexcept { return streaming_stats_; }
    std::uint64_t static_geometry_revision() const noexcept { return static_geometry_revision_; }
    void gather_dynamic_draw_boxes(std::vector<Box>& output) const;
    void gather_draw_boxes(std::vector<Box>& output) const;
    const Vec3& player_position() const noexcept { return player_position_; }
    Vec3 render_player_position() const noexcept;
    void set_render_interpolation(float alpha) noexcept;
    float player_speed_mps() const noexcept;
    float player_longitudinal_acceleration_mps2() const noexcept { return player_longitudinal_acceleration_; }
    bool player_running() const noexcept { return player_running_; }
    bool player_airborne() const noexcept { return !player_on_ground_; }
    float player_land_blend() const noexcept { return player_land_timer_/0.24f; }
    bool jump() noexcept;
    std::size_t static_box_count() const noexcept { return streaming_stats_.resident_boxes; }
    std::size_t building_count() const noexcept { return active_building_count_; }
    bool player_intersects_building() const noexcept;
    bool player_inside_interior() const noexcept;
    std::size_t interior_count() const noexcept;
    bool has_player_home() const noexcept { return has_player_home_; }
    const BuildingInterior& player_home() const noexcept { return player_home_; }
    bool cinematic_active() const noexcept { return intro_elapsed_ < 9.0f; }
    float cinematic_time() const noexcept { return intro_elapsed_; }
    MissionState mission_state() const noexcept { return mission_state_; }
    MissionStage mission_stage() const noexcept { return mission_stage_; }
    bool mission_completed() const noexcept { return mission_state_ == MissionState::Completed; }
    const Vec3& mission_target() const noexcept { return mission_target_; }
    float mission_distance() const noexcept { return mission_distance_; }
    std::uint8_t story_beat() const noexcept { return story_beat_; }
    const char* story_caption() const noexcept;
    const char* mission_instruction() const noexcept;
    const EnvironmentState& environment() const noexcept { return environment_; }
    const char* weather_name() const noexcept;
    std::size_t ambient_npc_count() const noexcept { return ambient_npcs_.size(); }
    std::size_t crowd_pedestrian_count() const noexcept { return crowd_pedestrians_.size(); }
    const Vec3& crowd_pedestrian_position(std::size_t index) const noexcept {
        return crowd_pedestrians_[index % crowd_pedestrians_.size()].position;
    }
    bool ambient_npc_inside_building(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].inside_building;
    }
    std::size_t ambient_npc_building_visits(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].building_visits;
    }
    NpcActivity ambient_npc_activity(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].activity;
    }
    const Vec3& ambient_npc_position(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].position;
    }
    bool ambient_npc_watching_player(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].watching;
    }
    bool ambient_npc_talking(std::size_t index) const noexcept {
        return dialogue_phase_==1U && dialogue_npc_index_==index%ambient_npcs_.size();
    }
    float ambient_npc_curiosity(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].curiosity;
    }
    float ambient_npc_sociability(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].sociability;
    }
    float ambient_npc_patience(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].patience;
    }
    bool ambient_npc_panicking(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].panic_timer > 0.0f;
    }
    bool dialogue_active() const noexcept { return dialogue_phase_!=0U; }
    bool player_talking() const noexcept { return dialogue_phase_==2U; }
    std::uint32_t voice_event_id() const noexcept { return voice_event_id_; }
    int voice_speaker_id() const noexcept { return voice_speaker_id_; }
    const char* dialogue_caption() const noexcept;
    NpcFocus ambient_npc_focus(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].focus;
    }
    std::uint16_t ambient_npc_memory(std::size_t index,NpcFocus focus) const noexcept {
        const std::size_t slot=static_cast<std::size_t>(focus);
        return slot<static_cast<std::size_t>(NpcFocus::Count)?
            ambient_npcs_[index % ambient_npcs_.size()].memory_observations[slot]:0U;
    }
    float ambient_npc_player_affinity(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].player_affinity;
    }
    NpcObjectUse ambient_npc_object_use(std::size_t index) const noexcept {
        return ambient_npcs_[index % ambient_npcs_.size()].object_use;
    }
    bool player_action_active() const noexcept { return player_action_timer_ > 0.0f; }
    PlayerAction player_action() const noexcept { return player_action_; }
    bool interact() noexcept;
    bool attack() noexcept;
    bool player_combat_ready() const noexcept {
        return !cinematic_active() && dialogue_phase_==0U && player_action_timer_<=0.0f &&
            !player_vehicle_occupied_ && combat_cooldown_<=0.0f;
    }
    std::uint8_t combat_hit_count() const noexcept { return combat_hit_count_; }
    const char* combat_feedback() const noexcept;
    bool police_arrested_recently() const noexcept { return police_arrest_feedback_timer_>0.0f; }
    const char* interaction_prompt() const noexcept;
    float ambient_npc_relationship(std::size_t first,std::size_t second) const noexcept {
        const std::size_t a=first%ambient_npcs_.size(),b=second%ambient_npcs_.size();
        return ambient_npcs_[a].relationships[b];
    }
    bool player_in_vehicle() const noexcept { return player_vehicle_occupied_; }
    float vehicle_speed_kph() const noexcept { return (player_vehicle_speed_<0.0f?-player_vehicle_speed_:player_vehicle_speed_)*3.6f; }
    std::uint8_t wanted_level() const noexcept { return wanted_level_; }
    bool police_active() const noexcept { return police_active_; }
    float police_distance() const noexcept { return police_distance_; }
    const Vec3& police_position() const noexcept { return police_position_; }
    bool player_vehicle_stolen() const noexcept { return player_vehicle_stolen_; }
    std::size_t traffic_vehicle_count() const noexcept { return traffic_vehicles_.size(); }
    const Vec3& traffic_vehicle_position(std::size_t index) const noexcept {
        return traffic_vehicles_[index % traffic_vehicles_.size()].position;
    }
    float traffic_vehicle_speed(std::size_t index) const noexcept {
        return traffic_vehicles_[index % traffic_vehicles_.size()].current_speed;
    }
    bool traffic_vehicle_braking(std::size_t index) const noexcept {
        return traffic_vehicles_[index % traffic_vehicles_.size()].braking;
    }
    bool traffic_vehicle_active(std::size_t index) const noexcept {
        return traffic_vehicles_[index % traffic_vehicles_.size()].active;
    }
private:
    struct AmbientNpc {
        Vec3 position{}, route_start{}, route_end{}, facing{0.0f,0.0f,1.0f};
        float speed{1.15f}, animation_phase{0.0f}, pause_timer{0.0f};
        float routine_offset_hours{0.0f}, speed_variation{1.0f};
        int direction{1};
        NpcActivity activity{NpcActivity::Commuting};
        float routine_pause{0.0f};
        BuildingInterior home{},workplace{},shop{},current_interior{},destination_interior{};
        std::vector<Vec3> nav_points;
        std::size_t nav_count{0},nav_index{0},building_visits{0};
        bool has_home{false},has_workplace{false},has_shop{false};
        NpcFocus focus{NpcFocus::None};
        NpcObjectUse object_use{NpcObjectUse::None};
        std::array<std::uint16_t,static_cast<std::size_t>(NpcFocus::Count)> memory_observations{};
        std::array<float,8> relationships{};
        float player_affinity{0.0f},memory_cooldown{0.0f};
        float curiosity{0.5f},sociability{0.5f},patience{0.5f},caution{0.5f};
        float panic_timer{0.0f};
        Vec3 panic_direction{0.0f,0.0f,1.0f};
        bool greeted_player{false};
        bool inside_building{false},exiting_building{false},routine_initialized{false};
        bool walking{true}, watching{false}, sheltering{false};
    };
    void initialize_ambient_npcs() noexcept;
    void initialize_crowd_pedestrians() noexcept;
    void capture_render_previous_state() noexcept;
    Vec3 interpolate_render_position(const Vec3& previous,const Vec3& current,
                                     float max_distance_squared) const noexcept;
    Vec3 interpolate_render_direction(const Vec3& previous,const Vec3& current) const noexcept;
    void update_crowd_pedestrians(float delta_seconds) noexcept;
    void assign_player_home() noexcept;
    void update_environment(float delta_seconds) noexcept;
    void update_ambient_npcs(float delta_seconds) noexcept;
    struct CrowdPedestrian {
        Vec3 position{}, route_start{}, route_end{}, facing{0.0f,0.0f,1.0f};
        Color shirt{0.18f,0.32f,0.42f,1},pants{0.16f,0.18f,0.20f,1};
        Color skin{0.72f,0.52f,0.39f,1},hair{0.055f,0.045f,0.040f,1};
        float speed{1.1f},animation_phase{0.0f},pause_timer{0.0f};
        float body_height{1.0f},body_width{1.0f};
        int direction{1};
        std::uint8_t outfit_style{0};
        bool active{false};
    };
    struct TrafficVehicle {
        Vec3 position{}, route_start{}, route_end{}, forward{0.0f,0.0f,1.0f};
        Color color{0.70f,0.18f,0.12f,1.0f};
        float cruise_speed{4.0f}, current_speed{0.0f}, pause_timer{0.0f};
        int direction{1};
        bool along_z{true}, braking{false}, utility_van{false},active{true};
    };
    void initialize_traffic_vehicles() noexcept;
    void update_traffic_vehicles(float delta_seconds) noexcept;
    void update_player_vehicle(float delta_seconds,const InputState& input) noexcept;
    void update_police(float delta_seconds) noexcept;
    WorldChunk generate_chunk(int chunk_x, int chunk_z) const;
    void sync_chunks();
    bool collides_with_building(const Vec3& candidate) const noexcept;
    void append_dynamic_draw_boxes(std::vector<Box>& output) const;
    std::vector<WorldChunk> active_chunks_;
    int stream_center_x_{0},stream_center_z_{0};
    bool stream_center_initialized_{false};
    Vec3 player_position_{};
    Vec3 player_velocity_{};
    Vec3 player_facing_{0.0f,0.0f,-1.0f};
    Vec3 previous_player_position_{};
    Vec3 previous_player_facing_{0.0f,0.0f,-1.0f};
    float player_animation_phase_{0.0f};
    float player_longitudinal_acceleration_{0.0f};
    float previous_player_animation_phase_{0.0f};
    float render_interpolation_{1.0f};
    Vec3 previous_player_vehicle_position_{},previous_police_position_{};
    float previous_player_vehicle_heading_{0.0f},previous_police_heading_{0.0f};
    std::array<Vec3,8> previous_ambient_positions_{},previous_ambient_facings_{};
    std::array<float,8> previous_ambient_animation_phases_{};
    std::array<Vec3,24> previous_crowd_positions_{},previous_crowd_facings_{};
    std::array<float,24> previous_crowd_animation_phases_{};
    std::array<Vec3,6> previous_traffic_positions_{},previous_traffic_forwards_{};
    float player_turn_amount_{0.0f};
    float player_vertical_velocity_{0.0f};
    float player_air_time_{0.0f};
    float player_land_timer_{0.0f};
    bool player_on_ground_{true};
    bool player_running_{false};
    Vec3 vehicle_position_{96.0f, 0.0f, -6.0f};
    Vec3 mission_target_{96.0f, 0.0f, -6.0f};
    Vec3 player_vehicle_position_{96.0f,0.0f,-6.0f};
    Color player_vehicle_color_{0.06f,0.25f,0.54f,1.0f};
    float player_vehicle_heading_{0.0f},player_vehicle_speed_{0.0f},player_vehicle_health_{1.0f};
    bool player_vehicle_exists_{false},player_vehicle_occupied_{false};
    bool player_vehicle_stolen_{false},parked_mission_car_available_{true};
    std::uint8_t wanted_level_{0};
    float police_escape_timer_{0.0f},police_siren_phase_{0.0f},police_distance_{0.0f};
    Vec3 police_position_{},police_forward_{1.0f,0.0f,0.0f};
    float police_heading_{0.0f},police_speed_{0.0f};
    float police_contact_timer_{0.0f},police_arrest_feedback_timer_{0.0f};
    bool police_active_{false};
    float combat_cooldown_{0.0f},combat_feedback_timer_{0.0f},combat_hit_flash_timer_{0.0f};
    float combat_swing_timer_{0.0f},combat_swing_phase_{0.0f};
    std::uint8_t combat_hit_count_{0};
    bool combat_last_attack_hit_{false};
    Vec3 combat_effect_position_{};
    float mission_distance_{96.0f};
    MissionState mission_state_{MissionState::InProgress};
    MissionStage mission_stage_{MissionStage::FindVehicle};
    bool package_delivered_{false};
    float npc_elapsed_{0.0f};
    float intro_elapsed_{0.0f};
    float player_action_timer_{0.0f};
    PlayerAction player_action_{PlayerAction::None};
    BuildingInterior player_home_{};
    bool has_player_home_{false};
    EnvironmentState environment_{};
    float weather_timer_{0.0f};
    std::size_t weather_sequence_{0};
    std::array<AmbientNpc,8> ambient_npcs_{};
    std::array<CrowdPedestrian,24> crowd_pedestrians_{};
    std::array<TrafficVehicle,6> traffic_vehicles_{};
    Vec3 traffic_anchor_position_{};
    Vec3 npc_anchor_position_{};
    std::uint8_t story_beat_{0};
    float story_line_timer_{0.0f};
    std::uint32_t voice_event_id_{0};
    std::uint8_t dialogue_line_id_{0},dialogue_phase_{0};
    std::size_t dialogue_npc_index_{0};
    int voice_speaker_id_{0};
    float dialogue_timer_{0.0f},dialogue_cooldown_{0.0f};
    std::size_t active_building_count_{0};
    std::uint64_t static_geometry_revision_{0};
    StreamingStats streaming_stats_{};
};
} // namespace global_engine
