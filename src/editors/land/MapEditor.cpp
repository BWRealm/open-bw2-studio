#include "StudioBridge.h"
#include "MapEditor.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter filters[] = {{"Terrain or scene", "ter;bwe"}, {"Terrain", "ter"}, {"Scene", "bwe"}};
constexpr float header = 56, footer = 35;
constexpr auto gold = ImVec4(0.99f, 0.81f, 0.47f, 1);

std::string Coordinates(Point p) {
    char text[96];
    std::snprintf(text, sizeof(text), "X %.1f   Y %.1f   Z %.1f", p.x, p.y, p.z);
    return text;
}

void Title() {
    ImGui::SetCursorPosY(16);
    Label("Map Editor", 20, {0.96f, 0.97f, 0.98f, 1});
}
}  // namespace

MapEditor::MapEditor(SDL_GPUDevice* device, const std::string& path, bool challenge) : canvas_(device) {
    scripts_.visible = challenge;
    if (!path.empty()) Open(path);
}

void MapEditor::Open(const std::string& path) {
    if (Key(Utf8(Path(path).extension())) == ".challenge") {
        try {
            scripts_.OpenDocument(Path(path));
            ShowChallenge(true);
            status_.clear();
        } catch (const std::exception& error) {
            status_ = error.what();
        }
        return;
    }
    if (pending_.valid()) return;
    status_ = "Reading maps and model sheets...";
    pending_ = std::async(std::launch::async, [path, current = doc_ ? doc_->catalog : nullptr] {
        auto catalog = std::make_shared<Catalog>(Catalog::OpenProject(Path(path), current.get(), Path(DefaultSource())));
        const auto i = catalog->start;
        return std::make_unique<Document>(catalog, i, Load(*catalog, catalog->maps[i]));
    });
}

void MapEditor::Select(std::size_t i) {
    if (pending_.valid() || doc_->index == i) return;
    status_ = "Loading " + doc_->catalog->maps[i].title + "...";
    pending_ = std::async(std::launch::async, [catalog = doc_->catalog, i] {
        return std::make_unique<Document>(catalog, i, Load(*catalog, catalog->maps[i]));
    });
}

void MapEditor::Poll() {
    if (scripts_.Busy() || !pending_.valid() || pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        auto next = pending_.get();
        if (!doc_ || doc_->catalog != next->catalog) search_[0] = 0;
        doc_ = std::move(next);
        placements_ = {};
        lastSave_ = {};
        RefreshTools();
        scripts_.Bind(doc_->catalog->files, doc_->catalog->maps[doc_->index], openStarter_);
        canvas_.Reset(doc_->map, initial_ && !doc_->catalog->single);
        initial_ = false;
        query_[0] = 0;
        missingOnly_ = false;
        Filter();
        status_.clear();
    } catch (const std::exception& ex) {
        status_ = ex.what();
    }
    openStarter_ = false;
}

void MapEditor::PlayButton(SDL_GPUDevice* device) {
    ImGui::SameLine(282);
    ImGui::SetCursorPosY(12);
    ImGui::BeginDisabled(!doc_ || Busy());
    if (ImGui::Button("Play", {67, 32})) {
        StopPreview();
        try {
            const auto radius = walk_.largeUnits ? std::make_optional(walk_.bodyRadius) : std::nullopt;
            play_ = std::make_unique<PlaySession>(device, doc_->catalog->files, doc_->map, canvas_.target, radius);
        } catch (const std::exception& ex) {
            status_ = ex.what();
        }
    }
    Hint("Control a creature on this map. The preview keeps your map edits intact.");
    ImGui::EndDisabled();
}

void MapEditor::Header(const Frame& frame) {
    auto* window = frame.window;
    Title();
    PlayButton(frame.device);
    TerrainMenu(window);
    WorkspaceToggle();
    NewProjectDialog(window);
    SaveButton(window);
    ImGui::SameLine(ImGui::GetWindowWidth() - 285);
    ImGui::SetCursorPosY(12);
    ImGui::BeginDisabled(Busy());
    if (ImGui::Button("Open file", {111, 32})) ChooseSource(window, filters, std::size(filters));
    Hint("Open a TER terrain or BWE scene");
    ImGui::SameLine();
    ImGui::SetCursorPosY(12);
    ImGui::PushStyleColor(ImGuiCol_Button, mint);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.49f, 0.94f, 0.83f, 1});
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    if (ImGui::Button("Open folder", {148, 32})) ChooseSource(window, nullptr, 0);
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    Shortcuts(window);
}

void MapEditor::Shortcuts(SDL_Window* window) {
    if (Busy() || canvas_.Moving()) return;
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
    if (doc_ && ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) return SaveRevision();
    if (doc_ && ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiMod_Shift | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) return SaveMapDialog();
    if (ImGui::GetIO().WantTextInput) return;
    if (ImGui::Shortcut(ImGuiMod_Shortcut | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) ChooseSource(window, filters, std::size(filters));
    if (ImGui::GetIO().KeyMods) return;
    if (!doc_) return;
    CanvasKeys();
}

void MapEditor::CanvasKeys() {
    if (scripts_.Previewing()) return;
    if (scripts_.visible && scripts_.hidden) return;
    if (ImGui::IsKeyPressed(ImGuiKey_F)) canvas_.Overview(doc_->map);
    if (tool_ != Tool::Walk && ImGui::IsKeyPressed(ImGuiKey_T)) canvas_.Town(doc_->map);
    if (!ImGui::IsKeyPressed(ImGuiKey_Escape)) return;
    if (EscapeTool()) return;
    if (canvas_.pin) canvas_.pin.reset();
    else canvas_.selected = -1;
}

void MapEditor::ToolButtons() {
    ImGui::BeginDisabled(Busy());
    if (Choice(scripts_.Dirty() ? "Challenge *" : "Challenge", true, -1)) scripts_.visible = true;
    Hint("Edit a Challenge source file beside the map");
    ImGui::EndDisabled();
    if (ImGui::Button("Sculpt", {ImGui::GetContentRegionAvail().x * 0.46f, 27})) ChooseTool(Tool::Sculpt);
    ImGui::SameLine();
    if (ImGui::Button("Objects", {-1, 27})) ChooseTool(Tool::Objects);
    Hint("Add trees, buildings or props to this scene");
    if (ImGui::Button(roads_.history.Dirty() ? "Roads *" : "Roads", {ImGui::GetContentRegionAvail().x * 0.46f, 27})) ChooseTool(Tool::Roads);
    Hint("Draw roads and edit existing paths");
    ImGui::SameLine();
    if (ImGui::Button(walls_.history.Dirty() ? "Walls *" : "Walls", {-1, 27})) ChooseTool(Tool::Walls);
    Hint("Create and reshape walls, towers and gates");
    if (ImGui::Button("Forests", {ImGui::GetContentRegionAvail().x * 0.46f, 27})) ChooseTool(Tool::Forest);
    Hint("Plant a mix of trees with a live count, density and spacing preview.");
    ImGui::SameLine();
    if (ImGui::Button(walk_.history.Dirty() ? "Navigation *" : "Navigation", {-1, 27})) ChooseTool(Tool::Walk);
    Hint("Paint walkable areas and edit their boundaries");
}

void MapEditor::Browser() {
    const auto& maps = doc_->catalog->maps;
    ToolButtons();
    Label("MAP LIBRARY");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%zu", maps.size());
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##maps", "Search maps...", search_, sizeof(search_), ImGuiInputTextFlags_EscapeClearsAll);
    auto term = Key(search_);
    ImGui::BeginChild("entries");
    std::string group;
    for (std::size_t i = 0; i < maps.size(); ++i) {
        const auto& entry = maps[i];
        if (Key(entry.title + " " + entry.region).find(term) == std::string::npos) continue;
        if (group != entry.region) {
            group = entry.region;
            ImGui::Spacing();
            Label(group.c_str(), 14);
        }
        ImGui::PushID(static_cast<int>(i));
        const bool current = i == doc_->index;
        if (ImGui::Selectable("##land", current, 0, {0, 25}) && !current) Request([this, i] { Select(i); });
        Hint(entry.terrain);
        const auto p = ImGui::GetItemRectMin();
        RowText({p.x + 9, p.y + 6}, ImGui::GetItemRectSize().x - 18, entry.title, current ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text), 15);
        ImGui::PopID();
    }
    if (group.empty()) ImGui::TextDisabled("No matching maps.");
    ImGui::EndChild();
}

void MapEditor::Layers() {
    const auto& map = doc_->map;
    Label("LAYERS");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4, 3});
    for (std::size_t i = 0; i < std::size(labels); ++i) {
        ImGui::BeginDisabled(!map.counts[i]);
        if (ImGui::Checkbox(labels[i], &canvas_.visible[i])) {
            canvas_.dirty = true;
            if (canvas_.selected >= 0 && Index(map.objects[canvas_.selected].layer) == i) canvas_.selected = -1;
            Filter();
        }
        if (i > Index(Layer::Water)) {
            const auto count = std::to_string(map.counts[i]);
            ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(count.c_str()).x - 15);
            ImGui::TextColored(muted, "%s", count.c_str());
        }
        ImGui::EndDisabled();
    }
    ImGui::PopStyleVar();
}

void MapEditor::Toolbar() {
    const auto& map = doc_->map;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9, 7});
    if (ImGui::GetWindowWidth() >= 300) {
        if (ImGui::Button("Overview")) canvas_.Overview(map);
        Hint("Fit the entire island  ·  F");
        ImGui::SameLine();
    }
    if (Choice("Top", canvas_.camera.orthographic)) canvas_.Top();
    Hint("Look straight down at this location");
    const bool editing = !scripts_.visible || WithTools();
    if (editing) HistoryTools();
    if (ImGui::GetWindowWidth() < (editing ? 572 : 408)) {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(map.towns.empty());
    if (ImGui::Button("Next town")) canvas_.Town(map);
    Hint(tool_ == Tool::Walk ? "Cycle through town centres" : "Cycle through town centres  ·  T");
    ImGui::EndDisabled();
    ImGui::SameLine(ImGui::GetWindowWidth() - 139);
    if (ImGui::Button("-", {28, 29})) canvas_.Zoom(0.8f);
    ImGui::SameLine();
    ImGui::Text("%4.1fx", canvas_.camera.zoom);
    ImGui::SameLine();
    if (ImGui::Button("+", {28, 29})) canvas_.Zoom(1.25f);
    ImGui::PopStyleVar();
}

void MapEditor::Filter() {
    filtered_.clear();
    const auto term = Key(query_);
    const auto& objects = doc_->map.objects;
    if (objects.size() == doc_->map.placed) missingOnly_ = false;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        const auto& p = objects[i];
        if (missingOnly_ ? p.loaded : !canvas_.visible[Index(p.layer)]) continue;
        if (Key(p.label + " " + p.mesh + " " + labels[Index(p.layer)]).find(term) != std::string::npos) filtered_.push_back(static_cast<int>(i));
    }
    jump_ = true;
}

void MapEditor::ObjectRow(int i) {
    const auto& p = doc_->map.objects[i];
    ImGui::PushID(i);
    if (ImGui::Selectable("##location", canvas_.selected == i, 0, {0, 24})) {
        canvas_.Focus(p.at, 46);
        canvas_.selected = i;
    }
    Hint(p.label + "  /  " + Coordinates(p.at));
    const auto at = ImGui::GetItemRectMin();
    RowText({at.x + 8, at.y + 6}, ImGui::GetItemRectSize().x - 13, p.label, p.loaded ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : gold, 14);
    ImGui::PopID();
}

void MapEditor::List() {
    Label("OBJECTS");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%zu", filtered_.size());
    const auto missing = doc_->map.objects.size() - doc_->map.placed;
    if (missing) {
        ImGui::SameLine();
        const auto label = "Missing " + std::to_string(missing);
        if (ImGui::Checkbox(label.c_str(), &missingOnly_)) Filter();
        Hint("Show unresolved placements in all layers. Select a row to focus its coordinates.");
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##objects", "Find object or mesh...", query_, sizeof(query_), ImGuiInputTextFlags_EscapeClearsAll)) Filter();
    ImGui::BeginChild("objects", {0, canvas_.selected < 0 ? -90.0f : 0.0f});
    if (jump_) ImGui::SetScrollY(0);
    jump_ = false;
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(filtered_.size()), 32);
    while (clip.Step()) {
        for (int row = clip.DisplayStart; row < clip.DisplayEnd; ++row) ObjectRow(filtered_[row]);
    }
    if (filtered_.empty()) ImGui::TextDisabled("No matching objects.");
    ImGui::EndChild();
}

void MapEditor::Properties() {
    if (canvas_.selected >= 0) {
        Inspect();
        Rule();
        List();
        return;
    }
    const auto& map = doc_->map;
    Label("NAVIGATOR");
    ImGui::SameLine();
    Label(map.scene.title.c_str(), 14, mint);
    canvas_.Navigator(map);
    ImGui::Spacing();
    Label("ALIGNMENT");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##alignment", &canvas_.options.alignment, -1, 1, "%+.2f", ImGuiSliderFlags_AlwaysClamp)) canvas_.dirty = true;
    Hint("Evil to Good for available model textures. Double-click to reset.");
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
        canvas_.options.alignment = 0;
        canvas_.dirty = true;
    }
    Rule();
    List();
    ImGui::Separator();
    Pair("Buildings", std::to_string(map.counts[Index(Layer::Buildings)]));
    Pair("Wall runs", std::to_string(map.wallRuns));
    Pair("Water level", std::to_string(int(sdk::SeaLevel(map.terrain))) + " m");
}

void MapEditor::PinBar() {
    const auto p = *canvas_.pin;
    const auto xyz = ChallengePosition(p, true);
    ImGui::TextColored(mint, "Challenge  %s", xyz.c_str());
    ImGui::SameLine();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 3});
    auto copy = [&](const std::string& text) {
        if (SDL_SetClipboardText(text.c_str())) copiedUntil_ = ImGui::GetTime() + 1.4;
        else status_ = SDL_GetError();
    };
    if (ImGui::Button("Copy XYZ")) copy(xyz);
    Hint("World position with explicit height");
    ImGui::SameLine();
    if (ImGui::Button("Copy XZ")) copy(ChallengePosition(p, false));
    Hint("Two components. The compiled vector uses zero for Y.");
    ImGui::SameLine();
    if (ImGui::Button("Focus pin")) canvas_.Focus(p, 40);
    ImGui::SameLine();
    if (ImGui::Button("Clear")) canvas_.pin.reset();
    if (scripts_.visible && !scripts_.hidden) InsertActions(p);
    ImGui::PopStyleVar();
    if (ImGui::GetTime() < copiedUntil_) {
        ImGui::SameLine();
        ImGui::TextColored(mint, "Copied");
    }
    if (p.y < sdk::SeaLevel(doc_->map.terrain)) {
        ImGui::SameLine();
        ImGui::TextColored(gold, "Below water");
    }
}

void MapEditor::Message(float width) {
    const auto p = ImGui::GetCursorScreenPos();
    const float available = width - (Busy() ? 32 : 120);
    RowText(p, available, status_, Busy() ? mint : warning, 14);
    ImGui::Dummy({available, 18});
    Hint(status_);
    if (Busy()) return;
    ImGui::SameLine(width - 92);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 2});
    if (ImGui::Button("Dismiss")) status_.clear();
    ImGui::PopStyleVar();
}

void MapEditor::Status(float width) {
    if (!status_.empty()) return Message(width);
    if (scripts_.visible && (!doc_ || scripts_.hidden)) {
        Label("Challenge    /    Ctrl + Space   Suggest    ·    Tab   Complete    ·    F6   Toggle map    ·    F9   Build    ·    F10   Step", 14, mint);
        return;
    }
    if (doc_ && canvas_.pin && !Busy()) return PinBar();
    if (!doc_) {
        Label("Open the game folder to browse its maps.");
        return;
    }
    if (scripts_.visible) return WorkspaceStatus();
    MapStatus(width);
}

void MapEditor::MapStatus(float width) {
    const auto& map = doc_->map;
    if (!scripts_.visible && tool_ == Tool::Patch)
        Label(width >= 1060 ? "Drag  ·  Select    Ctrl/Cmd + C / X / V  ·  Copy / cut / paste    R  ·  Rotate    Enter  ·  Apply"
                            : "Drag  ·  Select    R  ·  Rotate    Enter  ·  Apply");
    else if (!scripts_.visible && tool_ == Tool::Walk)
        Label(width >= 1060 ? "Drag  ·  Select    Shift  ·  Add    Ctrl  ·  Remove    M / R / S  ·  Move / rotate / scale    Right drag  ·  Orbit"
                            : "Drag  ·  Select    Right drag  ·  Orbit    Middle + Shift  ·  Pan");
    else Label(width >= 1060 ? "WASD  ·  Move    Middle / right drag  ·  Orbit    Shift + drag  ·  Pan    Scroll  ·  Zoom    Shift + click  ·  Pin coordinates"
                        : "WASD  ·  Move    Middle / right drag  ·  Orbit    Shift + drag  ·  Pan");
    ImGui::SameLine(width - 335);
    ImGui::TextColored(muted, "%u / %zu placed", map.placed, map.objects.size());
    if (!map.warnings.empty() || map.missingTiles) {
        ImGui::SameLine();
        ImGui::TextColored(gold, "Details");
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            for (const auto& message : map.warnings) ImGui::TextUnformatted(message.c_str());
            if (map.missingTiles) ImGui::Text("%u missing terrain textures", map.missingTiles);
            ImGui::EndTooltip();
        }
    }
    ImGui::SameLine(width - 118);
    ImGui::TextColored(mint, "X %.0f  Z %.0f", canvas_.target.x, canvas_.target.z);
}

float MapEditor::DockWidth(float width, float height) const {
    if (!scripts_.visible) return std::clamp(std::min(width * 0.2f, height * 0.34f), 202.f, 302.f);
    return WithTools() ? std::clamp(width - 742.f, 210.f, 264.f) : 0.f;
}

void MapEditor::Panes(const Frame& frame) {
    const auto [w, h] = EditorSize();
    const bool scripting = scripts_.visible;
    const auto base = h - footer;
    const float minimum = tool_ == Tool::Library ? 193.f : 232.f;
    const auto right = DockWidth(w, h);
    const auto minMap = std::max(200.f + right, std::min(278 + right, w - 472));
    const auto left = scripting ? scripts_.Split(w, header + 1, base - header - 2, doc_ != nullptr, minMap, !canvas_.Moving())
                                : std::clamp(w * .18f, minimum, 280.f);
    const auto middle = left + (scripting ? ScriptPane::divider : 1.f);
    const auto center = w - middle - right - 1;
    if (scripting) {
        Pane("Challenge", 0, header + 1, left, base - header - 2);
        scripts_.Draw(frame.window, canvas_, doc_ ? &doc_->map : nullptr, left < w && !pending_.valid());
        ImGui::End();
        if (left >= w || !doc_) return;
        if (scripts_.Previewing()) {
            Pane("Challenge playback", middle, header + 1, center + right, base - header - 2, {0, 0});
            scripts_.DrawPreview(canvas_, frame.commands, doc_->map);
            ImGui::End();
            return;
        }
    } else ToolPane(frame, left, base);
    CanvasPane(frame, middle, center, base);
    if (scripting && !right) return;
    Pane("Navigator", w - right, header + 1, right, base - header - 2);
    ImGui::BeginChild("Navigator content");
    if (scripting) WorkspaceDock(frame);
    else ToolProperties();
    ImGui::EndChild();
    ImGui::End();
}

void MapEditor::ToolProperties() {
    if (tool_ == Tool::Roads) RoadProperties();
    else if (tool_ == Tool::Walls) WallProperties();
    else if (tool_ == Tool::Walk) WalkProperties();
    else if (tool_ == Tool::Patch) PatchProperties();
    else if (tool_ == Tool::Sculpt && brush_.mode == BrushMode::Paint && CanPaint(doc_->map)) PaintProperties();
    else Properties();
}

void MapEditor::ToolPane(const Frame& frame, float left, float base) {
    const auto height = base - header - 2;
    if (tool_ != Tool::Library) {
        Pane("Map tools", 0, header + 1, left, height);
        ImGui::BeginChild("Tool options");
        ToolControls(frame);
        ImGui::EndChild();
        ImGui::End();
        return;
    }
    const auto layers = std::min(347.f, height - 315);
    Pane("Library", 0, header + 1, left, height - layers - 1);
    Browser();
    ImGui::End();
    Pane("Layers", 0, base - 1 - layers, left, layers);
    ImGui::BeginChild("Layer toggles");
    Layers();
    ImGui::EndChild();
    ImGui::End();
}

void MapEditor::CanvasPane(const Frame& frame, float middle, float center, float base) {
    const float extra = scripts_.visible ? 39.f : 0.f;
    Pane("Toolbar", middle, header + 1, center, 50 + extra, {11, 10});
    if (scripts_.visible) WorkspaceBar();
    Toolbar();
    ImGui::End();
    Pane("Canvas", middle, header + 52 + extra, center, base - header - 53 - extra, {0, 0});
    PlacementCanvas(frame);
    if (canvas_.pin && !Busy() && ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && ImGui::GetIO().KeyShift) {
        status_.clear();
        copiedUntil_ = 0;
    }
    ImGui::End();
}

void MapEditor::Draw(const Frame& frame) {
    if (frame.closing && !ConfirmClose(frame.window)) frame.cancelClose = true;
    if (play_) {
        if (!play_->Draw(frame, canvas_)) play_.reset();
        return;
    }
    Poll();
    PollSave(frame.window);
    if (!frame.open.empty()) {
        // A dropped source opens alongside the map and never replaces terrain or placements.
        if (Key(Utf8(Path(frame.open).extension())) == ".challenge") Open(frame.open);
        else Request([this, path = frame.open] { Open(path); });
    }
    const auto [w, h] = EditorSize();
    Pane("Header", 0, 0, w, header, {17, 14});
    Header(frame);
    HeightDialog(frame.window);
    Confirm();
    ImGui::End();
    if (doc_ || scripts_.visible) Panes(frame);
    else {
        Pane("Start", 0, header + 1, w, h - footer - header - 2);
        ImGui::SetCursorPos({w * 0.5f - 183, h * 0.41f});
        Label(pending_.valid() ? "Loading the landscape..." : "Explore a Black & White 2 map", 24, mint);
        ImGui::SetCursorPosX(w * 0.5f - 183);
        Label("Choose the game folder or drop a .ter / .bwe file here.", 15);
        ImGui::SetCursorPosX(w * 0.5f - 105);
        if (ImGui::Button("Open Challenge editor", {210, 32})) scripts_.visible = true;
        ImGui::End();
    }
    Pane("Status", 0, h - footer, w, footer, {15, 10});
    Status(w);
    ImGui::End();
}

bool MapEditor::EscapeTool() {
    if (tool_ == Tool::Sculpt && brush_.pickNext) {
        brush_.pickNext = false;
        return true;
    }
    if (tool_ == Tool::Forest && planting_) {
        planting_ = false;
        return true;
    }
    if (tool_ == Tool::Objects && placement_.model >= 0) {
        placement_.model = -1;
        return true;
    }
    if (tool_ == Tool::Roads) return roads_.Escape();
    if (tool_ == Tool::Walls) return walls_.Escape();
    if (tool_ == Tool::Walk) return walk_.Escape();
    if (tool_ == Tool::Patch) return patch_.Escape();
    return false;
}
}  // namespace studio::land
