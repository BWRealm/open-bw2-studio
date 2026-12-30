#pragma once

#include "Canvas.h"
#include "challenge/Document.h"

namespace studio::land {
// The map only proposes edits. The source pane owns the document, selection, and text history.
class ScriptMap {
public:
    struct Event {
        std::size_t index{};
        bool bookmark{};
        std::optional<Point> destination;
        bool keepY{};
    };

    bool Input(Canvas& canvas, const Canvas::ScriptEditing& edit, const Land& map, const CameraFrame& view,
               ImVec2 pos, ImVec2 area, std::optional<Point> hit);
    void Overlay(const Canvas::ScriptEditing& edit, const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area);
    bool Moving() const { return drag_.has_value(); }
    void Cancel();
    std::optional<Event> Take();

private:
    struct Drag {
        Event marker, click;
        Point original{};
        std::size_t revision{};
        bool moved{}, cancelled{};
    };
    std::optional<Drag> drag_;
    std::optional<Event> pending_, last_;
    void UpdateDrag(Canvas& canvas, const Land& map, std::optional<Point> hit);
    void Release(const challenge::Document& doc);
};
}  // namespace studio::land
