#include "Editor.h"
#include "Sample.h"
#include "rendering/Widgets.h"
#include "model/Bwm.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace studio {
namespace {
constexpr SDL_DialogFileFilter filters[] = {{"BWM / STUFF", "bwm;stuff"}, {"BWM", "bwm"}, {"STUFF", "stuff"}};
std::string NameOf(const Asset& file) {
    return Utf8(Path(Key(file.name)).filename());
}

const char* Origin(const Asset& file) {
    if (file.packed.owner) return "STUFF";
    const auto path = Key(file.name);
    if (path.find("battle of the gods/") != std::string::npos) return "Battle of the Gods";
    if (path.find("art/skins/") != std::string::npos) return "Skin";
    if (path.find("art/features/") != std::string::npos) return "Feature";
    return "Model";
}

}  // namespace

Editor::Editor(SDL_GPUDevice* device, const std::string& source) : device_(device), view_(device), thumb_(device) {
    Set(-1);
    Filter();
    if (!source.empty()) Open(source);
}

void Editor::ClearPreviews() {
    for (auto [index, texture] : previews_) {
        if (texture) SDL_ReleaseGPUTexture(device_, texture);
    }
    previews_.clear();
}

Editor::~Editor() { ClearPreviews(); }

void Editor::Open(const std::string& path) {
    if (pending_.valid() || dialog_.valid()) return;
    if (Key(path).ends_with(".obj")) {
        Import(path);
        return;
    }
    if (dirty_) {
        openAfterDiscard_ = path;
        return;
    }
    error_.clear();
    pending_ = std::async(std::launch::async, [path] { return Library::Scan(Path(path)); });
}

void Editor::Poll() {
    if (!pending_.valid() || pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        auto library = pending_.get();
        auto entries = library.List(".bwm");
        if (entries.empty()) throw std::runtime_error(library.warnings.empty() ? "No .bwm files in this source." : library.warnings.front());
        auto wanted = library.Find(library.preferred);
        if (!wanted) wanted = library.Find("data/art/models/m_greekabode_a.bwm");
        const auto pos = std::find(entries.begin(), entries.end(), wanted);
        const int start = pos == entries.end() ? 0 : static_cast<int>(pos - entries.begin());
        ClearPreviews();
        library_ = std::move(library);
        files_ = std::move(entries);
        current_ = -1;
        search_[0] = 0;
        Filter();
        Set(start);
        if (!library_.warnings.empty() && error_.empty()) error_ = library_.warnings.front();
        scrollToFile_ = true;
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void Editor::Set(int index) {
    if (dirty_) {
        switchAfterDiscard_ = index;
        return;
    }
    try {
        auto next = index < 0 ? Windmill() : LoadBwm(*files_.at(index), &library_);
        scene_ = std::move(next);
        points_.Reset(scene_);
        ResetTransform();
        notice_.clear();
        lastCopy_.clear();
        current_ = index;
        const Asset* file = index < 0 ? nullptr : files_.at(index);
        siblings_ = file ? library_.AlignmentMeshes(file->name) : AlignmentFiles{};
        view_.options.alignment = 0;
        if (siblings_.neutral) {
            if (file == siblings_.evil) view_.options.alignment = -1;
            if (file == siblings_.good) view_.options.alignment = 1;
        }
        view_.Changed(scene_);
        error_.clear();
    } catch (const std::exception& e) {
        error_ = NameOf(*files_.at(index)) + " · " + e.what();
    }
}

void Editor::Filter() {
    filtered_.clear();
    const std::string term = Key(search_);
    if (files_.empty() && std::string_view("windmill").find(term) != std::string_view::npos) filtered_.push_back(-1);
    for (std::size_t i = 0; i < files_.size(); ++i) {
        if (Key(files_[i]->name).find(term) != std::string::npos) filtered_.push_back(static_cast<int>(i));
    }
}

void Editor::Header(const Frame& frame) {
    ImGui::SetCursorPosY(16);
    Label("Model Editor", 20, {0.96f, 0.97f, 0.98f, 1});
    Files(frame);
    ImGui::SameLine(ImGui::GetWindowWidth() - 285);
    ImGui::SetCursorPosY(12);
    ImGui::BeginDisabled(pending_.valid() || dialog_.valid());
    if (ImGui::Button("Open file", {111, 32})) ChooseSource(frame.window, filters, std::size(filters));
    Hint("Open a BWM or STUFF file  ·  Ctrl / Cmd + O");
    ImGui::SameLine();
    ImGui::SetCursorPosY(12);
    ImGui::PushStyleColor(ImGuiCol_Button, mint);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.49f, 0.94f, 0.83f, 1});
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    if (ImGui::Button("Open folder", {148, 32})) ChooseSource(frame.window, nullptr, 0);
    ImGui::PopStyleColor(3);
    Hint("Choose the game folder, Data folder or a directory of models");
    ImGui::EndDisabled();
}

void Editor::PreviewRow(int index, const Frame& frame) {
    const auto p = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const bool selected = current_ == index;
    ImGui::PushID(index);
    if (ImGui::Selectable("##model", selected, 0, {width, 54})) Set(index);
    Hint(index < 0 ? "Studio sample" : files_[index]->Location());
    Generate(index, frame);
    auto it = previews_.find(index);
    if (it != previews_.end() && it->second) {
        ImGui::GetWindowDrawList()->AddImageRounded(reinterpret_cast<ImTextureID>(it->second), {p.x + 3, p.y + 4}, {p.x + 49, p.y + 50},
                                                    {0, 0}, {1, 1}, IM_COL32_WHITE, 6);
    }
    const auto name = index < 0 ? scene_.title : Utf8(Path(NameOf(*files_[index])).stem());
    const auto origin = index < 0 ? "Built-in sample" : Origin(*files_[index]);
    RowText({p.x + 60, p.y + 8}, width - 61, name, selected ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text), 15);
    if (it != previews_.end() && !it->second) RowText({p.x + 60, p.y + 29}, width - 61, "Unreadable", warning, 13);
    else RowText({p.x + 60, p.y + 29}, width - 61, origin, muted, 13);
    ImGui::PopID();
}

void Editor::Generate(int index, const Frame& frame) {
    if (generated_ || previews_.contains(index)) return;
    generated_ = true;
    try {
        auto preview = index < 0 ? Windmill() : LoadBwm(*files_[index], &library_, false);
        Selection selection;
        selection.Reset(preview);
        thumb_.Upload(frame.commands, preview);
        thumb_.Draw(frame.commands, preview, selection, Camera{}.Frame(preview, 1), ViewOptions(Shading::Solid, false, true), 96, 96);
        previews_[index] = thumb_.TakeImage();
    } catch (const std::runtime_error&) {
        previews_[index] = nullptr;
    }
}

void Editor::Browser(const Frame& frame) {
    Label("MODEL LIBRARY");
    ImGui::SameLine();
    const auto count = std::to_string(filtered_.size());
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 15 - ImGui::CalcTextSize(count.c_str()).x);
    ImGui::TextColored(mint, "%s", count.c_str());
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##search", "Search models...", search_, sizeof(search_), ImGuiInputTextFlags_EscapeClearsAll)) Filter();
    ImGui::Spacing();
    ImGui::BeginChild("list", {0, -1});
    if (scrollToFile_) {
        auto it = std::find(filtered_.begin(), filtered_.end(), current_);
        if (it != filtered_.end()) ImGui::SetScrollY(static_cast<float>(it - filtered_.begin()) * 62);
        scrollToFile_ = false;
    }
    generated_ = false;
    if (filtered_.empty()) ImGui::TextDisabled("No matching models.");
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(filtered_.size()), 62);
    while (clip.Step()) {
        for (int j = clip.DisplayStart; j < clip.DisplayEnd; ++j) PreviewRow(filtered_[j], frame);
    }
    if (files_.empty() && search_[0] == 0) {
        Rule();
        ImGui::PushTextWrapPos();
        ImGui::TextColored(muted, "Drop a .bwm file or Everything.stuff here.");
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
}

void Editor::ChangeLevel(unsigned level) {
    view_.selection.level = level;
    view_.selection.selected = -1;
    view_.selection.solo = false;
}

void Editor::TextureDetails(const Material& material) {
    if (material.cutout == Cutout::EmptyYard) {
        ImGui::TextColored(warning, "Approximate yard colour");
        Hint(material.source.name + " contains no visible pixels. Showing an approximate earth colour.");
        return;
    }
    const auto mix = material.Blend(view_.options.alignment);
    const auto& dominant = mix.weight > 0.5f ? mix.to : mix.from;
    const bool missing = !dominant.image && !dominant.name.empty();
    ImGui::TextColored(missing ? warning : muted, "%s", dominant.name.empty() ? "Solid material" : dominant.name.c_str());
    if (missing) Hint(dominant.name + " · Texture unavailable");
    else if (mix.weight > 0 && mix.weight < 1) Hint(mix.from.name + "  +  " + mix.to.name);
    else Hint(dominant.name);
}

void Editor::SetAlignment(int percent) {
    if (siblings_.neutral) {
        const auto* file = percent < 0 ? siblings_.evil : percent > 0 ? siblings_.good : siblings_.neutral;
        auto it = std::find(files_.begin(), files_.end(), file);
        if (it == files_.end()) return;
        const auto camera = view_.camera;
        Set(static_cast<int>(it - files_.begin()));
        view_.camera = camera;
        scrollToFile_ = true;
    } else {
        view_.options.alignment = percent / 100.0f;
    }
    view_.options.shading = Shading::Solid;
    view_.options.textures = true;
}

void Editor::Alignment() {
    const bool discrete = siblings_.neutral != nullptr;
    const bool evil = discrete || std::ranges::any_of(scene_.materials, &Material::HasEvil);
    const bool good = discrete || std::ranges::any_of(scene_.materials, &Material::HasGood);
    const bool enabled = evil || good;
    const int limit = discrete ? 1 : 100;
    const int step = std::min(limit, 10);
    const int value = static_cast<int>(std::lround(view_.options.alignment * limit));
    AlignmentLabel(enabled, discrete, value);
    ImGui::BeginDisabled(!enabled);
    const auto next = AlignmentSlider(value, limit, step, evil ? -limit : 0, good ? limit : 0);
    ImGui::EndDisabled();
    if (next != value) SetAlignment(next * 100 / limit);
}

void Editor::Controls() {
    Alignment();
    Rule();
    Label("VIEW OPTIONS");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 5});
    ImGui::Checkbox("Grid", &view_.options.grid);
    ImGui::Checkbox("Auto rotate", &view_.spin);
    ImGui::Checkbox("Orthographic", &view_.camera.orthographic);
    ImGui::BeginDisabled(scene_.markers.empty());
    ImGui::Checkbox("Attachment points", &view_.markers);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(scene_.circles.empty() && scene_.hull.empty());
    ImGui::Checkbox("Footprint", &view_.footprint);
    ImGui::EndDisabled();
    const bool mapped = std::any_of(scene_.materials.begin(), scene_.materials.end(), [](const auto& m) { return m.source.image != nullptr; });
    ImGui::BeginDisabled(!mapped);
    ImGui::Checkbox("DDS textures", &view_.options.textures);
    ImGui::EndDisabled();
    if (!mapped) Hint("No matching DDS textures found.");
    ImGui::PopStyleVar();
}

void Editor::Parts() {
    auto& sel = view_.selection;
    ImGui::BeginChild("parts", {0, -119});
    for (std::size_t i = 0; i < scene_.parts.size(); ++i) {
        const auto& part = scene_.parts[i];
        if (part.level != sel.level) continue;
        ImGui::PushID(static_cast<int>(i));
        bool visible = !sel.hidden[i];
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {3, 3});
        if (ImGui::Checkbox("##on", &visible)) {
            sel.hidden[i] = !visible;
            sel.solo = false;
        }
        ImGui::PopStyleVar();
        ImGui::SameLine();
        const auto& material = scene_.materials[part.material];
        const auto tint = material.tint;
        auto p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled({p.x + 6, p.y + 10}, 5, ImGui::ColorConvertFloat4ToU32({tint.x, tint.y, tint.z, 1}));
        ImGui::Dummy({12, 20});
        ImGui::SameLine();
        const bool activePart = sel.selected == static_cast<int>(i);
        if (ImGui::Selectable("##select", activePart, 0, {0, 21})) {
            sel.selected = activePart ? -1 : static_cast<int>(i);
            if (activePart) sel.solo = false;
        }
        const auto label = ImGui::GetItemRectMin();
        RowText({label.x + 5, label.y + 6}, ImGui::GetItemRectSize().x - 7, part.name, visible ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : muted, 14);
        Hint(part.name + "  /  " + material.name + "  /  " + std::to_string(part.count / 3) + " triangles");
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::Separator();
    PartDetails();
}

void Editor::PartDetails() {
    auto& sel = view_.selection;
    if (sel.selected < 0) {
        Label("PART DETAILS");
        ImGui::TextDisabled("Select a part to inspect it.");
        return;
    }
    const auto& part = scene_.parts[sel.selected];
    const auto& m = scene_.materials[part.material];
    ImGui::TextColored(mint, "%s", part.name.c_str());
    Hint(part.name);
    ImGui::Text("%s  ·  %u triangles", m.name.c_str(), part.count / 3);
    Hint(m.name);
    TextureDetails(m);
    if (Choice("Isolate", sel.solo)) sel.solo = !sel.solo;
    ImGui::SameLine();
    if (ImGui::Button("Deselect")) {
        sel.solo = false;
        sel.selected = -1;
    }
}

void Editor::Inspector() {
    Label(dirty_ ? "UNSAVED CHANGES" : "MODEL DETAILS", 13, dirty_ ? warning : muted);
    ImGui::PushFont(nullptr, 19);
    ImGui::TextUnformatted(scene_.title.c_str());
    ImGui::PopFont();
    Hint(scene_.location);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {3, 6});
    const float width = (ImGui::GetContentRegionAvail().x - 16) / 3;
    if (Choice("Parts", tab_ == Tab::Parts, width - 10)) tab_ = Tab::Parts;
    ImGui::SameLine();
    if (Choice("Transform", tab_ == Tab::Transform, width + 18)) tab_ = Tab::Transform;
    ImGui::SameLine();
    if (Choice("Points", tab_ == Tab::Points, width - 8)) tab_ = Tab::Points;
    ImGui::PopStyleVar();
    Rule();
    if (tab_ == Tab::Parts) return Details();
    ImGui::BeginChild("Editor");
    ImGui::BeginDisabled(current_ < 0 || pending_.valid() || dialog_.valid());
    if (tab_ == Tab::Transform) Transform();
    else if (points_.Draw(scene_, view_)) Edited();
    ImGui::EndDisabled();
    ImGui::EndChild();
}

void Editor::Details() {
    const auto& sel = view_.selection;
    unsigned triangles = 0, parts = 0;
    for (std::size_t i = 0; i < scene_.parts.size(); ++i) {
        if (!sel.Draw(scene_, i)) continue;
        triangles += scene_.parts[i].count / 3;
        ++parts;
    }
    Pair("Format", scene_.format);
    Pair("Total vertices", std::to_string(scene_.vertices.size()));
    unsigned mapped = 0, named = 0;
    for (const auto& material : scene_.materials) {
        mapped += bool(material.source.image);
        named += !material.source.name.empty();
    }
    Pair("DDS references", std::to_string(mapped) + " / " + std::to_string(named));
    if (named > mapped) Hint("Unresolved texture references use a solid preview material.");
    Pair("Visible triangles", std::to_string(triangles));
    Pair("Visible parts", std::to_string(parts));
    const auto size = scene_.high - scene_.low;
    char dimensions[96];
    std::snprintf(dimensions, sizeof(dimensions), "%.2f × %.2f × %.2f", size.x, size.y, size.z);
    Pair("X Y Z", dimensions);
    Rule();
    Label("PARTS");
    ImGui::SameLine(ImGui::GetWindowWidth() - 100);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 5);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 4});
    if (ImGui::SmallButton("Show all")) {
        std::fill(view_.selection.hidden.begin(), view_.selection.hidden.end(), false);
        view_.selection.solo = false;
    }
    ImGui::PopStyleVar();
    Parts();
}

void Editor::Toolbar() {
    const char* labels[] = {"Solid", "Wireframe", "Normals", "UV"};
    const bool narrow = ImGui::GetWindowWidth() < 488;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(narrow ? 6 : 10, 7));
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine(0, 4);
        const auto mode = static_cast<Shading>(i);
        ImGui::BeginDisabled(mode == Shading::Uv && !scene_.hasUv);
        if (Choice(labels[i], view_.options.shading == mode)) view_.options.shading = mode;
        ImGui::EndDisabled();
    }
    ImGui::SameLine(ImGui::GetWindowWidth() - (narrow ? 145 : 175));
    auto lod = [](unsigned n) { return "LOD " + std::to_string(n); };
    ImGui::SetNextItemWidth(narrow ? 72 : 87);
    if (ImGui::BeginCombo("##lod", lod(view_.selection.level).c_str())) {
        for (auto level : scene_.levels) {
            if (ImGui::Selectable(lod(level).c_str(), level == view_.selection.level)) ChangeLevel(level);
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Fit", {53.0f, 0})) view_.camera = {};
    Hint("Reset camera  ·  F");
    ImGui::PopStyleVar();
}

void Editor::Shortcuts(const Frame& frame) {
    if (ImGui::GetIO().WantTextInput || dialog_.valid() || pending_.valid()) return;
    if (current_ >= 0 && ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) Save(frame.window);
    if (ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) ChooseSource(frame.window, filters, std::size(filters));
    if (ImGui::IsKeyPressed(ImGuiKey_F)) view_.camera = {};
    if (ImGui::IsKeyPressed(ImGuiKey_Space)) view_.spin = !view_.spin;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        error_.clear();
        notice_.clear();
        view_.selection.selected = -1;
        view_.selection.solo = false;
    }
    CycleModels();
}

void Editor::CycleModels() {
    if (filtered_.empty()) return;
    int delta = int(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
    if (!delta || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) return;
    auto found = std::find(filtered_.begin(), filtered_.end(), current_);
    const int count = static_cast<int>(filtered_.size());
    const int pos = found == filtered_.end() ? 0 : (static_cast<int>(found - filtered_.begin()) + delta + count) % count;
    Set(filtered_[pos]);
    scrollToFile_ = true;
}

void Editor::Draw(const Frame& frame) {
    const auto [w, h] = EditorSize();
    const float left = std::clamp(w * 0.202f, 198.0f, 305.0f);
    const float right = std::clamp(w * 0.21f, 230.0f, 320.0f);
    const float center = w - left - right - 2;
    const float bottom = h - 35;
    const float controls = bottom - 361;
    Poll();
    PollEdit();
    if (!frame.open.empty()) Open(frame.open);
    Pane("Header", 0, 0, w, 56, {17, 14});
    Shortcuts(frame);
    Header(frame);
    Confirm();
    ImGui::End();
    Pane("Browser", 0, 57, left, controls - 58);
    ImGui::BeginDisabled(dialog_.valid() || pending_.valid());
    Browser(frame);
    ImGui::EndDisabled();
    ImGui::End();
    Pane("Controls", 0, controls, left, bottom - controls - 1);
    ImGui::BeginDisabled(dialog_.valid() || pending_.valid());
    Controls();
    ImGui::EndDisabled();
    ImGui::End();
    Pane("Tools", left + 1, 57, center, 50, {11, 10});
    ImGui::BeginDisabled(dialog_.valid());
    Toolbar();
    ImGui::EndDisabled();
    ImGui::End();
    Pane("Canvas", left + 1, 108, center, bottom - 109, {0, 0});
    view_.Draw(frame.commands, scene_);
    ImGui::End();
    Pane("Inspector", w - right, 57, right, bottom - 58);
    Inspector();
    ImGui::End();
    Pane("Status", 0, bottom, w, 35, {15, 10});
    if (pending_.valid()) Label("Scanning files...", 14, mint);
    else if (!error_.empty()) {
        Label(error_.c_str(), 14, warning);
        Hint(error_ + "  /  Esc");
    } else if (!notice_.empty()) {
        Label(notice_.c_str(), 14, mint);
        Hint(notice_);
    } else {
        Label("Left drag  ·  Orbit      Right drag  ·  Pan      Scroll  ·  Zoom      F  ·  Fit");
        ImGui::SameLine(w - 160);
        ImGui::TextColored(mint, "%s   /   %.0f%%", SDL_GetGPUDeviceDriver(device_), view_.camera.zoom * 100);
    }
    ImGui::End();
}
}  // namespace studio
