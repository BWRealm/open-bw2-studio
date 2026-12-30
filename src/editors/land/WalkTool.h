#pragma once

#include "land/Movement.h"
#include "rendering/Camera.h"

#include <SDL3/SDL_gpu.h>
#include <imgui.h>
#include <set>

namespace studio::land {
class Canvas;

class WalkTool {
public:
    enum class Mode { Select, Add, Cut, Move, Rotate, Scale };
    enum class Edit { Split, Thin, Delete };
    struct Screen {
        const CameraFrame& view;
        ImVec2 origin, area;
        std::optional<ImVec2> Project(const Land& map, Point point) const;
    };
    using Selection = std::set<std::pair<std::size_t, std::size_t>>;

    WalkHistory history;
    Selection selection;
    Mode mode{};
    bool shade = true, largeUnits{};
    float bodyRadius{};
    std::optional<Movement> obstacles;
    void Rebuild() { stale_ = true; obstacles.reset(); }
    float slope = 42, clearance = 1;
    std::string message;
    std::vector<Point> draft;
    std::optional<Point> cursor;
    bool Input(Canvas& canvas, Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> hit);
    SDL_GPUTexture* Mask(SDL_GPUDevice* device, SDL_GPUCommandBuffer* commands, const Land& map, bool& dirty);
    void Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area);
    bool Drawing() const { return mode == Mode::Add || mode == Mode::Cut; }
    bool Moving() const { return drag_.has_value(); }
    bool Escape();
    void Cancel();
    void Choose(Mode next);
    void Select(const WalkData& walk, std::size_t index);
    void Apply(WalkData& walk, Edit action);
    void Finish(WalkData& walk, bool cut);
    void Replay(WalkData& walk, bool undo);
    void SetExternal(WalkData& walk, std::size_t index, bool external);
    void Coordinate(WalkData& walk, WalkHandle h, Point p);
    void Island(Land& map, float maxSlope, float shore);
    void UndoPoint();
    void Import(WalkData& walk, std::span<const std::uint8_t> bytes);
    std::optional<WalkHandle> Active() const;

private:
    struct Drag {
        Mode action;
        ImVec2 start;
        Point anchor, centre;
        Selection previous;
        bool remove{}, add{}, valid{}, moved{}, secondary{};
        std::vector<WalkContour> preview;
    };
    struct Release {
        SDL_GPUDevice* device{};
        void operator()(SDL_GPUTexture* texture) const { SDL_ReleaseGPUTexture(device, texture); }
    };
    std::unique_ptr<SDL_GPUTexture, Release> mask_{nullptr, Release{}};
    bool stale_ = true, secondary_{};
    std::optional<Drag> drag_;
    std::optional<WalkHandle> hot_;

    bool Keys(WalkData& walk);
    void Start(const Land& map, bool secondary);
    void Pick(Drag& drag);
    bool Mouse(Land& map, const Screen& screen);
    bool RightClick(WalkData& walk);
    bool ContinueDrag(Land& map, const Screen& screen);
    void Update(Land& map, const Screen& screen);
    void DrawPoint(WalkData& walk, const Screen& screen, const Land& map);
    void Transform(const WalkData& walk, Drag& drag);
    void Changed(std::optional<WalkHandle> focus = {});
    void Commit(WalkData& walk, std::vector<WalkContour> next, Selection selected);
    void Box(const Land& map, const Screen& screen, const Drag& drag);
};
}  // namespace studio::land
