#include "StudioBridge.h"
#include "PatchTool.h"
#include "assets/Library.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace studio::land {
namespace {
using Rect = sdk::GridRect;
constexpr int last = sdk::lastVertex;
constexpr float spacing = sdk::gridStep, edge = last * spacing;
constexpr auto left = ImGuiMouseButton_Left, right = ImGuiMouseButton_Right;
constexpr ImU32 mintLine = IM_COL32(91, 241, 203, 255), goldLine = IM_COL32(255, 210, 119, 255);
constexpr ImU32 cutLine = IM_COL32(255, 130, 113, 255), dark = IM_COL32(10, 20, 30, 222);

Point Centre(Rect r) {
    return {(r.x0 + r.x1) * spacing / 2, 0, (r.z0 + r.z1) * spacing / 2};
}

Point GridPoint(const Canvas& canvas, Point at) {
    // Terrain includes the last vertex. Canvas::Snap excludes it for BWE object placement.
    const auto step = canvas.GridSpacing();
    if (step <= 0) return at;
    return {std::clamp(std::round(at.x / step) * step, 0.f, edge), at.y, std::clamp(std::round(at.z / step) * step, 0.f, edge)};
}

bool Inside(Rect r, Point at) {
    const auto x = sdk::NearestX(at.x), z = sdk::NearestZ(at.z);
    return x >= r.x0 && x <= r.x1 && z >= r.z0 && z <= r.z1;
}

bool Same(Rect a, Rect b) {
    return a.x0 == b.x0 && a.z0 == b.z0 && a.x1 == b.x1 && a.z1 == b.z1;
}

bool LeftAvailable() {
    const auto& io = ImGui::GetIO();
    return !io.KeyShift && !io.KeyCtrl && !io.KeySuper && !io.WantTextInput && !ImGui::IsMouseDown(right) &&
           !ImGui::IsMouseDown(ImGuiMouseButton_Middle);
}

bool Cancelled() {
    return ImGui::IsMouseClicked(right) || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::GetIO().AppFocusLost;
}

bool Moved(ImGuiMouseButton button) {
    return ImGui::GetIO().MouseDragMaxDistanceSqr[button] >= 16;
}

const char* Caption(PatchTool::Mode mode, bool clipped) {
    if (clipped) return "Clipped";
    return mode == PatchTool::Mode::Move ? "Move" : "Paste";
}

bool Press(ImGuiKey key) {
    return ImGui::IsKeyPressed(key, false);
}

// Sample the preview itself, not the source, so feather, overlap, clamping and the destination
// height unit are visible before an edit enters the sculpt history. Bound work for whole-map TERs.
struct Surface {
    const Ground& ground;
    const CameraFrame& camera;
    ImVec2 pos, area;
    const PatchPreview* preview{};
    float base{}, relief{};
    ImDrawList& draw = *ImGui::GetWindowDrawList();
    using Pin = std::optional<ImVec2>;
    static constexpr int divisions = 144;
    using Row = std::array<Pin, divisions + 1>;
    float lowX{}, highX{}, topY{};

    Pin Project(int x, int z) const {
        const auto y = preview ? preview->Height(x, z) : sdk::Sample(ground, x, z);
        const auto q = camera.Project({x * spacing, y, z * spacing});
        if (q.z <= camera.nearPlane) return {};
        return ImVec2{pos.x + (1 + q.x) * area.x / 2, pos.y + (1 - q.y) * area.y / 2};
    }

    std::optional<Point> ResizeAnchor(Rect r, Point at) const {
        if (Inside(r, at)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (r.x0 >= r.x1 || r.z0 >= r.z1 || ImGui::GetIO().KeyAlt) return {};
        const auto cursor = ImGui::GetMousePos();
        std::optional<Point> opposite;
        float radius = 7;
        for (int i = 0; i < 4; ++i) {
            const int x = i % 2 ? r.x1 : r.x0, z = i / 2 ? r.z1 : r.z0;
            const auto handle = Project(x, z);
            if (!handle) continue;
            const auto gap = std::hypot(handle->x - cursor.x, handle->y - cursor.y);
            if (gap >= radius) continue;
            radius = gap;
            const auto ox = r.x0 + r.x1 - x, oz = r.z0 + r.z1 - z;
            opposite = Point{ox * spacing, 0, oz * spacing};
            const auto other = Project(ox, oz).value_or(*handle);
            const auto slope = (other.x - handle->x) * (other.y - handle->y);
            ImGui::SetMouseCursor(slope >= 0 ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
        }
        return opposite;
    }

    void Link(Pin a, Pin b, ImU32 tint, bool border) const {
        if (!a || !b) return;
        if (border) {
            draw.AddLine(*a, *b, dark, 4);
            draw.AddLine(*a, *b, tint, 2);
        } else draw.AddLine(*a, *b, (tint & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 85));
    }

    void Cell(const Row& prior, const Row& row, int i, ImU32 fill) const {
        const auto& a = prior[i - 1];
        const auto& b = prior[i];
        const auto& c = row[i];
        const auto& d = row[i - 1];
        if (a && b && d) draw.AddTriangleFilled(*a, *b, *d, fill);
        if (c && b && d) draw.AddTriangleFilled(*b, *c, *d, fill);
    }

    void Handle(Pin point, ImU32 tint) const {
        if (!point) return;
        const auto [x, y] = *point;
        draw.AddRectFilled({x - 5, y - 5}, {x + 5, y + 5}, dark, 2);
        draw.AddRectFilled({x - 3, y - 3}, {x + 3, y + 3}, tint, 1);
    }

    int Steps(Pin a, Pin b, int cells) const {
        const auto full = (draw.Flags & ImDrawListFlags_AllowVtxOffset) ? divisions : 44;
        const auto limit = std::min(preview ? full : 22, cells);
        if (!a || !b || !limit) return limit;
        const auto span = std::hypot(a->x - b->x, a->y - b->y);
        const auto density = preview ? 3.5f : 7.f;
        return static_cast<int>(std::clamp(span / density, 1.f, float(limit)));
    }

    void Elevations(const PatchOptions& options, const LandPatch& clip, const PatchPreview& next) {
        preview = &next;
        const auto at = SelectPatch(options.centre, options.centre);
        const auto floor = options.relative ? sdk::Sample(ground, at.x0, at.z0) : clip.base;
        base = floor + options.offset;
        relief = (clip.peak - clip.base) * options.heightScale;
    }

    ImU32 Shade(int x, int z, ImU32 tint) const {
        if (!preview || tint != goldLine) return (tint & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 39);
        const auto y = preview->Height(x, z);
        if (y <= sdk::SeaLevel(ground)) return IM_COL32(25, 88, 133, 161);
        const float t = relief > 0 ? std::clamp((y - base) / relief, 0.f, 1.f) : 0.5f;
        return ImGui::ColorConvertFloat4ToU32({0.64f + 0.36f * t, 0.35f + 0.58f * t, 0.08f + 0.55f * t, 0.54f + t * 0.3f});
    }

    void Wire(Pin a, Pin b, int index, int lastLine, ImU32 tint) const {
        const bool border = index == 0 || index == lastLine;
        const int every = std::max(2, lastLine / 16);
        if (border || !preview || index % every == 0) Link(a, b, tint, border);
    }

    void Measure(Pin pin) {
        if (!pin) return;
        lowX = std::min(lowX, pin->x);
        highX = std::max(highX, pin->x);
        topY = std::min(topY, pin->y);
    }

    void Grid(Rect r, ImU32 tint) {
        highX = pos.x;
        lowX = pos.x + area.x;
        topY = pos.y + area.y;
        if (r.x0 > r.x1) return;
        const auto first = Project(r.x0, r.z0);
        const auto nx = Steps(first, Project(r.x1, r.z0), r.x1 - r.x0);
        const auto nz = Steps(first, Project(r.x0, r.z1), r.z1 - r.z0);
        // Adjacent triangles share edges. Antialiasing each fill separately draws diagonal seams.
        const auto flags = draw.Flags;
        draw.Flags &= ~ImDrawListFlags_AntiAliasedFill;
        Row prior{}, row{};
        for (int j = 0; j <= nz; ++j) {
            const int z = r.z0 + (r.z1 - r.z0) * j / std::max(1, nz);
            for (int i = 0; i <= nx; ++i) {
                const int x = r.x0 + (r.x1 - r.x0) * i / std::max(1, nx);
                row[i] = Project(x, z);
                Measure(row[i]);
                if (i && j) Cell(prior, row, i, Shade(x, z, tint));
                if (i) Wire(row[i - 1], row[i], j, nz, tint);
                if (j) Wire(prior[i], row[i], i, nx, tint);
            }
            prior = row;
        }
        draw.Flags = flags;
        Handle(Project(r.x0, r.z0), tint);
        Handle(Project(r.x1, r.z0), tint);
        Handle(Project(r.x0, r.z1), tint);
        Handle(Project(r.x1, r.z1), tint);
    }

    void Legend(Rect r, const char* action, ImU32 tint) const {
        if (r.x0 > r.x1 || highX < lowX || topY >= pos.y + area.y) return;
        char label[96];
        std::snprintf(label, sizeof(label), "%s   %.1f × %.1f m", action, (r.x1 - r.x0) * spacing, (r.z1 - r.z0) * spacing);
        const auto size = ImGui::CalcTextSize(label);
        const auto middle = (lowX + highX - size.x) * 0.5f;
        const auto x = std::max(pos.x + 14, std::min(middle, pos.x + area.x - size.x - 14));
        const auto y = std::max(pos.y + 14, std::min(topY - size.y - 15, pos.y + area.y - size.y - 14));
        draw.AddRectFilled({x - 7, y - 5}, {x + size.x + 7, y + size.y + 5}, dark, 5);
        draw.AddText({x, y}, tint, label);
    }
};
}  // namespace

void PatchTool::Cancel() {
    drag_.reset();
    mode_ = Mode::Select;
    move_ = {};
    preview_ = {};
    box_ = {};
    stale_ = dismiss_ = locked_ = false;
    message.clear();
}

void PatchTool::Reset() {
    Cancel();
    selected_ = {};
    options_ = {};
    clearHeight_ = 0;
}

bool PatchTool::Escape() {
    if (!Moving() && mode_ == Mode::Select && !Selected()) return false;
    if (mode_ == Mode::Select && !Moving()) selected_ = {};
    Cancel();
    return true;
}

const LandPatch& PatchTool::Payload() const {
    return mode_ == Mode::Move ? move_ : clipboard_;
}

void PatchTool::LoadRegion(LandPatch region) {
    if (region.Empty() || region.width != last + 1 || region.depth != last + 1) throw std::runtime_error("Invalid height region.");
    Reset();
    clipboard_ = std::move(region);
    source_ = "Height workspace";
    Start(Mode::Paste, Centre({0, 0, last, last}));
    locked_ = true;
}

void PatchTool::LoadTerrain(const std::string& path) {
    Ground terrain;
    const auto file = Path(path);
    if (Key(Utf8(file.extension())) != ".ter") throw std::runtime_error("Choose a TER terrain.");
    const auto bytes = Asset{"", file, {}}.Read();
    if (!sdk::ReadTerrain(terrain, bytes.data) || !sdk::FitsGrid(terrain)) {
        const auto side = std::to_string(sdk::resolution);
        throw std::runtime_error("Choose a readable " + side + " × " + side + " TER terrain.");
    }
    const auto area = Selected() ? selected_ : Rect{0, 0, last, last};
    auto patch = CopyPatch(terrain, area);
    if (patch.Empty()) throw std::runtime_error("This TER does not contain a supported heightfield.");
    Cancel();
    clipboard_ = std::move(patch);
    source_ = Utf8(file.filename());
    Start(Mode::Paste, Centre(area));
    locked_ = !Selected();
}

void PatchTool::Start(Mode mode, Point centre) {
    const auto feather = options_.feather;
    options_ = {};
    options_.feather = feather;
    mode_ = mode;
    locked_ = false;
    options_.centre = centre;
    message.clear();
    Invalidate();
}

void PatchTool::Aim(Point at) {
    const auto before = PatchBounds(Payload(), options_);
    const auto old = options_.centre;
    options_.centre = {std::clamp(at.x, 0.f, edge), 0, std::clamp(at.z, 0.f, edge)};
    if (!Same(before, PatchBounds(Payload(), options_))) Invalidate();
    if (options_.relative && !Same(SelectPatch(old, old), SelectPatch(options_.centre, options_.centre))) Invalidate();
}

void PatchTool::Prepare(const Land& map) {
    if (!stale_ || mode_ == Mode::Select) return;
    if (mode_ == Mode::Move) preview_ = MovePatch(map, selected_, options_, clearHeight_);
    else preview_ = PastePatch(map, clipboard_, options_);
    stale_ = false;
}

void PatchTool::Store(Canvas& canvas, const Editing& edit, const PatchPreview& patch) {
    if (patch.Empty()) throw std::runtime_error("Choose a valid area of terrain.");
    if (!patch.changes) return;
    if (!edit.sculpt.ApplyPatch(edit.map, patch)) {
        Invalidate();
        throw std::runtime_error("Terrain changed. Check the preview and try again.");
    }
    canvas.TerrainChanged(edit.sculpt, true);
}

void PatchTool::ReadSelection(Canvas& canvas, const Editing& edit, bool cut) {
    auto patch = CopyPatch(edit.map, selected_);
    if (patch.Empty()) return;
    if (cut) Store(canvas, edit, ClearPatch(edit.map, selected_, clearHeight_, options_.feather));
    clipboard_ = std::move(patch);
    source_ = cut ? "Cut terrain" : "Copied terrain";
    Start(Mode::Paste, Centre(selected_));
}

void PatchTool::Clear(Canvas& canvas, const Editing& edit) {
    if (!Selected()) return;
    const auto erased = ClearPatch(edit.map, selected_, clearHeight_, options_.feather);
    Store(canvas, edit, erased);
    if (!erased.changes) message = "No heights changed.";
}

void PatchTool::Apply(Canvas& canvas, const Editing& edit) {
    if (mode_ == Mode::Select) return;
    Prepare(edit.map);
    Store(canvas, edit, preview_);
    selected_ = preview_.bounds;
    const auto changes = preview_.changes;
    Cancel();
    if (!changes) message = "No heights changed.";
}

void PatchTool::UseSelection(Canvas& canvas, const Editing& edit, Action action) {
    if (action == Action::Clear) Clear(canvas, edit);
    if (action == Action::Move) {
        move_ = CopyPatch(edit.map, selected_);
        Start(Mode::Move, Centre(selected_));
    }
    if (action == Action::Copy || action == Action::Cut) ReadSelection(canvas, edit, action == Action::Cut);
}

void PatchTool::Perform(Canvas& canvas, const Editing& edit, Action action) {
    message.clear();
    if (action == Action::Deselect) {
        Cancel();
        selected_ = {};
        return;
    }
    try {
        if (action == Action::Apply) return Apply(canvas, edit);
        if (action == Action::Paste && !clipboard_.Empty()) Start(Mode::Paste, canvas.target);
        else if (mode_ == Mode::Select && Selected()) UseSelection(canvas, edit, action);
        Prepare(edit.map);
    } catch (const std::exception& error) {
        message = error.what();
    }
}

bool PatchTool::TransformKeys() {
    if (mode_ == Mode::Select) return false;
    if (Press(ImGuiKey_R)) options_.turns = (options_.turns + (ImGui::GetIO().KeyShift ? 3 : 1)) % 4;
    else if (Press(ImGuiKey_M)) options_.mirrorX = !options_.mirrorX;
    else if (Press(ImGuiKey_L)) locked_ = !locked_;
    else return false;
    Invalidate();
    return true;
}

bool PatchTool::Command(Canvas& canvas, const Editing& edit) {
    if (Press(ImGuiKey_C)) Perform(canvas, edit, Action::Copy);
    else if (Press(ImGuiKey_X)) Perform(canvas, edit, Action::Cut);
    else if (Press(ImGuiKey_V)) Perform(canvas, edit, Action::Paste);
    else return false;
    return true;
}

bool PatchTool::Keys(Canvas& canvas, const Editing& edit) {
    const auto& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return false;
    if (io.KeyCtrl || io.KeySuper) return Command(canvas, edit);
    if (io.KeyAlt) return false;
    if (Press(ImGuiKey_Delete) || Press(ImGuiKey_Backspace)) Perform(canvas, edit, Action::Clear);
    else if (Press(ImGuiKey_Enter)) Perform(canvas, edit, Action::Apply);
    else return TransformKeys();
    return true;
}

void PatchTool::Begin(Point at) {
    message.clear();
    const bool inside = mode_ == Mode::Select && Inside(selected_, at) && !ImGui::GetIO().KeyAlt;
    drag_ = Drag{at, mode_ == Mode::Select && !inside, inside};
}

void PatchTool::DragTo(const Land& map, Point at) {
    if (mode_ != Mode::Select) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    if (drag_ && drag_->selecting) {
        // Resizing starts inside an existing box. A stationary click leaves the corner in place.
        if (drag_->inside && !Moved(left)) return;
        box_ = SelectPatch(drag_->start, at);
        return;
    }
    if (drag_ && drag_->inside) {
        if (!Moved(left)) return;
        if (mode_ == Mode::Select) {
            move_ = CopyPatch(map, selected_);
            Start(Mode::Move, Centre(selected_));
        }
        at = Centre(selected_) + (at - drag_->start);
    }
    if (mode_ != Mode::Select && !locked_) Aim(at);
}

void PatchTool::Release(Canvas& canvas, const Editing& edit, bool valid) {
    const auto d = *drag_;
    drag_.reset();
    if (d.cancelled || !valid || !ImGui::IsMouseReleased(left)) return Cancel();
    if (d.selecting) selected_ = box_;
    else if (mode_ != Mode::Select) Apply(canvas, edit);
    box_ = {};
}

bool PatchTool::Dismiss() {
    if (ImGui::IsItemClicked(right)) dismiss_ = true;
    if (!ImGui::IsMouseReleased(right) || !dismiss_) return false;
    dismiss_ = false;
    return !Moved(right) && !drag_ && Escape();
}

bool PatchTool::Gesture(Canvas& canvas, const Editing& edit, std::optional<Point> hit) {
    if (!drag_ && hit && ImGui::IsItemClicked(left)) Begin(*hit);
    const bool owned = drag_.has_value() || Keys(canvas, edit);
    if (drag_ && Cancelled()) drag_->cancelled = true;
    if (hit && !(drag_ && drag_->cancelled)) DragTo(edit.map, *hit);
    Prepare(edit.map);
    if (drag_ && !ImGui::IsMouseDown(left)) Release(canvas, edit, hit.has_value());
    return owned;
}

bool PatchTool::Input(Canvas& canvas, const Editing& edit, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> hit) {
    try {
        if (Dismiss()) return true;
        if (hit && ImGui::IsItemHovered() && LeftAvailable()) hit = GridPoint(canvas, *hit);
        else hit.reset();
        std::optional<Point> fixed;
        if (hit && !drag_ && mode_ == Mode::Select) fixed = Surface{edit.map.terrain, view, pos, area}.ResizeAnchor(selected_, *hit);
        if (fixed && ImGui::IsItemClicked(left)) {
            box_ = selected_;
            drag_.emplace(*fixed, true, true);
            message.clear();
        }
        return Gesture(canvas, edit, hit);
    } catch (const std::exception& error) {
        Cancel();
        message = error.what();
        return true;
    }
}

void PatchTool::Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const {
    if (drag_ && drag_->cancelled) return;
    Surface surface{map.terrain, view, pos, area};
    const auto rect = drag_ && drag_->selecting ? box_ : selected_;
    if (mode_ == Mode::Select || preview_.Empty()) {
        surface.Grid(rect, mintLine);
        surface.Legend(rect, "Selection", mintLine);
        return;
    }
    if (mode_ == Mode::Paste && !Same(selected_, preview_.bounds)) surface.Grid(selected_, mintLine);
    surface.Elevations(options_, Payload(), preview_);
    if (mode_ == Mode::Move) surface.Grid(preview_.source, cutLine);
    const bool clipped = preview_.clipped || preview_.saturated;
    const auto tint = clipped ? cutLine : goldLine;
    surface.Grid(preview_.bounds, tint);
    surface.Legend(preview_.bounds, Caption(mode_, clipped), tint);
}
}  // namespace studio::land
