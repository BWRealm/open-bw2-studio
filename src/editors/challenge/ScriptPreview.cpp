#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace studio::land {
namespace {
void Overlays(const challenge::PreviewFrame& pose, const CameraFrame& view, ImVec2 pos, ImVec2 size) {
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    for (const auto& marker : pose.markers) {
        auto p = view.Project(marker.point);
        if (!(p.z > view.nearPlane && p.z < view.farPlane && std::abs(p.x) <= 1 && std::abs(p.y) <= 1))
            continue;
        const ImVec2 center{pos.x + size.x * (1 + p.x) / 2, pos.y + size.y * (1 - p.y) / 2};
        draw->AddCircleFilled(center, 7, IM_COL32_BLACK);
        draw->AddCircleFilled(center, 5, IM_COL32(88, 226, 195, 255));
        const auto label = "Marker " + std::to_string(marker.id);
        draw->AddText({center.x + 10, center.y - 7}, IM_COL32_BLACK, label.c_str());
        draw->AddText({center.x + 9, center.y - 8}, IM_COL32_WHITE, label.c_str());
    }
    if (pose.wide) {
        const float bar = size.y * .1f;
        draw->AddRectFilled(pos, {end.x, pos.y + bar}, IM_COL32_BLACK);
        draw->AddRectFilled({pos.x, end.y - bar}, end, IM_COL32_BLACK);
    }
    if (pose.alpha)
        draw->AddRectFilled(pos, end, IM_COL32(pose.red, pose.green, pose.blue, pose.alpha));
}

void PreviewStatus(const ScriptPlayback& playback, ImVec2 pos, float width) {
    const auto& run = playback.Run();
    const char* state = playback.Paused() ? "Paused" : run.Playing() ? "Playing" : "Finished";
    char title[48];
    std::snprintf(title, sizeof title, "%s  %.1fs    ", state, run.Seconds());
    std::string detail = run.LastCommand();
    if (detail.empty() && run.Playing())
        detail = "Waiting for the first command";
    if (run.Line())
        detail = "Source L" + std::to_string(run.Line()) + "   " + detail;
    if (!run.Playing() && !run.HasVisuals())
        detail = "No visual commands executed";
    const auto line = ImGui::GetTextLineHeightWithSpacing();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(pos, {pos.x + width, pos.y + 2 * line + 12}, IM_COL32(8, 19, 26, 210));
    RowText({pos.x + 12, pos.y + 6}, width - 24, title + run.Name(), mint, ImGui::GetFontSize());
    RowText({pos.x + 12, pos.y + line + 6}, width - 24, detail, muted, ImGui::GetFontSize());
}
}  // namespace

void ScriptPane::StopPreview() {
    arguments_.clear();
    playback_.Stop();
}

void ScriptPane::PreviewParameters() {
    constexpr auto dialog = "Script parameters";
    if (playback_.NeedsInput() && arguments_.empty()) {
        arguments_.resize(playback_.Run().Parameters().size());
        ImGui::OpenPopup(dialog);
    }
    ImGui::SetNextWindowSize({390, 0}, ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(dialog, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    if (!playback_.NeedsInput()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextColored(mint, "%s", playback_.Run().Name().c_str());
    ImGui::TextWrapped("Enter numeric arguments. Live mission objects are unavailable.");
    const float height = ImGui::GetFrameHeightWithSpacing() * std::min(7.f, static_cast<float>(arguments_.size()));
    ImGui::BeginChild("Parameters", {0, height});
    for (std::size_t i = 0; i < arguments_.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::SetNextItemWidth(135);
        ImGui::InputText("##value", &arguments_[i], ImGuiInputTextFlags_CharsScientific);
        ImGui::SameLine();
        ImGui::TextUnformatted(playback_.Run().Parameters()[i].c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!playback_.Error().empty())
        ImGui::TextColored(warning, "%s", playback_.Error().c_str());
    if (ImGui::Button("Play block")) {
        playback_.Play(arguments_);
        if (!playback_.NeedsInput())
            ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        StopPreview();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void ScriptPane::PreviewControls(const Canvas& canvas, const Land* map, bool mapShown) {
    const bool ready = map && mapShown && !canvas.Moving() && !Busy();
    if (!ready && (Previewing() || playback_.Pending() || playback_.NeedsInput()))
        StopPreview();
    playback_.Update(ImGui::GetIO().DeltaTime);
    const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    if (!popup && ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_F7, ImGuiInputFlags_RouteGlobal))
        StopPreview();
    if (playback_.Pending()) {
        if (ImGui::Button("Cancel"))
            StopPreview();
        ImGui::SameLine();
        ImGui::TextDisabled("Preparing script...");
    } else if (Previewing()) {
        ImGui::BeginDisabled(!playback_.Run().Playing());
        if (ImGui::Button(playback_.Paused() ? "Resume" : "Pause"))
            playback_.Pause();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Restart"))
            playback_.Play();
        ImGui::SameLine();
        if (ImGui::Button("Stop"))
            StopPreview();
        Hint("Restore the editor view  /  Shift + F7");
        ImGui::SameLine();
        ImGui::TextColored(mint, "%.1f s", playback_.Run().Seconds());
    } else {
        ImGui::BeginDisabled(!ready);
        ImGui::PushStyleColor(ImGuiCol_Button, mint);
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        const bool play = ImGui::Button("Play block  F7");
        ImGui::PopStyleColor(2);
        Hint("Preview one script with fresh state. Live mission objects and other scripts are unavailable.");
        ImGui::EndDisabled();
        if (ready && (play || (!popup && ImGui::Shortcut(ImGuiKey_F7, ImGuiInputFlags_RouteGlobal)))) {
            challenge::PreviewFrame initial;
            initial.eye = canvas.CameraEye(*map);
            initial.focus = canvas.target;
            initial.lens = 2.f * std::atan(1.f / 3.2f);
            auto range = selection_.begin < selection_.end ? selection_ : challenge::Span{cursor_, cursor_};
            arguments_.clear();
            playback_.Request(Source().text, range, initial);
        }
        ImGui::SameLine();
        if (!map)
            ImGui::TextDisabled("Open a map to preview");
        else if (!mapShown)
            ImGui::TextDisabled("%s", hidden ? "Show the map with F6" : "Widen the map workspace");
        else if (!ready)
            ImGui::TextDisabled("Finish the current operation");
        else
            ImGui::TextDisabled("Select a script or click inside it");
    }
    PreviewParameters();
    if (!playback_.NeedsInput() && !playback_.Error().empty()) {
        if (ImGui::SmallButton("Dismiss"))
            StopPreview();
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, warning);
        const auto line = playback_.Run().Line();
        const auto prefix = line ? "Source L" + std::to_string(line) + "  " : "";
        ImGui::TextWrapped("%s%s", prefix.c_str(), playback_.Error().c_str());
        ImGui::PopStyleColor();
    }
}

void ScriptPane::DrawPreview(Canvas& canvas, SDL_GPUCommandBuffer* commands, const Land& map) {
    const auto pos = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
    if (size.x < 1 || size.y < 1)
        return;
    const auto pose = playback_.Run().Frame();
    auto view = PreviewCamera(pose, size.x / size.y);
    // Keep top-down maps orthographic through waits, fades, marker changes and roll.
    if (view && playback_.UsesEditorCamera(pose)) {
        const auto original = canvas.View(map, size.x / size.y);
        view = original;
        const float c = std::cos(pose.roll), s = std::sin(pose.roll);
        view->right = original.right * c + original.up * s;
        view->up = original.up * c - original.right * s;
    }
    if (!view) {
        ImGui::TextColored(warning, "Invalid script camera at %.1fs", playback_.Run().Seconds());
        return;
    }
    const auto dpi = ImGui::GetIO().DisplayFramebufferScale;
    const auto width = static_cast<unsigned>(size.x * dpi.x), height = static_cast<unsigned>(size.y * dpi.y);
    try {
        auto* surface = canvas.Play(map, commands, *view, nullptr, width, height);
        ImGui::InvisibleButton("Playback", size);
        ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(surface), pos, {pos.x + size.x, pos.y + size.y});
        Overlays(pose, *view, pos, size);
        PreviewStatus(playback_, pos, size.x);
    } catch (const std::exception& e) {
        StopPreview();
        message_ = e.what();
        ImGui::TextWrapped("%s", message_.c_str());
    }
}
}  // namespace studio::land
