#pragma once

#include "land/RoadEdit.h"
#include "rendering/Camera.h"
#include <imgui.h>

namespace studio::land {
class Canvas;

class RoadTool {
public:
    enum class Mode { Select, Move, Freehand, Straight, Circle, Square };
    Mode mode{};
    RoadHistory history;
    std::optional<RoadHandle> selected;
    std::string message;
    unsigned town{};
    float buildPercent = 100;
    bool planned{}, snapToRoads{};

    bool Editing() const { return mode == Mode::Select || mode == Mode::Move; }
    bool Moving() const { return drag_.has_value(); }
    bool Escape();
    void Cancel();
    void Replay(Canvas& canvas, Land& map, bool undo);
    void Configure(Canvas& canvas, Land& map, float percent, bool plan);
    void Remove(Canvas& canvas, Land& map);
    void MoveTo(Canvas& canvas, Land& map, Point point);
    void EditPoint(Canvas& canvas, Land& map, bool insert);
    bool Input(Canvas& canvas, Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> ground);
    void Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const;

private:
    struct Drag {
        Point start;
        bool control{}, cancelled{}, valid{};
        std::vector<Point> trail, preview;
    };
    std::optional<Drag> drag_;
    std::optional<RoadHandle> hover_;
    std::optional<Point> cursor_;
    bool control_{}, snapped_{};
    bool CanSnap() const;
    void SnapCursor(const Canvas& canvas, const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, Point ground);
    void Pick(const Canvas& canvas, const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area);
    void Begin();
    void UpdateDrag(const Land& map);
    void Release(Canvas& canvas, Land& map);
    void DrawPreview(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const;
    void Preview(const Land& map, Point end);
    void Commit(Canvas& canvas, Land& map, const Drag& drag);
};
}  // namespace studio::land
