#include "Editor.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

namespace source_editor {
namespace {
int Edit(ImGuiInputTextCallbackData* state) {
    auto& request = *static_cast<EditRequest*>(state->UserData);
    if (request.pending || !request.insert.empty()) {
        const auto action = request.Apply({state->Buf, static_cast<std::size_t>(state->BufTextLen)});
        if (action.replace.empty()) {
            state->SelectionStart = action.start;
            state->SelectionEnd = state->CursorPos = action.end;
        } else {
            state->DeleteChars(action.start, action.end - action.start);
            state->CursorPos = action.start;
            state->InsertChars(action.start, action.replace.c_str());
        }
    }
    request.cursor = state->CursorPos;
    request.anchor = state->CursorPos == state->SelectionEnd ? state->SelectionStart : state->SelectionEnd;
    return 0;
}

ImU32 Tint(Kind kind) {
    switch (kind) {
    case Kind::Keyword: return IM_COL32(122, 215, 255, 255);
    case Kind::String: return IM_COL32(128, 224, 178, 255);
    case Kind::Number: return IM_COL32(252, 198, 130, 255);
    case Kind::Comment: return IM_COL32(137, 161, 178, 255);
    }
    return IM_COL32_WHITE;
}

// ImGui's multiline input owns scrolling, cursor movement and IME. Use its child
// clip and geometry for decorations without keeping a second editable buffer.
void Decorate(ImGuiID id, ImVec2 origin, const std::string& text, const LineIndex& lines, int cursor) {
    auto* parent = ImGui::GetCurrentWindow();
    if (parent->DC.ChildWindows.empty()) return;
    auto* child = parent->DC.ChildWindows.back();
    if (child->ChildId != id || child->SkipItems) return;
    const auto* state = ImGui::GetInputTextState(id);
    const float height = ImGui::GetTextLineHeight();
    const float scroll = state && ImGui::IsItemActive() ? state->Scroll.x : 0;
    const auto top = child->Pos.y + ImGui::GetStyle().FramePadding.y - child->Scroll.y;
    const auto left = child->Pos.x + ImGui::GetStyle().FramePadding.x - scroll;
    const auto first = static_cast<std::size_t>(std::max(0.0f, std::floor((child->InnerClipRect.Min.y - top) / height)));
    const auto current = lines.RowAt(cursor);
    child->DrawList->PushClipRect(child->InnerClipRect.Min, child->InnerClipRect.Max);
    for (auto row = first; row < lines.rows.size(); ++row) {
        const float y = top + height * static_cast<float>(row);
        if (y >= child->InnerClipRect.Max.y) break;
        const auto number = std::to_string(row + 1);
        auto ink = row == current ? IM_COL32(94, 234, 204, 255) : IM_COL32(113, 136, 151, 255);
        const float x = std::max(origin.x, child->Pos.x - ImGui::CalcTextSize(number.c_str()).x - height * 0.6f);
        parent->DrawList->AddText({x, y}, ink, number.c_str());

        auto next = row + 1 < lines.rows.size() ? lines.rows[row + 1] - 1 : text.size();
        const auto line = std::string_view(text).substr(lines.rows[row], next - lines.rows[row]);
        float pen = left;
        const char* begin = line.data();
        for (const auto& token : Colorize(line)) {
            const auto* start = line.data() + token.begin;
            pen += ImGui::GetFont()->CalcTextSizeA(height, FLT_MAX, 0, begin, start).x;
            if (pen >= child->InnerClipRect.Max.x) break;
            child->DrawList->AddText({pen, y}, Tint(token.kind), start, line.data() + token.end);
            begin = start;
        }
    }
    child->DrawList->PopClipRect();
}
}  // namespace

void Editor::TextArea() {
    ImGui::PushID(revision_);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const auto sample = std::to_string(std::max<std::size_t>(99, lines_.rows.size()));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::CalcTextSize(sample.c_str()).x + ImGui::GetFontSize());
    if ((focusEditor_ || edit_.pending || !edit_.insert.empty()) && !dialog_ && pending_ == Command::None) {
        focusEditor_ = false;
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.067f, 0.090f, 0.124f, 1));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.79f, 0.85f, 1));
    constexpr auto flags = ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_AllowTabInput;
    const ImGuiID id = ImGui::GetID("##source");
    if (ImGui::InputTextMultiline("##source", &doc_.text, ImGui::GetContentRegionAvail(), flags, Edit, &edit_)) Reindex();
    editing_ = ImGui::IsItemActive();
    Decorate(id, origin, doc_.text, lines_, edit_.cursor);
    ImGui::PopStyleColor(2);
    ImGui::PopID();
}
}  // namespace source_editor
