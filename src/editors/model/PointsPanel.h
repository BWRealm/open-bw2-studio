#pragma once
#include "rendering/Viewport.h"

namespace studio {
class PointsPanel {
public:
    void Reset(const Scene& scene);
    bool Draw(Scene& scene, Viewport& view);

private:
    std::vector<Marker> original_;
    int selected_ = -1;
    bool Edit(Scene& scene, Viewport& view);
    bool Manage(Scene& scene, Viewport& view);
};
}  // namespace studio
