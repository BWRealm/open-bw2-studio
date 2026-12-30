#include "ScriptPane.h"
#include "editors/land/ScriptMap.h"
#include "rendering/Widgets.h"
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>

namespace studio::land {
void ScriptPane::LinkOptions() {
    if (!canLink_ || Recovered()) return;
    if (tabs_.IsAddition()) {
        if (!ImGui::MenuItem("Unlink current source")) return;
        try {
            tabs_.UnlinkCurrent(project_);
            RefreshProject();
            message_ = "Source detached. The TXT tab is still open.";
        } catch (const std::exception& e) {
            message_ = e.what();
        }
        return;
    }
    if (BoundSource(Title())) {
        ImGui::TextColored(mint, "Current file belongs to this map");
        return;
    }
    if (ImGui::Button("Link current tab to map...")) {
        linkName_ = Title();
        linkError_.clear();
        ImGui::OpenPopup("Link source");
    }
    Hint("Include a copy in this map's source list, project search and build.");
    LinkDialog();
}

void ScriptPane::LinkDialog() {
    if (!ImGui::BeginPopup("Link source")) return;
    ImGui::TextUnformatted("MAP SOURCE");
    ImGui::SetNextItemWidth(280);
    const bool enter = ImGui::InputText("##localSource", &linkName_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::TextDisabled("Choose a unique TXT file name.");
    ImGui::TextDisabled("Save map folder exports a new copy.");
    if (ImGui::Button("Link to map") || enter) {
        try {
            tabs_.LinkCurrent(project_, linkName_);
            RefreshProject();
            message_ = "Linked " + Title() + ". Use Land > Save map folder to export the project.";
            ImGui::CloseCurrentPopup();
        } catch (const std::exception& e) {
            linkError_ = e.what();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    if (!linkError_.empty()) {
        ImGui::PushTextWrapPos(302);
        ImGui::TextColored(warning, "%s", linkError_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::EndPopup();
}

void ScriptPane::FocusPosition(std::size_t index, bool keep, std::optional<Point> destination) {
    if (index >= Doc().source.positions.size()) return;
    Select(index);
    keepY_ = keep;
    if (destination) {
        const auto p = *destination;
        Doc().Move(selected_, p.x, p.y, p.z, keepY_);
        SourceChanged();
    }
    const auto& pos = Doc().source.positions.at(selected_);
    locate_ = challenge::Span{pos.begin, pos.end};
    PositionLine();
}

void ScriptPane::MapEvent(Canvas& canvas, ScriptMap& markers) {
    const auto action = markers.Take();
    if (!action || Busy()) return;
    try {
        if (action->bookmark) {
            const auto& point = Doc().source.bookmarks.at(action->index);
            bookmark_ = action->index;
            canvas.pin = Point(point.x, point.y, point.z);
            locate_ = point.name;
            Jump(std::upper_bound(Doc().lines.begin(), Doc().lines.end(), point.line.begin) - Doc().lines.begin());
        } else FocusPosition(action->index, action->keepY, action->destination);
        drawer_ = Drawer::Closed;
    } catch (const std::exception& e) {
        message_ = e.what();
    }
}
}  // namespace studio::land
