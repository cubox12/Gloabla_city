#pragma once
#include "global_engine/world.hpp"
#include <cstdint>
#include <vector>

namespace global_engine {
struct NavigationObstacle {
    float min_x{0.0f}, max_x{0.0f}, min_z{0.0f}, max_z{0.0f};
    std::int32_t portal_index{-1};
};
struct NavigationPortal {
    float center_x{0.0f};
    float front_z{0.0f};
    float half_width{1.35f};
};

class CityNavigation {
public:
    // Grid A* with an explicit doorway transition. Enterable building interiors
    // are traversable, but a building boundary can only be crossed at its portal.
    static bool find_path(const Vec3& start, const Vec3& goal,
                          const std::vector<NavigationObstacle>& obstacles,
                          const std::vector<NavigationPortal>& portals,
                          std::vector<Vec3>& output,
                          float cell_size = 2.0f,
                          std::size_t max_nodes = 65536U);
};
} // namespace global_engine
