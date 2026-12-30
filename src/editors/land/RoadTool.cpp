#include "StudioBridge.h"
#include "RoadTool.h"
#include "Canvas.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace studio::land {
namespace {
using Mode = RoadTool::Mode;
using Points = std::vector<Point>;
constexpr float spacing = sdk::roadSpacing;
constexpr float minimumDrag = 0.5f;
constexpr auto turn = std::numbers::pi_v<float> * 2;
constexpr ImU32 selectedInk = IM_COL32(93, 241, 199, 255), draftInk = IM_COL32(255, 210, 118, 255);
constexpr ImU32 outline = IM_COL32(9, 22, 30, 216);

bool Closed(const Points& p) {
    return p.size() >= 4 && sdk::PlanarDistanceSquared(p.front(), p.back()) == 0;
}

void SetPoint(Points& points, std::size_t index, Point p) {
    if (Closed(points) && (index == 0 || index + 1 == points.size())) points.front() = points.back() = p;
    else points.at(index) = p;
}

int Intervals(float distance) {
    return std::max(1, static_cast<int>(std::round(distance / spacing)));
}

void Line(Points& out, Point start, Point end) {
    const auto intervals = Intervals(sdk::PlanarDistance(start, end));
    for (int i = 1; i < intervals; ++i) out.push_back(start + (end - start) * (float(i) / intervals));
    out.push_back(end);
}

void Square(Points& out, Point a, Point b) {
    const float length = std::max(std::abs(b.x - a.x), std::abs(b.z - a.z));
    const Point dx{std::copysign(length, b.x - a.x), 0, 0}, dz{0, 0, std::copysign(length, b.z - a.z)};
    Line(out, a, a + dx);
    Line(out, a + dx, a + dx + dz);
    Line(out, a + dx + dz, a + dz);
    Line(out, a + dz, a);
}

void Circle(Points& out, Point centre, Point end) {
    const auto radius = sdk::PlanarDistance(centre, end);
    // Multiples of four keep opposite and quarter-turn handles exactly one quadrant apart.
    const int sides = 4 * std::max(4, Intervals(turn * radius / 4));
    const auto arm = end - centre;
    out.clear();
    for (int i = 0; i < sides; ++i) {
        const auto angle = turn * i / sides;
        const auto c = std::cos(angle), s = std::sin(angle);
        out.push_back(centre + Point{arm.x * c - arm.z * s, 0, arm.z * c + arm.x * s});
    }
    out.push_back(out.front());
}

// Resample the entire dragged polyline by cumulative distance, preserving its exact endpoints.
// A tiny final mouse event never creates a short, doubled-back last span.
Points Freehand(const Points& trail, Point end) {
    Points raw = trail;
    if (sdk::PlanarDistanceSquared(raw.back(), end) != 0) raw.push_back(end);
    std::vector<float> distance{0};
    for (std::size_t i = 1; i < raw.size(); ++i) distance.push_back(distance.back() + sdk::PlanarDistance(raw[i - 1], raw[i]));
    if (distance.back() < minimumDrag) return {};
    const int intervals = Intervals(distance.back());
    Points out{raw.front()};
    std::size_t at = 1;
    for (int i = 1; i < intervals; ++i) {
        const auto d = distance.back() * (float(i) / intervals);
        while (distance[at] < d) ++at;
        const auto t = (d - distance[at - 1]) / (distance[at] - distance[at - 1]);
        out.push_back(raw[at - 1] + (raw[at] - raw[at - 1]) * t);
    }
    out.push_back(end);
    auto prev = out.front();
    for (std::size_t i = 1; i + 1 < out.size(); ++i) {
        const auto p = out[i];
        out[i] = (prev + p * 2 + out[i + 1]) * 0.25f;
        prev = p;
    }
    return out;
}

std::optional<ImVec2> Project(const CameraFrame& view, ImVec2 pos, ImVec2 area, Point p) {
    const auto q = view.Project(p);
    if (q.z < view.nearPlane) return {};
    return ImVec2{pos.x + area.x * (1 + q.x) / 2, pos.y + area.y * (1 - q.y) / 2};
}

float Distance(ImVec2 a, ImVec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

float DistanceToSegment(ImVec2 mouse, ImVec2 a, ImVec2 b) {
    const auto dx = b.x - a.x, dy = b.y - a.y;
    const auto len2 = dx * dx + dy * dy;
    if (!len2) return Distance(mouse, a);
    const auto t = std::clamp(((mouse.x - a.x) * dx + (mouse.y - a.y) * dy) / len2, 0.f, 1.f);
    return Distance(mouse, {a.x + t * dx, a.y + t * dy});
}

void Dot(ImDrawList& draw, ImVec2 p, ImU32 ink, float radius) {
    draw.AddCircleFilled(p, radius + 1.5f, outline);
    draw.AddCircleFilled(p, radius, ink);
}

struct Hit {
    ImVec2 mouse;
    float radius{};
    std::optional<RoadHandle> nearest{};

    void Consider(RoadHandle point, float distance) {
        if (distance >= radius) return;
        radius = distance;
        nearest = point;
    }

    void Path(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::size_t i, Hit* handles) {
        std::optional<ImVec2> prev;
        for (std::size_t j = 0; j < map.roads[i].points.size(); ++j) {
            auto p = Project(view, pos, area, RoadPosition(map, {i, j}));
            if (p && prev) Segment(i, j, *prev, *p);
            if (p && handles) handles->Consider({i, j}, Distance(mouse, *p));
            prev = p;
        }
    }

    void Snap(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, Point ground, std::size_t i) {
        const auto& points = map.roads[i].points;
        for (std::size_t j = 0; j < points.size(); ++j) {
            if (sdk::PlanarDistance(ground, points[j]) > spacing * 2) continue;
            const auto p = Project(view, pos, area, RoadPosition(map, {i, j}));
            if (p) Consider({i, j}, Distance(mouse, *p));
        }
    }

    void Segment(std::size_t path, std::size_t end, ImVec2 a, ImVec2 b) {
        const auto i = Distance(mouse, b) < Distance(mouse, a) ? end : end - 1;
        Consider({path, i}, DistanceToSegment(mouse, a, b));
    }
};

void Route(const Land& map, const Points& points, const CameraFrame& view, ImVec2 pos, ImVec2 area, ImU32 ink,
           std::optional<std::size_t> handle = {}) {
    auto& draw = *ImGui::GetWindowDrawList();
    std::optional<ImVec2> prev, dot, marked;
    for (std::size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
        auto p = points[pointIndex];
        if (detail::ValidRoadPoint(p)) p.y = sdk::Elevation(map.terrain, p.x, p.z);
        auto screen = Project(view, pos, area, p);
        if (screen && prev) {
            draw.AddLine(*prev, *screen, outline, 4);
            draw.AddLine(*prev, *screen, ink, 2);
        }
        if (screen && handle && (!dot || Distance(*screen, *dot) >= 9)) {
            Dot(draw, *screen, ink, 3);
            dot = screen;
        }
        if (handle == pointIndex) marked = screen;
        prev = screen;
    }
    if (marked) Dot(draw, *marked, draftInk, 5);
}
}  // namespace

bool RoadTool::Escape() {
    if (mode != Mode::Select) mode = Mode::Select;
    else if (selected) selected.reset();
    else return false;
    return true;
}

void RoadTool::Cancel() {
    drag_.reset();
    hover_.reset();
    cursor_.reset();
    snapped_ = false;
}

void RoadTool::Pick(const Canvas& canvas, const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) {
    const auto mouse = ImGui::GetMousePos();
    Hit segment{mouse, 8}, handle{mouse, 7};  // Screen-space radii, independent of map zoom.
    for (std::size_t i = 0; i < map.roads.size(); ++i) {
        const auto& path = map.roads[i];
        if (!canvas.visible[Index(path.layer)]) continue;
        const bool controls = mode == Mode::Select && selected && selected->path == i;
        segment.Path(map, view, pos, area, i, controls ? &handle : nullptr);
    }
    control_ = handle.nearest.has_value();
    hover_ = control_ ? handle.nearest : segment.nearest;
}

void RoadTool::Preview(const Land& map, Point end) {
    auto& drag = *drag_;
    auto& points = drag.preview;
    const auto start = drag.start;
    if (Editing()) {
        if (!selected) return;
        points = map.roads.at(selected->path).points;
        if (drag.control) SetPoint(points, selected->point, end);
        else for (auto& p : points) p = p + (end - start);
    } else if (mode == Mode::Freehand) {
        points = Freehand(drag.trail, end);
    } else {
        points = {start};
        if (sdk::PlanarDistance(start, end) < minimumDrag) return;
        if (mode == Mode::Straight) Line(points, start, end);
        if (mode == Mode::Circle) Circle(points, start, end);
        if (mode == Mode::Square) Square(points, start, end);
    }
    drag.valid = points.size() >= 2 && std::ranges::all_of(points, detail::ValidRoadPoint);
}

void RoadTool::Commit(Canvas& canvas, Land& map, const Drag& drag) {
    if (Editing()) {
        if (!selected || !history.Replace(map, selected->path, drag.preview)) return;
    } else {
        selected = {history.Add(map, drag.preview, town, buildPercent / 100, planned), 0};
        mode = Mode::Select;  // The next drag can immediately reshape the road just drawn.
        canvas.visible[Index(map.roads.at(selected->path).layer)] = true;
    }
    canvas.Rebuild(map);
}

void RoadTool::Begin() {
    message.clear();
    if (Editing()) selected = hover_;
    drag_.emplace();
    drag_->cancelled = !cursor_ || (Editing() && !selected);
    if (cursor_) drag_->trail.push_back(drag_->start = *cursor_);
    drag_->control = Editing() && control_;
}

void RoadTool::Release(Canvas& canvas, Land& map) {
    if (drag_->cancelled || !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) return Cancel();
    if (drag_->valid) {
        try {
            Commit(canvas, map, *drag_);
        } catch (const std::exception& error) {
            message = error.what();
        }
    } else if (ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= 16) message = "Drag a longer path inside the terrain.";
    Cancel();
}

bool RoadTool::CanSnap() const {
    if (!snapToRoads || ImGui::GetIO().KeyAlt) return false;
    if (Editing()) return drag_ && drag_->control;
    if (mode == Mode::Square) return !drag_;  // Anchor the first corner, then constrain the opposite corner.
    if (mode == Mode::Circle) return drag_.has_value();  // The centre need not lie on a road.
    return true;
}

void RoadTool::SnapCursor(const Canvas& canvas, const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, Point ground) {
    cursor_ = canvas.Snap(map, ground);
    if (!CanSnap()) return;
    // Limit by screen and world distance so a distant control cannot take over at overview zoom.
    Hit hit{ImGui::GetMousePos(), 10};
    for (std::size_t i = 0; i < map.roads.size(); ++i) {
        const auto& road = map.roads[i];
        if (!canvas.visible[Index(road.layer)]) continue;
        if (Editing() && selected && selected->path == i) continue;
        hit.Snap(map, view, pos, area, ground, i);
    }
    if (!hit.nearest) return;
    cursor_ = RoadPosition(map, *hit.nearest);
    snapped_ = true;
}

bool RoadTool::Input(Canvas& canvas, Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> ground) {
    constexpr auto button = ImGuiMouseButton_Left;
    const auto& io = ImGui::GetIO();
    hover_.reset();
    cursor_.reset();
    snapped_ = false;
    if (ground) SnapCursor(canvas, map, view, pos, area, *ground);
    if (!drag_) {
        if (io.KeyMods || io.WantTextInput || !ImGui::IsItemHovered()) return false;
        if (Editing()) Pick(canvas, map, view, pos, area);
        if (hover_) ImGui::SetMouseCursor(control_ ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeAll);
        if (!ImGui::IsItemClicked(button)) return ImGui::IsMouseReleased(button);
        Begin();
    }
    UpdateDrag(map);
    if (!ImGui::IsMouseDown(button)) Release(canvas, map);
    return true;
}

void RoadTool::UpdateDrag(const Land& map) {
    const auto& io = ImGui::GetIO();
    if (io.AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) drag_->cancelled = true;
    drag_->valid = false;
    if (drag_->cancelled || !cursor_ || io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16) return;
    if (mode == Mode::Freehand && !snapped_ && sdk::PlanarDistance(drag_->trail.back(), *cursor_) >= minimumDrag) drag_->trail.push_back(*cursor_);
    Preview(map, *cursor_);
}

void RoadTool::Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const {
    if (selected && selected->path < map.roads.size())
        Route(map, map.roads[selected->path].points, view, pos, area, selectedInk, selected->point);
    if (hover_ && (!selected || hover_->path != selected->path))
        Route(map, map.roads[hover_->path].points, view, pos, area, draftInk);
    DrawPreview(map, view, pos, area);
}

void RoadTool::DrawPreview(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) const {
    if (drag_ && !drag_->cancelled && !drag_->preview.empty()) {
        const auto ink = drag_->valid ? draftInk : ImGui::ColorConvertFloat4ToU32(warning);
        Route(map, drag_->preview, view, pos, area, ink);
        if (!drag_->valid) ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
    }
    if (cursor_ && (!Editing() || Moving())) {
        if (const auto p = Project(view, pos, area, *cursor_)) {
            auto& draw = *ImGui::GetWindowDrawList();
            Dot(draw, *p, snapped_ ? selectedInk : draftInk, 4);
            if (snapped_) draw.AddCircle(*p, 9, selectedInk, 20, 2);
        }
    }
}

void RoadTool::Replay(Canvas& canvas, Land& map, bool undo) {
    Cancel();
    message.clear();
    const auto count = map.roads.size();
    selected = undo ? history.Undo(map) : history.Redo(map);
    if (map.roads.size() < count || (selected && selected->path >= map.roads.size())) selected.reset();
    if (selected) {
        auto& path = map.roads[selected->path];
        selected->point = std::min(selected->point, path.points.size() - 1);
        canvas.visible[Index(path.layer)] = true;
    }
    canvas.Rebuild(map);
}

void RoadTool::Configure(Canvas& canvas, Land& map, float percent, bool plan) {
    if (!selected || !history.Configure(map, selected->path, percent / 100, plan)) return;
    canvas.visible[Index(map.roads.at(selected->path).layer)] = true;
    canvas.Rebuild(map);
}

void RoadTool::Remove(Canvas& canvas, Land& map) {
    if (!selected || !history.Delete(map, selected->path)) return;
    selected.reset();
    Cancel();
    message.clear();
    canvas.Rebuild(map);
}

void RoadTool::MoveTo(Canvas& canvas, Land& map, Point p) {
    if (!selected) return;
    auto points = map.roads.at(selected->path).points;
    SetPoint(points, selected->point, p);
    if (history.Replace(map, selected->path, points)) canvas.Rebuild(map);
}

void RoadTool::EditPoint(Canvas& canvas, Land& map, bool insert) {
    if (!selected) return;
    auto points = map.roads.at(selected->path).points;
    const bool closed = Closed(points);
    auto i = selected->point;
    if (insert) {
        if (i + 1 == points.size()) --i;
        const auto midpoint = (points[i] + points[i + 1]) * 0.5f;
        points.insert(points.begin() + ++i, midpoint);
    } else {
        if (points.size() <= (closed ? 4u : 2u)) return;
        points.erase(points.begin() + i);
        if (closed && i == 0) points.back() = points.front();
        if (closed && i == points.size()) points.front() = points.back();
        i = std::min(i, points.size() - 1);
    }
    if (history.Replace(map, selected->path, points)) {
        selected->point = i;
        canvas.Rebuild(map);
    }
}
}  // namespace studio::land
