#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <algorithm>

#if __has_include("challenge/Recovery.h")
#include "challenge/Recovery.h"
#endif

namespace studio::land {
namespace {
// A script may only declare locals before start. Be conservative while the user edits its boundaries.
bool EmptyBody(std::string_view source) {
    bool started = false;
    while (!source.empty()) {
        const auto end = source.find('\n');
        auto line = source.substr(0, end);
        source.remove_prefix(end == source.npos ? source.size() : end + 1);
        line = line.substr(0, line.find("//"));
        const auto first = line.find_first_not_of(" \t\r");
        if (first == line.npos) continue;
        line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
        if (started) return line.starts_with("end script ");
        started = line == "start";
    }
    return false;
}
}  // namespace

// Selection, pins, searches and build diagnostics always use combined-project offsets.
// Only the text widget and its gutter work in the local coordinates of a file or script.
void ScriptPane::ChoosePage(std::size_t index, Scope scope, bool focus) {
    StopPreview();
    auto& p = page_;
    p.scope = scope;
    p.active = scope != Scope::Project && index < p.parts.size();
    p.index = index < p.parts.size() ? index : 0;
    p.begin = p.firstLine = 0;
    p.end = Doc().text.size();
    if (p.active) {
        auto first = index, last = index;
        if (scope == Scope::File) {
            while (first && p.parts[first - 1].file == p.parts[index].file)
                --first;
            while (last + 1 < p.parts.size() && p.parts[last + 1].file == p.parts[index].file)
                ++last;
        }
        p.index = first;
        p.begin = p.parts[first].begin;
        p.end = p.parts[last].end;
        p.firstLine = std::lower_bound(Doc().lines.begin(), Doc().lines.end(), p.begin) - Doc().lines.begin();
        p.text.assign(Doc().text, p.begin, p.end - p.begin);
    } else {
        p.text.clear();
    }
    if (!focus)
        return;
    // Keep the definition in view when expanding a script into the full project.
    cursor_ = scope == Scope::Project && index < p.parts.size() ? p.parts[index].begin : p.begin;
    selection_ = {};
    suggestions_ = {};
    locate_ = challenge::Span{cursor_, cursor_};
    focusLine_ = jump_ = std::upper_bound(Doc().lines.begin(), Doc().lines.end(), cursor_) - Doc().lines.begin();
    const auto& pins = Doc().source.positions;
    auto pin = std::ranges::lower_bound(pins, p.begin, {}, &challenge::Position::begin);
    if (pin != pins.end() && pin->begin < p.end)
        Select(pin - pins.begin());
}

void ScriptPane::NavigatePage(std::size_t offset, bool isolate) {
    auto& p = page_;
    if (p.parts.empty() || p.invalid)
        return;
    if (!isolate && (!p.active || (offset >= p.begin && offset < p.end)))
        return;
    const auto part = std::ranges::upper_bound(p.parts, offset, {}, &Part::end);
    if (part == p.parts.end() || part->begin > offset) {
        ChoosePage(0, Scope::Project, false);
        return;
    }
    ChoosePage(part - p.parts.begin(), isolate ? Scope::Script : p.scope, false);
    cursor_ = offset;
    suggestions_ = {};
}

void ScriptPane::RefreshPage() {
    auto& p = page_;
    const bool entering = p.tab != CurrentId();
    if (entering || !Recovered()) {
        p = {};
        p.tab = CurrentId();
    }
#if __has_include("challenge/Recovery.h")
    if (!Recovered())
        return;
    auto parts = challenge::recovery::Parts(Doc().text);
    if (parts.empty() && p.active && p.end <= Doc().text.size() && Doc().text.compare(p.begin, p.end - p.begin, p.text) == 0) {
        // Keep the current slice usable while a header is being typed. Never navigate
        // with stale boundaries; the full document remains accessible during repairs.
        p.invalid = true;
        return;
    }
    p.parts.clear();
    p.invalid = false;
    for (auto& part : parts) {
        const auto source = std::string_view(Doc().text).substr(part.begin, part.end - part.begin);
        p.parts.push_back({std::move(part.file), std::move(part.name), part.begin, part.end, EmptyBody(source)});
    }
    if (p.parts.empty()) {
        ChoosePage(0, Scope::Project, false);
        return;
    }
    if (entering && !cursor_)
        cursor_ = p.parts.front().begin;
    ChoosePage(std::min(p.index, p.parts.size() - 1), p.scope, false);
    if (entering)
        NavigatePage(cursor_);
#endif
}

void ScriptPane::CommitPage() {
    auto& p = page_;
    // Never concatenate the final line of an edited file with the next script.
    if (p.end < Doc().text.size() && !p.text.empty() && p.text.back() != '\n')
        p.text.push_back('\n');
    Doc().text.replace(p.begin, p.end - p.begin, p.text);
    p.end = p.begin + p.text.size();
}

void ScriptPane::SectionBar() {
    auto& p = page_;
    if (p.parts.empty())
        return;
    const auto& list = p.parts;
    const auto current = p.index;
    auto first = current, last = current;
    while (first && list[first - 1].file == list[current].file)
        --first;
    while (last + 1 < list.size() && list[last + 1].file == list[current].file)
        ++last;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 5});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 5});
    const auto width = ImGui::GetContentRegionAvail().x;
    const bool narrow = width < 610;
    const auto toggle = p.active ? "Full project" : "By file";
    const float reserved = ImGui::CalcTextSize(toggle).x + 24;
    const float combo = std::max(80.f, (narrow ? width - reserved : (width - reserved) / 2) - 56);
    const auto arrow = [&](const char* label, const char* tip, bool enabled) {
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::Button(label, {22, 0});
        ImGui::EndDisabled();
        Hint(tip);
        return pressed;
    };
    ImGui::BeginDisabled(p.invalid);
    if (arrow("<##Previous file", "Previous source file", first > 0))
        ChoosePage(first - 1, Scope::File);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(combo);
    if (ImGui::BeginCombo("##original files", p.active ? list[current].file.c_str() : "All files")) {
        for (std::size_t i = 0; i < list.size();) {
            auto end = i + 1;
            while (end < list.size() && list[end].file == list[i].file)
                ++end;
            ImGui::PushID(static_cast<int>(i));
            const auto label = list[i].file + "   (" + std::to_string(end - i) + ")";
            if (ImGui::Selectable(label.c_str(), i == first && p.active))
                ChoosePage(i, Scope::File);
            if (i == first)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
            i = end;
        }
        ImGui::EndCombo();
    }
    Hint("Source files recorded by the original compiler");
    ImGui::SameLine();
    if (arrow(">##Next file", "Next source file", last + 1 < list.size()))
        ChoosePage(last + 1, Scope::File);
    if (!narrow)
        ImGui::SameLine();
    if (arrow("<##Previous script", "Previous script", current > 0))
        ChoosePage(current - 1, Scope::Script);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(combo);
    const auto count = p.active ? last - first + 1 : list.size();
    const auto title = p.scope == Scope::Script ? list[current].name : "All scripts (" + std::to_string(count) + ")";
    if (ImGui::BeginCombo("##original scripts", title.c_str())) {
        if (ImGui::Selectable("All scripts in this file", p.active && p.scope == Scope::File))
            ChoosePage(first, Scope::File);
        for (std::size_t i = p.active ? first : 0; i <= (p.active ? last : list.size() - 1); ++i) {
            const auto label = list[i].name + (list[i].empty ? "   (no commands)" : "");
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(label.c_str(), p.scope == Scope::Script && i == current))
                ChoosePage(i, Scope::Script);
            if (i == current)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    Hint("Focus on a single script. F9 still builds the complete project.");
    ImGui::SameLine();
    if (arrow(">##Next script", "Next script", current + 1 < list.size()))
        ChoosePage(current + 1, Scope::Script);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(toggle)) {
        if (p.invalid)
            p.parts.clear();
        ChoosePage(current, p.active ? Scope::Project : Scope::File);
    }
    Hint("Switch between grouped sources and the full editable project with its declarations.");
    BodyStatus();
    ImGui::PopStyleVar(2);
}

void ScriptPane::BodyStatus() {
    const auto& p = page_;
    if (p.parts.empty() || p.invalid) return;
    const auto here = std::ranges::upper_bound(p.parts, cursor_, {}, &Part::end);
    if (here == p.parts.end() || cursor_ < here->begin) {
        if (p.active) return;
        ImGui::TextDisabled("Project declarations");
        ImGui::SameLine();
        if (ImGui::Button("Go to scripts")) ShowFirstScript();
        return;
    }
    if (!here->empty) return;
    ImGui::TextDisabled("No commands after start");
    Hint("This script has no statements after start. Its declarations are preserved and you can add commands.");
    const auto next = std::ranges::find(here + 1, p.parts.end(), false, &Part::empty);
    const auto target = next == p.parts.end() ? std::ranges::find(p.parts, false, &Part::empty) : next;
    if (target == p.parts.end()) return;
    ImGui::SameLine();
    if (ImGui::Button("Next with code")) ChoosePage(target - p.parts.begin(), Scope::Script);
}
}  // namespace studio::land
