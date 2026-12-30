#include "MapEditor.h"
#include "rendering/Widgets.h"

#include <algorithm>

namespace studio::land {
void MapEditor::WorkspaceToggle() {
    if (!doc_ || ImGui::GetWindowWidth() < 1030) return;
    ImGui::SameLine(458);
    ImGui::SetCursorPosY(12);
    ImGui::BeginDisabled(Busy() || canvas_.Moving());
    if (ImGui::Button(scripts_.visible ? "Map only" : "Map + script", {114, 32})) {
        ShowChallenge(!scripts_.visible);
    }
    Hint("Keep the map, tools and Challenge source open together.");
    ImGui::EndDisabled();
}

void MapEditor::WorkspaceBar() {
    constexpr const char* modes[] = {"Script points", "Sculpt", "Objects", "Roads", "Walls", "Navigation", "Terrain patch", "Forests"};
    const auto width = ImGui::GetContentRegionAvail().x;
    ImGui::BeginDisabled(Busy() || canvas_.Moving());
    ImGui::SetNextItemWidth(std::min(width - 94, 156.f));
    if (ImGui::BeginCombo("##mapMode", modes[static_cast<int>(tool_)])) {
        for (std::size_t i = 0; i < std::size(modes); ++i) {
            const auto tool = static_cast<Tool>(i);
            if (!ImGui::Selectable(modes[i], tool == tool_)) continue;
            ChooseTool(tool);
            if (tool == Tool::Library) showMarkers_ = true;
        }
        ImGui::EndCombo();
    }
    Hint("Choose Script points to move source literals. Other tools edit the map beside your code.");
    ImGui::SameLine();
    if (ImGui::Checkbox("Markers", &showMarkers_)) markers_.Cancel();
    Hint("Show source positions and saved pins. Choose Script points to edit them.");
    if (width > 385) {
        ImGui::SameLine();
        ImGui::TextDisabled("%zu positions", scripts_.Source().source.positions.size());
    }
    ImGui::EndDisabled();
}

void MapEditor::ToolControls(const Frame& frame) {
    if (tool_ == Tool::Sculpt) BrushPanel(frame);
    else if (tool_ == Tool::Patch) PatchPanel(frame.window);
    else if (tool_ == Tool::Roads) RoadPanel();
    else if (tool_ == Tool::Walls) WallPanel();
    else if (tool_ == Tool::Walk) WalkPanel(frame.window);
    else if (tool_ == Tool::Objects) ObjectPanel();
    else if (tool_ == Tool::Forest) ForestPanel();
}

void MapEditor::WorkspaceDock(const Frame& frame) {
    if (!WithTools()) return;
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * .5f;
    if (Choice("Tools", !showDetails_, half)) showDetails_ = false;
    ImGui::SameLine();
    if (Choice("Details", showDetails_, half)) showDetails_ = true;
    Rule();
    ImGui::BeginChild(showDetails_ ? "Properties" : "Controls");
    if (showDetails_) ToolProperties();
    else ToolControls(frame);
    ImGui::EndChild();
}

void MapEditor::InsertActions(Point pin) {
    if (ImGui::GetContentRegionAvail().x < 205) return;
    ImGui::SameLine();
    if (ImGui::Button("Insert XZ")) scripts_.InsertPin(pin, false);
    Hint("Insert the pinned pair at the caret or replace the selection.");
    ImGui::SameLine();
    if (ImGui::Button("Insert XYZ")) scripts_.InsertPin(pin, true);
    Hint("Include the height of the pin.");
}

void MapEditor::SourcePoint() {
    const auto& item = doc_->map.objects.at(canvas_.selected);
    ImGui::TextColored(mint, "Object   %s", ChallengePosition(item.at, true).c_str());
    ImGui::SameLine();
    if (ImGui::Button("Pin object")) canvas_.pin = item.at;
    InsertActions(item.at);
}

void MapEditor::WorkspaceStatus() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 3});
    if (canvas_.selected >= 0 && static_cast<std::size_t>(canvas_.selected) < doc_->map.objects.size() && !Busy()) SourcePoint();
    else if (WithTools()) Label("Shift + click   Pin a coordinate     /     Script points   Edit positions     /     F6   Toggle map");
    else Label("Shift + click   Pin a location     /     Click a marker   Find its line     /     Drag   Move it     /     F6   Toggle map");
    ImGui::PopStyleVar();
}
}  // namespace studio::land
