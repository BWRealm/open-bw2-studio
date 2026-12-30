#include "StudioBridge.h"
#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
constexpr float edge = sdk::gridStep * sdk::lastVertex;

bool InBounds(Point p) {
    return p.x >= 0 && p.x < edge && p.z >= 0 && p.z < edge;
}

void Field(const char* title, float& value) {
    ImGui::SetNextItemWidth(118);
    ImGui::InputFloat(title, &value, 0, 0, "%.3f");
}
}  // namespace

void ScriptPane::StorePin(const Canvas& canvas) {
    if (!canvas.pin) {
        ImGui::TextDisabled("Shift + click the map to pick a position.");
        return;
    }
    const auto point = *canvas.pin;
    ImGui::Text("Current pin    %s", ChallengePosition(point, true).c_str());
    ImGui::SetNextItemWidth(-128);
    ImGui::InputTextWithHint("##pinName", "Pin name", &pinName_);
    ImGui::SameLine();
    if (ImGui::Button("Store pin")) {
        Doc().AddBookmark(pinName_, point.x, point.y, point.z);
        bookmark_ = Doc().source.bookmarks.size() - 1;
        pinMessage_ = "Stored. Use Recall to return to this point.";
        SourceChanged();
    }
}

void ScriptPane::BookmarkActions(Canvas& canvas) {
    const auto& pins = Doc().source.bookmarks;
    if (pins.empty()) return ImGui::TextDisabled("No pins stored in this file.");
    bookmark_ = std::min(bookmark_, pins.size() - 1);
    const auto label = [&](std::size_t i) { return std::to_string(i + 1) + "   " + std::string(Doc().BookmarkName(i)); };
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##storedPins", label(bookmark_).c_str())) {
        for (std::size_t i = 0; i < pins.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(label(i).c_str(), i == bookmark_)) bookmark_ = i;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    const auto& pin = pins[bookmark_];
    const Point point{pin.x, pin.y, pin.z};
    ImGui::Text("Stored pin    %s", ChallengePosition(point, true).c_str());
    ImGui::BeginDisabled(!InBounds(point));
    if (ImGui::Button("Recall")) {
        canvas.pin = point;
        canvas.Focus(point, 35);
        hidden = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    Hint("Focus the map here. Use pin can then move the selected marker or camera.");
    ImGui::SameLine();
    const bool xyz = ImGui::Button("Copy XYZ");
    ImGui::SameLine();
    if (ImGui::Button("Copy XZ") || xyz) {
        pinMessage_ = SDL_SetClipboardText(ChallengePosition(point, xyz).c_str()) ? "Copied." : SDL_GetError();
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove")) {
        Doc().RemoveBookmark(bookmark_);
        SourceChanged();
        pinMessage_ = "Pin removed. Undo edit restores it.";
    }
}

void ScriptPane::Bookmarks(Canvas& canvas) {
    if (ImGui::Button("Pins...")) {
        pinMessage_.clear();
        pinName_.clear();
        ImGui::OpenPopup("Map pins");
    }
    Hint("Name and reuse points in this file");
    ImGui::SetNextWindowSize({480, 0}, ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Map pins", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("Stored pins are comments at the end of the current script. Save the source to keep them.");
    try {
        StorePin(canvas);
        ImGui::Separator();
        BookmarkActions(canvas);
    } catch (const std::exception& error) {
        pinMessage_ = error.what();
    }
    if (!pinMessage_.empty()) ImGui::TextWrapped("%s", pinMessage_.c_str());
    if (ImGui::Button("Done") || (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void ScriptPane::PinFields(Canvas& canvas, const Ground& terrain, bool triple) {
    ImGui::BeginDisabled(!canvas.pin);
    if (ImGui::Button("From pin")) {
        picked_ = *canvas.pin;
        elevation_ = 0;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("From map centre")) picked_ = canvas.target;
    Hint("Use the centre of the visible map");
    ImGui::SameLine();
    ImGui::BeginDisabled(!InBounds(picked_));
    if (ImGui::Button("Snap to grid")) {
        const auto snap = [](float v) { return std::round(v / sdk::gridStep) * sdk::gridStep; };
        picked_.x = snap(picked_.x);
        picked_.z = snap(picked_.z);
    }
    ImGui::EndDisabled();
    Field("X", picked_.x);
    ImGui::SameLine();
    Field("Z", picked_.z);
    if (!InBounds(picked_)) return ImGui::TextColored(warning, "X and Z must be between 0 and %.1f (exclusive).", edge);
    const auto ground = sdk::Elevation(terrain, picked_.x, picked_.z);
    const auto water = sdk::SeaLevel(terrain);
    ImGui::TextColored(ground < water ? warning : muted, "Ground %.3f m   /   Water %.3f m", ground, water);
    if (!triple) {
        picked_.y = ground;
        return ImGui::TextDisabled("The script keeps X and Z only. The pin uses ground height.");
    }
    ImGui::SetNextItemWidth(170);
    ImGui::Combo("Height", &elevation_, "Manual\0Ground + offset\0Water + offset\0Keep original\0");
    if (elevation_ == 0) Field("Y", picked_.y);
    else if (elevation_ == 3) picked_.y = Doc().source.positions[selected_].y;
    else {
        Field("Offset", heightOffset_);
        picked_.y = (elevation_ == 1 ? ground : water) + heightOffset_;
    }
}

void ScriptPane::PinSettings(Canvas& canvas, const Ground& terrain) {
    const auto pos = Doc().source.positions[selected_];
    if (ImGui::Button("Edit...")) {
        picked_ = {pos.x, pos.y, pos.z};
        heightOffset_ = 0;
        elevation_ = keepY_ ? 3 : 0;
        ImGui::OpenPopup("Edit coordinates");
    }
    Hint("Enter coordinates, snap X/Z to terrain vertices or set an elevation offset");
    if (!ImGui::BeginPopupModal("Edit coordinates", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextColored(mint, "%s", Target(selected_).c_str());
    PinFields(canvas, terrain, pos.hasY);
    const bool valid = InBounds(picked_) && std::isfinite(picked_.y);
    if (valid) ImGui::Text("New   %s", ChallengePosition(picked_, pos.hasY).c_str());
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    ImGui::BeginDisabled(!valid);
    if (ImGui::Button("Apply and reveal")) {
        Doc().Move(selected_, picked_.x, picked_.y, picked_.z, false);
        SourceChanged();
        PositionLine();
        canvas.pin = picked_;
        canvas.Focus(picked_, 35);
        hidden = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
}
}  // namespace studio::land
