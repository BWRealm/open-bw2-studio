#include "StudioBridge.h"
#include "WalkTool.h"
#include "Canvas.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
using Mode = WalkTool::Mode;
using Screen = WalkTool::Screen;
using Handle = WalkHandle;
constexpr float radius = 8;

bool Control() { return ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper; }

float Distance(ImVec2 p, ImVec2 q) { return std::hypot(p.x - q.x, p.y - q.y); }

std::optional<Handle> Nearest(const Land& map, const Screen& screen) {
    float closest = radius;
    std::optional<Handle> hit;
    for (std::size_t i = 0; i < map.walk.contours.size(); ++i) {
        const auto& points = map.walk.contours[i].points;
        for (std::size_t j = 0; j < points.size(); ++j) {
            const auto q = screen.Project(map, points[j]);
            const auto dist = q ? Distance(*q, ImGui::GetMousePos()) : radius;
            if (dist >= closest) continue;
            hit.emplace(i, j);
            closest = dist;
        }
    }
    return hit;
}

Mode Gesture(Mode action, bool selection) {
    if (!selection) return Mode::Select;
    if (ImGui::IsKeyDown(ImGuiKey_M)) return Mode::Move;
    if (ImGui::IsKeyDown(ImGuiKey_R)) return Mode::Rotate;
    if (ImGui::IsKeyDown(ImGuiKey_S)) return Mode::Scale;
    return action;
}

bool Ignore() {
    return ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}
}  // namespace

void WalkTool::Cancel() {
    cursor.reset();
    hot_.reset();
    if (drag_) selection = std::move(drag_->previous);
    drag_.reset();
    draft.clear();
    secondary_ = false;
}

void WalkTool::Choose(Mode next) {
    Cancel();
    message.clear();
    mode = next;
    if (Drawing()) selection.clear();
}

bool WalkTool::Escape() {
    if (Moving()) Cancel();
    else if (mode != Mode::Select) Choose(Mode::Select);
    else if (!selection.empty()) selection.clear();
    else return false;
    return true;
}

void WalkTool::UndoPoint() {
    if (!draft.empty()) draft.pop_back();
    message.clear();
}

bool WalkTool::Keys(WalkData& walk) {
    if (Ignore() || ImGui::IsAnyItemActive()) return false;
    if (Drawing()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) UndoPoint();
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false)) Finish(walk, mode == Mode::Cut || Control());
        return false;
    }
    if (selection.empty()) return false;
    if (ImGui::IsKeyPressed(ImGuiKey_T, false)) Apply(walk, Control() ? Edit::Thin : Edit::Split);
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) Apply(walk, Edit::Delete);
    return ImGui::IsKeyDown(ImGuiKey_S);
}

void WalkTool::DrawPoint(WalkData& walk, const Screen& screen, const Land& map) {
    if (!cursor) return;
    if (draft.size() >= 3) {
        const auto first = screen.Project(map, draft.front());
        if (first && Distance(*first, ImGui::GetMousePos()) < radius) return Finish(walk, mode == Mode::Cut || Control());
    }
    if (draft.empty() || sdk::PlanarDistanceSquared(draft.back(), *cursor) > 0) draft.push_back(*cursor);
    message.clear();
}

void WalkTool::Start(const Land& map, bool secondary) {
    message.clear();
    auto& drag = drag_.emplace();
    drag.start = ImGui::GetMousePos();
    drag.previous = selection;
    drag.remove = Control();
    drag.add = ImGui::GetIO().KeyShift;
    drag.secondary = secondary;
    drag.action = secondary ? Mode::Select : Gesture(mode, !selection.empty());
    Pick(drag);
    if (!cursor || drag.action == Mode::Select) {
        drag.action = Mode::Select;
        return;
    }
    drag.anchor = *cursor;
    drag.preview = map.walk.contours;
    for (auto [i, j] : selection) drag.centre = drag.centre + drag.preview.at(i).points.at(j);
    drag.centre = drag.centre * (1.f / float(selection.size()));
}

void WalkTool::Box(const Land& map, const Screen& screen, const Drag& drag) {
    const auto a = drag.start, b = ImGui::GetMousePos();
    selection = drag.previous;
    if (!drag.add && !drag.remove) selection.clear();
    for (std::size_t i = 0; i < map.walk.contours.size(); ++i) {
        const auto& points = map.walk.contours[i].points;
        for (std::size_t j = 0; j < points.size(); ++j) {
            const auto q = screen.Project(map, points[j]);
            if (!q || q->x < std::min(a.x, b.x) || q->x > std::max(a.x, b.x)) continue;
            if (q->y < std::min(a.y, b.y) || q->y > std::max(a.y, b.y)) continue;
            if (drag.remove) selection.erase(std::make_pair(i, j));
            else selection.emplace(i, j);
        }
    }
}

void WalkTool::Update(Land& map, const Screen& screen) {
    auto& drag = *drag_;
    const int button = drag.secondary ? ImGuiMouseButton_Right : ImGuiMouseButton_Left;
    drag.moved |= Distance(drag.start, ImGui::GetMousePos()) >= 3;
    if (drag.moved) {
        if (drag.action == Mode::Select) Box(map, screen, drag);
        else Transform(map.walk, drag);
    }
    if (ImGui::IsMouseDown(button)) return;
    auto result = std::move(drag);
    drag_.reset();
    if (!result.moved || result.action == Mode::Select) return;
    if (result.valid) Commit(map.walk, std::move(result.preview), selection);
    else message = "Release on the landscape to move the selection.";
}

void WalkTool::Pick(Drag& drag) {
    if (drag.action != Mode::Select) return;
    if (!hot_) {
        if (!drag.add && !drag.remove) selection.clear();
        return;
    }
    const std::pair key{hot_->contour, hot_->point};
    if (drag.remove) {
        selection.erase(key);
        return;
    }
    if (!drag.add && !selection.contains(key)) selection.clear();
    selection.insert(key);
    drag.action = Mode::Move;
}

bool WalkTool::ContinueDrag(Land& map, const Screen& screen) {
    try {
        Update(map, screen);
    } catch (const std::exception& e) {
        drag_.reset();
        message = e.what();
    }
    return true;
}

bool WalkTool::RightClick(WalkData& walk) {
    secondary_ = false;
    if (ImGui::GetIO().MouseDragMaxDistanceSqr[1] >= 16) return false;
    if (Drawing()) Finish(walk, mode == Mode::Cut || Control());
    else if (cursor) {
        const auto point = *cursor;
        Choose(Mode::Add);
        draft.push_back(point);
    }
    return true;
}

bool WalkTool::Mouse(Land& map, const Screen& screen) {
    if (ImGui::IsMouseClicked(0)) {
        if (Drawing()) DrawPoint(map.walk, screen, map);
        else Start(map, false);
        return true;
    }
    if (ImGui::IsMouseClicked(1) && Control() && !Drawing()) {
        Start(map, true);
        return true;
    }
    if (ImGui::IsMouseClicked(1)) secondary_ = true;
    if (ImGui::IsMouseReleased(1) && secondary_) return RightClick(map.walk);
    return ImGui::IsMouseDown(0) || ImGui::IsMouseReleased(0);
}

bool WalkTool::Input(Canvas& canvas, Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, std::optional<Point> hit) {
    if (!map.walk.error.empty()) return false;
    const Screen screen{view, pos, area};
    cursor = hit;
    if (hit) {
        cursor = canvas.Snap(map, *hit);
        cursor->y = 0;
    }
    if (ImGui::GetIO().AppFocusLost || (Moving() && ImGui::IsKeyPressed(ImGuiKey_Escape))) {
        Cancel();
        return true;
    }
    if (Moving()) return ContinueDrag(map, screen);
    const bool reserved = Keys(map.walk);
    hot_ = !Drawing() && ImGui::IsItemHovered() ? Nearest(map, screen) : std::nullopt;
    if (!ImGui::IsItemHovered() || Ignore()) {
        secondary_ = false;
        return reserved;
    }
    return Mouse(map, screen) || reserved;
}
}  // namespace studio::land
