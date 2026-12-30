#include "MapEditor.h"
#include "WallTool.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace studio::land {
namespace {
using Mode = WallTool::Mode;
constexpr auto degrees = 180 / std::numbers::pi_v<float>;
constexpr ImGuiSliderFlags clamp = ImGuiSliderFlags_AlwaysClamp;

bool Shortcut(ImGuiKeyChord chord) {
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return false;
    return ImGui::Shortcut(ImGuiMod_Shortcut | chord, ImGuiInputFlags_RouteGlobal);
}

bool HistoryAction(const char* label, bool enabled, ImGuiKeyChord chord) {
    ImGui::SameLine();
    ImGui::BeginDisabled(!enabled);
    const auto clicked = ImGui::Button(label);
    ImGui::EndDisabled();
    Hint(chord == ImGuiKey_Z ? "Undo wall edit  ·  Ctrl/Cmd+Z" : "Redo wall edit  ·  Ctrl/Cmd+Shift+Z");
    return clicked || (enabled && Shortcut(chord));
}

bool Deleting() {
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return false;
    if (ImGui::GetIO().KeyMods) return false;
    return ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
}

bool Button(const char* name, bool allowed) {
    ImGui::BeginDisabled(!allowed);
    const auto clicked = ImGui::Button(name);
    ImGui::EndDisabled();
    return clicked;
}

bool Navigate(Canvas& canvas, Point p) {
    ImGui::TextDisabled("X %.2f   Z %.2f", p.x, p.z);
    if (ImGui::Button("Focus")) canvas.Focus(p, 52);
    ImGui::SameLine();
    if (ImGui::Button("Pin")) canvas.pin = p;
    ImGui::SameLine();
    return Button("To pin", canvas.pin.has_value());
}

bool Slider(const char* name, float& value, bool rotation) {
    ImGui::SetNextItemWidth(-1);
    if (rotation) return ImGui::SliderFloat(name, &value, -180, 180, "Yaw %.1f°", clamp);
    return ImGui::SliderFloat(name, &value, 0, 100, "%.0f%% built", clamp);
}

bool CommitSlider(std::optional<float>& active, float& value, bool rotation) {
    value = active.value_or(value);
    if (Slider("##existing", value, rotation)) active = value;
    if (ImGui::IsItemActive()) return false;
    active.reset();
    return ImGui::IsItemDeactivatedAfterEdit() && !ImGui::IsKeyPressed(ImGuiKey_Escape);
}

void Modes(WallTool& tool, bool available) {
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (Choice("Select", tool.mode == Mode::Select, half)) tool.Choose(Mode::Select);
    ImGui::BeginDisabled(!available);
    ImGui::SameLine();
    if (Choice("Wall run", tool.mode == Mode::Run, half)) tool.Choose(Mode::Run);
    if (Choice("Tower", tool.mode == Mode::Tower, half)) tool.Choose(Mode::Tower);
    ImGui::SameLine();
    if (Choice("Gatehouse", tool.mode == Mode::Gate, half)) tool.Choose(Mode::Gate);
    ImGui::EndDisabled();
}

const char* Guidance(Mode mode, bool anchored) {
    if (mode == Mode::Select) return "Select a run and drag a point to reshape it. Drag a tower to move connected walls.";
    if (mode == Mode::Tower) return "Click to place a tower. Connect it to a run to build it in the game.";
    if (mode == Mode::Gate) return "Drag from the centre along the opening to orient the gate and its two wings.";
    return anchored ? "Click the end of the new run. Escape cancels." : "Drag between towers or across open ground.";
}

std::string Name(const WallTown& town) {
    return "Town " + std::to_string(town.id) + "  /  " + town.tribe;
}

std::string Circuit(unsigned group) {
    return "Circuit " + std::to_string(group);
}

bool Connected(const Land& map, const WallTower& item) {
    const auto linked = [&](const WallRun& run) {
        return run.first == item.id || run.second == item.id || run.first == item.sister || run.second == item.sister;
    };
    return std::ranges::any_of(map.wall.runs, linked);
}
}  // namespace

void MapEditor::WallHistoryTools() {
    const bool enabled = !Busy() && !change_ && !walls_.Moving();
    const auto& h = walls_.history;
    const bool undo = HistoryAction("Undo", enabled && h.CanUndo(), ImGuiKey_Z);
    const bool redo = HistoryAction("Redo", enabled && h.CanRedo(), ImGuiMod_Shift | ImGuiKey_Z);
    if (!enabled) return;
    try {
        if (undo) walls_.Replay(canvas_, doc_->map, true);
        else if (redo || (h.CanRedo() && Shortcut(ImGuiKey_Y))) walls_.Replay(canvas_, doc_->map, false);
    } catch (const std::exception& error) {
        walls_.message = error.what();
    }
}

void MapEditor::WallPanel() {
    if (ImGui::Button(scripts_.visible ? "Back to script points" : "Back to library", {-1, 0})) return ChooseTool(Tool::Library);
    Rule();
    Label(walls_.history.Dirty() ? "WALLS   *" : "WALLS", 15, mint);
    if (!CanEditWalls(doc_->map)) {
        ImGui::TextWrapped("Wall editing needs a supported scene and its linked wall data. Open a BWE or create a new land.");
        return;
    }
    // Keep the live heading and placement settings readable during a canvas drag.
    if (walls_.Moving()) ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.94f);
    ImGui::BeginDisabled(Busy() || walls_.Moving() || change_);
    const auto save = walls_.Options(canvas_, doc_->map);
    Rule();
    ImGui::BeginDisabled(!save);
    if (ImGui::Button("Save map folder...", {-1, 0})) SaveMapDialog();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (walls_.Moving()) ImGui::PopStyleVar();
    ImGui::TextWrapped("Reopen the exported BWE to load your walls with this map.");
    if (walls_.message.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, warning);
    ImGui::TextWrapped("%s", walls_.message.c_str());
    ImGui::PopStyleColor();
}

void MapEditor::WallProperties() {
    if (!CanEditWalls(doc_->map)) return canvas_.Navigator(doc_->map);
    if (walls_.Moving()) ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.94f);
    walls_.Properties(canvas_, doc_->map, Busy() || walls_.Moving() || change_);
    if (walls_.Moving()) ImGui::PopStyleVar();
}

void WallTool::TownOptions(Land& map) {
    const auto& towns = WallTowns(map);
    if (towns.empty()) return;
    if (!town) town = towns.front().id;
    Label("WALL TOWN");
    ImGui::SetNextItemWidth(-1);
    const auto name = Name(detail::WallTownOf(map, *town));
    if (!ImGui::BeginCombo("##town", name.c_str())) return;
    for (const auto& option : towns) {
        if (!ImGui::Selectable(Name(option).c_str(), option.id == town)) continue;
        town = option.id;
        container.reset();
    }
    ImGui::EndCombo();
}

void WallTool::Containers(const Land& map) {
    const auto& groups = map.wall.containers;
    if (container && (!groups.contains(*container) || groups.at(*container).planned != planned)) container.reset();
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo("##circuit", container ? Circuit(*container).c_str() : "New circuit")) return;
    if (ImGui::Selectable("New circuit", !container)) container.reset();
    for (const auto& [id, group] : groups) {
        if (group.town != town || group.planned != planned) continue;
        if (ImGui::Selectable(Circuit(id).c_str(), id == container)) container = id;
    }
    ImGui::EndCombo();
}

void WallTool::Construction() {
    if (ImGui::Checkbox("Planned", &planned)) container.reset();
    if (mode != Mode::Tower && !planned) Slider("##initial", buildPercent, false);
    if (mode == Mode::Run) {
        ImGui::Checkbox("Trace a curve", &curved);
        ImGui::Checkbox("Join nearby towers", &connect);
        Hint("Zoom in to see available towers. An attached run inherits its circuit's town and planned state.");
    } else {
        float yaw = (drag_ ? drag_->bearing : angle) * degrees;
        if (Slider("##angle", yaw, true)) angle = yaw / degrees;
    }
}

bool WallTool::Options(Canvas& canvas, Land& map) {
    const auto available = !WallTowns(map).empty();
    Modes(*this, available);
    if (!available) ImGui::TextWrapped("New walls require a supported town.");
    ImGui::TextWrapped("%s", Guidance(mode, from_.has_value()));
    if (mode != Mode::Select && !from_) {
        TownOptions(map);
        Construction();
        if (mode == Mode::Tower) Containers(map);
    }
    Rule();
    canvas.GridControl();
    if (ImGui::Checkbox("Show plans", &canvas.visible[Index(Layer::Plans)])) {
        canvas.dirty = true;
        if (selected.Planned(map)) selected = {};
    }
    if (!detail::HasWallModels(map)) ImGui::TextWrapped("Open the game folder to load wall models.");
    const auto missing = detail::UnpairedGate(map);
    if (!missing) return true;
    ImGui::PushStyleColor(ImGuiCol_Text, warning);
    ImGui::TextWrapped("Reconnect gate %u or remove the opposite wing before saving.", *missing);
    ImGui::PopStyleColor();
    if (ImGui::Button("Focus disconnected gate", {-1, 0})) PickItem(canvas, map, {*missing, {}});
    return false;
}

void WallTool::TowerActions(Canvas& canvas, Land& map) {
    const auto& item = map.wall.towers.at(*selected.tower);
    ImGui::TextColored(mint, "%s %u", item.sister ? "Gatehouse" : "Tower", item.id);
    ImGui::TextDisabled("Town %u  /  Circuit %u", item.town, item.container);
    if (item.sister) ImGui::TextDisabled("Paired with %u", *item.sister);
    float yaw = std::remainder(item.angle * degrees, 360.f);
    if (CommitSlider(setting_, yaw, true)) return Move(canvas, map, item.at, yaw / degrees);
    if (Navigate(canvas, detail::WallGround(map, item.at))) return Move(canvas, map, *canvas.pin, item.angle);
    const bool available = CanConnectWall(map, item.id);
    ImGui::BeginDisabled(!available);
    const auto extend = ImGui::Button("Extend wall", {-1, 0});
    ImGui::EndDisabled();
    if (!available) Hint("No free wall connection. A tower takes two runs and a gatehouse takes one.");
    if (extend) {
        Choose(Mode::Run);
        from_ = item.id;
        connect = true;
        planned = item.planned;
        town = item.town;
    }
    const auto connected = Connected(map, item);
    if (Button(item.sister ? "Delete gate pair" : "Delete tower", !connected)) Remove(canvas, map);
    if (connected) Hint("Delete attached runs before removing a tower or gate pair.");
}

bool WallTool::ApplyConstruction(Canvas& canvas, Land& map) {
    const auto& item = map.wall.runs.at(*selected.run);
    bool plan = item.planned;
    const bool toggle = ImGui::Checkbox("Planned circuit", &plan);
    Hint("This changes all runs in the circuit, including linked gatehouse pairs.");
    if (toggle) {
        setting_.reset();
        Configure(canvas, map, 100, plan);
        return true;
    }
    float percent = item.build * 100;
    if (plan || !CommitSlider(setting_, percent, false)) return false;
    Configure(canvas, map, percent, false);
    return true;
}

void WallTool::PointActions(Canvas& canvas, Land& map) {
    const auto& item = map.wall.runs.at(*selected.run);
    const auto count = static_cast<int>(item.points.size());
    if (count) {
        int number = static_cast<int>(selected.control) + 1;
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderInt("##control", &number, 1, count, "Point %d", clamp)) selected.control = static_cast<std::size_t>(number - 1);
        const auto point = detail::WallGround(map, item.points.at(selected.control));
        if (Navigate(canvas, point)) return Move(canvas, map, *canvas.pin, 0);
    }
    const bool insert = ImGui::Button("Insert");
    ImGui::SameLine();
    const bool erase = Button("Remove point", count > 1);
    if (insert || erase) EditPoint(canvas, map, insert);
}

void WallTool::RunActions(Canvas& canvas, Land& map) {
    const auto& item = map.wall.runs.at(*selected.run);
    Label(item.key.c_str(), 15, mint);
    ImGui::TextDisabled("Town %u  /  %zu points", item.town, item.points.size());
    if (ApplyConstruction(canvas, map)) return;
    PointActions(canvas, map);
    if (ImGui::Button("Delete run", {-1, 0})) Remove(canvas, map);
    Hint("Removes only the segment. The end buildings remain available for reconnection.");
}

void WallTool::PickItem(Canvas& canvas, const Land& map, WallPick item) {
    Choose(Mode::Select);
    selected = item;
    if (item.tower) SelectTower(map, *item.tower);
    canvas.visible[Index(item.Planned(map) ? Layer::Plans : Layer::Walls)] = true;
    if (item.tower) return canvas.Focus(detail::WallGround(map, map.wall.towers.at(*item.tower).at), 50);
    const auto line = WallLine(map, *item.run);
    canvas.Focus(line[line.size() / 2], 35);
}

void WallTool::RunList(Canvas& canvas, const Land& map) {
    const auto& runs = map.wall.runs;
    if (runs.empty()) return ImGui::TextWrapped("Drag a wall run on the map to add your first segment.");
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const auto label = runs[i].key + (runs[i].planned ? "  (plan)" : "");
        if (ImGui::Selectable(label.c_str(), selected.run == i)) PickItem(canvas, map, {std::nullopt, i, runs[i].points.size() / 2});
    }
}

void WallTool::TowerList(Canvas& canvas, const Land& map) {
    if (map.wall.towers.empty()) return ImGui::TextWrapped("Use Tower or Gatehouse to add a wall building.");
    for (const auto& [id, item] : map.wall.towers) {
        const auto label = std::string(item.sister ? "Gate " : "Tower ") + std::to_string(id) + (item.planned ? "  (plan)" : "");
        if (ImGui::Selectable(label.c_str(), selected.tower == id)) PickItem(canvas, map, {id, std::nullopt});
    }
}

void WallTool::List(Canvas& canvas, const Land& map) {
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (Choice("Runs", !towerList_, half)) towerList_ = false;
    ImGui::SameLine();
    if (Choice("Towers", towerList_, half)) towerList_ = true;
    ImGui::BeginChild(towerList_ ? "Tower list" : "Wall list", {0, std::max(120.f, ImGui::GetContentRegionAvail().y)});
    if (towerList_) TowerList(canvas, map);
    else RunList(canvas, map);
    ImGui::EndChild();
}

void WallTool::Properties(Canvas& canvas, Land& map, bool disabled) {
    ImGui::BeginDisabled(disabled);
    if (selected) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 4});
        try {
            if (!disabled && mode == Mode::Select && Deleting()) Remove(canvas, map);
            else if (selected.tower) TowerActions(canvas, map);
            else RunActions(canvas, map);
        } catch (const std::exception& error) {
            message = error.what();
        }
        ImGui::PopStyleVar();
    } else {
        Label("NAVIGATOR");
        canvas.Navigator(map);
    }
    Rule();
    List(canvas, map);
    ImGui::EndDisabled();
}
}  // namespace studio::land
