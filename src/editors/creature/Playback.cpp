#include "StudioBridge.h"
#include "Editor.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>

namespace studio::creature {
namespace {
constexpr float rates[] = {0.25f, 0.5f, 1, 1.5f, 2};
constexpr const char* speeds[] = {"0.25x", "0.5x", "1x", "1.5x", "2x"};

bool Amount(const char* title, int& value) {
    const auto initial = value;
    ImGui::PushID(title);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(title);
    ImGui::SameLine(78);
    ImGui::BeginDisabled(value <= 0);
    if (ImGui::Button("-", {23, 24})) value -= 10;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-31);
    ImGui::SliderInt("##percent", &value, 0, FurSettings::maximum, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine();
    ImGui::BeginDisabled(value >= FurSettings::maximum);
    if (ImGui::Button("+", {23, 24})) value += 10;
    ImGui::EndDisabled();
    ImGui::PopID();
    value = std::clamp(value, 0, FurSettings::maximum);
    return value != initial;
}

bool Matches(const Clip& clip, bool reactions, const std::string& filter) {
    if (!clip.primary || clip.expression || (reactions && !sdk::Reaction(clip.code))) return false;
    return filter.empty() || Key(clip.label).find(filter) != std::string::npos || Key(clip.code).find(filter) != std::string::npos;
}

bool ClipRow(const Clip& clip, bool selected) {
    ImGui::PushID(clip.id);
    const float width = ImGui::GetContentRegionAvail().x;
    const auto pos = ImGui::GetCursorScreenPos();
    const bool play = ImGui::Selectable("##clip", selected, 0, {width, 24});
    const auto color = selected ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text);
    RowText({pos.x + 3, pos.y + 4}, width - 53, clip.label, color, 15);
    char duration[32];
    SDL_snprintf(duration, sizeof(duration), "%.2fs", static_cast<double>(clip.duration));
    RowText({pos.x + width - 43, pos.y + 5}, 43, duration, muted, 13);
    Hint(clip.code + "  /  " + std::to_string(clip.frames) + " frames");
    ImGui::PopID();
    return play;
}
}  // namespace

void Editor::FurControls() {
    if (!Active().strands) {
        Label("FUR");
        ImGui::TextDisabled("No strands for this skin.");
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4, 4});
    if (ImGui::Checkbox("Fur", &fur_)) Hair();
    Hint("Preview the strands from the companion CHA file");
    ImGui::SameLine();
    ImGui::TextColored(muted, "%u strands", Active().strands);
    ImGui::BeginDisabled(!fur_);
    const bool thickness = Amount("Thickness", strands_.thickness);
    const bool length = Amount("Length", strands_.length);
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    if (thickness || length) {
        Hair();
        Refresh();
    }
}

void Editor::Tick() {
    if (!body_.playing && !expression_.playing) return;
    const float delta = ImGui::GetIO().DeltaTime;
    body_.Advance(delta * rates[speed_], loop_);
    expression_.Advance(delta, false);
    Refresh();
}

void Editor::Play(const Clip& clip) {
    if (clip.expression) expression_ = {&clip, 0, true};
    else body_ = {&clip, 0, true};
    Refresh();
    if (clip.expression != head_) Aim(clip.expression);
}

void Editor::Variants() {
    const auto* current = body_.clip;
    const auto options = data_.banks[current_].Versions(current ? current->id : -1);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(muted, "Variant");
    ImGui::SameLine();
    ImGui::BeginDisabled(options.size() <= 1);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##variant", current ? current->variant.c_str() : "Select a clip")) {
        for (const auto& clip : options) {
            if (ImGui::Selectable(clip.variant.c_str(), current == &clip)) Play(clip);
        }
        ImGui::EndCombo();
    }
    Hint("Recorded versions of the selected animation. Look settings remain independent.");
    ImGui::EndDisabled();
}

void Editor::Animations() {
    const auto& clips = data_.banks[current_].Clips();
    const float half = (ImGui::GetContentRegionAvail().x - 8) / 2;
    if (Choice("All clips", !reactions_, half)) reactions_ = false;
    ImGui::SameLine();
    if (Choice("Reactions", reactions_, half)) reactions_ = true;
    Hint("Individual actions including happy, sad, angry and frightened reactions");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##find", "Search walk, happy, fight...", filter_.data(), filter_.size());
    if (!Design().Imported() || !Design().rig.empty()) Variants();
    const auto filter = Key(filter_.data());
    const auto match = [&](const Clip& clip) { return Matches(clip, reactions_, filter); };
    const auto count = std::ranges::count_if(clips, match);
    Label("ANIMATIONS");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%d", static_cast<int>(count));
    ImGui::BeginChild("Clips");
    if (!count) ImGui::TextDisabled("No matching clips.");
    for (const auto& clip : clips) {
        if (!match(clip)) continue;
        if (ClipRow(clip, body_.clip && body_.clip->id == clip.id)) Play(clip);
    }
    ImGui::EndChild();
}

void Editor::ExpressionControls() {
    const auto* clip = expression_.clip;
    if (!clip) {
        ImGui::TextWrapped("Select an expression to preview it on its own or over a motion clip.");
        return;
    }
    ImGui::TextColored(mint, "%s", clip->label.c_str());
    float amount = clip->duration ? expression_.time * 100 / clip->duration : 100;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##expression", &amount, 0, 100, "Intensity  %.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
        expression_ = {clip, amount * 0.01f * clip->duration, false};
        Refresh();
    }
    const float half = (ImGui::GetContentRegionAvail().x - 8) / 2;
    if (ImGui::Button("Replay", {half, 0})) Play(*clip);
    ImGui::SameLine();
    if (ImGui::Button("Clear", {half, 0})) {
        expression_ = {};
        Refresh();
    }
}

void Editor::Emotions() {
    const auto& clips = data_.banks[current_].Clips();
    Label("FACIAL EXPRESSIONS");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%d", static_cast<int>(std::ranges::count_if(clips, &Clip::expression)));
    ExpressionControls();
    Rule();
    ImGui::BeginChild("Expressions");
    for (const auto& clip : clips) {
        if (!clip.expression) continue;
        if (ImGui::Selectable(clip.label.c_str(), expression_.clip == &clip, 0, {0, 24})) Play(clip);
        Hint(clip.code);
    }
    ImGui::EndChild();
}

void Editor::Timeline() {
    const auto& clip = *body_.clip;
    const auto p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {7, 5});
    if (ImGui::Button(body_.playing ? "Pause" : "Play", {62, 0})) body_.Toggle();
    Hint("Play or pause  ·  Space");
    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
        body_ = {};
        Refresh();
    }
    Hint("Clear the body clip and keep the current expression");
    ImGui::SameLine();
    ImGui::Checkbox("Loop", &loop_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(77);
    ImGui::Combo("##speed", &speed_, speeds, static_cast<int>(std::size(speeds)));
    ImGui::SameLine();
    const auto x = ImGui::GetCursorScreenPos().x;
    RowText({x + 4, p.y + 5}, ImGui::GetContentRegionAvail().x - 4, clip.label, mint, 15);
    ImGui::NewLine();
    ImGui::SetNextItemWidth(-109);
    if (ImGui::SliderFloat("##position", &body_.time, 0, clip.duration, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
        body_.playing = false;
        Refresh();
    }
    ImGui::SameLine();
    ImGui::Text("%.2f / %.2fs", static_cast<double>(body_.time), static_cast<double>(clip.duration));
    ImGui::PopStyleVar();
}
}  // namespace studio::creature
