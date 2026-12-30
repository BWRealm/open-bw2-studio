#include "ArchivePanel.h"

#include "assets/Archive.h"
#include "assets/Dialog.h"
#include "model/Bwm.h"
#include "rendering/Widgets.h"

#include <chrono>

namespace studio {
namespace {
constexpr SDL_DialogFileFilter bwm{"Black & White model", "bwm"};
constexpr SDL_DialogFileFilter stuff{"Black & White archive", "stuff"};
constexpr auto panel = "Create a STUFF archive";

void FileLabel(const std::string& text) {
    const auto pos = ImGui::GetCursorScreenPos();
    const auto width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy({width, 18});
    RowText(pos, width, text, ImGui::GetStyleColorVec4(ImGuiCol_Text), 15);
    Hint(text);
}

bool Ready(std::future<std::string>& job) {
    return job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}
}  // namespace

void ArchivePanel::Write(const std::string& destination) {
    auto path = Path(destination);
    if (path.extension().empty()) path += ".stuff";
    status_.clear();
    // Hold a copy of the selection, including its mapping, for the duration of the background job.
    save_ = std::async(std::launch::async, [path, model = model_, folder = folder_, replacement = replacement_, tree = fromFolder_] {
        if (!tree && !replacement.empty()) LoadBwm(Asset("", Path(replacement), Bytes()), nullptr, false);
        const auto count = tree ? PackFolder(Path(folder), path) : PackModel(*model, Path(replacement), path);
        return std::to_string(count) + (count == 1 ? " entry saved to " : " entries saved to ") + Utf8(path);
    });
}

void ArchivePanel::Poll() {
    try {
        if (Ready(save_)) {
            status_ = save_.get();
            failed_ = false;
        }
        if (!Ready(dialog_)) return;
        const auto path = dialog_.get();
        if (path.empty()) return;
        status_.clear();
        if (picking_ == Pick::Folder) folder_ = path;
        else if (picking_ == Pick::Model) replacement_ = path;
        else Write(path);
    } catch (const std::exception& error) {
        failed_ = true;
        status_ = error.what();
    }
}

void ArchivePanel::Model(SDL_Window* window) {
    if (model_->packed.owner) {
        ImGui::TextWrapped("Create a copy of this archive. All other entries keep their contents and timestamps.");
        FileLabel(Utf8(model_->source));
    } else {
        ImGui::TextWrapped("This is a loose model. Only this BWM will be packed. To include textures or other files, use Pack folder.");
    }
    Label("ARCHIVE ENTRY");
    FileLabel(ArchiveModelName(*model_));
    Label("MODEL CONTENTS");
    FileLabel(replacement_.empty() ? "Original BWM" : replacement_);
    if (ImGui::Button("Choose BWM")) {
        picking_ = Pick::Model;
        dialog_ = Dialog::Open(window, bwm);
    }
    Hint("Use the BWM saved after importing your Blender edits");
    ImGui::SameLine();
    ImGui::BeginDisabled(replacement_.empty());
    if (ImGui::Button("Use original")) {
        replacement_.clear();
        status_.clear();
    }
    ImGui::EndDisabled();
}

void ArchivePanel::Source(SDL_Window* window) {
    const auto half = (ImGui::GetContentRegionAvail().x - 8) / 2;
    ImGui::BeginDisabled(!model_);
    if (Choice("Current model", !fromFolder_, half)) {
        fromFolder_ = false;
        status_.clear();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (Choice("Pack folder", fromFolder_, half)) {
        fromFolder_ = true;
        status_.clear();
    }
    Rule();
    if (!fromFolder_) return Model(window);
    ImGui::TextWrapped("Choose an extracted folder or its Data subfolder. Paths are relative to the folder. Selecting Data keeps the data/ prefix.");
    ImGui::TextWrapped("Includes all files except existing STUFF archives, symbolic links and common system metadata.");
    Label("SOURCE FOLDER");
    FileLabel(folder_.empty() ? "No folder selected" : folder_);
    if (ImGui::Button("Choose folder")) {
        picking_ = Pick::Folder;
        dialog_ = Dialog::Folder(window);
    }
}

void ArchivePanel::Actions(SDL_Window* window) {
    Rule();
    if (save_.valid()) Label("Writing and verifying the archive...", 15, mint);
    else if (status_.empty()) Label("Existing files will never be overwritten.");
    else {
        ImGui::PushStyleColor(ImGuiCol_Text, failed_ ? warning : mint);
        ImGui::TextWrapped("%s", status_.c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::Button("Close", {102, 32})) ImGui::CloseCurrentPopup();
    ImGui::SameLine(ImGui::GetWindowWidth() - 171);
    ImGui::BeginDisabled(fromFolder_ && folder_.empty());
    ImGui::PushStyleColor(ImGuiCol_Button, active);
    ImGui::PushStyleColor(ImGuiCol_Text, mint);
    if (ImGui::Button("Save archive...", {154, 32})) {
        picking_ = Pick::Destination;
        dialog_ = Dialog::Save(window, stuff);
    }
    ImGui::PopStyleColor(2);
    ImGui::EndDisabled();
}

void ArchivePanel::Draw(SDL_Window* window, const Asset* model, const std::string& output) {
    Poll();
    if (ImGui::Button("STUFF", {86, 32})) {
        model_.reset();
        if (model) model_ = *model;
        fromFolder_ = !model;
        replacement_ = output;
        status_.clear();
        ImGui::OpenPopup(panel);
    }
    Hint("Pack a folder or write a new archive with a replacement model");
    ImGui::SetNextWindowSize({510, 0});
    if (!ImGui::BeginPopupModal(panel, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::BeginDisabled(dialog_.valid() || save_.valid());
    Source(window);
    Actions(window);
    ImGui::EndDisabled();
    ImGui::EndPopup();
}
}  // namespace studio
