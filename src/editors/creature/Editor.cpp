#include "Editor.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace studio::creature {
namespace {
constexpr SDL_DialogFileFilter filters[] = {{"Creatures", "fbx;glb;bwcreature;csk;stuff"}, {"Models", "fbx;glb"}, {"Project", "bwcreature"}};
constexpr float header = 56, footer = 35;

Camera Facing(const Skin& skin, bool face) {
    const auto& scene = skin.scene;
    const auto size = scene.high - scene.low;
    auto centre = scene.Center();
    centre.z += (skin.face.z - centre.z) * 0.62f;
    if (face) {
        centre = skin.face;
        centre.y -= size.y * 0.035f;
    }
    Camera camera;
    camera.yaw = std::numbers::pi_v<float> - (face ? 0.18f : 0.31f);
    camera.pitch = face ? 0.015f : 0.09f;
    camera.pivotOffset = centre - scene.Center();
    const bool imported = scene.format == "FBX" || scene.format.starts_with("GLB");
    const float radius = face ? size.y * (imported ? 0.34f : 0.15f) : std::max(size.x, size.y) * (imported ? 0.59f : 0.5f);
    camera.zoom = std::clamp(scene.radius / std::max(0.01f, radius), 0.5f, 10.0f);
    return camera;
}

void ImageAt(SDL_GPUTexture* texture, ImVec2 pos, float side) {
    if (!texture) return;
    ImGui::GetWindowDrawList()->AddImageRounded(reinterpret_cast<ImTextureID>(texture), pos, {pos.x + side, pos.y + side},
                                               {0, 0}, {1, 1}, IM_COL32_WHITE, 6);
}

int Limit(const Skin& skin, const char* name) {
    return skin.Supports(name) ? 100 : 0;
}
}  // namespace

Editor::Editor(SDL_GPUDevice* device, const std::string& source) : device_(device), view_(device), previews_(device) {
    if (!source.empty()) Open(source);
    else start_ = true;
}

Editor::~Editor() { Clear(); }

void Editor::Clear() {
    for (const auto& row : icons_) {
        for (auto* texture : row) {
            if (texture) SDL_ReleaseGPUTexture(device_, texture);
        }
    }
    icons_.clear();
}

Editor::Collection Editor::Scan(const std::string& path) {
    auto files = Library::Scan(Path(path));
    auto* selected = files.Find(files.preferred);
    Collection result;
    for (const auto* file : List(files)) {
        try {
            auto skin = Load(*file, files);
            if (file == selected || (!selected && skin.scene.title == "Lion")) result.start = result.skins.size();
            result.banks.emplace_back(*file, files, skin.bones);
            result.banks.back().Configure(skin);
            Project project;
            project.species = project.name = skin.scene.title;
            if (std::ranges::find(Archetypes(), project.species) != Archetypes().end()) project.archetype = project.species;
            result.saved.emplace_back(project);
            result.histories.emplace_back(project);
            result.projects.push_back(std::move(project));
            result.skins.push_back(std::move(skin));
        } catch (const std::runtime_error& e) {
            if (selected == file) throw;
            result.warning = Name(*file) + " / " + e.what();
        }
    }
    if (result.skins.empty()) throw std::runtime_error(result.warning.empty() ? "No creature skins found. Open the game folder." : result.warning);
    if (selected && std::ranges::none_of(result.skins, [&](const Skin& s) { return s.scene.location == selected->Location(); }))
        throw std::runtime_error("Select a creature CSK file.");
    return result;
}

void Editor::Open(const std::string& path) {
    if (pending_.valid()) return;
    const bool model = Key(path).ends_with(".glb") || Key(path).ends_with(".fbx");
    if (model || Key(path).ends_with(".bwcreature")) {
        try {
            AddProject(model ? ImportProject(Path(path)) : LoadProject(Path(path)));
            if (!model) data_.saved[current_] = Design();
        } catch (const std::exception& error) {
            status_ = error.what();
        }
        return;
    }
    status_ = "Reading skins, textures and animation banks...";
    pending_ = std::async(std::launch::async, Scan, path);
}

void Editor::Poll() {
    if (!pending_.valid() || pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        auto next = pending_.get();
        RetainEdits(next);
        Clear();
        data_ = std::move(next);
        icons_.resize(data_.skins.size());
        status_ = data_.warning;
        values_ = {};
        strands_ = {};
        fur_ = true;
        Choose(data_.start);
    } catch (const std::exception& e) {
        status_ = e.what();
    }
}

void Editor::Aim(bool face) {
    head_ = face;
    view_.camera = Facing(Active(), face);
    if (Design().Imported() && Design().rig.empty() && !Design().reverseFacing) view_.camera.yaw -= std::numbers::pi_v<float>;
    const auto scale = Active().Scale();
    if (head_) view_.camera.pivotOffset += faceOffset_;
    else if (scale > 1) view_.camera.pivotOffset += (Active().scene.Center() + view_.camera.pivotOffset) * (scale - 1);
    view_.camera.zoom /= head_ ? scale : std::max(1.0f, scale);
}

void Editor::Choose(std::size_t i) {
    current_ = i;
    values_ = Design().values;
    strands_ = Design().fur;
    fur_ = Design().showFur;
    if (Custom()) panel_ = Panel::Look;
    body_ = expression_ = {};
    faceOffset_ = {};
    view_.Changed(Active().scene);
    view_.selection.selected = -1;
    Hair();
    Update(values_);
    Aim(head_);
    scroll_ = true;
}

void Editor::Update(Appearance values) {
    auto& skin = Active();
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = std::clamp(values[i], -Limit(skin, axes[i].negative), Limit(skin, axes[i].positive));
    values.back() = std::max(values.back(), static_cast<int>(std::floor(skin.minimumSize * 200)) - 100);
    const auto oldAge = values_.back();
    values_ = values;
    Design().values = values_;
    view_.options.alignment = values[0] / 100.0f;
    Refresh();
    if (oldAge != values_.back()) Aim(head_);
}

void Editor::Refresh() {
    auto& skin = Active();
    Design().fur = strands_;
    Design().showFur = fur_;
    skin.Apply(values_, strands_);
    try {
        faceOffset_ = data_.banks[current_].Pose(skin, body_, expression_) - skin.face;
    } catch (const std::exception& error) {
        status_ = error.what();
        body_ = expression_ = {};
        skin.Apply(values_, strands_);
        faceOffset_ = {};
    }
    if (head_) view_.camera.pivotOffset = Facing(skin, true).pivotOffset + faceOffset_;
    view_.VerticesChanged();
}

void Editor::Reset() {
    if (Design().Procedural() && Design().rig.empty()) {
        Design().anatomy = {};
        BuildDesign();
        return;
    }
    Design().bodyTint = Design().eyeTint = Design().furTint = {1, 1, 1};
    Recolour();
    fur_ = true;
    strands_ = {};
    Hair();
    Update({});
}

void Editor::Hair() {
    Design().showFur = fur_;
    const auto& parts = Active().scene.parts;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].name.starts_with("Fur / ")) view_.selection.hidden[i] = !fur_ || !strands_.length || !strands_.thickness;
    }
}

void Editor::Step(int amount) {
    if (Custom() && Design().rig.empty()) return;
    auto next = values_;
    next[0] += amount;
    Update(next);
}

void Editor::Shortcuts() {
    if (ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) return;
    const auto pressed = [](ImGuiKey key) {
        return ImGui::Shortcut(key, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused | ImGuiInputFlags_Repeat);
    };
    if (pressed(ImGuiKey_LeftArrow) || pressed(ImGuiKey_Minus) || pressed(ImGuiKey_KeypadSubtract)) Step(-10);
    if (pressed(ImGuiKey_RightArrow) || pressed(ImGuiKey_Equal) || pressed(ImGuiKey_KeypadAdd)) Step(10);
    if (pressed(ImGuiKey_UpArrow)) Choose(current_ ? current_ - 1 : data_.skins.size() - 1);
    if (pressed(ImGuiKey_DownArrow)) Choose((current_ + 1) % data_.skins.size());
    ViewKeys();
}

void Editor::ViewKeys() {
    if (ImGui::IsKeyPressed(ImGuiKey_F, false)) Aim(false);
    if (ImGui::IsKeyPressed(ImGuiKey_H, false)) Aim(true);
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        if (body_.clip) body_.Toggle();
        else view_.spin = !view_.spin;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) Reset();
}

void Editor::Header(const Frame& frame) {
    ImGui::SetCursorPosY(16);
    Label("Creature Editor", 20, {0.96f, 0.97f, 0.98f, 1});
    FileActions(frame);
    ImGui::SameLine(ImGui::GetWindowWidth() - 224);
    ImGui::SetCursorPosY(12);
    ImGui::BeginDisabled(pending_.valid() || destination_.valid());
    const bool open = ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_O, ImGuiInputFlags_RouteGlobal);
    if (ImGui::Button("Open", {85, 32}) || open) ChooseSource(frame.window, filters, std::size(filters));
    Hint("Open an FBX or GLB model, project, CSK skin or STUFF archive");
    ImGui::SameLine();
    ImGui::SetCursorPosY(12);
    ImGui::PushStyleColor(ImGuiCol_Button, mint);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.49f, 0.94f, 0.83f, 1});
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    if (ImGui::Button("Game folder", {114, 32})) ChooseSource(frame.window, nullptr, 0);
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
}

SDL_GPUTexture* Editor::Preview(const Frame& frame, std::size_t index, int alignment) {
    auto& target = icons_[index][1 + alignment / 100];
    if (target || madeIcon_) return target;
    madeIcon_ = true;
    auto& skin = data_.skins[index];
    auto saved = std::move(skin.scene.vertices);
    const auto savedAppearance = skin.appearance;
    skin.Apply({alignment});
    data_.banks[index].Pose(skin, {}, {});
    skin.appearance = savedAppearance;
    Selection selection;
    selection.Reset(skin.scene);
    previews_.Upload(frame.commands, skin.scene);
    auto framing = Facing(skin, !data_.projects[index].Imported());
    const auto& project = data_.projects[index];
    if (project.Imported() && project.rig.empty() && !project.reverseFacing) framing.yaw -= std::numbers::pi_v<float>;
    const auto camera = framing.Frame(skin.scene, 1);
    const ViewOptions options{Shading::Solid, false, true, alignment / 100.0f, false};
    previews_.Draw(frame.commands, skin.scene, selection, camera, options, 176, 176);
    skin.scene.vertices = std::move(saved);
    target = previews_.TakeImage();
    return target;
}

void Editor::LibraryPanel(const Frame& frame) {
    Label("CREATURES");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%zu", data_.skins.size());
    ImGui::Spacing();
    ImGui::BeginChild("Library", {0, -40});
    for (std::size_t i = 0; i < data_.skins.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const auto& skin = data_.skins[i];
        const auto p = ImGui::GetCursorScreenPos();
        const auto w = ImGui::GetContentRegionAvail().x;
        if (ImGui::Selectable("##species", i == current_, 0, {w, 60})) Choose(i);
        if (scroll_ && i == current_) ImGui::SetScrollHereY();
        Hint(skin.scene.location);
        ImageAt(Preview(frame, i, 0), {p.x + 5, p.y + 4}, 52);
        RowText({p.x + 68, p.y + 10}, w - 70, data_.projects[i].name, i == current_ ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text), 16);
        const auto& project = data_.projects[i];
        const auto name = project.species.empty() ? (project.Imported() ? skin.scene.format : "Legacy design") : project.species;
        RowText({p.x + 68, p.y + 34}, w - 70, name, muted, 13);
        ImGui::PopID();
    }
    scroll_ = false;
    ImGui::EndChild();
    HistoryButtons();
}

void Editor::Toolbar() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 7});
    if (Choice("Body", !head_)) Aim(false);
    Hint("Frame the full body  ·  F");
    ImGui::SameLine();
    if (Choice("Face", head_)) Aim(true);
    Hint("Frame the face  ·  H");
    const char* styles[] = {"Solid", "Wire", "Normals", "UV"};
    for (int i = 0; i < static_cast<int>(std::size(styles)); ++i) {
        if (!i) ImGui::SameLine(ImGui::GetWindowWidth() - 254);
        else ImGui::SameLine();
        if (Choice(styles[i], view_.options.shading == Shading(i))) view_.options.shading = Shading(i);
    }
    ImGui::PopStyleVar();
}

void Editor::Portraits(const Frame& frame) {
    const float size = std::floor((ImGui::GetContentRegionAvail().x - 16) / 3);
    for (int i = -1; i <= 1; ++i) {
        if (i != -1) ImGui::SameLine();
        const bool supported = i == 0 || Active().Supports(i < 0 ? "evil" : "good");
        const auto p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        ImGui::BeginDisabled(!supported);
        if (ImGui::InvisibleButton("##look", {size, size})) Step(i * 100 - values_[0]);
        const auto accent = ImGui::IsItemHovered() || values_[0] == i * 100;
        if (supported) ImageAt(Preview(frame, current_, i * 100), p, size);
        const auto color = ImGui::ColorConvertFloat4ToU32(accent ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Border));
        ImGui::GetWindowDrawList()->AddRect(p, {p.x + size, p.y + size}, color, 6, 0, accent ? 2 : 1);
        Hint("Show this alignment with the current body settings");
        ImGui::EndDisabled();
        ImGui::PopID();
    }
}

void Editor::Controls() {
    auto next = values_;
    const auto& skin = Active();
    Label("BODY SHAPE");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {7, 4});
    for (std::size_t i = 1; i + 1 < std::size(axes); ++i) {
        const auto axis = axes[i];
        const auto low = -Limit(skin, axis.negative), high = Limit(skin, axis.positive);
        if (low == high) continue;
        ImGui::PushID(axis.label);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(axis.label);
        ImGui::SameLine(88);
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderInt("##shape", &next[i], low, high, "%d%%", ImGuiSliderFlags_AlwaysClamp);
        Hint(std::string(low ? axis.negative : "base") + " to " + (high ? axis.positive : "base"));
        ImGui::PopID();
    }
    const int minimum = static_cast<int>(std::floor(skin.minimumSize * 200)) - 100;
    float growth = 100.0f * skin.Growth();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Age");
    ImGui::SameLine(88);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##growth", &growth, 100 * skin.minimumSize, 100, "%.1f%%", ImGuiSliderFlags_AlwaysClamp))
        next.back() = std::clamp(static_cast<int>(std::lround(growth * 2)) - 100, minimum, 100);
    Hint("Growth as a percentage of maximum height. The game uses this value to drive young and old shapes.");
    ImGui::TextDisabled("Height  %.2f / %.2f", static_cast<double>(skin.Growth() * skin.maximumHeight), static_cast<double>(skin.maximumHeight));
    ImGui::PopStyleVar();
    if (next != values_) Update(next);
}

void Editor::Inspector(const Frame& frame) {
    ProjectName();
    SetupButton();
    if (Custom()) {
        if (Design().Imported() || !Design().rig.empty()) return ModelPanel(frame.window);
        RigPicker();
        DesignTools();
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {3, 7});
    const float width = (ImGui::GetContentRegionAvail().x - 16) / 3;
    if (Choice("Look", panel_ == Panel::Look, width - 11)) panel_ = Panel::Look;
    ImGui::SameLine();
    if (Choice("Motion", panel_ == Panel::Motion, width)) panel_ = Panel::Motion;
    ImGui::SameLine();
    if (Choice("Emotions", panel_ == Panel::Emotions, width + 11)) panel_ = Panel::Emotions;
    ImGui::PopStyleVar();
    Rule();
    if (panel_ == Panel::Look) {
        ImGui::BeginChild("Appearance");
        Look(frame);
        ImGui::EndChild();
    } else if (!data_.banks[current_].Issue().empty()) {
        ImGui::TextWrapped("%s", data_.banks[current_].Issue().c_str());
    } else if (panel_ == Panel::Motion) Animations();
    else Emotions();
}

void Editor::Look(const Frame& frame) {
    const auto& skin = Active();
    const auto low = -Limit(skin, "evil"), high = Limit(skin, "good");
    AlignmentLabel(low || high, false, values_[0]);
    if (low || high) Portraits(frame);
    ImGui::BeginDisabled(!low && !high);
    const auto next = AlignmentSlider(values_[0], 100, 10, low, high);
    if (next != values_[0]) Step(next - values_[0]);
    ImGui::EndDisabled();
    if (!low && !high) ImGui::TextDisabled("No alignment variants.");
    if (skin.bankAlignment) ImGui::TextWrapped("Recorded poses and fur only. No alternate diffuse maps.");
    if (skin.scene.materials.front().source.image == nullptr) ImGui::TextColored(warning, "Diffuse map unavailable");
    Rule();
    Controls();
    Rule();
    FurControls();
    Rule();
    Colours();
    if (ImGui::Button("Reset appearance", {-1, 0})) Reset();
    Hint("Restore body shape, alignment and fur  ·  R");
    Rule();
    Display();
}

void Editor::Display() {
    const auto& skin = Active();
    Label("DISPLAY");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 4});
    ImGui::Checkbox("Textures", &view_.options.textures);
    ImGui::SameLine(104);
    ImGui::Checkbox("Grid", &view_.options.grid);
    ImGui::Checkbox("Auto rotate", &view_.spin);
    ImGui::PopStyleVar();
    Rule();
    Label("SKIN DATA");
    Pair("Vertices", std::to_string(skin.vertices));
    Pair("Triangles", std::to_string(skin.triangles));
    Pair("Bones", std::to_string(skin.bones));
    Pair("Fur strands", std::to_string(skin.strands));
}

void Editor::Panes(const Frame& frame) {
    const auto [w, h] = EditorSize();
    const auto left = std::clamp(w * 0.18f, 195.0f, 262.0f);
    const auto right = std::clamp(w * 0.225f, 244.0f, 314.0f);
    const auto centre = w - left - right - 2;
    const auto height = h - header - footer - 2;
    madeIcon_ = false;
    Pane("Species", 0, header + 1, left, height);
    LibraryPanel(frame);
    ImGui::End();
    Pane("Views", left + 1, header + 1, centre, 50, {11, 10});
    Toolbar();
    ImGui::End();
    Pane("Properties", w - right, header + 1, right, height, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {15, 15});
    ImGui::BeginChild("Properties contents", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    Inspector(frame);
    ImGui::EndChild();
    ImGui::End();
    const float bar = body_.clip ? 86 : 0;
    if (body_.clip) {
        Pane("Playback", left + 1, h - footer - bar, centre, bar - 1, {12, 7});
        Timeline();
        ImGui::End();
    }
    Pane("Preview", left + 1, header + 52, centre, height - 51 - bar, {0, 0});
    view_.Draw(frame.commands, Active().scene);
    ImGui::End();
}

void Editor::Empty() {
    const auto [w, h] = EditorSize();
    Pane("Start", 0, header + 1, w, h - header - footer - 2);
    ImGui::SetCursorPos({w * 0.5f - 184, h * 0.41f});
    Label(pending_.valid() ? "Loading creature skins..." : "Create a creature", 24, mint);
    ImGui::SetCursorPosX(w * 0.5f - 184);
    Label("Drop an FBX or GLB model here or choose New.", 15);
    ImGui::End();
}

void Editor::Status() {
    if (!status_.empty()) {
        Label(status_.c_str(), 14, pending_.valid() || status_.starts_with("Saved") ? mint : warning);
        Hint(status_);
    } else if (data_.skins.empty()) {
        Label("Open a folder, creature skin or archive.");
    } else if (Custom()) {
        Label("Custom design     Drag  ·  Orbit     Right drag  ·  Pan     Scroll  ·  Zoom     F  ·  Body     H  ·  Face");
    } else if (!Active().warning.empty()) {
        Label(Active().warning.c_str(), 14, warning);
    } else {
        Label("Left / Right  ·  Alignment     Up / Down  ·  Creature     Drag  ·  Orbit     Right drag  ·  Pan     Scroll  ·  Zoom");
        ImGui::SameLine(ImGui::GetWindowWidth() - 153);
        Label("F  ·  Body      H  ·  Face", 13, mint);
    }
}

void Editor::Draw(const Frame& frame) {
    DropIcon();
    Poll();
    CompleteSave();
    if (!frame.open.empty()) Open(frame.open);
    const auto [w, h] = EditorSize();
    Pane("Header", 0, 0, w, header, {17, 14});
    Header(frame);
    NewDesign(frame.window);
    Settings();
    Tick();
    if (!data_.skins.empty()) Shortcuts();
    ImGui::End();
    if (data_.skins.empty()) Empty();
    else {
        Panes(frame);
        if (!ImGui::IsAnyItemActive()) data_.histories[current_].Record(Design());
    }
    Pane("Status", 0, h - footer, w, footer, {15, 10});
    Status();
    ImGui::End();
}
}  // namespace studio::creature
