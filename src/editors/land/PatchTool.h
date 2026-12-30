#pragma once

#include "StudioBridge.h"
#include "Canvas.h"
#include "land/LandPatch.h"

namespace studio::land {
class PatchTool {
public:
    using Editing = Canvas::PatchEditing;
    using Rect = sdk::GridRect;
    enum class Mode { Select, Paste, Move };
    enum class Action { Copy, Cut, Paste, Move, Clear, Apply, Deselect };

    bool Input(Canvas& canvas, const Editing& edit, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> hit);
    void Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const;
    bool Moving() const { return drag_.has_value(); }
    bool Escape();
    void Cancel();
    void Reset();
    void Invalidate() { stale_ = true; }
    void LoadRegion(LandPatch region);
    void LoadTerrain(const std::string& path);
    void Perform(Canvas& canvas, const Editing& edit, Action action);
    void Options(Canvas& canvas, const Editing& edit);
    void Properties(Canvas& canvas, const Editing& edit);

    Mode Current() const { return mode_; }
    bool Selected() const { return selected_.x0 <= selected_.x1; }
    Rect Selection() const { return selected_; }
    const LandPatch& Clipboard() const { return clipboard_; }
    const PatchPreview& Preview() const { return preview_; }
    const PatchOptions& Transform() const { return options_; }
    std::string message;

private:
    struct Drag {
        Point start;
        bool selecting{}, inside{}, cancelled{};
    };
    Mode mode_{};
    Rect selected_, box_;
    LandPatch clipboard_, move_;
    std::string source_;
    PatchPreview preview_;
    PatchOptions options_;
    std::optional<Drag> drag_;
    float clearHeight_{};
    bool stale_{}, dismiss_{}, locked_{};
    const LandPatch& Payload() const;
    void Begin(Point at);
    void DragTo(const Land& map, Point at);
    void Release(Canvas& canvas, const Editing& edit, bool valid);
    void Aim(Point at);
    void Prepare(const Land& map);
    bool Keys(Canvas& canvas, const Editing& edit);
    bool TransformKeys();
    bool Command(Canvas& canvas, const Editing& edit);
    void UseSelection(Canvas& canvas, const Editing& edit, Action action);
    bool Dismiss();
    bool Gesture(Canvas& canvas, const Editing& edit, std::optional<Point> hit);
    void Start(Mode mode, Point centre);
    void ReadSelection(Canvas& canvas, const Editing& edit, bool cut);
    void Apply(Canvas& canvas, const Editing& edit);
    void Clear(Canvas& canvas, const Editing& edit);
    void Store(Canvas& canvas, const Editing& edit, const PatchPreview& preview);
    void SelectionButtons(Canvas& canvas, const Editing& edit);
    void TransformControls(const Ground& ground);
    void ClearSettings(const Land& map);
    void PlacementButtons(Canvas& canvas, const Editing& edit);
    void PositionControls(Canvas& canvas);
    void PreviewInfo() const;
    void ClipboardInfo() const;
};
}  // namespace studio::land
