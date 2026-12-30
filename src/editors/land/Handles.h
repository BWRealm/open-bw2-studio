#pragma once

#include "land/Land.h"
#include "rendering/Camera.h"
#include <imgui.h>

namespace studio::land {
// A mesh is shared across all the placements in one render batch. Cache the bounds and material
// ranges once, then transform only the picking ray when the camera or a placement moves.
class ObjectHits {
public:
    void Build(const Scene& scene);
    int Pick(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, const bool* visible, unsigned level) const;
    float Radius(const Placement& item) const;

private:
    struct Batch {
        float bound{}, footprint{};
        std::vector<std::size_t> parts;
    };
    std::vector<Batch> batches_;
    std::vector<unsigned> ids_;
    const Batch& Model(const Placement& item) const { return batches_[ids_[item.instance]]; }
    bool Intersect(const Scene& scene, const Placement& item, CameraFrame::Ray ray, unsigned level, float& nearest) const;
};

enum class Handle { None, Move, Turn };

struct Gizmo {
    ImVec2 center{}, radii{};
    float yaw{};
    bool turns{};
    explicit operator bool() const { return radii.x > 0; }
    float Bearing(ImVec2 mouse) const;
    bool Contains(ImVec2 mouse) const;
    Handle Hit(ImVec2 mouse) const;
    void Draw(float angle, Handle hot, bool selected) const;
    static Gizmo At(const CameraFrame& view, ImVec2 pos, ImVec2 area, const Placement& item, float footprint);
private:
    ImVec2 OnRing(float angle) const;
};
}  // namespace studio::land
