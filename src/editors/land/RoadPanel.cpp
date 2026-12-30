#include "StudioBridge.h"
#include "MapEditor.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
using Mode = RoadTool::Mode;
struct ChoiceInfo {
    Mode mode;
    const char* title;
    const char* help;
};

constexpr ChoiceInfo choices[] = {
    {Mode::Select, "Select", "Click a road. Drag a dot to bend it, or drag between dots to move the road."},
    {Mode::Move, "Move", "Drag anywhere on a road to move the entire path."},
    {Mode::Freehand, "Freehand", "Hold the left button and trace a road. Release to smooth and place it."},
    {Mode::Straight, "Straight", "Drag from the start to the end of a straight road."},
    {Mode::Circle, "Circle", "Drag from the centre to set the radius of a closed road."},
    {Mode::Square, "Square", "Drag from one corner towards the opposite corner. All sides stay equal."},
};

float Length(const RoadPath& road) {
    float length{};
    for (std::size_t i = 1; i < road.points.size(); ++i) length += sdk::PlanarDistance(road.points[i], road.points[i - 1]);
    return length;
}

bool Completion(float& percent) {
    ImGui::SetNextItemWidth(-1);
    const bool changed = ImGui::SliderFloat("##built", &percent, 0, 100, "%.0f%% built", ImGuiSliderFlags_AlwaysClamp);
    Hint("Initial construction progress. The preview shows the whole path.");
    return changed;
}

bool DeleteShortcut() {
    const auto& io = ImGui::GetIO();
    if (io.WantTextInput || io.KeyMods || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return false;
    return ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
}
}  // namespace

void MapEditor::RoadOptions() {
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    const char* help = "";
    if (doc_->map.indexedRoads && !roads_.Editing()) roads_.mode = Mode::Select;
    const auto count = doc_->map.indexedRoads ? 2u : std::size(choices);
    for (std::size_t i = 0; i < count; ++i) {
        if (i % 2) ImGui::SameLine();
        const auto& option = choices[i];
        ImGui::BeginDisabled(towns_.empty() && option.mode != Mode::Select && option.mode != Mode::Move);
        if (Choice(option.title, roads_.mode == option.mode, half)) {
            roads_.mode = option.mode;
            roads_.message.clear();
        }
        ImGui::EndDisabled();
        if (roads_.mode == option.mode) help = option.help;
    }
    ImGui::TextWrapped("%s", help);
}

namespace {
void IndexedControls(RoadTool& tool, Land& map) {
    ImGui::TextWrapped("Moving a shared junction updates all connected roads.");
    if (ImGui::Button("Convert for drawing...", {-1, 0})) ImGui::OpenPopup("Convert shared roads");
    Hint("Enable drawing, deletion and control point editing on this legacy map.");
    if (!ImGui::BeginPopupModal("Convert shared roads", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::Text("Convert %zu roads to version 100?", map.roads.size());
    ImGui::TextDisabled("Junctions become independent points. Roads start at 100%% built.");
    ImGui::TextDisabled("Undo restores the shared layout. Saving creates a separate project.");
    if (ImGui::Button("Convert", {120, 0})) {
        tool.history.ConvertIndexed(map);
        tool.mode = Mode::Select;
        tool.message.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {120, 0})) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
}  // namespace

void MapEditor::RoadPanel() {
    if (ImGui::Button(BackLabel(), {-1, 0})) return ChooseTool(Tool::Library);
    Rule();
    Label(roads_.history.Dirty() ? "ROADS   *" : "ROADS", 15, mint);
    if (!CanEditRoads(doc_->map)) {
        ImGui::TextWrapped("This map has no editable road network. Open a supported BWE scene or create a new land.");
        return;
    }
    ImGui::BeginDisabled(Busy() || roads_.Moving() || change_);
    RoadOptions();
    Rule();
    if (doc_->map.indexedRoads) IndexedControls(roads_, doc_->map);
    else if (towns_.empty()) ImGui::TextWrapped("New roads require a town.");
    else if (!roads_.Editing()) {
        TownChoice();
        ImGui::Checkbox("Plan new roads", &roads_.planned);
        if (!roads_.planned) Completion(roads_.buildPercent);
    }
    roads_.town = townId_;
    RoadVisibility();
    Rule();
    if (ImGui::Button("Save map folder...", {-1, 0})) SaveMapDialog();
    ImGui::EndDisabled();
    ImGui::TextWrapped("Save roads with the scene and terrain, then open the new BWE to resume editing.");
    if (!roads_.message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, warning);
        ImGui::TextWrapped("%s", roads_.message.c_str());
        ImGui::PopStyleColor();
    }
}

void MapEditor::RoadVisibility() {
    ImGui::Checkbox("Snap to roads", &roads_.snapToRoads);
    Hint("Align with a visible road point. Hold Alt during a drag to bypass. Matching coordinates stay independently editable.");
    canvas_.GridControl();
    if (doc_->map.counts[Index(Layer::Plans)] && ImGui::Checkbox("Show planned roads", &canvas_.visible[Index(Layer::Plans)])) {
        canvas_.dirty = true;
        if (roads_.selected && doc_->map.roads[roads_.selected->path].layer == Layer::Plans) roads_.selected.reset();
    }
}

void MapEditor::RoadRow(std::size_t index) {
    const auto& map = doc_->map;
    const auto& path = map.roads[index];
    const auto title = path.key + (path.layer == Layer::Plans ? "  (plan)" : "");
    if (!ImGui::Selectable(title.c_str(), roads_.selected && roads_.selected->path == index, 0, {0, 23})) return;
    roads_.mode = Mode::Select;
    roads_.selected = {index, path.points.size() / 2};
    canvas_.visible[Index(path.layer)] = true;
    canvas_.Focus(RoadPosition(map, *roads_.selected), 35);
}

void MapEditor::RoadList() {
    const auto& map = doc_->map;
    Label("ROAD LIST");
    ImGui::SameLine();
    ImGui::TextColored(mint, "%zu", map.roads.size());
    if (map.roads.empty()) return ImGui::TextWrapped("Choose a drawing tool and drag on the map to add a road.");
    ImGui::BeginChild("Road list", {0, std::max(120.f, ImGui::GetContentRegionAvail().y)});
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(map.roads.size()));
    while (clip.Step()) {
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) RoadRow(static_cast<std::size_t>(i));
    }
    ImGui::EndChild();
}

bool MapEditor::RoadSettings() {
    auto& map = doc_->map;
    const auto& road = map.roads.at(roads_.selected->path);
    if (map.indexedRoads) return false;
    bool planned = road.layer == Layer::Plans;
    if (ImGui::Checkbox("Planned road", &planned)) {
        editingBuild_.reset();
        roads_.Configure(canvas_, map, 100, planned);
        return true;
    }
    if (planned) return false;
    float percent = editingBuild_.value_or(road.build * 100);
    if (Completion(percent)) editingBuild_ = percent;
    if (ImGui::IsItemActive()) return false;
    editingBuild_.reset();
    if (!ImGui::IsItemDeactivatedAfterEdit() || ImGui::IsKeyPressed(ImGuiKey_Escape)) return false;
    roads_.Configure(canvas_, map, percent, false);
    return true;
}

void MapEditor::RoadActions() {
    auto& map = doc_->map;
    const auto path = roads_.selected->path;
    const auto& road = map.roads.at(path);
    Label(road.key.c_str(), 15, mint);
    ImGui::TextDisabled("%.1f m  /  %zu points", Length(road), road.points.size());
    if (RoadSettings()) return;
    int number = static_cast<int>(roads_.selected->point) + 1;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderInt("##control", &number, 1, static_cast<int>(road.points.size()), "Point %d", ImGuiSliderFlags_AlwaysClamp))
        roads_.selected->point = static_cast<std::size_t>(number - 1);
    const auto point = RoadPosition(map, *roads_.selected);
    ImGui::TextDisabled("X %.2f   Z %.2f", point.x, point.z);
    if (ImGui::Button("Focus")) canvas_.Focus(point, 55);
    ImGui::SameLine();
    if (ImGui::Button("Pin")) {
        canvas_.pin = point;
        status_.clear();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!canvas_.pin);
    const auto move = ImGui::Button("To pin");
    Hint("Move the selected point to the pin.");
    ImGui::EndDisabled();
    if (move) return roads_.MoveTo(canvas_, map, *canvas_.pin);
    if (map.indexedRoads) return;
    const bool insert = ImGui::Button("Insert");
    Hint("Add a control point halfway along the adjacent segment.");
    ImGui::SameLine();
    const auto& p = road.points;
    const bool closed = p.size() >= 4 && sdk::PlanarDistanceSquared(p.front(), p.back()) == 0;
    ImGui::BeginDisabled(p.size() <= (closed ? 4u : 2u));
    const bool erase = ImGui::Button("Remove point");
    ImGui::EndDisabled();
    const bool remove = ImGui::Button("Delete road", {-1, 0});
    Hint("Delete the whole path. Undo restores it.");
    if (remove) roads_.Remove(canvas_, map);
    else if (insert || erase) roads_.EditPoint(canvas_, map, insert);
}

void MapEditor::RoadProperties() {
    const bool disabled = Busy() || roads_.Moving() || change_;
    ImGui::BeginDisabled(disabled);
    if (roads_.selected) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 4});
        try {
            if (!disabled && !doc_->map.indexedRoads && roads_.Editing() && DeleteShortcut()) roads_.Remove(canvas_, doc_->map);
            else RoadActions();
        } catch (const std::exception& error) {
            roads_.message = error.what();
        }
        ImGui::PopStyleVar();
    } else {
        Label("NAVIGATOR");
        canvas_.Navigator(doc_->map);
    }
    Rule();
    RoadList();
    ImGui::EndDisabled();
}
}  // namespace studio::land
