#include "PointsPanel.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cstdio>

namespace studio {
void PointsPanel::Reset(const Scene& scene) {
    original_ = scene.markers;
    selected_ = original_.empty() ? -1 : 0;
}

bool PointsPanel::Manage(Scene& scene, Viewport& view) {
    auto& items = scene.markers;
    bool changed = false;
    const auto width = (ImGui::GetContentRegionAvail().x - 16) / 3;
    if (ImGui::Button("Add", {width, 0})) {
        items.push_back({"Point_" + std::to_string(items.size() + 1), scene.Center()});
        selected_ = static_cast<int>(items.size()) - 1;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(selected_ < 0);
    if (ImGui::Button("Copy", {width, 0})) {
        auto copy = items.at(selected_);
        copy.name = copy.name.substr(0, 240) + "_copy";
        selected_ = static_cast<int>(items.size());
        items.push_back(std::move(copy));
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete", {width, 0})) {
        items.erase(items.begin() + selected_);
        selected_ = std::min(selected_, static_cast<int>(items.size()) - 1);
        changed = true;
    }
    ImGui::EndDisabled();
    if (changed) view.markers = true;
    return changed;
}

bool PointsPanel::Edit(Scene& scene, Viewport& view) {
    auto& point = scene.markers.at(selected_);
    char name[256];
    std::snprintf(name, sizeof(name), "%s", point.name.c_str());
    ImGui::PushID(selected_);
    ImGui::SetNextItemWidth(-1);
    bool edited = ImGui::InputTextWithHint("##name", "Attachment name", name, sizeof(name));
    if (edited) point.name = name;
    if (point.name.empty()) ImGui::TextColored(warning, "Enter a name to save.");
    const float speed = scene.radius * 0.001f;
    for (auto [axis, value] : {std::pair{"X", &point.position.x}, {"Y", &point.position.y}, {"Z", &point.position.z}}) {
        ImGui::SetNextItemWidth(-26);
        if (ImGui::DragFloat(axis, value, speed, 0, 0, "%.4f")) edited = true;
    }
    ImGui::PopID();
    if (ImGui::Button("Focus")) {
        view.camera.pivotOffset = point.position - scene.Center();
        view.camera.panX = view.camera.panY = 0;
        view.markers = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(point.record >= original_.size());
    if (ImGui::Button("Restore point")) {
        point = original_[point.record];
        edited = true;
    }
    ImGui::EndDisabled();
    if (edited) view.markers = true;
    return edited;
}

bool PointsPanel::Draw(Scene& scene, Viewport& view) {
    if (selected_ >= static_cast<int>(scene.markers.size())) selected_ = -1;
    ImGui::Checkbox("Show labels", &view.markers);
    ImGui::SameLine();
    ImGui::TextColored(mint, "%zu points", scene.markers.size());
    ImGui::BeginChild("Points list", {0, std::clamp(ImGui::GetContentRegionAvail().y - 275, 70.0f, 240.0f)});
    for (std::size_t i = 0; i < scene.markers.size(); ++i) {
        const auto& marker = scene.markers[i];
        const std::string label = std::to_string(i + 1) + "   " + (marker.name.empty() ? "(unnamed)" : marker.name);
        if (ImGui::Selectable(label.c_str(), selected_ == static_cast<int>(i))) {
            selected_ = static_cast<int>(i);
            view.markers = true;
        }
    }
    ImGui::EndChild();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 4});
    bool changed = Manage(scene, view);
    if (selected_ >= 0 && Edit(scene, view)) changed = true;
    if (ImGui::Button("Restore all points", {-1, 0})) {
        scene.markers = original_;
        selected_ = original_.empty() ? -1 : 0;
        changed = true;
    }
    ImGui::PopStyleVar();
    ImGui::TextWrapped("Scripts can refer to points by name. Save a BWM copy to keep edits.");
    return changed;
}
}  // namespace studio
