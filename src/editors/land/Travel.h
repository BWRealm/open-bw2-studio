#pragma once

#include "land/Movement.h"
#include "rendering/Camera.h"

namespace studio::land {
// Studio traversal is local to the preview. It never adds the character to the editable scene.
class Travel {
public:
    explicit Travel(const Land& land, Point start, std::optional<float> radius = {});
    bool Spawn(Point location);
    bool Move(float forward, float turn, bool run, float dt);
    void Orbit(float horizontal, float vertical, float wheel);
    void Centre();
    CameraFrame Chase(float height, float aspect) const;
    Instance Transform() const;
    Point Position() const { return position_; }

private:
    struct Obstacle {
        Point centre;
        float radius;
    };
    const Land& land_;
    bool useWalk_{};
    std::optional<Movement> movement_;
    float radius_{};
    std::vector<Obstacle> obstacles_;
    Point position_{};
    float heading_{}, orbit_{}, pitch_{}, zoom_{};

    void Obstacles();
    bool Clear(Point position, float margin) const;
    bool LandAt(Point point);
    bool Visible(const CameraFrame& view, Point target) const;
};
}  // namespace studio::land
