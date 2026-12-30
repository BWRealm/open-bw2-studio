#include "StudioBridge.h"
#include "Handles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace studio::land {
namespace {
constexpr float pi = std::numbers::pi_v<float>;
constexpr ImU32 ink = IM_COL32(10, 20, 30, 218);
constexpr ImU32 handle = IM_COL32(78, 234, 197, 255);
constexpr ImU32 highlight = IM_COL32(255, 220, 125, 255);

Point Local(Point p, const Instance& pose) {
    // Shift the pick ray into model space.
    return {(pose.cosine * p.x + pose.sine * p.z) / pose.scale, p.y / pose.scale, (pose.cosine * p.z - pose.sine * p.x) / pose.scale};
}

float Distance(ImVec2 a, ImVec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

bool TracePart(const Scene& scene, const Part& part, Point origin, Point direction, float& nearest) {
    bool hit = false;
    for (auto i = part.first; i + 2 < part.first + part.count; i += 3) {
        Point corners[3];
        for (unsigned k = 0; k < 3; ++k) corners[k] = scene.vertices[scene.indices[i + k]].position;
        if (sdk::Intersect(origin, direction, corners, nearest)) hit = true;
    }
    return hit;
}
}  // namespace

void ObjectHits::Build(const Scene& scene) {
    ids_.assign(scene.instances.size(), 0);
    batches_.clear();
    batches_.resize(ids_.size());
    for (std::size_t i = 0; i < scene.parts.size(); ++i) {
        const auto& part = scene.parts[i];
        if (!part.firstInstance || !part.copies || part.hidden) continue;
        auto& model = batches_.at(part.firstInstance);
        model.parts.push_back(i);
        for (unsigned copy = 0; copy < part.copies; ++copy) ids_.at(part.firstInstance + copy) = part.firstInstance;
        for (auto j = part.first; j < part.first + part.count; ++j) {
            const auto& point = scene.vertices[scene.indices[j]].position;
            model.bound = std::max(model.bound, sdk::SquaredLength(point));
            model.footprint = std::max(model.footprint, point.x * point.x + point.z * point.z);
        }
    }
}

float ObjectHits::Radius(const Placement& item) const {
    return item.loaded ? std::sqrt(Model(item).footprint) * item.scale : 0;
}

bool ObjectHits::Intersect(const Scene& scene, const Placement& item, CameraFrame::Ray ray, unsigned level, float& nearest) const {
    const auto& model = Model(item);
    const auto& pose = scene.instances[item.instance];
    const auto offset = ray.origin - pose.origin;
    const auto distance = std::clamp(-sdk::Dot(offset, ray.direction) / sdk::SquaredLength(ray.direction), 0.f, nearest);
    if (sdk::SquaredLength(offset + ray.direction * distance) > model.bound * pose.scale * pose.scale) return false;
    const auto origin = Local(offset, pose), direction = Local(ray.direction, pose);
    bool hit = false;
    for (auto i : model.parts) {
        const auto& part = scene.parts[i];
        if (part.level && part.level != level) continue;
        if (TracePart(scene, part, origin, direction, nearest)) hit = true;
    }
    return hit;
}

int ObjectHits::Pick(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, const bool* visible, unsigned level) const {
    const auto mouse = ImGui::GetMousePos();
    const auto ray = view.RayAt(2 * (mouse.x - pos.x) / area.x - 1, 1 - 2 * (mouse.y - pos.y) / area.y);
    float nearest = view.farPlane;
    int picked = -1, nearby = -1;
    float best = 12 * 12;
    for (std::size_t i = 0; i < map.objects.size(); ++i) {
        const auto& item = map.objects[i];
        if (!item.loaded || !visible[Index(item.layer)]) continue;
        if (Intersect(map.scene, item, ray, level, nearest)) picked = static_cast<int>(i);
        // Tiny props at overview zoom can be smaller than a pixel. Fall back to the closest visible origin.
        if (picked >= 0) continue;
        const auto p = view.Project(item.at);
        const auto x = pos.x + area.x * (1 + p.x) / 2 - mouse.x;
        const auto y = pos.y + area.y * (1 - p.y) / 2 - mouse.y;
        const auto distance = x * x + y * y;
        if (p.z <= view.nearPlane || distance >= best) continue;
        best = distance;
        nearby = static_cast<int>(i);
    }
    return picked >= 0 ? picked : nearby;
}

Gizmo Gizmo::At(const CameraFrame& view, ImVec2 pos, ImVec2 area, const Placement& item, float footprint) {
    const auto p = view.Project(item.at);
    if (p.z < view.nearPlane || p.z > view.farPlane) return {};
    const auto units = view.sx * area.x / (2 * (view.perspective ? p.z : 1));
    // A screen-space floor keeps the ground ring reachable even over a subpixel tree or a low camera.
    const auto radius = std::clamp(footprint * units + 10, 42.f, 88.f);
    const ImVec2 center{pos.x + area.x * (1 + p.x) / 2, pos.y + area.y * (1 - p.y) / 2};
    const ImVec2 radii{radius, radius * std::max(0.45f, std::abs(view.forward.y))};
    return {center, radii, std::atan2(view.right.z, -view.right.x), item.source && item.source->angleColumn != 0};
}

float Gizmo::Bearing(ImVec2 mouse) const {
    return std::atan2((mouse.y - center.y) / radii.y, (mouse.x - center.x) / radii.x);
}

ImVec2 Gizmo::OnRing(float angle) const {
    return {center.x + radii.x * std::cos(angle), center.y + radii.y * std::sin(angle)};
}

bool Gizmo::Contains(ImVec2 mouse) const {
    if (!*this) return false;
    if (!turns) return Distance(mouse, center) <= 10;
    return std::hypot((mouse.x - center.x) / (radii.x + 7), (mouse.y - center.y) / (radii.y + 7)) <= 1;
}

Handle Gizmo::Hit(ImVec2 mouse) const {
    if (!*this) return Handle::None;
    if (Distance(mouse, center) <= 10) return Handle::Move;
    if (turns && Distance(mouse, OnRing(Bearing(mouse))) <= 7) return Handle::Turn;
    return Handle::None;
}

void Gizmo::Draw(float angle, Handle hot, bool selected) const {
    if (!*this) return;
    auto& draw = *ImGui::GetWindowDrawList();
    const auto color = selected ? handle : IM_COL32(245, 250, 255, 180);
    if (turns) {
        const auto rim = hot == Handle::Turn ? highlight : color;
        std::array<ImVec2, 64> arc;
        for (unsigned i = 0; i < arc.size(); ++i) arc[i] = OnRing(i * (2 * pi / arc.size()));
        draw.AddPolyline(arc.data(), arc.size(), ink, ImDrawFlags_Closed, 5);
        draw.AddPolyline(arc.data(), arc.size(), rim, ImDrawFlags_Closed, 2);
        const auto heading = OnRing(pi / 2 - angle - yaw);
        draw.AddLine(center, heading, ink, 4);
        draw.AddLine(center, heading, rim, 2);
        draw.AddCircleFilled(heading, 6, ink);
        draw.AddCircleFilled(heading, 4, rim);
    }
    const auto middle = hot == Handle::Move ? highlight : color;
    draw.AddCircleFilled(center, 10, ink);
    draw.AddCircle(center, 9, middle, 24, 2);
    draw.AddLine({center.x - 5, center.y}, {center.x + 5, center.y}, middle, 2);
    draw.AddLine({center.x, center.y - 5}, {center.x, center.y + 5}, middle, 2);
}
}  // namespace studio::land
