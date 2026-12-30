#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
float ScriptPane::Split(float width, float y, float height, bool hasMap, float minMap, bool allowToggle) {
    if (!hasMap) return width;
    if (allowToggle && !Busy() && ImGui::Shortcut(ImGuiKey_F6, ImGuiInputFlags_RouteGlobal)) hidden = !hidden;
    if (hidden) return width;
    constexpr float minEditor = 460;
    const float limit = width - minMap - divider;
    if (limit < minEditor) return width;
    const float edge = std::clamp(std::round(width * split_), minEditor, limit);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    Pane("Resize workspace", edge, y, divider, height, {0, 0});
    ImGui::PopStyleVar();
    ImGui::InvisibleButton("##split", {divider, height});
    const bool held = ImGui::IsItemActive();
    const bool hot = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) || held;
    if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (held) split_ = std::clamp(ImGui::GetMousePos().x - divider * 0.5f, minEditor, limit) / width;
    if (ImGui::IsItemClicked() && ImGui::IsMouseDoubleClicked(0)) split_ = defaultSplit;
    Hint("Drag to resize  /  Double-click to reset  /  F6 to hide the map");
    auto* draw = ImGui::GetWindowDrawList();
    DrawGrip(edge, ImGui::GetWindowPos().y, height, hot, draw);
    ImGui::End();
    return edge;
}

void ScriptPane::DrawGrip(float edge, float y, float height, bool hot, ImDrawList* draw) {
    const float x = edge + divider * 0.5f;
    const float mid = y + height * 0.5f;
    draw->AddLine({x, y}, {x, y + height}, ImGui::GetColorU32(hot ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Border)), hot ? 2 : 1);
    draw->AddRectFilled({x - 2, mid - 21}, {x + 2, mid + 21}, ImGui::GetColorU32(hot ? mint : muted), 2);
}

ImFont* ScriptPane::CodeFont() {
    // Match the proposal's ui-monospace stack. The SDL backend supplies each monitor's framebuffer density.
    ImFontConfig config;
    config.PixelSnapH = true;
    config.OversampleH = 2;
    const char* paths[] = {"/System/Library/Fonts/SFNSMono.ttf", "/System/Library/Fonts/Menlo.ttc", "C:/Windows/Fonts/consola.ttf",
                           "C:/Windows/Fonts/cour.ttf", "/usr/share/fonts/truetype/liberation2/LiberationMono-Regular.ttf",
                           "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
                           "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf"};
    for (const auto* path : paths) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) continue;
        if (auto* face = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, defaultFont, &config)) return face;
    }
    return ImGui::GetIO().Fonts->AddFontDefault();
}

void ScriptPane::FontBar() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 3});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 3});
    if (ImGui::Button("A-##smaller")) size_ = std::max(13.f, size_ - 1);
    Hint("Smaller source text");
    ImGui::SameLine();
    if (ImGui::Button(std::to_string(static_cast<int>(size_)).c_str(), {29, 0})) size_ = defaultFont;
    Hint("Reset text size");
    ImGui::SameLine();
    if (ImGui::Button("A+##larger")) size_ = std::min(32.f, size_ + 1);
    Hint("Larger source text");
    ImGui::PopStyleVar(2);
}
}  // namespace studio::land
