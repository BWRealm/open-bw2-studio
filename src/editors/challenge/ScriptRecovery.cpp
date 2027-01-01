#include <algorithm>
#include <stdexcept>
#include "ScriptPane.h"
#include "assets/Dialog.h"
#include "rendering/Widgets.h"
#if __has_include("challenge/Recovery.h")
#include "challenge/Recovery.h"
#endif

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter binary{"Compiled Challenge", "chl"};
}

bool ScriptPane::Recovered() const {
#if __has_include("challenge/Recovery.h")
    return challenge::recovery::Detect(Doc().text).has_value();
#else
    return false;
#endif
}

void ScriptPane::RecoverFile(const std::filesystem::path& path, bool expansion) {
#if __has_include("challenge/Recovery.h")
    namespace recovery = challenge::recovery;
    const auto bytes = Asset{"", path, {}}.Read();
    const auto table = recovery::LoadDialogueTable(path);
    auto project = recovery::Decompile(bytes.data, expansion ? recovery::Game::BotG : recovery::Game::BW2, table);
    // The whole project has passed recompilation before opening a tab or discarding a previous build.
    Load(project.source, Utf8(path.stem()) + ".challenge");
    ShowFirstScript();
    const auto empty = std::ranges::count(page_.parts, true, &Part::empty);
    message_ = "Verified " + std::to_string(project.scripts) + " scripts and " + std::to_string(project.instructions) + " instructions.";
    if (empty) message_ += " No commands after start in " + std::to_string(empty) + " scripts.";
#else
    (void)path;
    (void)expansion;
    throw std::runtime_error("This SDK does not provide CHL recovery.");
#endif
}

void ScriptPane::FolderDialog(const std::filesystem::path& path) {
#if __has_include("challenge/Recovery.h")
    if (action_ == Action::ImportSources) {
        OpenDocument(path / "Project.challenge");
        message_ = "Loaded source files. F9 builds the combined project.";
    } else {
        const auto folder = path / Path(Utf8(Path(Title()).stem()) + "-sources");
        challenge::recovery::ExportFolder(folder, Doc().text);
        message_ = "Saved source files in " + Utf8(folder);
    }
#else
    (void)path;
#endif
}

void ScriptPane::ShowFirstScript() {
    if (!Recovered())
        return;
    if (!page_.parts.empty() && !page_.invalid) {
        const auto first = std::ranges::find(page_.parts, false, &Part::empty);
        const auto index = first == page_.parts.end() ? 0 : static_cast<std::size_t>(first - page_.parts.begin());
        ChoosePage(index, index ? Scope::Script : Scope::File);
        return;
    }
    const auto at = Doc().text.find("\nbegin script ");
    if (at == std::string::npos)
        return;
    cursor_ = at + 1;
    locate_ = challenge::Span{cursor_, cursor_};
    Jump(std::upper_bound(Doc().lines.begin(), Doc().lines.end(), cursor_) - Doc().lines.begin());
}

void ScriptPane::ChlMenu(SDL_Window* window) {
#if __has_include("challenge/Recovery.h")
    if (ImGui::Button("Open CHL"))
        ImGui::OpenPopup("CHL actions");
    Hint("Recover editable source or inspect compiled code.");
    if (!ImGui::BeginPopup("CHL actions"))
        return;
    ImGui::TextColored(mint, "Decompile to a new tab");
    ImGui::TextDisabled("Choose the game that compiled the file.");
    const auto choose = [&](const char* title, Action action) {
        if (!ImGui::MenuItem(title))
            return;
        action_ = action;
        file_ = Dialog::Open(window, binary);
    };
    choose("Black & White 2...", Action::RecoverBase);
    choose("Battle of the Gods...", Action::RecoverExpansion);
    ImGui::Separator();
    choose("Inspect bytecode only...", Action::LoadCode);
    ImGui::Separator();
    if (ImGui::MenuItem("Open source folder...")) {
        action_ = Action::ImportSources;
        file_ = Dialog::Folder(window);
    }
    if (ImGui::MenuItem("Export source folder...", nullptr, false, Recovered() && !page_.parts.empty() && !page_.invalid)) {
        action_ = Action::ExportSources;
        file_ = Dialog::Folder(window);
    }
    ImGui::EndPopup();
#else
    if (ImGui::Button("Open CHL")) {
        action_ = Action::LoadCode;
        file_ = Dialog::Open(window, binary);
    }
    Hint("Inspect compiled bytecode separately. The current script stays open.");
#endif
}
}  // namespace studio::land
