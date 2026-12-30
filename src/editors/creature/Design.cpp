#include "Editor.h"

#include "assets/Dialog.h"
#include "model/Exchange.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace studio::creature {
namespace {
constexpr SDL_DialogFileFilter projectType{"Creature project", "bwcreature"};
constexpr SDL_DialogFileFilter meshType{"Wavefront mesh", "obj"};

bool Colour(const char* name, Point& c) {
    float rgb[] = {c.x, c.y, c.z};
    ImGui::PushID(name);
    const bool changed = ImGui::ColorEdit3("##colour", rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
    ImGui::SameLine();
    ImGui::TextUnformatted(name);
    if (changed) c = {rgb[0], rgb[1], rgb[2]};
    ImGui::PopID();
    return changed;
}

bool Slider(const char* label, float& value) {
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(87);
    ImGui::SetNextItemWidth(-1);
    float percent = value * 100;
    const bool changed = ImGui::SliderFloat("##amount", &percent, 0, 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp);
    if (changed) value = percent / 100;
    ImGui::PopID();
    return changed;
}

bool Button(const char* label, float width) {
    ImGui::SetCursorPosY(12);
    const bool clicked = ImGui::Button(label, {width, 32});
    ImGui::SameLine();
    return clicked;
}

}  // namespace

bool Editor::Dirty() const {
    for (std::size_t i = 0; i < data_.projects.size(); ++i) {
        if (data_.saved[i] != data_.projects[i]) return true;
    }
    return false;
}

void Editor::RetainEdits(Collection& next) {
    // Keep custom designs and modified skins, including their original animation banks.
    for (std::size_t i = 0; i < data_.projects.size(); ++i) {
        const auto& project = data_.projects[i];
        Project original;
        original.name = original.species = project.species;
        if (std::ranges::find(Archetypes(), project.species) != Archetypes().end()) original.archetype = project.species;
        if (!project.species.empty() && project == original && !data_.histories[i].CanRedo()) continue;
        if (project.species.empty() && i == current_) next.start = next.skins.size();
        next.skins.push_back(std::move(data_.skins[i]));
        next.banks.push_back(std::move(data_.banks[i]));
        next.histories.push_back(std::move(data_.histories[i]));
        next.projects.push_back(project);
        next.saved.push_back(std::move(data_.saved[i]));
    }
}

Actor Editor::Assemble(const Project& project) {
    const auto& species = project.species.empty() ? project.rig : project.species;
    const auto match = std::ranges::find(data_.projects, species, &Project::species);
    if (species.empty() || match == data_.projects.end()) return MakeActor(project);
    const auto i = static_cast<std::size_t>(match - data_.projects.begin());
    return MakeActor(project, &data_.skins[i], &data_.banks[i]);
}

bool Editor::Replace(Project project) {
    try {
        auto next = Assemble(project);
        Design() = std::move(project);
        Active() = std::move(next.skin);
        data_.banks[current_] = std::move(next.motion);
        staleIcon_ = current_;
        Choose(current_);
        status_.clear();
        return true;
    } catch (const std::exception& e) {
        status_ = e.what();
        return false;
    }
}

void Editor::AddProject(Project project) {
    auto [skin, motion] = Assemble(project);
    data_.skins.push_back(std::move(skin));
    data_.banks.push_back(std::move(motion));
    data_.saved.emplace_back(std::nullopt);
    data_.histories.emplace_back(project);
    data_.projects.push_back(std::move(project));
    icons_.resize(data_.skins.size());
    head_ = palette_ = false;
    panel_ = Panel::Look;
    Choose(data_.skins.size() - 1);
    view_.options.shading = Shading::Solid;
    status_.clear();
}

void Editor::Restore(const Project& design) {
    if (Custom()) {
        Replace(design);
        return;
    }
    Design() = design;
    Recolour();
    strands_ = Design().fur;
    fur_ = Design().showFur;
    Hair();
    Update(Design().values);
}

void Editor::HistoryButtons() {
    auto& history = data_.histories[current_];
    const bool keys = !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    const float width = (ImGui::GetContentRegionAvail().x - 16) / 3;
    ImGui::BeginDisabled(!history.CanUndo());
    if (ImGui::Button("Undo", {width, 30}) || (keys && ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal)))
        Restore(history.Undo());
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!history.CanRedo());
    const auto redo = ImGuiMod_Shortcut | ImGuiMod_Shift | ImGuiKey_Z;
    if (ImGui::Button("Redo", {width, 30}) || (keys && ImGui::Shortcut(redo, ImGuiInputFlags_RouteGlobal)))
        Restore(history.Redo());
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Copy", {width, 30})) {
        auto copy = Design();
        copy.name = copy.name.size() > 122 ? "Copy" : copy.name + " copy";
        AddProject(std::move(copy));
    }
    Hint("Duplicate this design as an independent project");
}

void Editor::BuildDesign() {
    auto& skin = Active();
    const auto camera = view_.camera;
    staleIcon_ = current_;
    skin = Create(Design().anatomy);
    skin.scene.title = Design().name;
    view_.Changed(skin.scene);
    Aim(head_);
    view_.camera.yaw = camera.yaw;
    view_.camera.pitch = camera.pitch;
    view_.camera.panX = camera.panX;
    view_.camera.panY = camera.panY;
    view_.camera.zoom = camera.zoom;
}

void Editor::ProjectName() {
    char name[128];
    std::snprintf(name, sizeof(name), "%s", Design().name.c_str());
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##name", "Name your creature", name, sizeof(name))) {
        Design().name = name;
        if (Custom()) Active().scene.title = name;
    }
    Hint(Custom() ? "Project name" : Active().scene.location);
}

void Editor::FileActions(const Frame& frame) {
    ImGui::SameLine(ImGui::GetWindowWidth() - 575);
    ImGui::BeginDisabled(pending_.valid() || destination_.valid());
    if (Button("New", 58)) start_ = true;
    ImGui::BeginDisabled(data_.skins.empty());
    const bool save = ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_S, ImGuiInputFlags_RouteGlobal);
    if (Button("Save as", 81) || (save && !data_.skins.empty() && !destination_.valid())) {
        saving_ = Design();
        savingIndex_ = current_;
        operation_ = Operation::Save;
        destination_ = Dialog::Save(frame.window, projectType, "Creature.bwcreature");
    }
    if (Button("Export OBJ", 103)) {
        saving_ = Design();
        exporting_ = Active().scene;
        if (!fur_ || !strands_.length || !strands_.thickness) std::erase_if(exporting_.parts, [](const Part& part) { return part.name.starts_with("Fur / "); });
        operation_ = Operation::Export;
        destination_ = Dialog::Save(frame.window, meshType, "Creature.obj");
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (Button("Guide", 70)) ImGui::OpenPopup("Creature settings");
}

void Editor::CompleteSave() {
    if (!destination_.valid() || destination_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    auto scene = std::move(exporting_);
    try {
        const auto selected = destination_.get();
        if (selected.empty()) return;
        if (operation_ == Operation::Model || operation_ == Operation::Clips) return ImportResult(selected);
        auto output = Path(selected);
        if (!output.has_extension()) output += operation_ == Operation::Save ? ".bwcreature" : ".obj";
        if (operation_ == Operation::Save) {
            SaveProject(saving_, output);
            data_.saved.at(savingIndex_) = saving_;
        } else ExportObj(scene, scene.levels.front(), saving_.values[0] / 100.0f, output);
        status_ = "Saved  " + Utf8(output);
    } catch (const std::exception& e) {
        status_ = e.what();
    }
}

void Editor::Recolour() {
    Tint(Active(), Design());
    staleIcon_ = current_;
}

void Editor::DropIcon() {
    if (staleIcon_ >= icons_.size()) return;
    auto& row = icons_[staleIcon_];
    for (auto* texture : row) {
        if (texture) SDL_ReleaseGPUTexture(device_, texture);
    }
    row = {};
    staleIcon_ = std::string::npos;
}

void Editor::Colours() {
    Label("COLOUR TINTS");
    auto& design = Design();
    bool changed = Colour("Body", design.bodyTint);
    if (Active().strands && Colour("Fur", design.furTint)) changed = true;
    const auto eyes = [](const Material& m) { return Key(m.name).find("eyes") != std::string::npos; };
    if (std::ranges::any_of(Active().scene.materials, eyes) && Colour("Eyes", design.eyeTint)) changed = true;
    if (changed) Recolour();
}

void Editor::CustomControls() {
    auto& a = Design().anatomy;
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 5});
    if (palette_) {
        Label("COLOURS");
        changed = Colour("Coat", a.coat);
        changed |= Colour("Belly", a.belly);
        changed |= Colour("Accents", a.accent);
        changed |= Colour("Eyes", a.iris);
        changed |= Slider("Markings", a.markings);
    } else {
        Label("PROPORTIONS");
        changed = Slider("Build", a.build);
        changed |= Slider("Height", a.height);
        changed |= Slider("Arms", a.arms);
        changed |= Slider("Paws", a.paws);
        Rule();
        Label("FACE");
        changed |= Slider("Head", a.head);
        changed |= Slider("Snout", a.snout);
        changed |= Slider("Eyes", a.eyes);
        Rule();
        Label("FEATURES");
        changed |= Slider("Ears", a.ears);
        changed |= Slider("Horns", a.horns);
        changed |= Slider("Wings", a.wings);
        changed |= Slider("Tail", a.tail);
        Hint("Set a feature to zero to remove it");
    }
    ImGui::PopStyleVar();
    if (changed) BuildDesign();
}

void Editor::DesignTools() {
    const float width = (ImGui::GetContentRegionAvail().x - 8) / 2;
    if (Choice("Anatomy", !palette_, width)) palette_ = false;
    ImGui::SameLine();
    if (Choice("Colours", palette_, width)) palette_ = true;
    Rule();
    ImGui::BeginChild("Design tools");
    CustomControls();
    Rule();
    if (ImGui::Button("Reset design", {-1, 0})) Reset();
    ImGui::Checkbox("Grid", &view_.options.grid);
    ImGui::SameLine();
    ImGui::Checkbox("Auto rotate", &view_.spin);
    ImGui::TextDisabled("%u triangles", Active().triangles);
    ImGui::EndChild();
}

void Editor::Settings() {
    ImGui::SetNextWindowSize({490, 0}, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Creature settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    Label("FROM MAYA OR BLENDER", 14, mint);
    ImGui::TextWrapped("New opens a blank import workflow. Export an FBX or GLB with materials, armature, weights and named actions. "
                       "Use a clear rest pose and in-place motion. Drag it into the editor or choose New.");
    Rule();
    Label("RIG AND MOTION", 14, mint);
    ImGui::TextWrapped("Keep your own rig for exact weights. Add clips imports compatible animations from the same rig. "
                       "Alternatively, open a game folder to estimate weights from a similarly shaped creature. Check the result in motion.");
    Rule();
    Label("PLAY IN OPEN BW2", 14, mint);
    ImGui::TextWrapped("In Play setup, choose behaviour, height and actions. Install adds a separate entry to Map Editor > Play. "
                       "Existing species stay available. This does not change a retail installation.");
    Rule();
    Label("SAVE AND EXPORT", 14, mint);
    ImGui::TextWrapped("Save as writes a new .bwcreature with the imported files. A borrowed rig or skin still needs the matching game files. "
                       "Export OBJ captures the current static pose. Copy, Undo and Redo operate independently for each design.");
    Rule();
    if (ImGui::Button("Close", {-1, 0})) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
}  // namespace studio::creature
