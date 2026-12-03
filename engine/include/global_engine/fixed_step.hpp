#pragma once
#include <algorithm>
#include <cmath>

namespace global_engine {

struct FixedStepBatch {
    unsigned int steps{0};
    float interpolation_alpha{0.0f};
    float dropped_seconds{0.0f};
};

// Decouples simulation from display refresh. Five catch-up steps cap work after
// a hitch, while the fractional remainder is retained for render interpolation.
class FixedStepClock {
public:
    static constexpr float kStepSeconds = 1.0f / 60.0f;
    static constexpr unsigned int kMaximumSteps = 5U;
    static constexpr float kMaximumFrameSeconds =
        kStepSeconds * static_cast<float>(kMaximumSteps);

    FixedStepBatch advance(float frame_seconds) noexcept {
        if (!std::isfinite(frame_seconds) || frame_seconds <= 0.0f)
            return {0U, interpolation_alpha(), 0.0f};
        const float accepted = std::min(frame_seconds, kMaximumFrameSeconds);
        const float dropped = frame_seconds - accepted;
        accumulator_ += accepted;
        unsigned int steps = 0U;
        constexpr float epsilon = 1.0e-7f;
        while (accumulator_ + epsilon >= kStepSeconds && steps < kMaximumSteps) {
            accumulator_ = std::max(0.0f, accumulator_ - kStepSeconds);
            ++steps;
        }
        return {steps, interpolation_alpha(), dropped};
    }

    void reset() noexcept { accumulator_ = 0.0f; }
    float interpolation_alpha() const noexcept {
        return std::max(0.0f, std::min(1.0f, accumulator_ / kStepSeconds));
    }

private:
    float accumulator_{0.0f};
};

} // namespace global_engine
