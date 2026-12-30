#pragma once

#include "Canvas.h"
#include "WallOutline.h"
#include "WallGhost.h"

namespace studio::land {
class WallTool {
public:
    enum class Mode { Select, Run, Tower, Gate };
    using Editing = Canvas::WallEditing;
    Mode mode{};
    WallHistory history;
    WallPick selected;
    std::optional<unsigned> town, container;
    std::string message;
    float buildPercent = 100, angle{};
    bool planned{}, curved{}, connect = true, changed{};

    bool Input(Canvas& canvas, const Editing& edit, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> ground);
    void Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const;
    std::optional<RenderLayer> Render(SDL_GPUCommandBuffer* commands, ViewOptions options);
    bool Escape();
    bool Moving() const { return drag_.has_value(); }
    void Cancel();
    void Choose(Mode tool);
    void Replay(Canvas& canvas, Land& map, bool undo);
    void Remove(Canvas& canvas, Land& map);
    void Move(Canvas& canvas, Land& map, Point p, float yaw);
    void Configure(Canvas& canvas, Land& map, float percent, bool plan);
    void EditPoint(Canvas& canvas, Land& map, bool insert);
    bool Options(Canvas& canvas, Land& map);
    void Properties(Canvas& canvas, Land& map, bool disabled);

private:
    struct Drag {
        Point origin{}, target{};
        std::optional<unsigned> first, second;
        std::vector<Point> trail, line;
        float bearing{};
        unsigned owner{};
        bool plan{};
        bool cancelled{}, valid{};
    };
    std::optional<Drag> drag_, guide_;
    std::optional<Point> anchor_;
    WallPick hover_;
    WallGhost ghost_;
    std::optional<std::array<Point, 4>> gate_;
    bool showPlans_{}, sockets_{};
    bool hadPreview_{};
    void Ghost(const Editing& edit);
    void GhostDraft(const Land& map);
    void Hover(const Canvas& canvas, const Land& map, const detail::WallOutline& view, Point ground);
    void GhostGate(const Land& map, Point origin, float direction);
    void GhostMove(const Land& map, Point to);
    void GhostRun(const Land& map, const Drag& d);
    void Guide(const Land& map);
    void SelectTower(const Land& map, unsigned id);
    void DrawGate(const detail::WallOutline& view) const;
    std::optional<float> setting_;
    std::optional<unsigned> from_;
    bool towerList_{};
    void Refresh(Canvas& canvas, Land& map);
    void Begin(const Land& map);
    void Process(Canvas& canvas, const Editing& edit);
    void Update(const Editing& edit);
    void Finish(Canvas& canvas, const Editing& edit);
    void Commit(Canvas& canvas, Land& map);
    void Trace(const Land& map, Drag& d);
    void DrawSelection(const detail::WallOutline& view) const;
    void DrawDraft(const detail::WallOutline& view) const;
    void TownOptions(Land& map);
    void Construction();
    void Containers(const Land& map);
    void TowerActions(Canvas& canvas, Land& map);
    void RunActions(Canvas& canvas, Land& map);
    void PointActions(Canvas& canvas, Land& map);
    void List(Canvas& canvas, const Land& map);
    void RunList(Canvas& canvas, const Land& map);
    void TowerList(Canvas& canvas, const Land& map);
    bool ApplyConstruction(Canvas& canvas, Land& map);
    void PickItem(Canvas& canvas, const Land& map, WallPick item);
};
}  // namespace studio::land
