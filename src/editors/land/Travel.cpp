#include "StudioBridge.h"
#include "Travel.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace studio::land {
namespace {
constexpr float edge = sdk::gridStep * sdk::lastVertex;
constexpr float circle = 2 * std::numbers::pi_v<float>;

bool Inside(Point p) {
    return p.x >= 0 && p.x < edge && p.z >= 0 && p.z < edge;
}

struct Bounds {
    Point low{}, high{};
    bool started{};
    std::size_t copies{};

    void Include(Point p) {
        if (!started) low = high = p;
        started = true;
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
};
}  // namespace

Travel::Travel(const Land& land, Point start, std::optional<float> radius) : land_(land), radius_(radius.value_or(0)) {
    useWalk_ = land.walk.error.empty() && (!land.walk.source.empty() || !land.walk.contours.empty());
    if (useWalk_ && radius) movement_.emplace(land);
    Centre();
    Obstacles();
    if (Spawn(start)) return;
    for (auto town : land_.towns) {
        if (Spawn(town)) return;
    }
    for (float z = 0; z < edge; z += 20) {
        for (float x = 0; x < edge; x += 20)
            if (LandAt({x, 0, z})) return;
    }
    throw std::runtime_error("No accessible dry land found on this map.");
}

// Estimate solid footprints from the loaded batches, including placement changes made in the editor.
void Travel::Obstacles() {
    const auto& scene = land_.scene;
    std::map<std::size_t, Bounds> bounds;
    for (std::size_t i = 0; i < scene.parts.size(); ++i) {
        const auto& part = scene.parts[i];
        if (part.level > 1 || (land_.layers[i] != Layer::Buildings && land_.layers[i] != Layer::Walls)) continue;
        auto& box = bounds[part.firstInstance];
        box.copies = part.copies;
        for (auto j = part.first; j < part.first + part.count; ++j) box.Include(scene.vertices[scene.indices[j]].position);
    }
    for (const auto& [first, box] : bounds) {
        if (!box.started) continue;
        const auto mid = (box.low + box.high) * 0.5f;
        const auto size = box.high - box.low;
        for (std::size_t i = first; i < first + box.copies; ++i) {
            const auto& pose = scene.instances.at(i);
            Point p;
            p.x = pose.cosine * mid.x - pose.sine * mid.z;
            p.z = pose.sine * mid.x + pose.cosine * mid.z;
            p.y = box.high.y;
            auto& object = obstacles_.emplace_back();
            object.centre = pose.origin + p * pose.scale;
            object.radius = std::min(size.x, size.z) * pose.scale * 0.45f;
        }
    }
}

bool Travel::Clear(Point position, float margin) const {
    for (const auto& object : obstacles_) {
        const auto delta = object.centre - position;
        const auto radius = object.radius + margin;
        if (delta.y > 0 && delta.x * delta.x + delta.z * delta.z < radius * radius) return false;
    }
    return true;
}

bool Travel::LandAt(Point p) {
    if (!Inside(p)) return false;
    const auto& ground = land_.terrain;
    p.y = sdk::Elevation(ground, p.x, p.z);
    if (p.y <= sdk::SeaLevel(ground) || !Clear(p, 2)) return false;
    for (float d : {-sdk::gridStep, sdk::gridStep}) {
        if (std::abs(sdk::Elevation(ground, p.x + d, p.z) - p.y) > 1.4f) return false;
        if (std::abs(sdk::Elevation(ground, p.x, p.z + d) - p.y) > 1.4f) return false;
    }
    if (movement_ && !movement_->Clear(p, radius_)) return false;
    if (useWalk_ && !Walkable(land_.walk, p)) return false;
    position_ = p;
    return true;
}

bool Travel::Spawn(Point location) {
    if (LandAt(location)) return true;
    for (float distance = 3; distance <= 60; distance += 3) {
        for (float angle = 0; angle < circle; angle += 3 / distance)
            if (LandAt({location.x + std::sin(angle) * distance, 0, location.z - std::cos(angle) * distance})) return true;
    }
    return false;
}

bool Travel::Move(float forward, float turn, bool run, float dt) {
    const float seconds = std::clamp(dt, 0.0f, 0.1f);
    heading_ = std::remainder(heading_ - turn * seconds * 2.2f, circle);
    const float distance = forward * seconds * (run ? 15.0f : 6.0f);
    if (!distance) return false;
    const Point direction{std::sin(heading_), 0, -std::cos(heading_)};
    const auto& ground = land_.terrain;
    auto next = position_ + direction * distance;
    if (!Inside(next)) return false;
    next.y = sdk::Elevation(ground, next.x, next.z);
    if (next.y <= sdk::SeaLevel(ground) || std::abs(next.y - position_.y) > std::abs(distance) * 0.95f || !Clear(next, 0.8f)) return false;
    if (movement_ && !movement_->Cross(position_, next, radius_)) return false;
    if (useWalk_ && !CanWalkSegment(land_.walk, position_, next)) return false;
    position_ = next;
    return true;
}

Instance Travel::Transform() const {
    // The player faces local +Z; heading zero travels north, along the map's -Z axis.
    return {position_, 1, -std::cos(heading_), -std::sin(heading_)};
}

void Travel::Centre() {
    orbit_ = 0;
    pitch_ = 0.4f;
    zoom_ = 1;
}

void Travel::Orbit(float horizontal, float vertical, float wheel) {
    orbit_ = std::remainder(orbit_ + horizontal * 0.008f, circle);
    pitch_ = std::clamp(pitch_ + vertical * 0.008f, 0.06f, 1.42f);
    zoom_ = std::clamp(zoom_ * std::exp(wheel * 0.13f), 0.4f, 1.6f);
}

bool Travel::Visible(const CameraFrame& view, Point target) const {
    for (float t = 1; t > 0; t -= 0.125f) {
        const auto p = target + (view.eye - target) * t;
        if (sdk::Elevation(land_.terrain, p.x, p.z) + 0.5f > p.y || !Clear(p, 0.5f)) return false;
    }
    return true;
}

CameraFrame Travel::Chase(float height, float aspect) const {
    Camera camera;
    camera.yaw = orbit_ - heading_;
    camera.pitch = pitch_;
    camera.zoom = zoom_;
    const auto target = position_ + Point{0, height * 0.55f, 0};
    auto view = camera.LandFrame(target, height, aspect);
    while (camera.pitch < 1.42f && !Visible(view, target)) {
        camera.pitch += 0.1f;
        view = camera.LandFrame(target, height, aspect);
    }
    view.nearPlane = 0.15f;
    view.farPlane = edge * 1.5f;
    return view;
}
}  // namespace studio::land
