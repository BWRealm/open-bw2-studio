#include "StudioBridge.h"
#include "MapEditor.h"
#include "assets/Dialog.h"
#include "land/NewLand.h"
#include "land/SaveLand.h"
#include "rendering/Widgets.h"

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter terrain{"Terrain copy", "ter"};
}  // namespace

void MapEditor::LandMenu(SDL_Window* window) {
    Label("LAND PROJECT", 14, mint);
    if (ImGui::MenuItem("New land...")) {
        newProject_ = true;
        emptyLand_ = false;
        openProjectDialog_ = true;
    }
    ImGui::BeginDisabled(!doc_);
    if (ImGui::MenuItem("Save revision", "Ctrl/Cmd+S")) SaveRevision();
    Hint("Choose a folder the first time. Each revision saves a new sibling folder.");
    if (ImGui::MenuItem("Save map folder...", "Ctrl/Cmd+Shift+S")) SaveMapDialog();
    if (ImGui::MenuItem("Open last revision", nullptr, false, !lastSave_.scene.empty()))
        Request([this] { Open(lastSave_.scene); });
    if (ImGui::MenuItem("Save terrain copy...")) {
        action_ = Action::SaveHeights;
        save_ = Dialog::Save(window, terrain, doc_->map.scene.title + "-edited.ter");
    }
    ImGui::Separator();
    LandTools();
    ImGui::EndDisabled();
    ImGui::Separator();
}

void MapEditor::LandTools() {
    if (ImGui::MenuItem("Sculpt terrain")) ChooseTool(Tool::Sculpt);
    if (ImGui::MenuItem("Select terrain...")) ChooseTool(Tool::Patch);
    if (ImGui::MenuItem("Larger terrain...")) openHeights_ = true;
    if (ImGui::MenuItem("Plant forest")) ChooseTool(Tool::Forest);
    if (ImGui::MenuItem("Place objects")) ChooseTool(Tool::Objects);
    if (ImGui::MenuItem("Edit roads")) ChooseTool(Tool::Roads);
    if (ImGui::MenuItem("Edit walls")) ChooseTool(Tool::Walls);
    if (ImGui::MenuItem("Edit navigation")) ChooseTool(Tool::Walk);
    if (ImGui::MenuItem("Add trees")) {
        ChooseTool(Tool::Objects);
        placement_.category = Layer::Trees;
        paletteSearch_[0] = 0;
    }
    if (ImGui::MenuItem("Challenge editor")) scripts_.visible = true;
}

void MapEditor::SaveMapDialog() {
    newProject_ = false;
    includeSource_ = scripts_.LinkedCount() > 0 || scripts_.Additions() > 0;
    openProjectDialog_ = true;
}

void MapEditor::NewProjectDialog(SDL_Window* window) {
    const auto title = newProject_ ? "New land" : "Save map folder";
    if (openProjectDialog_) {
        ImGui::OpenPopup(title);
        openProjectDialog_ = false;
    }
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::SetNextItemWidth(285);
    ImGui::InputText("Folder name", projectName_, sizeof(projectName_));
    ImGui::TextDisabled("Use letters A-Z, numbers, hyphens or underscores.");
    if (newProject_) {
        if (ImGui::RadioButton("Starter land", !emptyLand_)) emptyLand_ = false;
        ImGui::SameLine();
        if (ImGui::RadioButton("Empty land", emptyLand_)) emptyLand_ = true;
        ImGui::SetNextItemWidth(285);
        ImGui::DragFloat("Ground (m)", &projectHeight_, 0.5f, 0, sdk::heightLimit, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetNextItemWidth(285);
        ImGui::DragFloat("Water (m)", &projectWater_, 0.5f, 0, sdk::heightLimit, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (projectWater_ > projectHeight_) ImGui::TextColored(warning, "This land will start underwater.");
        ImGui::TextDisabled("%s", emptyLand_ ? "Flat terrain only. No objects or startup actions."
                                            : "Flat terrain, a Greek town, a forest and a starter script.");
        ImGui::TextDisabled("Uses the current game library or the default installation.");
    } else {
        ImGui::TextUnformatted("Save terrain, roads, walls, navigation and scene together.");
        SourceOptions();
        NavigationWarnings();
    }
    ImGui::Separator();
    ImGui::TextDisabled("Choose the parent folder. Existing files stay untouched.");
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    ImGui::BeginDisabled(!*projectName_ || Busy());
    if (ImGui::Button("Choose location...")) {
        action_ = newProject_ ? Action::NewLand : Action::SaveLand;
        save_ = Dialog::Folder(window);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
}

void MapEditor::SourceOptions() {
    const auto count = scripts_.LinkedCount();
    const auto additions = scripts_.Additions();
    if (!count && !additions) {
        ImGui::TextDisabled("Copies listed files from disk. Save unrelated scripts separately.");
        return;
    }
    ImGui::Checkbox("Include linked Challenge sources", &includeSource_);
    ImGui::TextDisabled("%zu linked sources   /   %s", count, includeSource_ ? "from editor" : "from disk");
    if (additions) ImGui::TextColored(includeSource_ ? mint : warning, "%zu new sources %s", additions, includeSource_ ? "included" : "excluded");
    ImGui::TextDisabled("The original file stays unchanged. Rebuild CHL separately.");
}

void MapEditor::CreateProject(const std::string& parent) {
    try {
        const auto layout = emptyLand_ ? LandTemplate::Empty : LandTemplate::Starter;
        const auto scene = CreateLand(Path(parent), projectName_, projectHeight_, projectWater_, layout);
        scripts_.visible = false;
        Open(Utf8(scene));
        openStarter_ = true;
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

bool MapEditor::UnfinishedEdit() const {
    return !walk_.draft.empty() || roads_.Moving() || walls_.Moving() || sculpt_.Active() || walk_.Moving() || patch_.Moving();
}

void MapEditor::SaveRevision() {
    if (!doc_ || Busy() || canvas_.Moving()) return;
    if (lastSave_.scene.empty() || (!lastSave_.scripts && (scripts_.LinkedCount() || scripts_.Additions()))) return SaveMapDialog();
    if (UnfinishedEdit()) {
        status_ = "Finish or cancel the draft before saving a revision.";
        return;
    }
    try {
        action_ = Action::SaveLand;
        includeSource_ = lastSave_.scripts;
        ProjectFolder(lastSave_.parent, true);
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void MapEditor::ProjectFolder(const std::string& parent, bool revision) {
    if (action_ == Action::LandSaved) {
        pendingSave_.scene = parent;
        lastSave_ = std::move(pendingSave_);
        placements_.MarkSaved();
        sculpt_.MarkSaved();
        roads_.history.MarkSaved();
        walls_.history.MarkSaved();
        walk_.history.MarkSaved();
        scripts_.MarkExported(savingScripts_);
        savingScripts_.clear();
        status_ = "Saved map   /   " + parent;
        return;
    }
    if (action_ == Action::NewLand) return Request([this, parent] { CreateProject(parent); });
    savingScripts_ = includeSource_ ? scripts_.ProjectEdits() : std::vector<SourceOverride>{};
    status_ = "Saving the map folder...";
    pendingSave_ = {parent, revision ? lastSave_.base : projectName_, {}, includeSource_};
    save_ = std::async(std::launch::async, [doc = doc_.get(), parent, base = pendingSave_.base, source = savingScripts_, revision] {
        const auto name = revision ? RevisionName(Path(parent), base) : base;
        return Utf8(SaveLandCopy(*doc->catalog, doc->catalog->maps.at(doc->index), doc->map, Path(parent), name, source));
    });
    action_ = Action::LandSaved;
}

void MapEditor::NavigationWarnings() const {
    if (sculpt_.Dirty() && !walk_.history.Dirty())
        ImGui::TextColored(warning, "Terrain changed. Check walkable areas in Navigation.");
    if (!walk_.draft.empty()) ImGui::TextColored(warning, "Unfinished outlines are excluded from the saved map.");
    if (!doc_->map.walk.error.empty()) ImGui::TextColored(warning, "Unrecognized navigation will be copied unchanged.");
}
}  // namespace studio::land
