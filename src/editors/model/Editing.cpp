#include "Editor.h"

#include "assets/Dialog.h"
#include "model/Exchange.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace studio {
namespace {
constexpr SDL_DialogFileFilter obj{"Wavefront OBJ", "obj"};
constexpr SDL_DialogFileFilter bwm{"BW2 model", "bwm"};

std::filesystem::path Destination(const std::string& value, const char* extension) {
    auto output = Path(value);
    if (output.extension().empty()) output += extension;
    return output;
}

Point Rotated(Point value, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return {value.x * c + value.z * s, value.y, value.z * c - value.x * s};
}

// A packet may share vertices with another. Mark each slot once, including shared corners.
std::vector<bool> Affected(const Scene& scene, int selected) {
    std::vector<bool> affected(scene.vertices.size(), selected < 0);
    if (selected >= 0) {
        const auto& part = scene.parts.at(selected);
        for (unsigned i = 0; i < part.count; ++i) affected[scene.indices[part.first + i]] = true;
    }
    return affected;
}

Point Pivot(const std::vector<Vertex>& vertices, const std::vector<bool>& included) {
    Point total{};
    unsigned count{};
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (!included[i]) continue;
        total += vertices[i].position;
        ++count;
    }
    return count ? total * (1.0f / count) : Point{};
}
}  // namespace

void Editor::Edited() {
    notice_.clear();
    error_.clear();
    dirty_ = true;
    lastCopy_.clear();
}

void Editor::Save(SDL_Window* window) {
    action_ = Action::Save;
    dialog_ = Dialog::Save(window, bwm, Utf8(Path(scene_.title).stem()) + "_edited.bwm");
}

void Editor::Import(const std::string& source) {
    try {
        if (current_ < 0) throw std::runtime_error("Open a source BWM before importing the edited OBJ.");
        scene_ = ImportObj(scene_, view_.selection.level, Path(source), keepNormals_ ? ObjNormals::Keep : ObjNormals::Import);
        ResetTransform();
        Edited();
        view_.VerticesChanged();
        notice_ = "Imported " + source + "   /   Use Save BWM to write a new copy.";
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void Editor::PollEdit() {
    if (!dialog_.valid() || dialog_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        const auto selected = dialog_.get();
        if (selected.empty()) return;
        error_.clear();
        if (action_ == Action::Import) return Import(selected);
        if (action_ == Action::Save) {
            const auto output = Destination(selected, ".bwm");
            SaveBwmCopy(*files_.at(current_), scene_, output);
            dirty_ = false;
            lastCopy_ = Utf8(std::filesystem::absolute(output));
            notice_ = "Saved " + lastCopy_ + "   /   Use STUFF to package this copy.";
        } else {
            const auto output = Destination(selected, ".obj");
            ExportObj(scene_, view_.selection.level, view_.options.alignment, output);
            notice_ = "Exported " + Utf8(output) + " and Blender material files.";
        }
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void Editor::Blender(SDL_Window* window) {
    if (!ImGui::BeginPopup("Blender exchange")) return;
    Label("BLENDER  /  WAVEFRONT OBJ");
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 306);
    ImGui::Text("LOD %u  ·  All parts at this level", view_.selection.level);
    ImGui::TextUnformatted("Export one OBJ with a material library and the available diffuse maps.");
    if (ImGui::Button("Export OBJ", {306, 0})) {
        const auto name = Utf8(Path(scene_.title).stem()) + "_lod" + std::to_string(view_.selection.level) + ".obj";
        action_ = Action::Export;
        dialog_ = Dialog::Save(window, obj, name);
        ImGui::CloseCurrentPopup();
    }
    Rule();
    ImGui::TextUnformatted("Keep vertex order and triangles intact. In Blender, export only this object with Y up and -Z forward.");
    ImGui::TextUnformatted("Import positions and UVs onto this LOD. Material assignments stay unchanged.");
    ImGui::Checkbox("Keep BWM normals", &keepNormals_);
    Hint("Use this when Blender splits normals at a shared vertex. All existing shading normals will be kept.");
    if (ImGui::Button("Import edited OBJ", {306, 0})) {
        action_ = Action::Import;
        dialog_ = Dialog::Open(window, obj);
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
}

void Editor::Files(const Frame& frame) {
    const float start = ImGui::GetWindowWidth() - 571;
    ImGui::SameLine(start);
    ImGui::SetCursorPosY(12);
    const auto* file = current_ < 0 ? nullptr : files_.at(current_);
    ImGui::BeginDisabled(!file || dialog_.valid() || pending_.valid());
    if (ImGui::Button("Blender", {80, 32})) ImGui::OpenPopup("Blender exchange");
    Hint("Export this LOD or import its edited OBJ");
    Blender(frame.window);
    ImGui::SameLine(start + 88);
    ImGui::SetCursorPosY(12);
    if (dirty_) ImGui::PushStyleColor(ImGuiCol_Button, active);
    if (ImGui::Button("Save BWM", {96, 32})) Save(frame.window);
    if (dirty_) ImGui::PopStyleColor();
    Hint("Write geometry and attachment points to a new BWM copy  ·  Ctrl / Cmd + S");
    ImGui::EndDisabled();
    ImGui::SameLine(start + 192);
    ImGui::SetCursorPosY(12);
    archives_.Draw(frame.window, file, lastCopy_);
}

void Editor::Confirm() {
    if (switchAfterDiscard_ < 0 && openAfterDiscard_.empty()) return;
    ImGui::OpenPopup("Unsaved changes");
    if (!ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("Discard changes to this model?");
    if (ImGui::Button("Keep editing", {135, 0})) {
        switchAfterDiscard_ = -1;
        openAfterDiscard_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard", {110, 0})) {
        dirty_ = false;
        const int index = std::exchange(switchAfterDiscard_, -1);
        auto path = std::exchange(openAfterDiscard_, {});
        if (path.empty()) Set(index);
        else Open(path);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Editor::ResetTransform() {
    adjustment_ = {};
}

void Editor::ApplyTransform() {
    const auto& edit = adjustment_;
    const auto mask = Affected(scene_, edit.part);
    const Point move{edit.move[0], edit.move[1], edit.move[2]};
    const Point origin = Pivot(edit.before, mask);
    const float angle = edit.turn * std::numbers::pi_v<float> / 180;
    const auto center = scene_.Center();
    const float radius = scene_.radius;
    for (std::size_t i = 0; i < edit.before.size(); ++i) {
        if (!mask[i]) continue;
        const auto& original = edit.before[i];
        auto& result = scene_.vertices[i];
        result.position = Rotated(original.position - origin, angle) * edit.scale + origin + move;
        result.normal = Rotated(original.normal, angle);
        if (!edit.turn && edit.scale == 1) result.position = original.position + move;
    }
    scene_.Measure();
    view_.camera.pivotOffset += center - scene_.Center();
    view_.camera.zoom = std::clamp(view_.camera.zoom * scene_.radius / radius, 0.12f, 12.0f);
    view_.VerticesChanged();
    Edited();
}

void Editor::Transform() {
    const auto selected = view_.selection.selected;
    if (adjustment_.part != selected) {
        ResetTransform();
        adjustment_.part = selected;
        adjustment_.before = scene_.vertices;
    }
    Label("EDIT GEOMETRY");
    if (selected >= 0) {
        ImGui::TextWrapped("%s", scene_.parts[selected].name.c_str());
        if (ImGui::Button("Select whole model")) view_.selection.selected = -1;
    } else {
        ImGui::TextColored(mint, "Whole model  /  All LODs");
        ImGui::TextWrapped("Click a mesh to edit just that part.");
    }
    Rule();
    bool changed = false;
    const auto speed = scene_.radius * 0.001f;
    const char* labels[] = {"Move X", "Move Y", "Move Z"};
    for (unsigned i = 0; i < adjustment_.move.size(); ++i) {
        ImGui::SetNextItemWidth(-68);
        if (ImGui::DragFloat(labels[i], &adjustment_.move[i], speed, -10000, 10000, "%.4f", ImGuiSliderFlags_AlwaysClamp)) changed = true;
    }
    ImGui::SetNextItemWidth(-68);
    if (ImGui::DragFloat("Turn Y", &adjustment_.turn, 0.5f, -180, 180, "%.1f deg", ImGuiSliderFlags_AlwaysClamp)) changed = true;
    ImGui::SetNextItemWidth(-68);
    if (ImGui::DragFloat("Scale", &adjustment_.scale, 0.01f, 0.01f, 100, "%.3fx", ImGuiSliderFlags_AlwaysClamp)) changed = true;
    if (ImGui::Button("Reset transform", {-1, 0})) {
        adjustment_.move = {};
        adjustment_.turn = 0;
        adjustment_.scale = 1;
        changed = true;
    }
    if (changed) ApplyTransform();
    Rule();
    ImGui::TextWrapped("Shared vertices move together. Attachment points and footprint stay in place.");
    if (ImGui::Button("Reload original BWM", {-1, 0})) Set(current_);
}
}  // namespace studio
