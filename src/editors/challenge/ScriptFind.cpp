#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <chrono>

namespace studio::land {
using challenge::SearchMode;

void ScriptPane::BeginFind(bool project) {
    projectSearch_ = project && !project_.empty();
    if (selection_.end > selection_.begin && selection_.end <= Doc().text.size() && selection_.end - selection_.begin <= 128) {
        const auto word = Doc().text.substr(selection_.begin, selection_.end - selection_.begin);
        if (word.find('\n') == word.npos) {
            search_ = word;
            searchMode_ = SearchMode::Text;
        }
    }
    searchDirty_ = true;
    ImGui::OpenPopup("Find in file");
}

void ScriptPane::Find() {
    constexpr auto shortcut = ImGuiMod_Shortcut | ImGuiKey_F;
    if (ImGui::Button("Find") || (!Busy() && ImGui::Shortcut(shortcut, ImGuiInputFlags_RouteGlobal))) BeginFind(false);
    Hint("Find in file   /   Ctrl or Cmd + F\nFind in project   /   Ctrl or Cmd + Shift + F");
    if (!Busy() && ImGui::Shortcut(shortcut | ImGuiMod_Shift, ImGuiInputFlags_RouteGlobal)) BeginFind(true);
    if (Recovered()) {
        ImGui::SameLine();
        if (ImGui::Button("Scripts")) {
            searchMode_ = SearchMode::Outline;
            search_.clear();
            projectSearch_ = false;
            searchDirty_ = true;
            ImGui::OpenPopup("Find in file");
        }
        Hint("Jump to a recovered script by name.");
    }
    if (!ImGui::BeginPopup("Find in file")) return;
    SearchOptions();
    Matches();
    ImGui::EndPopup();
}

void ScriptPane::SearchOptions() {
    const auto mode = [&](const char* label, SearchMode which) {
        if (!Choice(label, searchMode_ == which)) return;
        if (which == SearchMode::Usages && search_.empty()) search_ = challenge::IdentifierAt(Doc(), cursor_);
        searchMode_ = which;
        searchDirty_ = true;
    };
    mode("Outline", SearchMode::Outline);
    ImGui::SameLine();
    mode("Usages", SearchMode::Usages);
    ImGui::SameLine();
    mode("Text", SearchMode::Text);
    ImGui::SameLine();
    ImGui::BeginDisabled(project_.empty());
    if (ImGui::Checkbox("Project", &projectSearch_)) searchDirty_ = true;
    ImGui::EndDisabled();
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(435);
    const char* hint = projectSearch_ ? "Search project sources..." : "Search this file...";
    if (searchMode_ == SearchMode::Outline) hint = "Filter script names...";
    if (ImGui::InputTextWithHint("##query", hint, &search_, ImGuiInputTextFlags_AutoSelectAll)) searchDirty_ = true;
}

bool ScriptPane::UpdateSearch() {
    try {
        if (searching_.valid()) {
            if (searching_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
            hits_ = searching_.get();
        }
        if (!searchDirty_) return true;
        searchDirty_ = false;
        searchError_.clear();
        if (projectSearch_) {
            searching_ = std::async(std::launch::async, SearchProject, project_, ProjectEdits(), searchMode_, search_);
            return false;
        }
        hits_ = challenge::Search(Doc(), searchMode_, search_);
    } catch (const std::exception& error) {
        hits_ = {};
        searchError_ = error.what();
    }
    return true;
}

void ScriptPane::VisitMatch(const challenge::SearchHit& hit) {
    if (projectSearch_) {
        const auto file = std::ranges::find(project_, hit.filename, &ScriptFile::name);
        if (file == project_.end()) return;
        OpenItem(nullptr, *file);
        if (tabs_.Find(*file) != tabs_.Index()) return;
    }
    if (!projectSearch_ && searchMode_ == SearchMode::Outline) NavigatePage(hit.begin, true);
    locate_.emplace(hit.begin, hit.end);
    Jump(hit.line);
    ImGui::CloseCurrentPopup();
}

void ScriptPane::Matches() {
    const bool ready = UpdateSearch();
    if (!ready) ImGui::TextDisabled("Searching project...");
    else if (!searchError_.empty()) ImGui::TextColored(warning, "%s", searchError_.c_str());
    else ImGui::TextDisabled("%zu matching lines%s", hits_.items.size(), hits_.truncated ? "   /   Refine your search" : "");
    if (ready && hits_.skipped) ImGui::TextColored(warning, "%zu unreadable files skipped", hits_.skipped);
    ImGui::BeginChild("Results", {435, 245});
    if (!ready) {
        ImGui::EndChild();
        return;
    }
    int id = 0;
    for (const auto& hit : hits_.items) {
        ImGui::PushID(projectSearch_ ? id++ : static_cast<int>(hit.begin));
        const bool here = hit.line == focusLine_ && (!projectSearch_ || BoundSource(hit.filename));
        if (ImGui::Selectable("##match", here, 0, {0, 22})) VisitMatch(hit);
        const auto p = ImGui::GetItemRectMin();
        auto label = hit.filename + "  " + std::to_string(hit.line) + "    " + hit.label;
        if (!projectSearch_ && searchMode_ == SearchMode::Outline && !page_.invalid) {
            const auto part = std::ranges::upper_bound(page_.parts, hit.begin, {}, &Part::end);
            if (part != page_.parts.end() && hit.begin >= part->begin && part->empty) label += "   (no commands)";
        }
        RowText({p.x + 5, p.y + 3}, 408, label, mint, 15);
        Hint(label);
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void ScriptPane::Locate(ImGuiInputTextCallbackData& edit) {
    if (!locate_) return;
    if (locate_->begin >= page_.begin && locate_->end <= page_.begin + static_cast<std::size_t>(edit.BufTextLen)) {
        edit.SelectionStart = static_cast<int>(locate_->begin - page_.begin);
        edit.CursorPos = edit.SelectionEnd = static_cast<int>(locate_->end - page_.begin);
    }
    locate_.reset();
}
}  // namespace studio::land
