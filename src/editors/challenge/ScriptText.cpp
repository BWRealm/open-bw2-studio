#include "ScriptPane.h"
#include "rendering/Widgets.h"
#if __has_include("challenge/Recovery.h")
#include "challenge/Recovery.h"
#endif

#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cfloat>

namespace studio::land {
namespace {
using namespace challenge;

ImU32 Color(TokenKind kind) {
    switch (kind) {
    case TokenKind::Comment: return IM_COL32(143, 159, 177, 255);
    case TokenKind::Number: return IM_COL32(255, 203, 123, 255);
    case TokenKind::Keyword: return IM_COL32(100, 224, 199, 255);
    case TokenKind::EnumConstant: return IM_COL32(119, 191, 255, 255);
    case TokenKind::String: return IM_COL32(195, 174, 255, 255);
    default: return IM_COL32(227, 234, 246, 255);
    }
}

float Width(const char* start, const char* end) {
    return ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0, start, end).x;
}

void DrawLine(ImDrawList& draw, ImVec2 at, const Document& doc, std::size_t line) {
    const auto& tokens = doc.source.tokens;
    auto pos = doc.lines[line];
    const auto end = line + 1 < doc.lines.size() ? doc.lines[line + 1] - 1 : doc.text.size();
    const auto* text = doc.text.data();
    auto it = std::lower_bound(tokens.begin(), tokens.end(), pos, [](const Token& t, std::size_t start) { return t.end <= start; });
    for (; it != tokens.end() && it->begin < end; ++it) {
        const auto start = std::max(pos, it->begin);
        at.x += Width(text + pos, text + start);
        pos = std::min(it->end, end);
        draw.AddText(at, Color(it->kind), text + start, text + pos);
        at.x += Width(text + start, text + pos);
    }
}

// InputTextMultiline owns selection, caret, IME and scrolling. Paint its visible lines in the same
// child window so the map, file dialogs and popups always keep their own clip and draw order.
void Highlight(ImGuiWindow& child, const Document& doc, std::size_t selected, float scrollX, const std::vector<CompileError>& issues,
               std::size_t base, std::size_t limit, const auto& local) {
    const auto& clip = child.InnerClipRect;
    const auto padding = ImGui::GetStyle().FramePadding;
    const auto height = ImGui::GetFontSize();
    const float x = child.Pos.x + padding.x - scrollX;
    const float top = child.Pos.y + padding.y - child.Scroll.y;
    auto& draw = *child.DrawList;
    draw.PushClipRect(clip.Min, clip.Max, false);
    auto* gutter = ImGui::GetWindowDrawList();
    gutter->PushClipRect({ImGui::GetWindowPos().x, clip.Min.y}, {child.Pos.x, clip.Max.y}, true);
    const auto first = static_cast<std::size_t>(std::max(0.f, (clip.Min.y - top) / height));
    for (std::size_t i = base + first; i < doc.lines.size() && doc.lines[i] <= limit; ++i) {
        const float y = top + (i - base) * height;
        if (y > clip.Max.y) break;
        const auto number = std::to_string(i + 1 - base);
        const auto error = std::ranges::any_of(issues, [&](const auto& issue) { return issue.line == i + 1 && local(issue); });
        const auto tint = error ? IM_COL32(255, 132, 120, 255) : Color(i == selected ? TokenKind::Keyword : TokenKind::Comment);
        if (i == selected) draw.AddRectFilled({clip.Min.x, y}, {clip.Max.x, y + height}, IM_COL32(94, 217, 188, 20));
        gutter->AddText({child.Pos.x - 9 - ImGui::CalcTextSize(number.c_str()).x, y}, tint, number.c_str());
        if (doc.lines[i] < limit) DrawLine(draw, {x, y}, doc, i);
    }
    gutter->PopClipRect();
    draw.PopClipRect();
}

int Printable(ImGuiInputTextCallbackData* data) {
    const auto c = data->EventChar;
    return (c < ' ' && c != '\t' && c != '\n') || c == 0x7F;
}

std::size_t ActiveLine(const Document& doc, std::size_t index) {
    if (index >= doc.source.positions.size()) return doc.lines.size();
    const auto p = doc.source.positions[index].begin;
    return std::upper_bound(doc.lines.begin(), doc.lines.end(), p) - doc.lines.begin() - 1;
}
}  // namespace

void ScriptAI::PreviewText::Draw(std::string_view code) {
    if (doc.text != code) {
        doc.text.assign(code);
        doc.Reindex();
        width = ImGui::CalcTextSize(code.data(), code.data() + code.size()).x;
        ImGui::SetScrollY(0);
        ImGui::SetScrollX(0);
    }
    const float height = ImGui::GetTextLineHeightWithSpacing();
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(doc.lines.size()), height);
    while (clip.Step()) {
        for (int line = clip.DisplayStart; line < clip.DisplayEnd; ++line) {
            auto pos = ImGui::GetCursorScreenPos();
            ImGui::TextColored(muted, "%4d", line + 1);
            ImGui::SameLine();
            pos.x += ImGui::GetFontSize() * 3.5f;
            DrawLine(*ImGui::GetWindowDrawList(), pos, doc, line);
            ImGui::Dummy(ImVec2(width + 20, ImGui::GetTextLineHeight()));
        }
    }
}

void ScriptPane::FollowCursor(std::size_t cursor) {
    const auto& list = Doc().source.positions;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i != selected_ && list[i].begin <= cursor && cursor <= list[i].end) Select(i);
    }
}

void ScriptPane::SourceUndoShortcut(ImGuiID id) {
    if (!Doc().CanUndoMove() || Busy() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
    const bool editing = ImGui::GetActiveID() == id;
    if (!editing && (ImGui::IsAnyItemActive() || !ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))) return;
    if (!ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverActive)) return;
    if (editing) ImGui::ClearActiveID();
    UndoEdit();
    locate_ = challenge::Span{cursor_, cursor_};
}

void ScriptPane::Editor(float bottom) {
    if (page_.active) ImGui::PushID(static_cast<int>(page_.begin * 2 + (page_.scope == Scope::Script)));
    ImGui::PushFont(font_, size_);
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, IM_COL32(241, 244, 252, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(27, 32, 42, 255));
    const auto digits = std::to_string(Doc().lines.size());
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(46.f, ImGui::CalcTextSize(digits.c_str()).x + 14));
    auto& windows = ImGui::GetCurrentWindow()->DC.ChildWindows;
    const auto before = windows.Size;
    const auto id = ImGui::GetID("##source");
    SourceUndoShortcut(id);
    auto flags = ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackCharFilter;
    if (locate_) {
        ImGui::SetKeyboardFocusHere();
        flags |= ImGuiInputTextFlags_CallbackAlways;
    } else if (ImGui::GetActiveID() == id && NavigateCompletions()) {
        // Multiline input normally moves the caret on arrows. Restore it in the same edit callback.
        locate_ = challenge::Span{cursor_, cursor_};
        flags |= ImGuiInputTextFlags_CallbackAlways;
    }
    auto& buffer = page_.active ? page_.text : Doc().text;
    const bool scoped = page_.active;
    const bool changed = ImGui::InputTextMultiline("##source", &buffer, {-1, -bottom}, flags, EditCallback, this);
    ImGui::PopStyleColor(3);
    if (changed) {
        if (scoped) CommitPage();
        Doc().Reindex();
        Select(0);
        SourceChanged();
    }
    if (windows.Size > before) RenderSource(*windows.back(), id, changed);
    ImGui::PopFont();
    if (scoped) ImGui::PopID();
}

void ScriptPane::RenderSource(ImGuiWindow& child, ImGuiID id, bool changed) {
    const auto* state = ImGui::GetInputTextState(id);
    const auto active = ImGui::GetActiveID();
    const bool scrolling = active == ImGui::GetWindowScrollbarID(&child, ImGuiAxis_Y);
    if (state && active == id) {
        const auto a = static_cast<std::size_t>(state->GetSelectionStart()), b = static_cast<std::size_t>(state->GetSelectionEnd());
        selection_ = {page_.begin + std::min(a, b), page_.begin + std::max(a, b)};
        UpdateCaret(page_.begin + static_cast<std::size_t>(state->GetCursorPos()), changed, state->HasSelection());
    } else suggestions_ = {};
    const auto line = focusLine_ ? focusLine_ - 1 : ActiveLine(Doc(), selected_);
    ScrollToLine(&child);
    Highlight(child, Doc(), line, state && (active == id || scrolling) ? state->Scroll.x : 0, issues_,
              page_.firstLine, page_.active ? page_.end : Doc().text.size(), [this](const auto& issue) { return LocalIssue(issue); });
}

void ScriptPane::ScrollToLine(ImGuiWindow* child) {
    if (!jump_) return;
    const auto target = jump_ > page_.firstLine ? jump_ - 1 - page_.firstLine : 0;
    ImGui::SetScrollY(child, std::max(0.f, target * ImGui::GetFontSize() - child->Size.y * 0.4f));
    jump_ = 0;
}

void ScriptPane::UpdateCaret(std::size_t caret, bool changed, bool selection) {
    if (selection) suggestions_ = {};
    if (caret != cursor_ || changed) {
        // Replacing a selection can insert a phrase while moving the byte cursor backwards.
        const bool suggest = changed && !selection && !ImGui::IsKeyDown(ImGuiKey_Tab);
        cursor_ = caret;
        focusLine_ = 0;
        FollowCursor(cursor_);
        suggestion_ = 0;
        suggestions_ = suggest ? challenge::Complete(Doc(), local_, shared_, cursor_, false) : challenge::Suggestions{};
    }
    if (!selection) Completions();
}

int ScriptPane::EditCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter) return Printable(data);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackAlways) static_cast<ScriptPane*>(data->UserData)->Locate(*data);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) static_cast<ScriptPane*>(data->UserData)->Accept(*data);
    return 0;
}

void ScriptPane::Accept(ImGuiInputTextCallbackData& edit) {
    const auto cursor = static_cast<std::size_t>(edit.CursorPos);
    if (edit.HasSelection()) return;
    if (suggestions_.options.empty() || cursor + page_.begin != cursor_ || suggestions_.begin < page_.begin ||
        suggestions_.end > page_.begin + static_cast<std::size_t>(edit.BufTextLen) || std::string_view(edit.Buf, edit.BufTextLen) != VisibleSource()) {
        edit.InsertChars(edit.CursorPos, "    ");
        return;
    }
    const auto& selected = suggestions_.options.at(suggestion_);
    const auto from = static_cast<int>(suggestions_.begin - page_.begin);
    edit.DeleteChars(from, static_cast<int>(suggestions_.end - suggestions_.begin));
    edit.InsertChars(from, selected.c_str());
    edit.CursorPos = edit.SelectionStart = edit.SelectionEnd = from + static_cast<int>(selected.size());
    suggestions_ = {};
    cursor_ = page_.begin + static_cast<std::size_t>(edit.CursorPos);
}

bool ScriptPane::NavigateCompletions() {
    const auto count = suggestions_.options.size();
    if (!count || ImGui::GetIO().KeyMods) return false;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("##suggestions"), ImGuiInputFlags_LockUntilRelease);
        suggestions_ = {};
        return false;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) suggestion_ = (suggestion_ + 1) % count;
    else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) suggestion_ = (suggestion_ + count - 1) % count;
    else return false;
    return true;
}

void ScriptPane::Completions() {
    const auto& io = ImGui::GetIO();
    if ((io.KeyCtrl || (io.ConfigMacOSXBehaviors && io.KeySuper)) && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        if (suggestions_.options.empty()) {
            suggestions_ = challenge::Complete(Doc(), local_, shared_, cursor_, true);
            suggestion_ = 0;
        } else suggestion_ = (suggestion_ + 1) % suggestions_.options.size();
    }
    const auto& list = suggestions_.options;
    if (list.empty()) return;
    const auto pos = ImGui::GetCurrentContext()->PlatformImeData.InputPos;
    const auto rows = std::min<std::size_t>(list.size(), 8);
    const auto first = std::min(suggestion_ / rows * rows, list.size() - rows);
    const auto height = (rows + 1) * ImGui::GetTextLineHeightWithSpacing() + 24;
    float width = ImGui::CalcTextSize("0000/0000   Up/Down   Tab insert   Esc close").x;
    for (auto i = first; i < first + rows; ++i) width = std::max(width, ImGui::CalcTextSize(list[i].c_str()).x + size_ * 17);
    ImGui::SetNextWindowPos({std::clamp(pos.x, 4.f, std::max(4.f, io.DisplaySize.x - width - 24)),
                             pos.y + height + size_ > io.DisplaySize.y ? std::max(0.f, pos.y - height) : pos.y + size_ + 3});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 3});
    if (ImGui::BeginTooltip()) {
        for (auto i = first; i < first + rows; ++i) {
            auto symbol = challenge::FindCompilerEnum(list[i]);
#if __has_include("challenge/Recovery.h")
            if (symbol) {
                if (const auto game = challenge::recovery::Detect(Doc().text)) {
                    const auto value = challenge::recovery::NamedValue(*game, list[i]);
                    if (!value) symbol.reset();
                    else {
                        symbol->value = *value;
                        if (*game == challenge::recovery::Game::BotG) symbol->source = "BotG";
                    }
                }
            }
#endif
            const auto tint = symbol ? ImGui::ColorConvertU32ToFloat4(Color(TokenKind::EnumConstant)) : ImGui::GetStyleColorVec4(ImGuiCol_Text);
            if (i == suggestion_) {
                const auto at = ImGui::GetCursorScreenPos();
                const ImVec2 end{at.x + width, at.y + ImGui::GetTextLineHeight()};
                ImGui::GetWindowDrawList()->AddRectFilled(at, end, IM_COL32(51, 73, 95, 255));
            }
            ImGui::TextColored(tint, "%s%s", i == suggestion_ ? "> " : "  ", list[i].c_str());
            if (symbol) {
                ImGui::SameLine();
                ImGui::TextDisabled(" = %d   %.*s", symbol->value, static_cast<int>(symbol->source.size()), symbol->source.data());
            }
        }
        ImGui::TextDisabled("%zu/%zu   Up/Down   Tab insert   Esc close", suggestion_ + 1, list.size());
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar();
}
}  // namespace studio::land
