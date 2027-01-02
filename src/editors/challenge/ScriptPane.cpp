#include "StudioBridge.h"
#include "ScriptPane.h"
#include "assets/Dialog.h"
#if __has_include("challenge/Recovery.h")
#include "challenge/Recovery.h"
#endif
#include "assets/Output.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter sourceFilter{"Challenge source", "txt;challenge"};
constexpr SDL_DialogFileFilter recoveredFilter{"Recovered Challenge", "challenge"};
constexpr SDL_DialogFileFilter txtFilter{"Challenge source", "txt"};
constexpr std::string_view example =
    "// Shift + click the map, then choose Use pin.\n"
    "begin script CoastWatch\n"
    "    Beacon = 0\n"
    "start\n"
    "    Beacon = marker at {1980, 100.719, 890}\n"
    "    set camera focus to {1740, 111.656, 1790}\n"
    "    wait 2 seconds\n"
    "end script CoastWatch\n";

void Reveal(Canvas& canvas, const Ground& terrain, const challenge::Position& p) {
    constexpr float edge = sdk::gridStep * sdk::lastVertex;
    if (p.x < 0 || p.z < 0 || p.x >= edge || p.z >= edge) throw std::runtime_error("Position outside this terrain.");
    canvas.pin = Point{p.x, p.hasY ? p.y : sdk::Elevation(terrain, p.x, p.z), p.z};
    canvas.Focus(*canvas.pin, 35);
}

const char* Role(challenge::PositionRole role) {
    if (role == challenge::PositionRole::CameraPosition) return "Camera eye";
    if (role == challenge::PositionRole::CameraFocus) return "Camera focus";
    return "Marker";
}
}  // namespace

bool ScriptPane::Discard(SDL_Window* window, const char* message) {
    constexpr SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Keep editing"}, {0, 1, "Discard"}};
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING, window, "Unsaved changes", message, 2, buttons, nullptr};
    int answer{};
    return SDL_ShowMessageBox(&box, &answer) && answer == 1;
}

ScriptPane::ScriptPane(AssistantClient client) : assistant_(std::move(client)) {
    font_ = CodeFont();
    Load(example, "CoastWatch.txt");
}

bool ScriptPane::ConfirmClose(SDL_Window* window, bool sceneDirty) const {
    if (sceneDirty && Dirty()) return Discard(window, "Discard both the Challenge source edits and the map edits?");
    if (sceneDirty) return Discard(window, "Discard unsaved map edits?");
    return !Dirty() || Discard(window, "Discard unsaved Challenge source edits?");
}

void ScriptPane::Load(std::string_view raw, std::string title) {
    Remember();
    tabs_.Open(raw, std::move(title));
    Restore();
}

void ScriptPane::Save(std::filesystem::path path) {
    const auto extension = Recovered() ? ".challenge" : ".txt";
    if (Key(Utf8(path.extension())) != extension) path += extension;
    const auto raw = Doc().Serialize();
    WriteNewFile(path, {reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size()});
    if (tabs_.Current().location.empty()) {
        tabs_.Current().name = Utf8(path.filename());
        tabs_.Current().location = Utf8(std::filesystem::absolute(path).lexically_normal());
        if (!Recovered()) ClearBuild();
    }
    tabs_.MarkCopySaved();
    if (tabs_.IsAddition()) RefreshProject();
    message_ = "Saved " + Utf8(path);
}

void ScriptPane::Poll() {
    if (symbols_.valid() && symbols_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) shared_ = symbols_.get();
    if (!file_.valid() || file_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    PollDialog(file_.get());
}

void ScriptPane::PollDialog(const std::string& name) {
    if (name.empty()) return;
    if (action_ == Action::SDKFolder) { sdk_ = name; return; }
    if (action_ == Action::Runner) { runner_ = name; return; }
    const auto path = Path(name);
    if (action_ == Action::ImportSources || action_ == Action::ExportSources) return FolderDialog(path);
    if (action_ == Action::SaveText) return Save(path);
    if (action_ == Action::LoadCode) return ReadCode(path);
    if (action_ == Action::RecoverBase || action_ == Action::RecoverExpansion)
        return RecoverFile(path, action_ == Action::RecoverExpansion);
    if (action_ == Action::SaveCode) return ExportCode(path);
    OpenDocument(path);
}

void ScriptPane::OpenDocument(const std::filesystem::path& path) {
    if (Busy()) throw std::runtime_error("Finish the current Challenge operation before opening a file.");
    const auto extension = Key(Utf8(path.extension()));
    if (extension != ".txt" && extension != ".challenge") throw std::runtime_error("Choose a source file or use Open CHL for bytecode.");
#if !__has_include("challenge/Recovery.h")
    if (extension == ".challenge") throw std::runtime_error("Opening recovered projects requires a newer Studio SDK.");
#endif
    const Asset file{"", std::filesystem::absolute(path).lexically_normal(), {}};
    const ScriptFile source{"", Utf8(path.filename()), file};
    const auto existing = tabs_.Find(source);
    if (existing == tabs_.Index()) return;
    Remember();
#if __has_include("challenge/Recovery.h")
    if (!existing && Key(Utf8(path.filename())) == "project.challenge") {
        auto text = ReadSource(file);
        auto title = source.name;
        if (text.find("\nbegin script ") == text.npos && text.find("end manifest") != text.npos) {
            text = challenge::recovery::ImportFolder(file.source.parent_path());
            title = Utf8(file.source.parent_path().filename()) + ".challenge";
        }
        tabs_.Open(text, title, file.Location());
    } else
#endif
    {
        tabs_.Open(source);
    }
    Restore();
    if (!existing) ShowFirstScript();
}

namespace {
challenge::Symbols ProjectSymbols(const std::vector<ScriptFile>& files) {
    challenge::Symbols names;
    for (const auto& item : files) {
        if (!item.file) continue;
        challenge::Document source;
        source.Load(ReadSource(*item.file));
        challenge::CollectSymbols(source, names, true);
    }
    return names;
}
}  // namespace

void ScriptPane::MarkExported(std::span<const SourceOverride> saved) {
    tabs_.MarkExported(project_, saved);
    if (!saved.empty() && Additions()) RefreshProject();
}

void ScriptPane::RefreshProject() {
    tabs_.SyncAdditions(project_);
    ClearBuild();
    searchDirty_ = true;
    shared_.clear();
    symbols_ = std::async(std::launch::async, ProjectSymbols, project_);
}

void ScriptPane::Bind(const Library& files, const Entry& entry, bool openStarter) {
    StopPreview();
    ClearBuild();
    searchDirty_ = true;
    projectSearch_ = false;
    canLink_ = false;
    project_.clear();
    shared_.clear();
    try {
        project_ = tabs_.Bind(files, entry);
        canLink_ = true;
        symbols_ = std::async(std::launch::async, ProjectSymbols, project_);
        if (openStarter && project_.size() == 1 && project_[0].file) OpenItem(nullptr, project_[0]);
    } catch (const std::exception& error) {
        message_ = error.what();
    }
}

void ScriptPane::OpenItem(SDL_Window*, const ScriptFile& item) {
    try {
        Remember();
        tabs_.Open(item);
        Restore();
    } catch (const std::exception& error) {
        message_ = error.what();
    }
}

void ScriptPane::Project(SDL_Window* window) {
    ImGui::BeginDisabled(!canLink_ && project_.empty());
    if (ImGui::Button("Project")) ImGui::OpenPopup("Source lists");
    ImGui::EndDisabled();
    Hint(canLink_ ? "Link the current tab to this map, browse sources or build the project." : "Open a land to link source files.");
    if (!ImGui::BeginPopup("Source lists")) return;
    LinkOptions();
    ImGui::BeginDisabled(project_.empty() || Recovered());
    if (ImGui::MenuItem("Build project", "Shift + F9")) CompileLand();
    ImGui::EndDisabled();
    ImGui::TextDisabled("%zu linked sources   /   %zu new sources", LinkedCount(), Additions());
    ImGui::Separator();
    std::string list;
    for (const auto& item : project_) {
        if (list != item.list) {
            list = item.list;
            Label(list.c_str(), 14, mint);
        }
        ImGui::PushID(&item);
        if (ImGui::MenuItem(item.name.c_str(), nullptr, tabs_.Find(item).has_value(), item.file.has_value())) OpenItem(window, item);
        if (item.added) Hint("New map source. Use Save map folder to export it with this project.");
        else if (!item.file) Hint("Missing source file");
        ImGui::PopID();
    }
    ImGui::EndPopup();
}

void ScriptPane::FileBar(SDL_Window* window, bool hasMap) {
    if (!hasMap || ImGui::GetIO().DisplaySize.x < 1030) {
        if (ImGui::Button(hasMap ? "Map only" : "Back")) visible = false;
        ImGui::SameLine();
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 6});
    Project(window);
    ImGui::SameLine();
    if (ImGui::Button("New")) Load({}, "Untitled.txt");
    ImGui::SameLine();
    if (ImGui::Button("Open source")) {
        action_ = Action::LoadText;
        file_ = Dialog::Open(window, sourceFilter);
    }
    ImGui::SameLine();
    if (ImGui::Button("Save copy")) {
        action_ = Action::SaveText;
        const bool recovered = Recovered();
        file_ = Dialog::Save(window, recovered ? recoveredFilter : txtFilter,
                             Utf8(Path(Title()).stem()) + (recovered ? "-edited.challenge" : "-edited.txt"));
    }
    Hint("Write a new source file. Existing files are protected.");
    ImGui::SameLine();
    if (ImGui::Button("AI...") || (!Busy() && ImGui::Shortcut(ImGuiKey_F8, ImGuiInputFlags_RouteGlobal))) ImGui::OpenPopup("AI assistant");
    Hint("Write Challenge code with ChatGPT or Claude. Review changes before applying.  /  F8");
    ImGui::PopStyleVar();
    FileTitle(hasMap);
    if (tabs_.Size() > 1) TabBar(window);
}

void ScriptPane::FileTitle(bool hasMap) {
    const auto x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    Find();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    const auto pos = ImGui::GetCursorScreenPos();
    const float titleWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x - 202);
    RowText({pos.x, pos.y + 4}, titleWidth, Title() + (Doc().Dirty() ? " *" : ""), mint, 16);
    ImGui::Dummy({titleWidth, 22});
    Hint(Title());
    ImGui::SameLine(x - 195);
    FontBar();
    ImGui::SameLine(x - 91);
    ImGui::BeginDisabled(!hasMap);
    if (ImGui::Button(hidden ? "Show map" : "Hide map", {91, 24})) hidden = !hidden;
    ImGui::EndDisabled();
    Hint(hasMap ? "Toggle the map  /  F6" : "Open a land to view it beside the source");
}

void ScriptPane::Select(std::size_t index) {
    selected_ = index;
    const auto& list = Doc().source.positions;
    keepY_ = index < list.size() && list[index].role == challenge::PositionRole::CameraPosition;
}

std::string ScriptPane::Target(std::size_t index) const {
    const auto& p = Doc().source.positions[index];
    const auto line = std::upper_bound(Doc().lines.begin(), Doc().lines.end(), p.begin) - Doc().lines.begin();
    auto label = "L" + std::to_string(line);
    if (page_.active && !page_.invalid) {
        if (p.begin >= page_.begin && p.begin < page_.end) label = "L" + std::to_string(line - page_.firstLine);
        else {
            const auto part = std::ranges::upper_bound(page_.parts, p.begin, {}, &Part::end);
            if (part != page_.parts.end()) label = part->file + " / " + part->name;
        }
    }
    return label + "   " + Role(p.role) + "   " + ChallengePosition({p.x, p.y, p.z}, p.hasY);
}

void ScriptPane::ChooseTarget() {
    const auto& list = Doc().source.positions;
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo("##target", Target(selected_).c_str())) return;
    for (std::size_t i = 0; i < list.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable(Target(i).c_str(), i == selected_)) {
            Select(i);
            PositionLine();
        }
        if (i == selected_) ImGui::SetItemDefaultFocus();
        ImGui::PopID();
    }
    ImGui::EndCombo();
}

void ScriptPane::UndoEdit() {
    cursor_ = Doc().UndoMove();
    SourceChanged();
    Select(selected_ < Doc().source.positions.size() ? selected_ : 0);
    PositionLine();
}

void ScriptPane::UndoButton() {
    ImGui::BeginDisabled(!Doc().CanUndoMove());
    if (ImGui::Button("Undo edit")) UndoEdit();
    ImGui::EndDisabled();
    Hint("Undo a pin, snippet or AI edit. Typing starts a new edit history.");
}

void ScriptPane::Positions(Canvas& canvas, const Land& map) {
    InsertMenu(canvas, map);
    ImGui::SameLine();
    Bookmarks(canvas);
    ImGui::SameLine();
    const auto& list = Doc().source.positions;
    if (list.empty()) {
        ImGui::TextDisabled("No literal marker or camera targets.");
        UndoButton();
        return;
    }
    ChooseTarget();
    const auto pos = list[selected_];
    if (ImGui::Button("Reveal")) {
        Reveal(canvas, map.terrain, pos);
        hidden = false;
    }
    Hint("Focus the selected position. Pairs are displayed at ground height.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!canvas.pin);
    if (ImGui::Button("Use pin")) {
        const auto p = *canvas.pin;
        Doc().Move(selected_, p.x, p.y, p.z, keepY_);
        SourceChanged();
        PositionLine();
    }
    ImGui::EndDisabled();
    Hint("Replace only this literal. Pairs keep two components.");
    ImGui::SameLine();
    UndoButton();
    // Undoing a generated snippet may remove the last positional literal.
    if (selected_ >= Doc().source.positions.size()) return;
    if (Doc().source.positions[selected_].hasY) {
        ImGui::SameLine();
        ImGui::Checkbox("Keep Y", &keepY_);
    }
    ImGui::SameLine();
    PinSettings(canvas, map.terrain);
}

void ScriptPane::Status(bool standalone) {
    if (standalone && Doc().CanUndoMove() && drawer_ == Drawer::Closed) {
        UndoButton();
        ImGui::SameLine();
    }
    if (!message_.empty()) {
        ImGui::TextColored(warning, "%s", message_.c_str());
        Hint(message_);
    } else if (!issues_.empty()) {
        ImGui::TextColored(warning, "%s  L%zu   %s", issues_[0].filename.c_str(), issues_[0].line, issues_[0].message.c_str());
        Hint(issues_[0].message);
    } else if (!output_.empty() && Recovered())
        ImGui::TextColored(mint, "Recovered project   ·   %zu bytes   ·   Export CHL", output_.size());
    else if (!output_.empty())
        ImGui::TextColored(mint, "CHL v%u   ·   %zu bytes   ·   %zu instructions", sdk::scriptVersion, output_.size(), trace_.InstructionCount());
    else ImGui::TextDisabled("Ctrl + Space   Suggest    ·    Tab   Complete    ·    F9   Build");
}

void ScriptPane::AssistantDialog(SDL_Window* window, const Canvas& canvas) {
    const auto pin = canvas.pin ? ChallengePosition(*canvas.pin, true) : std::string{};
    if (assistant_.Dialog(window, Doc(), cursor_, selection_, font_, pin)) {
        SourceChanged();
        Select(0);
        cursor_ = assistant_.Location();
        Jump(std::upper_bound(Doc().lines.begin(), Doc().lines.end(), cursor_) - Doc().lines.begin());
        drawer_ = Drawer::Closed;
    }
}

void ScriptPane::Draw(SDL_Window* window, Canvas& canvas, const Land* map, bool mapShown) {
    try {
        PollSDK();
        Poll();
    } catch (const std::exception& error) {
        message_ = error.what();
    }
    ImGui::BeginDisabled(file_.valid() || sdkBuild_.valid());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 6});
    FileBar(window, map != nullptr);
    AssistantDialog(window, canvas);
    BuildBar(window);
    SDKSettings(window);
    SectionBar();
    PreviewControls(canvas, map, mapShown && !hidden);
    const float available = ImGui::GetContentRegionAvail().y;
    const bool showPins = map && drawer_ == Drawer::Closed && !Previewing();
    float bottom = showPins ? 100.f : 28.f;
    if (drawer_ != Drawer::Closed) bottom += std::min(std::max(available * 0.46f, 198.f), available - 110.f);
    const auto tab = static_cast<int>(tabs_.Current().id);
    if (tab != 1) ImGui::PushID(tab);
    Editor(bottom);
    if (tab != 1) ImGui::PopID();
    try {
        if (drawer_ == Drawer::Debug) Debug();
        else if (drawer_ == Drawer::Problems) Problems();
        else if (showPins) Positions(canvas, *map);
    } catch (const std::exception& error) {
        message_ = error.what();
    }
    Status(!map);
    ImGui::PopStyleVar();
    ImGui::EndDisabled();
}
}  // namespace studio::land
