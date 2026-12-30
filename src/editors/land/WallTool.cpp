#include "StudioBridge.h"
#include "WallTool.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>

namespace studio::land {
namespace {
using namespace detail;
using Line = std::vector<Point>;
constexpr float step = sdk::wallSpacing;
constexpr auto button = ImGuiMouseButton_Left;

bool Dragged() {
    return ImGui::GetIO().MouseDragMaxDistanceSqr[button] >= 16;
}

bool Available() {
    const auto& io = ImGui::GetIO();
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) return false;
    return ImGui::IsItemHovered() && !io.KeyMods && !io.WantTextInput;
}

bool Cancelled() {
    return ImGui::GetIO().AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
}

// Sample along the trace, including a final partial mouse segment. Keep explicit endpoint buildings
// separate from the interior controls so no synthetic endpoints reach the WAL.
Line Sample(Line raw, Point end) {
    if (sdk::PlanarDistanceSquared(raw.back(), end) != 0) raw.push_back(end);
    std::vector<float> cumulative{0};
    for (std::size_t i = 1; i < raw.size(); ++i) cumulative.push_back(cumulative.back() + sdk::PlanarDistance(raw[i - 1], raw[i]));
    if (cumulative.back() < step) return {};
    const auto count = std::max(2, static_cast<int>(std::round(cumulative.back() / step)));
    Line line{raw.front()};
    std::size_t j = 1;
    for (int i = 1; i < count; ++i) {
        const auto d = cumulative.back() * (float(i) / count);
        while (cumulative[j] < d) ++j;
        const auto t = (d - cumulative[j - 1]) / (cumulative[j] - cumulative[j - 1]);
        line.push_back(raw[j - 1] + (raw[j] - raw[j - 1]) * t);
    }
    line.push_back(end);
    return line;
}

void DrawTower(const WallOutline& view, unsigned id, ImU32 ink) {
    const auto& item = view.map.wall.towers.at(id);
    if (item.sister) view.Handle(view.map.wall.towers.at(*item.sister).at, ink, 5, true);
    view.Handle(item.at, ink, 6, true);
}

bool ShowConnections(WallTool::Mode mode, bool join, float zoom) {
    return zoom >= 6 && (mode == WallTool::Mode::Select || (mode == WallTool::Mode::Run && join));
}

void MeasureRun(const WallOutline& view, const Line& points) {
    float length = 0;
    for (std::size_t i = 1; i < points.size(); ++i) length += sdk::PlanarDistance(points[i - 1], points[i]);
    char text[64];
    std::snprintf(text, sizeof(text), "%.1f m   /   %zu points", length, points.size() - 2);
    view.Badge(text);
}

void CheckConnections(const Land& map, std::optional<unsigned> first, std::optional<unsigned> second) {
    if (first && !CanConnectWall(map, *first)) throw std::runtime_error("The starting tower has no free wall connection.");
    if (second && !CanConnectWall(map, *second)) throw std::runtime_error("The destination has no free wall connection.");
    if (first && second) {
        const auto& a = map.wall.towers.at(*first);
        const auto& b = map.wall.towers.at(*second);
        if (a.container != b.container) throw std::runtime_error("Both ends must belong to the same wall circuit.");
    }
}

bool Touches(const WallRun& run, unsigned id) {
    return run.first == id || run.second == id;
}

void ReplaceEndpoint(Line& line, const WallRun& run, unsigned id, Point point) {
    if (run.first == id) {
        if (line.size() > 2 && sdk::PlanarDistanceSquared(line[1], line.front()) == 0) line[1] = point;
        line.front() = point;
    }
    if (run.second == id) {
        if (line.size() > 2 && sdk::PlanarDistanceSquared(line[line.size() - 2], line.back()) == 0) line[line.size() - 2] = point;
        line.back() = point;
    }
}
}  // namespace

void WallTool::Cancel() {
    drag_.reset();
    guide_.reset();
    hover_ = {};
    anchor_.reset();
    ghost_.Clear();
    gate_.reset();
}

void WallTool::Choose(Mode tool) {
    Cancel();
    mode = tool;
    if (mode != Mode::Select) selected = {};
    from_.reset();
    setting_.reset();
    message.clear();
}

bool WallTool::Escape() {
    if (mode != Mode::Select) Choose(Mode::Select);
    else if (selected) selected = {};
    else return false;
    return true;
}

void WallTool::SelectTower(const Land& map, unsigned id) {
    const auto& tower = map.wall.towers.at(id);
    selected = {id, {}};
    town = tower.town;
    container = tower.container;
    towerList_ = true;
}

void WallTool::Begin(const Land& map) {
    message.clear();
    setting_.reset();
    auto& drag = drag_.emplace();
    if (mode == Mode::Select) {
        selected = hover_;
        if (selected.tower) SelectTower(map, *selected.tower);
        if (selected.run) towerList_ = false;
    }
    drag.cancelled = !anchor_ || (mode == Mode::Select && !selected);
    if (drag.cancelled) return;
    drag.origin = *anchor_;
    if (mode == Mode::Run && (from_ || (connect && hover_.tower))) {
        drag.first = from_ ? from_ : hover_.tower;
        drag.origin = map.wall.towers.at(*drag.first).at;
    }
    drag.trail.push_back(drag.origin);
}

void WallTool::Trace(const Land& map, Drag& d) {
    d.second = connect ? hover_.tower : std::nullopt;
    CheckConnections(map, d.first, d.second);
    if (d.second) d.target = map.wall.towers.at(*d.second).at;
    message.clear();
    const auto attached = d.first ? d.first : d.second;
    d.owner = attached ? map.wall.towers.at(*attached).town : town.value();
    d.plan = attached ? map.wall.towers.at(*attached).planned : planned;
    if (curved && sdk::PlanarDistance(d.trail.back(), d.target) >= step / 4) d.trail.push_back(d.target);
    d.line = Sample(d.trail, d.target);
    d.valid = !d.line.empty() && sdk::PlanarDistance(d.origin, d.target) >= step;
}

void WallTool::Update(const Editing& edit) {
    auto& d = *drag_;
    d.valid = false;
    d.line.clear();
    if (Cancelled()) d.cancelled = true;
    if (!anchor_ || d.cancelled) return;
    d.target = *anchor_;
    d.bearing = angle;
    if (mode == Mode::Run) return Trace(edit.map, d);
    if (mode == Mode::Select && !Dragged()) return;
    if (mode == Mode::Gate && Dragged()) d.bearing = std::atan2(d.target.z - d.origin.z, d.target.x - d.origin.x);
    if (mode == Mode::Select && selected.run) {
        d.line = WallLine(edit.map, *selected.run);
        if (d.line.size() <= 2) return;
        d.line.at(selected.control + 1) = d.target;
    }
    d.valid = true;
}

void WallTool::Commit(Canvas& canvas, Land& map) {
    const auto& d = *drag_;
    if (mode == Mode::Select) {
        const auto yaw = selected.tower ? map.wall.towers.at(*selected.tower).angle : 0.f;
        return Move(canvas, map, d.target, yaw);
    }
    if (mode == Mode::Run) {
        const auto index = history.Add(map, d.owner, d.line, d.first, d.second, buildPercent / 100, d.plan);
        selected = {std::nullopt, index, 0};
        towerList_ = false;
    } else {
        const auto id = mode == Mode::Gate ? history.AddGate(map, town.value(), d.origin, d.bearing, buildPercent / 100, planned)
                                           : history.AddTower(map, town.value(), d.target, d.bearing, planned, container);
        SelectTower(map, id);
    }
    Choose(Mode::Select);
    Refresh(canvas, map);
}

void WallTool::Finish(Canvas& canvas, const Editing& edit) {
    if (!drag_->cancelled && ImGui::IsMouseReleased(button)) {
        if (drag_->valid) Commit(canvas, edit.map);
        else if (mode == Mode::Run && message.empty()) message = "Leave enough room between the buildings for one wall segment.";
    }
    Cancel();
    canvas.dirty = true;
}

bool WallTool::Input(Canvas& canvas, const Editing& edit, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> ground) {
    const auto& map = edit.map;
    if (!CanEditWalls(map)) return false;
    showPlans_ = canvas.visible[Index(Layer::Plans)];
    sockets_ = ShowConnections(mode, connect, canvas.camera.zoom);
    if (!town && !WallTowns(map).empty()) town = WallTowns(map).front().id;
    anchor_.reset();
    hover_ = {};
    const bool available = Available();
    if (available && ground) Hover(canvas, map, WallOutline{map, view, pos, area}, *ground);
    if (!drag_ && available && ImGui::IsItemClicked(button)) Begin(map);
    const bool owned = drag_.has_value();
    Process(canvas, edit);
    return owned;
}

void WallTool::Hover(const Canvas& canvas, const Land& map, const WallOutline& view, Point ground) {
    anchor_ = canvas.Snap(map, ground);
    if (mode == Mode::Select || sockets_) hover_ = view.Pick(showPlans_, mode == Mode::Select);
    if (hover_.tower && sockets_ && mode == Mode::Run) anchor_ = map.wall.towers.at(*hover_.tower).at;
    if (mode == Mode::Run && hover_.tower && !CanConnectWall(map, *hover_.tower)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
        ImGui::SetTooltip("No free wall connection");
    } else if (hover_) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

void WallTool::Process(Canvas& canvas, const Editing& edit) {
    try {
        if (drag_) Update(edit);
        if (drag_ && !ImGui::IsMouseDown(button)) Finish(canvas, edit);
        Ghost(edit);
    } catch (const std::exception& error) {
        message = error.what();
        ghost_.Clear();
        if (drag_) drag_->valid = false;
        if (!ImGui::IsMouseDown(button)) Cancel();
    }
    if (hadPreview_ != ghost_.Visible() || ghost_.Changed()) canvas.dirty = true;
    hadPreview_ = ghost_.Visible();
}

void WallTool::Refresh(Canvas& canvas, Land& map) {
    message.clear();
    changed = true;
    if (container && !map.wall.containers.contains(*container)) container.reset();
    if (selected) canvas.visible[Index(selected.Planned(map) ? Layer::Plans : Layer::Walls)] = true;
    canvas.selected = -1;
    canvas.Rebuild(map);
}

void WallTool::Replay(Canvas& canvas, Land& map, bool undo) {
    if (!(undo ? history.Undo(map) : history.Redo(map))) return;
    Choose(Mode::Select);
    selected = {};
    Refresh(canvas, map);
}

void WallTool::Remove(Canvas& canvas, Land& map) {
    if (!selected) return;
    const bool erased = selected.tower ? history.DeleteTower(map, *selected.tower) : history.Delete(map, *selected.run);
    if (!erased) return;
    selected = {};
    Choose(Mode::Select);
    Refresh(canvas, map);
}

void WallTool::Move(Canvas& canvas, Land& map, Point p, float yaw) {
    if (selected.tower) {
        if (history.Move(map, *selected.tower, p, yaw)) Refresh(canvas, map);
    } else if (selected.run) {
        auto controls = map.wall.runs.at(*selected.run).points;
        if (controls.empty()) return;
        controls.at(selected.control) = p;
        if (history.Replace(map, *selected.run, controls)) Refresh(canvas, map);
    }
}

void WallTool::Configure(Canvas& canvas, Land& map, float percent, bool plan) {
    if (selected.run && history.Configure(map, *selected.run, percent / 100, plan)) {
        container.reset();
        Refresh(canvas, map);
    }
}

void WallTool::EditPoint(Canvas& canvas, Land& map, bool insert) {
    if (!selected.run) return;
    const auto index = *selected.run;
    auto points = map.wall.runs.at(index).points;
    auto i = selected.control;
    if (insert) {
        const auto line = WallLine(map, index);
        if (!points.empty()) ++i;
        const auto p = (line.at(i) + line.at(i + 1)) * 0.5f;
        points.insert(points.begin() + i, p);
    } else {
        if (points.size() <= 1) return;
        points.erase(points.begin() + i);
        i = std::min(i, points.size() - 1);
    }
    if (history.Replace(map, index, points)) {
        selected.control = i;
        Refresh(canvas, map);
    }
}

void WallTool::DrawSelection(const WallOutline& view) const {
    const auto& map = view.map;
    if (sockets_) view.Sockets(showPlans_, mode == Mode::Run);
    if (selected.tower) DrawTower(view, *selected.tower, wallInk);
    if (selected.run) {
        const auto line = WallLine(map, *selected.run);
        view.Line(line, wallInk, true);
        if (line.size() > 2) view.Handle(line.at(1 + selected.control), wallHot, 5);
    }
    if (hover_.tower) DrawTower(view, *hover_.tower, wallHot);
    if (hover_.run && hover_.run != selected.run) view.Line(WallLine(map, *hover_.run), wallHot, false);
}

void WallTool::DrawDraft(const WallOutline& view) const {
    if (!anchor_ || (drag_ && drag_->cancelled)) return;
    if (mode == Mode::Gate) return DrawGate(view);
    const auto& preview = drag_ ? drag_ : guide_;
    if (preview && preview->line.size() > 2) {
        view.Line(preview->line, wallHot, false);
        MeasureRun(view, preview->line);
    }
    if (mode != Mode::Select || Moving()) view.Handle(*anchor_, wallHot, 4, mode != Mode::Run);
}

void WallTool::Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const {
    WallOutline outline{map, view, pos, area};
    if (!HasWallModels(map)) outline.Wireframe(showPlans_);
    DrawSelection(outline);
    DrawDraft(outline);
}

void WallTool::GhostGate(const Land& map, Point origin, float direction) {
    const auto id = town.value();
    const auto& tribe = WallTownOf(map, id).tribe;
    gate_ = GateLine(map, id, origin, direction);
    const std::span<const Point> line(*gate_);
    ghost_.Span(map, id, line.first(2));
    ghost_.Span(map, id, line.last(2));
    ghost_.Building(map, sdk::TowerModel(tribe), line[0], direction);
    ghost_.Building(map, sdk::GateModel(tribe), line[1], direction);
    ghost_.Building(map, sdk::GateModel(tribe), line[2], direction + std::numbers::pi_v<float>);
    ghost_.Building(map, sdk::TowerModel(tribe), line[3], direction);
}

void WallTool::DrawGate(const WallOutline& view) const {
    if (!gate_) return;
    const std::span<const Point> line(*gate_);
    view.Line(line.first(2), wallHot, false);
    view.Line(line.last(2), wallHot, false);
    if (!drag_) return;
    char text[64];
    std::snprintf(text, sizeof(text), "Yaw %.1f°", drag_->bearing * 180 / std::numbers::pi_v<float>);
    view.Badge(text);
}

void WallTool::GhostRun(const Land& map, const Drag& d) {
    ghost_.Span(map, d.owner, d.line);
    const auto name = sdk::TowerModel(WallTownOf(map, d.owner).tribe);
    if (!d.first) ghost_.Building(map, name, d.origin, 0);
    if (!d.second) ghost_.Building(map, name, d.target, 0);
}

void WallTool::GhostMove(const Land& map, Point to) {
    const auto& item = map.wall.towers.at(*selected.tower);
    ghost_.Building(map, item.label, to, item.angle);
    Point other{};
    if (item.sister) {
        const auto& sibling = map.wall.towers.at(*item.sister);
        other = sibling.at + (to - item.at);
        ghost_.Building(map, sibling.label, other, sibling.angle);
    }
    for (std::size_t i = 0; i < map.wall.runs.size(); ++i) {
        const auto& run = map.wall.runs[i];
        if (!Touches(run, item.id) && !(item.sister && Touches(run, *item.sister))) continue;
        auto line = WallLine(map, i);
        ReplaceEndpoint(line, run, item.id, to);
        if (item.sister) ReplaceEndpoint(line, run, *item.sister, other);
        ghost_.Span(map, run.town, line);
    }
}

void WallTool::Ghost(const Editing& edit) {
    ghost_.Begin();
    guide_.reset();
    gate_.reset();
    if (!anchor_ || (drag_ && drag_->cancelled)) return;
    const auto& map = edit.map;
    if (mode == Mode::Gate && town) GhostGate(map, drag_ ? drag_->origin : *anchor_, drag_ ? drag_->bearing : angle);
    else if (mode == Mode::Tower && town) ghost_.Building(map, sdk::TowerModel(WallTownOf(map, *town).tribe), *anchor_, angle);
    else if (drag_) GhostDraft(map);
    else if (from_) Guide(map);
    ghost_.Finish(edit.device);
}

void WallTool::Guide(const Land& map) {
    auto& d = guide_.emplace();
    d.first = from_;
    d.origin = map.wall.towers.at(*from_).at;
    d.trail.push_back(d.origin);
    d.target = *anchor_;
    Trace(map, d);
    if (d.valid) GhostRun(map, d);
}

void WallTool::GhostDraft(const Land& map) {
    if (!drag_->valid) return;
    if (mode == Mode::Run) GhostRun(map, *drag_);
    else if (selected.tower) GhostMove(map, drag_->target);
    else if (selected.run) ghost_.Span(map, map.wall.runs.at(*selected.run).town, drag_->line);
}

std::optional<RenderLayer> WallTool::Render(SDL_GPUCommandBuffer* commands, ViewOptions options) {
    return ghost_.Render(commands, options);
}
}  // namespace studio::land
