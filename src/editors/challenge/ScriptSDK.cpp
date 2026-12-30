#include "ScriptPane.h"
#include "assets/Dialog.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>

namespace studio::land {
namespace {
challenge::SDKResult PortableBuild(const std::vector<ScriptFile>& project, const std::vector<SourceOverride>& edits) {
    return {challenge::CompileProject(ProjectInputs(project, edits)), {}};
}

challenge::SDKResult ExternalBuild(const std::vector<ScriptFile>& project, const std::vector<SourceOverride>& edits,
                                    const std::string& folder, const std::string& runner) {
    std::vector<challenge::SDKSource> units;
    if (project.empty()) units.push_back({edits.at(0).name, edits.at(0).text});
    else units = ProjectInputs(project, edits);
    return challenge::CompileSDK(Path(folder), units, Path(runner));
}
}  // namespace

void ScriptPane::CompileLand() {
    if (Busy() || project_.empty()) return;
    ClearBuild();
    try {
        auto edits = ProjectEdits();
        portableProject_ = projectBuild_ = true;
        issues_.clear();
        message_ = "Building project in source list order...";
        sdkBuild_ = std::async(std::launch::async, PortableBuild, project_, std::move(edits));
    } catch (const std::exception& error) {
        message_ = error.what();
    }
}

void ScriptPane::StartSDK() {
    ClearBuild();
    try {
        portableProject_ = false;
        projectBuild_ = sdkProject_;
        const auto files = sdkProject_ ? project_ : std::vector<ScriptFile>{};
        if (sdkProject_ && files.empty()) throw std::runtime_error("This land has no source list.");
        auto edits = sdkProject_ ? ProjectEdits() : std::vector<SourceOverride>{};
        if (!sdkProject_) edits.push_back({Title(), Doc().Serialize()});
        sdkBuild_ = std::async(std::launch::async, ExternalBuild, files, std::move(edits), sdk_, runner_);
        sdkLog_ = "Building in an isolated temporary folder...";
    } catch (const std::exception& error) {
        sdkLog_ = error.what();
    }
}

void ScriptPane::PollSDK() {
    if (!sdkBuild_.valid() || sdkBuild_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        auto result = sdkBuild_.get();
        message_.clear();
        if (!portableProject_) sdkLog_ = std::move(result.log);
        issues_ = std::move(result.errors);
        if (issues_.empty()) {
            if (portableProject_) return SetBuild(std::move(result.bytes), "Project");
            SetBuild(std::move(result.bytes), sdkProject_ ? "SDK project" : Title());
            sdkLog_ = "Build succeeded. Close this window to inspect or export the CHL.\n" + sdkLog_;
        } else {
            drawer_ = Drawer::Problems;
            if (portableProject_) return VisitIssue(issues_.front());
            sdkLog_ = issues_.front().message + "\n" + sdkLog_;
        }
    } catch (const std::exception& error) {
        if (portableProject_) message_ = error.what();
        else sdkLog_ = error.what();
    }
}

void ScriptPane::SDKSettings(SDL_Window* window) {
    if (!ImGui::BeginPopupModal("Original SDK", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextColored(mint, "CHALLENGE   /   ORIGINAL COMPILER");
    ImGui::TextUnformatted("Choose trusted tools. Building runs the selected executable.");
    ImGui::TextDisabled("The game files stay unchanged. Output goes to a temporary folder.");
    SDKTools(window);
    ImGui::Separator();
    if (ImGui::RadioButton("Current file", !sdkProject_)) sdkProject_ = false;
    ImGui::SameLine();
    const bool found = !project_.empty();
    ImGui::BeginDisabled(!found);
    if (ImGui::RadioButton("Project in list order", sdkProject_)) sdkProject_ = true;
    ImGui::EndDisabled();
    if (!found) sdkProject_ = false;
    ImGui::TextDisabled("Project builds use the linked tabs and read unopened files from disk.");
    ImGui::BeginChild("SDK log", {510, 145}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::TextUnformatted(sdkLog_.c_str());
    ImGui::EndChild();
    if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    ImGui::BeginDisabled(sdk_.empty() || Busy());
    if (ImGui::Button("Build with SDK")) StartSDK();
    ImGui::EndDisabled();
    ImGui::EndPopup();
}

void ScriptPane::SDKTools(SDL_Window* window) {
    if (ImGui::Button("SDK folder...")) {
        action_ = Action::SDKFolder;
        file_ = Dialog::Folder(window);
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(sdk_.empty() ? "Select Tools/Script Compiler" : Utf8(Path(sdk_).filename()).c_str());
    Hint(sdk_);
#ifndef _WIN32
    if (ImGui::Button("Windows runner...")) {
        static constexpr SDL_DialogFileFilter executable{"Executable", "*"};
        action_ = Action::Runner;
        file_ = Dialog::Open(window, executable);
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(runner_.empty() ? "Select a compatible Windows runner" : Utf8(Path(runner_).filename()).c_str());
    Hint(runner_);
#endif
}
}  // namespace studio::land
