#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <utility>

namespace studio::land {
void ScriptPane::Remember() {
    if (!tabs_.Size()) return;
    auto& tab = tabs_.Current();
    tab.cursor = cursor_;
    tab.position = selected_;
}

void ScriptPane::Restore() {
    const auto& tab = tabs_.Current();
    cursor_ = std::min(tab.cursor, tab.doc.text.size());
    requestedTab_ = tab.id;
    if (!projectBuild_) ClearBuild();
    RefreshSource();
    Select(tab.position < tab.doc.source.positions.size() ? tab.position : 0);
    jump_ = std::upper_bound(tab.doc.lines.begin(), tab.doc.lines.end(), cursor_) - tab.doc.lines.begin();
    if (cursor_) locate_ = challenge::Span{cursor_, cursor_};
}

void ScriptPane::SwitchTab(std::size_t index) {
    if (index == tabs_.Index()) return;
    Remember();
    tabs_.Select(index);
    Restore();
}

void ScriptPane::CloseTab(SDL_Window* window, std::size_t index) {
    const auto& tab = tabs_.At(index);
    if (tab.doc.Dirty() && !Discard(window, ("Discard edits to " + tab.name + "?").c_str())) return;
    const bool active = index == tabs_.Index();
    if (projectBuild_) ClearBuild();
    tabs_.Close(index);
    if (active) Restore();
}

void ScriptPane::TabBar(SDL_Window* window) {
    constexpr auto flags = ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_TabListPopupButton;
    if (!ImGui::BeginTabBar("Documents", flags)) return;
    const auto request = std::exchange(requestedTab_, 0);
    std::optional<std::size_t> close;
    for (std::size_t i = 0; i < tabs_.Size(); ++i) {
        const auto& tab = tabs_.At(i);
        const auto name = tab.name + "###source" + std::to_string(tab.id);
        ImGuiTabItemFlags opts = tab.doc.Dirty() ? ImGuiTabItemFlags_UnsavedDocument : 0;
        if (tab.id == request) opts |= ImGuiTabItemFlags_SetSelected;
        bool show = true;
        if (ImGui::BeginTabItem(name.c_str(), &show, opts)) {
            ImGui::EndTabItem();
            if (!request) SwitchTab(i);
        }
        if (!tab.location.empty()) Hint(tab.location);
        if (!show) close = i;
    }
    ImGui::EndTabBar();
    if (close) CloseTab(window, *close);
}

bool ScriptPane::LocalIssue(const challenge::CompileError& issue) const {
    if (!projectBuild_) return true;
    if (issue.filename.empty()) return false;
    return BoundSource(issue.filename);
}

bool ScriptPane::BoundSource(std::string_view name) const {
    for (const auto& item : project_) {
        if (Key(item.name) == Key(name)) return tabs_.Find(item) == tabs_.Index();
    }
    return false;
}

void ScriptPane::VisitIssue(challenge::CompileError issue) {
    if (!LocalIssue(issue)) {
        if (issue.filename.empty()) return;
        const auto key = Key(issue.filename);
        const auto file = std::ranges::find_if(project_, [&](const auto& item) { return Key(item.name) == key; });
        if (file == project_.end()) return;
        OpenItem(nullptr, *file);
    }
    if (LocalIssue(issue)) Jump(issue.line);
}
}  // namespace studio::land
