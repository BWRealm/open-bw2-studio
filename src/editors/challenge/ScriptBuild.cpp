#include "ScriptPane.h"
#include "assets/Dialog.h"
#include "assets/Output.h"
#include "rendering/Widgets.h"

#include <algorithm>

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter chl{"Compiled Challenge", "chl"};
}  // namespace

void ScriptPane::Jump(std::size_t line) {
    if (line && line <= Doc().lines.size()) {
        if (page_.active) NavigatePage(Doc().lines[line - 1]);
        focusLine_ = jump_ = line;
    }
}

void ScriptPane::PositionLine() {
    if (selected_ >= Doc().source.positions.size()) return;
    const auto pos = Doc().source.positions[selected_].begin;
    Jump(std::upper_bound(Doc().lines.begin(), Doc().lines.end(), pos) - Doc().lines.begin());
}

void ScriptPane::ClearBuild() {
    if (projectBuild_) issues_ = challenge::CheckSource(Doc());
    projectBuild_ = false;
    output_.clear();
    trace_ = {};
    traceTitle_.clear();
    if (drawer_ == Drawer::Debug) drawer_ = Drawer::Closed;
}

void ScriptPane::SourceChanged() {
    if (!output_.empty() || projectBuild_) ClearBuild();
    RefreshSource();
}

void ScriptPane::RefreshSource() {
    StopPreview();
    RefreshPage();
    selection_ = {};
    locate_.reset();
    searchDirty_ = true;
    cursor_ = std::min(cursor_, Doc().text.size());
    message_.clear();
    focusLine_ = 0;
    if (!projectBuild_) issues_ = challenge::CheckSource(Doc());
    local_.clear();
    challenge::CollectSymbols(Doc(), local_);
}

void ScriptPane::Build() {
    ClearBuild();
    message_.clear();
    issues_ = challenge::CheckSource(Doc());
    if (issues_.empty()) {
        auto result = challenge::Compile(Doc().text, Title());
        issues_ = std::move(result.errors);
        if (issues_.empty() && Recovered()) {
            // Original line numbers belong to several source files. Do not jump to them in the combined document.
            output_ = std::move(result.bytes);
            drawer_ = Drawer::Closed;
            message_ = "Built " + std::to_string(output_.size()) + " bytes. Export CHL writes a new file.";
            return;
        }
        if (issues_.empty()) return SetBuild(std::move(result.bytes), Title());
    }
    drawer_ = Drawer::Problems;
    Jump(issues_.front().line);
}

void ScriptPane::SetBuild(std::vector<std::uint8_t> bytes, const std::string& name) {
    trace_.Load(bytes);
    output_ = std::move(bytes);
    traceTitle_ = name;
    drawer_ = Drawer::Debug;
    registers_ = false;
    message_.clear();
    FollowPC();
}

void ScriptPane::ReadCode(const std::filesystem::path& path) {
    const auto bytes = Asset{"", path, {}}.Read();
    trace_.Load(bytes.data);
    if (projectBuild_) issues_ = challenge::CheckSource(Doc());
    projectBuild_ = false;
    output_.clear();
    traceTitle_ = Utf8(path.filename());
    message_.clear();
    drawer_ = Drawer::Debug;
    registers_ = false;
    FollowPC();
}

void ScriptPane::ExportCode(std::filesystem::path path) {
    if (output_.empty()) throw std::runtime_error("Source changed. Build again before exporting.");
    if (Key(Utf8(path.extension())) != ".chl") path += ".chl";
    WriteNewFile(path, output_);
    message_ = "Saved " + Utf8(path);
}

void ScriptPane::BuildBar(SDL_Window* window) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 5});
    const auto problems = issues_.empty() ? std::string("Check") : "Issues " + std::to_string(issues_.size());
    if (Choice(problems.c_str(), drawer_ == Drawer::Problems)) drawer_ = drawer_ == Drawer::Problems ? Drawer::Closed : Drawer::Problems;
    Hint("Inspect syntax and build diagnostics. Click again to close.");
    ImGui::SameLine();
    if (ImGui::Button("Build") || (!Busy() && ImGui::Shortcut(ImGuiKey_F9, ImGuiInputFlags_RouteGlobal))) {
        try {
            Build();
        } catch (const std::exception& error) {
            message_ = error.what();
        }
    }
    Hint(Recovered() ? "Recompile the entire recovered project  /  F9"
                     : "Compile this file to CHL  /  F9\nPortable language subset. Unsupported statements are reported.");
    if (!Busy() && !Recovered() && !project_.empty() && ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_F9, ImGuiInputFlags_RouteGlobal)) CompileLand();
    BuildActions(window);
    ImGui::PopStyleVar();
}

void ScriptPane::BuildActions(SDL_Window* window) {
    ImGui::SameLine();
    ImGui::BeginDisabled(output_.empty());
    if (ImGui::Button("Export CHL")) {
        action_ = Action::SaveCode;
        file_ = Dialog::Save(window, chl, Utf8(Path(Title()).stem()) + ".chl");
    }
    ImGui::EndDisabled();
    Hint("Write a verified build to a new file");
    ImGui::SameLine();
    ChlMenu(window);
    if (Recovered() && traceTitle_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(mint, "%s", Doc().text.starts_with("challenge botg") ? "BotG" : "BW2");
        Hint("Recovered project. Use Scripts to navigate. F9 compiles the complete project.");
        return;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(trace_.ScriptCount() == 0);
    if (Choice("Debug", drawer_ == Drawer::Debug)) drawer_ = drawer_ == Drawer::Debug ? Drawer::Closed : Drawer::Debug;
    ImGui::EndDisabled();
    Hint("Toggle the single-task trace. Build or open a CHL first.");
    if (Recovered()) return;
    ImGui::SameLine();
    if (ImGui::Button("SDK")) ImGui::OpenPopup("Original SDK");
    Hint("Build a file or an ordered project using the original Windows SDK");
}

void ScriptPane::Problems() {
    ImGui::BeginChild("Diagnostics", {-1, -27}, ImGuiChildFlags_Borders);
    if (issues_.empty()) {
        ImGui::TextColored(mint, "No structural issues found.");
        ImGui::TextWrapped("Build to check statements and references supported by the portable compiler.");
    }
    int id = 0;
    std::optional<challenge::CompileError> requested;
    for (const auto& error : issues_) {
        ImGui::PushID(id++);
        const auto label = error.filename + "  L" + std::to_string(error.line) + "    " + error.message;
        if (ImGui::Selectable(label.c_str(), LocalIssue(error) && error.line == focusLine_)) requested = error;
        Hint(error.message);
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (requested) VisitIssue(*requested);
}
}  // namespace studio::land
