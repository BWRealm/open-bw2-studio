#include "StudioBridge.h"
#include "MapEditor.h"
#include "assets/Dialog.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cstdio>
#include <limits>

namespace studio::land {
namespace {
using Mode = PatchTool::Mode;
using Rect = PatchTool::Rect;
constexpr SDL_DialogFileFilter terrainFilter{"Terrain height selection", "ter"};
constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
constexpr float spacing = sdk::gridStep, edge = sdk::lastVertex * spacing;

float Half() {
    return (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
}

bool Button(const char* text, bool enabled, float width = -1) {
    ImGui::BeginDisabled(!enabled);
    const auto pressed = ImGui::Button(text, {width, 0});
    ImGui::EndDisabled();
    return pressed;
}

void Metres(int cellsX, int cellsZ) {
    ImGui::Text("%.1f × %.1f m", cellsX * spacing, cellsZ * spacing);
    ImGui::TextDisabled("%d × %d samples", cellsX + 1, cellsZ + 1);
}

void Area(Rect r, Canvas& canvas, const Land& map, bool committed) {
    Label(committed ? "SELECTION" : "SELECTING", 14, mint);
    Metres(r.x1 - r.x0, r.z1 - r.z0);
    ImGui::TextDisabled("X   %.1f   –   %.1f", r.x0 * spacing, r.x1 * spacing);
    ImGui::TextDisabled("Z   %.1f   –   %.1f", r.z0 * spacing, r.z1 * spacing);
    if (!committed || !ImGui::Button("Focus selection", {-1, 0})) return;
    const auto x = (r.x0 + r.x1) * spacing / 2, z = (r.z0 + r.z1) * spacing / 2;
    const auto extent = std::max(r.x1 - r.x0, r.z1 - r.z0) * spacing;
    canvas.Focus({x, sdk::Elevation(map.terrain, x, z), z}, std::clamp(edge / std::max(extent, 1.f) * 0.65f, 1.f, 100.f));
}

// A small elevation swatch from the clipboard's original samples. Downsample for whole-map imports.
void Swatch(const LandPatch& clip) {
    const auto top = ImGui::GetCursorScreenPos();
    const float side = std::clamp(ImGui::GetContentRegionAvail().x - 150.f, 46.f, 86.f);
    const float scale = side / std::max(clip.width, clip.depth);
    const float width = std::max(1.f, scale * clip.width), height = std::max(1.f, scale * clip.depth);
    const ImVec2 origin{top.x + (side - width) / 2, top.y + (side - height) / 2};
    const int cols = std::min(clip.width, 36), rows = std::min(clip.depth, 36);
    auto& draw = *ImGui::GetWindowDrawList();
    draw.AddRectFilled(top, {top.x + side, top.y + side}, IM_COL32(8, 18, 26, 255), 3);
    const auto range = clip.peak - clip.base;
    const float factor = range > 0 ? 1.f / range : 0.f, base = factor ? 0.f : 0.5f;
    for (int j = 0; j < rows; ++j) {
        const int row = j * (clip.depth - 1) / std::max(1, rows - 1);
        for (int i = 0; i < cols; ++i) {
            const auto y = clip.heights[row * clip.width + (cols - 1 - i) * (clip.width - 1) / std::max(1, cols - 1)];
            const auto t = (y - clip.base) * factor + base;
            const auto rgb = ImGui::ColorConvertFloat4ToU32(ImVec4(0.06f + 0.51f * t, 0.19f + 0.71f * t, 0.29f + 0.48f * t, 1));
            const ImVec2 a(origin.x + width * i / cols, origin.y + height * j / rows);
            const ImVec2 b(origin.x + width * (i + 1) / cols, origin.y + height * (j + 1) / rows);
            draw.AddRectFilled(a, b, rgb);
        }
    }
    ImGui::Dummy({side, side});
    Hint("Source height range. Lighter areas are higher.");
}

bool Percent(const char* name, float& value, float low) {
    float percent = value * 100;
    if (!ImGui::SliderFloat(name, &percent, low, 400, "%.0f%%", clamp)) return false;
    value = percent * 0.01f;
    return true;
}

void Problem(const std::string& message) {
    if (message.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, warning);
    ImGui::TextWrapped("%s", message.c_str());
    ImGui::PopStyleColor();
}
}  // namespace

void MapEditor::PatchImports(SDL_Window* window) {
    if (ImGui::Button("Larger terrain...", {-1, 0})) openHeights_ = true;
    const auto side = std::to_string(sdk::resolution);
    Hint("Move a " + side + " x " + side + " region over a larger 16-bit height workspace.");
    if (ImGui::Button("Import TER...", {-1, 0})) {
        action_ = Action::ImportPatch;
        save_ = Dialog::Open(window, terrainFilter);
    }
    Hint(patch_.Selected() ? "Read the same selected coordinates from another TER." : "Load an entire TER into the height clipboard.");
}

void MapEditor::PatchPanel(SDL_Window* window) {
    const Canvas::PatchEditing edit{doc_->map, sculpt_, patch_};
    const bool moving = patch_.Moving();
    if (moving) ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.94f);
    ImGui::BeginDisabled(Busy() || moving || change_ || sculpt_.Active());
    if (ImGui::Button(ShortBackLabel(), {Half(), 0})) ChooseTool(Tool::Library);
    ImGui::SameLine();
    if (ImGui::Button("Sculpt", {-1, 0})) ChooseTool(Tool::Sculpt);
    Rule();
    Label(sculpt_.Dirty() ? "TERRAIN PATCH   *" : "TERRAIN PATCH", 15, mint);
    patch_.Options(canvas_, edit);
    Rule();
    PatchImports(window);
    if (ImGui::Button("Save map folder...", {-1, 0})) SaveMapDialog();
    Hint("Save committed terrain and scene edits to a new project.");
    ImGui::EndDisabled();
    if (moving) ImGui::PopStyleVar();
    Problem(patch_.message);
}

void MapEditor::PatchProperties() {
    const bool moving = patch_.Moving();
    if (moving) ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.94f);
    ImGui::BeginDisabled(Busy() || moving || change_ || sculpt_.Active());
    patch_.Properties(canvas_, {doc_->map, sculpt_, patch_});
    ImGui::EndDisabled();
    if (moving) ImGui::PopStyleVar();
}

void PatchTool::SelectionButtons(Canvas& canvas, const Editing& edit) {
    const auto half = Half();
    ImGui::TextWrapped("Drag to select. Drag a corner to resize or the inside to move. Alt-drag starts a new box.");
    if (Button("Copy", Selected(), half)) Perform(canvas, edit, Action::Copy);
    Hint("Copy the selection and preview a new placement. Ctrl/Cmd+C");
    ImGui::SameLine();
    if (Button("Cut", Selected())) Perform(canvas, edit, Action::Cut);
    Hint("Copy, then clear the selection now. Undo restores the original heights. Ctrl/Cmd+X");
    if (Button("Move", Selected(), half)) Perform(canvas, edit, Action::Move);
    Hint("Move and clear in a single undo step.");
    ImGui::SameLine();
    if (Button("Paste", !clipboard_.Empty())) Perform(canvas, edit, Action::Paste);
    Hint("Use the last copied or imported heights. Ctrl/Cmd+V");
    if (Button("Clear heights", Selected(), half)) Perform(canvas, edit, Action::Clear);
    Hint("Set the selected terrain to the clear height. Delete");
    ImGui::SameLine();
    if (Button("Deselect", Selected())) Perform(canvas, edit, Action::Deselect);
}

void PatchTool::ClearSettings(const Land& map) {
    Label("CLEAR HEIGHT");
    ImGui::SetNextItemWidth(-1);
    const auto limit = sdk::HeightScale(map.terrain) * std::numeric_limits<std::uint16_t>::max();
    if (ImGui::DragFloat("##clear", &clearHeight_, 0.25f, 0, limit, "%.2f m", clamp)) Invalidate();
    Hint("Cut, Clear heights and Move use this elevation for the original area.");
    if (ImGui::Button("Zero", {Half(), 0})) {
        clearHeight_ = 0;
        Invalidate();
    }
    ImGui::SameLine();
    if (ImGui::Button("Water level", {-1, 0})) {
        clearHeight_ = std::clamp(sdk::SeaLevel(map.terrain), 0.f, limit);
        Invalidate();
    }
}

void PatchTool::PlacementButtons(Canvas& canvas, const Editing& edit) {
    const bool move = mode_ == Mode::Move;
    Label(move ? "MOVE PREVIEW" : "PASTE PREVIEW", 14);
    ImGui::TextWrapped("Click to place. Press L to lock the centre. Right-click or Escape cancels the preview.");
    ImGui::BeginDisabled(preview_.Empty());
    if (Choice("Apply", true, Half())) Perform(canvas, edit, Action::Apply);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {-1, 0})) Cancel();
    if (preview_.clipped) Problem("Only the portion inside the map will be placed.");
    if (preview_.saturated) Problem("Some elevations reach the terrain height limit.");
    if (move && preview_.clipped) Problem("Moving still clears the full source area.");
}

void PatchTool::Options(Canvas& canvas, const Editing& edit) {
    if (mode_ == Mode::Select) SelectionButtons(canvas, edit);
    else PlacementButtons(canvas, edit);
    Rule();
    if (mode_ != Mode::Paste) ClearSettings(edit.map);
    Label("FEATHER");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##feather", &options_.feather, 0, 150, "%.1f m", clamp)) Invalidate();
    Hint("Blend the outer edge into the surrounding terrain. Zero keeps a hard border.");
    Rule();
    canvas.GridControl();
    if (ImGui::Checkbox("Show water", &canvas.visible[Index(Layer::Water)])) canvas.dirty = true;
    ImGui::TextWrapped("Heights only. Paint new land in Sculpt and review objects and routes.");
}

void PatchTool::TransformControls(const Ground& ground) {
    const auto half = Half();
    Label("TRANSFORM");
    if (ImGui::Button("Rotate left", {half, 0})) {
        options_.turns = (options_.turns + 3) % 4;
        Invalidate();
    }
    Hint("Rotate 90 degrees counterclockwise. Shift+R");
    ImGui::SameLine();
    if (ImGui::Button("Rotate right", {-1, 0})) {
        options_.turns = (options_.turns + 1) % 4;
        Invalidate();
    }
    Hint("Rotate 90 degrees clockwise. R");
    if (Choice("Mirror X", options_.mirrorX, half)) {
        options_.mirrorX = !options_.mirrorX;
        Invalidate();
    }
    Hint("Flip the source along X before rotating. M");
    ImGui::SameLine();
    if (Choice("Mirror Z", options_.mirrorZ, -1)) {
        options_.mirrorZ = !options_.mirrorZ;
        Invalidate();
    }
    Hint("Flip the source along Z before rotating.");
    ImGui::PushItemWidth(-1);
    Label("FOOTPRINT SCALE");
    if (Percent("##size", options_.scale, 1)) Invalidate();
    Label("HEIGHT SCALE");
    if (Percent("##relief", options_.heightScale, 0)) Invalidate();
    Hint("Scale height differences above the lowest point.");
    Label("HEIGHT OFFSET");
    const auto limit = sdk::HeightScale(ground) * std::numeric_limits<std::uint16_t>::max();
    if (ImGui::DragFloat("##offset", &options_.offset, 0.25f, -limit, limit, "%.2f m", clamp)) Invalidate();
    ImGui::PopItemWidth();
    if (ImGui::Checkbox("Relative to ground", &options_.relative)) Invalidate();
    Hint("Anchor the lowest copied sample to the terrain under the centre.");
    if (ImGui::Button("Reset transform", {-1, 0})) {
        const auto fixed = locked_;
        Start(mode_, options_.centre);
        locked_ = fixed;
    }
}

void PatchTool::PositionControls(Canvas& canvas) {
    Label("CENTRE   X / Z");
    float coords[]{options_.centre.x, options_.centre.z};
    ImGui::SetNextItemWidth(-1);
    if (ImGui::DragFloat2("##centre", coords, spacing, 0, edge, "%.2f", clamp)) {
        Aim({coords[0], 0, coords[1]});
        locked_ = true;
    }
    Hint("Type or drag world coordinates to lock the centre.");
    ImGui::Checkbox("Lock centre", &locked_);
    Hint("Keep the placement still while navigating. L");
    ImGui::SameLine();
    if (Button("To pin", canvas.pin.has_value())) {
        Aim(*canvas.pin);
        locked_ = true;
    }
    Hint("Shift-click the terrain to place a pin.");
}

void PatchTool::ClipboardInfo() const {
    Label("HEIGHT CLIPBOARD");
    if (clipboard_.Empty()) return ImGui::TextWrapped("Copy or import part of a terrain, then paste it here or on another map.");
    const bool beside = ImGui::GetContentRegionAvail().x >= 195;
    Swatch(clipboard_);
    if (beside) ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextWrapped("%s", source_.c_str());
    Metres(clipboard_.width - 1, clipboard_.depth - 1);
    ImGui::TextDisabled("%.2f – %.2f m high", clipboard_.base, clipboard_.peak);
    ImGui::EndGroup();
    Hint("Heights remain available when you open another map.");
}

void PatchTool::PreviewInfo() const {
    Label("PLACEMENT", 14, mint);
    if (preview_.Empty()) return;
    Metres(preview_.bounds.x1 - preview_.bounds.x0, preview_.bounds.z1 - preview_.bounds.z0);
    ImGui::TextDisabled("%d°   /   %zu changes", options_.turns * 90, preview_.changes);
}

void PatchTool::Properties(Canvas& canvas, const Editing& edit) {
    if (mode_ != Mode::Select) {
        PreviewInfo();
        Rule();
        TransformControls(edit.map.terrain);
        Rule();
        PositionControls(canvas);
    } else {
        Label("NAVIGATOR");
        canvas.Navigator(edit.map);
        const bool drawing = drag_ && drag_->selecting;
        if (Selected() || drawing) {
            Rule();
            Area(drawing ? box_ : selected_, canvas, edit.map, !drawing);
        }
    }
    Rule();
    ClipboardInfo();
}
}  // namespace studio::land
