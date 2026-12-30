#include "StudioBridge.h"
#include "MapEditor.h"
#include "assets/Dialog.h"
#include "assets/Output.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
using Mode = WalkTool::Mode;
using Edit = WalkTool::Edit;

void Toggle(WalkTool& tool, Mode action, const char* text, float width = -1) {
    if (Choice(text, tool.mode == action, width)) tool.Choose(action);
}

void Modes(WalkTool& tool, WalkData& walk) {
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
    Toggle(tool, Mode::Select, "Select points");
    Toggle(tool, Mode::Add, "Add area", half);
    ImGui::SameLine();
    Toggle(tool, Mode::Cut, "Cut out");
    if (tool.Drawing()) {
        ImGui::TextWrapped("Click corners. Close at the first point or press Enter. Esc cancels.");
        ImGui::BeginDisabled(tool.draft.size() < 3);
        if (ImGui::Button("Finish", {half, 0})) tool.Finish(walk, tool.mode == Mode::Cut);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", {-1, 0})) tool.Choose(Mode::Select);
        return;
    }
    ImGui::BeginDisabled(tool.selection.empty());
    Toggle(tool, Mode::Move, "Move", half);
    ImGui::SameLine();
    Toggle(tool, Mode::Rotate, "Rotate");
    Toggle(tool, Mode::Scale, "Scale");
    ImGui::EndDisabled();
    ImGui::TextWrapped("Drag a point or box-select a group. Hold M, R or S and drag to transform.");
}

void MovementPanel(WalkTool& tool) {
    Label("MOVEMENT PREVIEW");
    const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * .4f;
    if (Choice("People", !tool.largeUnits, width)) {
        tool.largeUnits = false;
        tool.Rebuild();
    }
    ImGui::SameLine();
    if (Choice("Creature / army", tool.largeUnits, -1)) {
        tool.largeUnits = true;
        tool.Rebuild();
    }
    ImGui::Checkbox("Tint blocked ground", &tool.shade);
    if (tool.largeUnits) {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderFloat("##body", &tool.bodyRadius, 0, 15, "Body radius   %.1f m", ImGuiSliderFlags_AlwaysClamp)) tool.Rebuild();
        if (ImGui::Button("Rebuild obstacles", {-1, 0})) tool.Rebuild();
        ImGui::TextWrapped("Red cells are closed. Orange shows obstacle clearance. Play adds this check to creature movement.");
        if (!tool.obstacles) return;
        ImGui::TextDisabled("%zu closed  /  %zu edges", tool.obstacles->blocked, tool.obstacles->edges);
    } else ImGui::TextWrapped("Green marks blocked ground. Add areas or cut holes to edit the shared walk file.");
    ImGui::TextDisabled("Both previews use one walk file.");
}

void TracePanel(WalkTool& tool, Land& map) {
    if (!ImGui::CollapsingHeader("Trace dry land")) return;
    ImGui::TextWrapped("Draft boundaries from terrain height and slope. Check coastlines and paths after tracing.");
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##slope", &tool.slope, 1, 85, "Slope limit   %.0f°", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##shore", &tool.clearance, 0, 20, "Above water   %.1f m", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::Button("Trace terrain...", {-1, 0})) ImGui::OpenPopup("Trace walkable land");
    if (!ImGui::BeginPopupModal("Trace walkable land", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::Text("Replace %zu contours with a terrain estimate?", map.walk.contours.size());
    ImGui::TextDisabled("Buildings and bridges need manual review. You can undo this edit.");
    if (ImGui::Button("Trace and replace", {165, 0})) {
        tool.Island(map, tool.slope, tool.clearance);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {96, 0})) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Contours(WalkTool& tool, const WalkData& walk) {
    Label("CONTOURS");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%zu", walk.contours.size());
    if (walk.contours.empty()) return ImGui::TextWrapped("Choose Add area to outline a walkable region or trace dry land.");
    ImGui::BeginChild("Walk contours", {0, std::max(120.f, ImGui::GetContentRegionAvail().y)});
    const auto current = tool.Active();
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(walk.contours.size()));
    while (clip.Step()) {
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            const auto index = static_cast<std::size_t>(i);
            const auto& ring = walk.contours[index];
            const auto name = std::string(ring.external ? "Area " : "Hole ") + std::to_string(ring.id) + "    ·    " + std::to_string(ring.points.size());
            if (ImGui::Selectable(name.c_str(), current && current->contour == index)) tool.Select(walk, index);
        }
    }
    ImGui::EndChild();
}

void Focus(Canvas& canvas, const Land& map, const WalkTool::Selection& selection) {
    Point centre{};
    for (auto [i, j] : selection) centre = centre + map.walk.contours.at(i).points.at(j);
    centre = centre * (1.f / float(selection.size()));
    float radius = 1;
    for (auto [i, j] : selection) radius = std::max(radius, sdk::PlanarDistance(centre, map.walk.contours.at(i).points.at(j)));
    centre.y = sdk::Elevation(map.terrain, centre.x, centre.z);
    canvas.Focus(centre, std::clamp(map.scene.radius * 0.6f / radius, 1.f, 40.f));
    canvas.Top();
}

void SelectionPanel(Canvas& canvas, WalkTool& tool, Land& map, WalkHandle h) {
    auto& walk = map.walk;
    const auto& ring = walk.contours.at(h.contour);
    Label("SELECTION");
    ImGui::TextColored(mint, "%zu points", tool.selection.size());
    if (ImGui::Button("Frame selection", {-1, 0})) Focus(canvas, map, tool.selection);
    if (tool.selection.size() == 1) {
        const auto point = ring.points.at(h.point);
        float coords[] = {point.x, point.z};
        Label("X / Z   ·   METRES");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputFloat2("##coords", coords, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue))
            return tool.Coordinate(walk, h, {coords[0], 0, coords[1]});
        Hint("Press Enter to move this point.");
    }
    if (tool.selection.rbegin()->first == h.contour) {
        auto external = ring.external;
        if (ImGui::Checkbox("Walkable area", &external)) return tool.SetExternal(walk, h.contour, external);
        if (ImGui::Button("Select contour", {-1, 0})) tool.Select(walk, h.contour);
    }
    if (ImGui::Button("Subdivide   T", {-1, 0})) return tool.Apply(walk, Edit::Split);
    Hint("Insert midpoints between consecutive selected vertices.");
    if (ImGui::Button("Thin   Ctrl + T", {-1, 0})) return tool.Apply(walk, Edit::Thin);
    if (ImGui::Button("Delete selection", {-1, 0})) tool.Apply(walk, Edit::Delete);
}
}  // namespace

void MapEditor::WalkFile(const std::string& file) {
    try {
        auto& walk = doc_->map.walk;
        auto path = Path(file);
        if (action_ == Action::ImportWalk) {
            Asset asset;
            asset.source = path;
            const auto input = asset.Read();
            walk_.Import(walk, input.data);
            return;
        }
        if (Key(Utf8(path.extension())) != ".xml") path += ".xml";
        const auto bytes = WalkCopy(walk);
        if (bytes.empty()) throw std::runtime_error("Draw a walkable area before exporting.");
        WriteNewFile(path, bytes);
        status_ = "Saved navigation   /   " + Utf8(path);
    } catch (const std::exception& error) {
        walk_.message = error.what();
    }
}

void MapEditor::WalkExchange(SDL_Window* window) {
    constexpr SDL_DialogFileFilter xml{"Navigation contours", "xml"};
    if (!ImGui::CollapsingHeader("Navigation XML")) return;
    ImGui::BeginDisabled(!walk_.draft.empty());
    if (ImGui::Button("Import XML...", {-1, 0})) {
        action_ = Action::ImportWalk;
        save_ = Dialog::Open(window, xml);
    }
    Hint("Replace contours in the editor. Undo restores the previous set.");
    if (ImGui::Button("Export XML copy...", {-1, 0})) {
        action_ = Action::ExportWalk;
        save_ = Dialog::Save(window, xml, doc_->map.scene.title + "_walk.xml");
    }
    Hint("Save only navigation. Use Save map folder to keep all edits together.");
    ImGui::EndDisabled();
}

void MapEditor::WalkPanel(SDL_Window* window) {
    auto& map = doc_->map;
    if (ImGui::Button(BackLabel(), {-1, 0})) return ChooseTool(Tool::Library);
    Rule();
    Label(walk_.history.Dirty() ? "NAVIGATION   *" : "NAVIGATION", 15, mint);
    if (!map.walk.error.empty()) return ImGui::TextWrapped("%s", map.walk.error.c_str());
    ImGui::BeginDisabled(Busy() || walk_.Moving() || change_);
    Modes(walk_, map.walk);
    Rule();
    MovementPanel(walk_);
    Hint("The same contours feed both previews. Terrain only. Live objects and fire can further restrict travel.");
    if (ImGui::Button("Top view", {-1, 0})) canvas_.Top();
    if (!canvas_.options.textures || canvas_.options.shading != Shading::Solid)
        ImGui::TextWrapped("Enable solid textured terrain to see the blocked ground tint.");
    canvas_.GridControl();
    Rule();
    TracePanel(walk_, map);
    WalkExchange(window);
    if (ImGui::Button("Save map folder...", {-1, 0})) SaveMapDialog();
    ImGui::EndDisabled();
    if (!walk_.message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, warning);
        ImGui::TextWrapped("%s", walk_.message.c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::CollapsingHeader("Shortcuts")) {
        ImGui::TextWrapped("Shift adds points. Ctrl removes points. Ctrl + right drag removes a group.");
        ImGui::TextWrapped("Right-click to start or finish an area. Ctrl + right-click finishes a cut. Backspace removes the last corner.");
    }
}

void MapEditor::WalkProperties() {
    auto& map = doc_->map;
    ImGui::BeginDisabled(Busy() || walk_.Moving() || change_);
    if (auto handle = walk_.Active()) SelectionPanel(canvas_, walk_, map, *handle);
    else {
        Label("NAVIGATOR");
        canvas_.Navigator(map);
    }
    Rule();
    if (walk_.Drawing()) ImGui::TextColored(mint, "%zu corners", walk_.draft.size());
    if (walk_.cursor) {
        const auto p = *walk_.cursor;
        ImGui::Text("X %.1f    Z %.1f", p.x, p.z);
        const auto row = [](const char* name, bool ok) {
            ImGui::TextColored(ok ? mint : warning, "%s    %s", name, ok ? "Open" : "Blocked");
        };
        row("People", Walkable(map.walk, p));
        if (walk_.largeUnits && walk_.obstacles) row("Creature / army", walk_.obstacles->Clear(p, walk_.bodyRadius));
    }
    ImGui::BeginDisabled(walk_.Drawing() && !walk_.draft.empty());
    Contours(walk_, map.walk);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
}
}  // namespace studio::land
