#include "Editor.h"

#include "assets/Dialog.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <stdexcept>

namespace studio::creature {
namespace {
constexpr SDL_DialogFileFilter models{"FBX or binary glTF", "fbx;glb"};

std::string IdFor(std::string_view name) {
    std::string id;
    for (char c : Key(name)) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') id += c;
        else if (!id.empty() && id.back() != '-') id += '-';
        if (id.size() == 48) break;
    }
    return id.empty() ? "my-creature" : id;
}

std::string ClipName(const Clip& clip) {
    return clip.primary ? clip.label : clip.label + " / " + clip.variant;
}

bool PickClip(const char* label, const Motion& motion, int& slot, const Clip* resolved) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(83);
    ImGui::SetNextItemWidth(-64);
    const auto preview = resolved ? (slot < 0 ? "Auto / " : "") + ClipName(*resolved) : "Rest pose";
    if (!ImGui::BeginCombo("##clip", preview.c_str(), ImGuiComboFlags_HeightLarge)) return false;
    const auto old = slot;
    if (ImGui::Selectable("Automatic", slot < 0)) slot = -1;
    int index = 0;
    for (const auto& clip : motion.Clips()) {
        ImGui::PushID(index);
        if (ImGui::Selectable(ClipName(clip).c_str(), slot == index)) slot = index;
        if (slot == index) ImGui::SetItemDefaultFocus();
        ImGui::PopID();
        ++index;
    }
    ImGui::EndCombo();
    return old != slot;
}
}  // namespace

void Editor::ImportDialog(SDL_Window* window, bool clips) {
    if (destination_.valid()) return;
    appendTo_ = current_;
    operation_ = clips ? Operation::Clips : Operation::Model;
    destination_ = Dialog::Open(window, models);
}

void Editor::ImportResult(const std::string& path) {
    if (operation_ == Operation::Model) return AddProject(ImportProject(Path(path)));
    if (current_ != appendTo_) throw std::runtime_error("Select the original project before adding clips.");
    auto next = Design();
    AppendFile(next, Path(path));
    if (Replace(std::move(next))) panel_ = Panel::Motion;
}

void Editor::NewDesign(SDL_Window* window) {
    if (start_) {
        ImGui::OpenPopup("New creature");
        start_ = false;
    }
    ImGui::SetNextWindowSize({460, 0}, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("New creature", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    Label("START WITH YOUR MODEL", 14, mint);
    ImGui::TextWrapped("Export a character from Maya or Blender. Include the skeleton, skin weights and any named actions you have.");
    ImGui::Spacing();
    if (ImGui::Button("Import FBX or GLB", {-1, 38})) {
        ImportDialog(window, false);
        ImGui::CloseCurrentPopup();
    }
    Rule();
    Label("NEXT STEPS");
    ImGui::TextWrapped("Add compatible animation files or try a rig from your game folder. Use Play setup to map actions and install a separate creature.");
    ImGui::Spacing();
    ImGui::TextWrapped("Already have a .bwcreature file? Open it directly to install or edit it.");
    if (ImGui::Button("Open project", {206, 30})) {
        static constexpr SDL_DialogFileFilter type{"Creature project", "bwcreature"};
        ChooseSource(window, &type, 1);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {-1, 30})) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Editor::RigPicker() {
    Label("SKELETON");
    const auto& current = Design().rig;
    const auto fallback = Design().Imported() ? "From model" : "No rig";
    const auto title = current.empty() ? fallback : current.c_str();
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo("##rig", title)) return;
    auto selected = current;
    if (ImGui::Selectable(fallback, current.empty())) selected.clear();
    std::vector<std::string> offered;
    for (std::size_t i = 0; i < data_.projects.size(); ++i) {
        const auto& source = data_.projects[i].species;
        if (source.empty() || data_.banks[i].Clips().empty() || std::ranges::find(offered, source) != offered.end()) continue;
        offered.push_back(source);
        if (ImGui::Selectable(source.c_str(), source == current)) selected = source;
    }
    if (offered.empty()) ImGui::TextDisabled("Open a game folder for more rigs.");
    ImGui::EndCombo();
    SetRig(selected);
}

void Editor::SetRig(const std::string& selected) {
    if (selected == Design().rig) return;
    auto next = Design();
    next.rig = selected;
    next.actions = autoActions;
    next.values = {};
    if (!selected.empty() && std::ranges::find(Archetypes(), selected) != Archetypes().end()) next.archetype = selected;
    Replace(std::move(next));
}

void Editor::AddAnimation(SDL_Window* window) {
    if (ImGui::Button("Add animation file", {-1, 29})) ImportDialog(window, true);
    Hint("Choose an animation exported from the same rig in the same format");
}

void Editor::ModelPanel(SDL_Window* window) {
    const auto width = (ImGui::GetContentRegionAvail().x - 8) / 2;
    if (Choice("Model", panel_ == Panel::Look, width)) panel_ = Panel::Look;
    ImGui::SameLine();
    if (Choice("Motion", panel_ == Panel::Motion, width)) panel_ = Panel::Motion;
    Rule();
    if (panel_ == Panel::Motion) {
        if (Design().rig.empty()) AddAnimation(window);
        return Animations();
    }
    ImGui::BeginChild("Model settings");
    RigPicker();
    Pair("Bones", std::to_string(Active().bones));
    Pair("Clips", std::to_string(data_.banks[current_].Clips().size()));
    if (!Design().rig.empty()) {
        ImGui::TextWrapped("Estimated weights. Preview movement and check the fit before installing.");
    } else if (Design().Imported()) {
        AddAnimation(window);
        if (ImGui::Checkbox("Reverse facing", &Design().reverseFacing)) {
            staleIcon_ = current_;
            Aim(head_);
        }
        ImGui::TextWrapped("Use matching bone names and the same bind pose. Export in-place clips for movement.");
    }
    Rule();
    Colours();
    Rule();
    Display();
    ImGui::EndChild();
}

void Editor::Profiles() {
    Label("IN THE GAME", 14, mint);
    auto& project = Design();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Behaviour");
    ImGui::SameLine(102);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##profile", project.archetype.c_str())) {
        for (auto name : Archetypes()) {
            if (ImGui::Selectable(name.data(), name == project.archetype)) project.archetype = name;
        }
        ImGui::EndCombo();
    }
    Hint("The simulation uses this species for behaviour and balance. The model and name remain yours.");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Height");
    ImGui::SameLine(102);
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##height", &project.height, 1, 30, "%.1f units", ImGuiSliderFlags_AlwaysClamp);
}

void Editor::ActionSlots() {
    const auto& motion = data_.banks[current_];
    Label("MAP CONTROLS", 14, mint);
    if (motion.Clips().empty()) {
        ImGui::TextWrapped("No motion available. Select a skeleton or add animation clips first.");
        return;
    }
    constexpr const char* labels[] = {"Idle", "Walk", "Run", "Action"};
    for (int i = 0; i < static_cast<int>(std::size(labels)); ++i) {
        ImGui::PushID(i);
        const auto action = static_cast<Action>(i);
        const auto* clip = Resolve(Design(), motion, action);
        const bool changed = PickClip(labels[i], motion, Design().actions[i], clip);
        ImGui::SameLine();
        const auto test = ImGui::Button("Test", {-1, 0});
        if (test || changed) Play(*Resolve(Design(), motion, action));
        if (test) ImGui::CloseCurrentPopup();
        ImGui::PopID();
    }
    ImGui::TextDisabled("W / S move    Shift runs    Space performs the action");
}

void Editor::InstallPanel() {
    Label("ADD TO OPEN BW2", 14, mint);
    ImGui::SetNextItemWidth(-120);
    if (ImGui::InputTextWithHint("##id", "Unique ID", installId_.data(), installId_.size())) {
        installDone_ = false;
        installStatus_.clear();
    }
    Hint("A unique file name. Use lowercase letters, digits, underscores and hyphens.");
    ImGui::SameLine();
    ImGui::BeginDisabled(installDone_ || data_.banks[current_].Clips().empty());
    if (ImGui::Button("Install", {-1, 0})) {
        try {
            const auto path = Install(Design(), installId_.data());
            installDone_ = true;
            installStatus_ = "Installed. Choose Play in Map Editor.\n" + Utf8(path);
        } catch (const std::exception& error) {
            installStatus_ = error.what();
        }
    }
    ImGui::EndDisabled();
    if (!installStatus_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, installDone_ ? mint : warning);
        ImGui::TextWrapped("%s", installStatus_.c_str());
        ImGui::PopStyleColor();
    } else ImGui::TextWrapped("Adds a new entry to Map Editor > Play. Save as creates a shareable .bwcreature project.");
}

void Editor::Setup() {
    ImGui::SetNextWindowSize({475, 0}, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Play setup", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    Profiles();
    Rule();
    ActionSlots();
    Rule();
    InstallPanel();
    Rule();
    if (ImGui::Button("Done", {-1, 28})) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Editor::SetupButton() {
    if (ImGui::Button("Play setup / Install", {-1, 30})) {
        const auto id = IdFor(Design().name);
        std::copy(id.begin(), id.end(), installId_.begin());
        installId_[id.size()] = 0;
        installStatus_.clear();
        installDone_ = false;
        ImGui::OpenPopup("Play setup");
    }
    Setup();
}
}  // namespace studio::creature
