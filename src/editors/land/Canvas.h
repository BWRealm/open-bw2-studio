#pragma once

#include "StudioBridge.h"
#include "Handles.h"
#include "land/Sculpt.h"
#include "rendering/Renderer.h"
#include <imgui.h>

#include <functional>

namespace studio::challenge { struct Document; }
namespace studio::land {
class RoadTool;
class WallTool;
class WalkTool;
class PatchTool;
class ScriptMap;
struct ForestBrush;
class Canvas {
public:
    explicit Canvas(SDL_GPUDevice* device) : device_(device), renderer_(device) {}
    void Reset(const Land& map, bool city);
    void Overview(const Land& map);
    void Focus(Point p, float zoom);
    void Town(const Land& map);
    using MoveAction = std::function<void(std::size_t, Pose)>;
    struct Painting {
        Land& map;
        Sculpt& sculpt;
        Brush& brush;
    };
    struct RoadEditing {
        Land& map;
        RoadTool& tool;
    };
    struct WallEditing {
        Land& map;
        WallTool& tool;
        const Catalog& catalog;
        const Entry& entry;
        SDL_GPUDevice* device{};
    };
    struct WalkEditing {
        Land& map;
        WalkTool& tool;
    };
    struct PatchEditing {
        Land& map;
        Sculpt& sculpt;
        PatchTool& tool;
    };
    struct ScriptEditing {
        const challenge::Document& doc;
        ScriptMap& tool;
        std::size_t selected{};
        bool keepY{};
        bool overlayOnly{};
    };
    Point CameraEye(const Land& map) const { return View(map, height_ ? static_cast<float>(width_) / height_ : 1.f).eye; }
    CameraFrame View(const Land& map, float aspect) const;
    SDL_GPUTexture* Draw(const Land& map, SDL_GPUCommandBuffer* commands, const MoveAction& move = {}, Painting* paint = nullptr,
                         bool placing = false, RoadEditing* roads = nullptr, WallEditing* walls = nullptr, WalkEditing* walk = nullptr,
                         PatchEditing* patch = nullptr, ScriptEditing* script = nullptr, const ForestBrush* forest = nullptr);
    void TerrainChanged(const Sculpt& sculpt, bool complete);
    void Rebuild(const Land& map);
    std::optional<Point> drop;
    void GridControl();
    float GridSpacing() const;
    Point Snap(const Land& map, Point point) const;
    bool Moving() const { return painting_ || drag_.has_value() || networkDrag_; }
    int holdRate = 10;  // Dabs per second, independent of display refresh.
    SDL_GPUTexture* Play(const Land& map, SDL_GPUCommandBuffer* commands, const CameraFrame& view, const RenderLayer* player,
                         unsigned width, unsigned height);
    SDL_GPUTexture* OverviewTexture(const Land& map) const { return renderer_.TextureFor(map.overview.get()); }
    void Navigator(const Land& map);
    void Zoom(float factor);
    void PlacementsChanged() { instancesChanged_ = dirty = true; }
    void Top();

    bool visible[Index(Layer::Count)]{};
    ViewOptions options;
    Camera camera;
    Point target{};
    std::optional<Point> pin;
    int selected = -1;
    bool dirty{};

private:
    struct Drag {
        int index{};
        Handle kind{};
        float start{};
        std::optional<Point> destination{};
        std::optional<float> angle{};
        bool cancelled{};
    };
    ObjectHits hits_;
    Gizmo gizmo_;
    Handle hot_{};
    int activeGizmo_ = -1;
    bool previewing_{};
    std::optional<Drag> drag_;
    std::optional<Point> hover_, previous_;
    double pendingDabs_{};
    bool painting_{}, overviewChanged_{}, placingClick_{};
    bool snap_{}, networkDrag_{};
    unsigned gridIndex_{};
    sdk::GridRect painted_;
    std::size_t firstVertex_{}, endVertex_{};
    struct Tools {
        RoadEditing* roads;
        WallEditing* walls;
        WalkEditing* walk;
        PatchEditing* patch;
        ScriptEditing* script;
        void Cancel();
    };
    bool ToolGesture(const Land& map, ImVec2 p, ImVec2 area, const Tools& tools);
    void ScreenTools(const Land& map, ImVec2 p, ImVec2 area, const Tools& tools);
    void Gestures(const Land& map, ImVec2 p, ImVec2 area, const MoveAction& move, Painting* paint, bool placing,
                  const Tools& tools);
    void ForestPreview(const Land& map, ImVec2 pos, ImVec2 area, const ForestBrush& forest) const;
    void PlacementInput(const Land& map);
    bool PaintInput(Painting& tool);
    void Stroke(Painting& tool, Point centre);
    int StrokeSamples(Point centre, const Brush& brush);
    void TrackPointer(const Land& map, ImVec2 pos, ImVec2 area);
    void BrushRing(const Land& map, ImVec2 pos, ImVec2 area, const Brush* brush) const;
    bool ToolInput(const Land& map, ImVec2 pos, ImVec2 area, Painting* paint, bool placing);
    void ReleaseStroke(Painting& tool, bool cancel);
    SDL_GPUDevice* device_{};
    Renderer renderer_;
    SDL_GPUTexture* surface_{};
    Selection selection_;
    struct ReleaseMask {
        SDL_GPUDevice* device{};
        void operator()(SDL_GPUTexture* texture) const { SDL_ReleaseGPUTexture(device, texture); }
    };
    std::unique_ptr<SDL_GPUTexture, ReleaseMask> fertilityMask_{nullptr, ReleaseMask{}};
    SDL_GPUTexture* FertilityMask(const Fertility& layer, SDL_GPUCommandBuffer* commands);
    bool showingMask_{}, fertilityVisible_{};
    unsigned width_{}, height_{};
    bool upload_{}, instancesChanged_{};
    std::size_t town_{};
    void RenderMap(const Land& map, SDL_GPUCommandBuffer* commands, ImVec2 area, WallEditing* walls, WalkEditing* walk);
    void Prepare(const Land& map, SDL_GPUCommandBuffer* commands);
    void CameraDrag(const Land& map, ImVec2 area);
    void Input(const Land& map, ImVec2 pos, ImVec2 area);
    bool Editable(const Land& map) const;
    int ObjectUnderMouse(const Land& map, ImVec2 pos, ImVec2 area) const;
    Gizmo ObjectGizmo(const Land& map, ImVec2 pos, ImVec2 area, int index) const;
    bool BeginHandle(const Land& map, ImVec2 pos, ImVec2 area, bool placing);
    bool MoveInput(const Land& map, ImVec2 pos, ImVec2 area, const MoveAction& move, bool placing);
    void Target(const Land& map, ImVec2 pos, ImVec2 area);
    void PreviewInstance(const Land& map, SDL_GPUCommandBuffer* commands);
    void Drop(const Land& map, const MoveAction& move);
    void Preview(const Land& map, ImVec2 pos, ImVec2 area) const;
    void Navigate(const Land& map, ImVec2 area);
    void Pan(const Land& map, ImVec2 area, ImVec2 delta);
    void Pick(const Land& map, ImVec2 pos, ImVec2 area, bool focus);
    void PinOverlay(const Land& map, ImVec2 pos, ImVec2 area) const;
    void Highlight(const Land& map, ImVec2 pos, ImVec2 area);
};
}  // namespace studio::land
