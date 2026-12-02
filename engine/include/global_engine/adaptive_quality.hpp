#pragma once
#include <algorithm>
#include <cmath>

namespace global_engine {

// Hysteretic frame-pacing controller. It ignores startup frames and isolated
// spikes, then changes one quality tier at a time after sustained pressure.
class AdaptiveQualityController {
public:
    bool record_frame_time(float frame_ms) noexcept {
        if(!std::isfinite(frame_ms)||frame_ms<=0.0f)return false;
        const float sample=std::max(1.0f,std::min(frame_ms,100.0f));
        const float smoothing=1.0f-std::exp(-sample/kSmoothingTimeMs);
        average_frame_ms_=sample_count_==0U?sample:
            average_frame_ms_+(sample-average_frame_ms_)*smoothing;
        ++sample_count_;
        if(sample_count_<=60U)return false;

        const float elapsed=sample/1000.0f;
        cooldown_seconds_=std::max(0.0f,cooldown_seconds_-elapsed);
        if(average_frame_ms_>kDownshiftThresholdMs){
            over_budget_seconds_+=elapsed;
            under_budget_seconds_=0.0f;
        }else if(average_frame_ms_<kRecoveryThresholdMs){
            under_budget_seconds_+=elapsed;
            over_budget_seconds_=0.0f;
        }else{
            over_budget_seconds_=std::max(0.0f,over_budget_seconds_-elapsed*0.5f);
            under_budget_seconds_=std::max(0.0f,under_budget_seconds_-elapsed*0.5f);
        }

        const int previous=level_;
        if(cooldown_seconds_<=0.0f&&over_budget_seconds_>=kDownshiftHoldSeconds){
            if(level_<kMaximumLevel){
                ++level_;
                cooldown_seconds_=kDownshiftCooldownSeconds;
            }
            over_budget_seconds_=0.0f;
            under_budget_seconds_=0.0f;
        }else if(cooldown_seconds_<=0.0f&&under_budget_seconds_>=kRecoveryHoldSeconds){
            if(level_>0){
                --level_;
                cooldown_seconds_=kRecoveryCooldownSeconds;
            }
            under_budget_seconds_=0.0f;
            over_budget_seconds_=0.0f;
        }
        return level_!=previous;
    }

    int level() const noexcept { return level_; }
    float average_frame_ms() const noexcept { return average_frame_ms_; }
    float frames_per_second() const noexcept {
        return average_frame_ms_>0.0f?1000.0f/average_frame_ms_:0.0f;
    }

    static constexpr int kMaximumLevel=6;
    static float resolution_scale(int level) noexcept {
        constexpr float scales[kMaximumLevel+1]={1.0f,0.96f,0.92f,0.88f,0.84f,0.80f,0.76f};
        const int index=std::max(0,std::min(kMaximumLevel,level));
        return scales[index];
    }

private:
    // Hold a small hysteresis band around 60 Hz: a stable 60 Hz display can
    // recover to native resolution instead of being trapped below the target.
    static constexpr float kDownshiftThresholdMs=19.2f;
    static constexpr float kRecoveryThresholdMs=16.9f;
    static constexpr float kSmoothingTimeMs=120.0f;
    static constexpr float kDownshiftHoldSeconds=1.25f;
    static constexpr float kRecoveryHoldSeconds=9.0f;
    static constexpr float kDownshiftCooldownSeconds=2.0f;
    static constexpr float kRecoveryCooldownSeconds=4.0f;
    float average_frame_ms_{16.67f};
    float over_budget_seconds_{0.0f};
    float under_budget_seconds_{0.0f};
    float cooldown_seconds_{0.0f};
    unsigned int sample_count_{0U};
    int level_{0};
};

} // namespace global_engine
