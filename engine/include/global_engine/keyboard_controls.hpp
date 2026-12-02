#pragma once
#include <cstdint>

namespace global_engine {

enum class KeyboardKey : std::uint8_t {
    W, A, S, D, Up, Down, Left, Right, ShiftLeft, ShiftRight
};

struct KeyboardMovement {
    float move_x{0.0f};
    float move_z{0.0f};
    bool sprint{false};
};

// Tracks physical keys independently, so releasing one key cannot cancel
// another held key mapped to the same movement axis.
class KeyboardControls {
public:
    void set(KeyboardKey key, bool pressed) noexcept {
        const std::uint16_t mask = bit(key);
        if (pressed) pressed_ = static_cast<std::uint16_t>(pressed_ | mask);
        else pressed_ = static_cast<std::uint16_t>(pressed_ & static_cast<std::uint16_t>(~mask));
    }

    void reset() noexcept { pressed_ = 0U; }

    KeyboardMovement movement() const noexcept {
        const bool forward = is_down(KeyboardKey::W) || is_down(KeyboardKey::Up);
        const bool backward = is_down(KeyboardKey::S) || is_down(KeyboardKey::Down);
        const bool left = is_down(KeyboardKey::A) || is_down(KeyboardKey::Left);
        const bool right = is_down(KeyboardKey::D) || is_down(KeyboardKey::Right);
        return {
            static_cast<float>(right) - static_cast<float>(left),
            static_cast<float>(backward) - static_cast<float>(forward),
            is_down(KeyboardKey::ShiftLeft) || is_down(KeyboardKey::ShiftRight)
        };
    }

private:
    static std::uint16_t bit(KeyboardKey key) noexcept {
        return static_cast<std::uint16_t>(1U << static_cast<unsigned int>(key));
    }
    bool is_down(KeyboardKey key) const noexcept {
        return (pressed_ & bit(key)) != 0U;
    }

    std::uint16_t pressed_{0U};
};

} // namespace global_engine
