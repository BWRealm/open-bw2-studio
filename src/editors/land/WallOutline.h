#pragma once

#include "StudioBridge.h"
#include "land/WallEdit.h"
#include "rendering/Camera.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <span>

namespace studio::land {
struct WallPick {
    std::optional<unsigned> tower;
    std::optional<std::size_t> run;
    std::size_t control{};  // Index into WAL interior controls. The end buildings have their own ids.
    explicit operator bool() const { return tower || run; }
    bool Planned(const Land& map) const {
        if (tower) return map.wall.towers.at(*tower).planned;
        return run && map.wall.runs.at(*run).planned;
    }
};

namespace detail {
inline constexpr ImU32 wallInk = IM_COL32(93, 241, 199, 255), wallHot = IM_COL32(255, 210, 118, 255);
inline constexpr ImU32 wallDark = IM_COL32(9, 22, 30, 216);

inline bool HasWallModels(const Land& map) {
    return std::ranges::any_of(map.wallModels, [](const auto& item) { return !item.second.parts.empty(); });
}

inline Point WallGround(const Land& map, Point p) {
    p.y = sdk::Elevation(map.terrain, p.x, p.z);
    return p;
}

inline float Gap(ImVec2 p, ImVec2 q) {
    return std::hypot(q.x - p.x, q.y - p.y);
}

inline float WallGap(ImVec2 mouse, ImVec2 a, ImVec2 b) {
    const auto dx = b.x - a.x, dy = b.y - a.y;
    const auto length = dx * dx + dy * dy;
    if (!length) return Gap(mouse, a);
    const auto t = std::clamp(((mouse.x - a.x) * dx + (mouse.y - a.y) * dy) / length, 0.f, 1.f);
    return Gap(mouse, {a.x + t * dx, a.y + t * dy});
}

struct WallOutline {
    const Land& map;
    const CameraFrame& view;
    ImVec2 pos, area;
    ImDrawList& draw = *ImGui::GetWindowDrawList();
    ImVec2 mouse = ImGui::GetMousePos();

    std::optional<ImVec2> Project(Point p) const {
        const auto q = view.Project(WallGround(map, p));
        if (q.z <= view.nearPlane) return {};
        return ImVec2{pos.x + (1 + q.x) * area.x / 2, pos.y + (1 - q.y) * area.y / 2};
    }

    void Handle(Point point, ImU32 color, float radius, bool square = false) const {
        const auto p = Project(point);
        if (!p) return;
        if (!square) {
            draw.AddCircleFilled(*p, radius + 1.5f, wallDark);
            draw.AddCircleFilled(*p, radius, color);
            return;
        }
        draw.AddRectFilled({p->x - radius - 2, p->y - radius - 2}, {p->x + radius + 2, p->y + radius + 2}, wallDark, 3);
        draw.AddRectFilled({p->x - radius, p->y - radius}, {p->x + radius, p->y + radius}, color, 2);
    }

    void Line(std::span<const Point> line, ImU32 color, bool controls) const {
        if (line.size() < 2) return;
        auto prev = Project(line.front());
        for (std::size_t i = 1; i < line.size(); ++i) {
            const auto p = Project(line[i]);
            if (p && prev) {
                draw.AddLine(*prev, *p, wallDark, 4);
                draw.AddLine(*prev, *p, color, 2);
            }
            if (controls && i + 1 < line.size()) Handle(line[i], color, 3);
            prev = p;
        }
        Handle(line.front(), color, 5, true);
        Handle(line.back(), color, 5, true);
    }

    void Badge(const char* text) const {
        const auto extent = ImGui::CalcTextSize(text);
        const auto x = std::min(mouse.x + 18, pos.x + area.x - extent.x - 16);
        const auto y = std::max(mouse.y - extent.y - 16, pos.y + 10);
        draw.AddRectFilled({x - 7, y - 4}, {x + extent.x + 7, y + extent.y + 4}, wallDark, 5);
        draw.AddText({x, y}, wallHot, text);
    }

    void Sockets(bool plans, bool freeOnly) const {
        for (const auto& [id, item] : map.wall.towers) {
            if (!plans && item.planned) continue;
            if (freeOnly && !CanConnectWall(map, id)) continue;
            Handle(item.at, wallInk, 3, true);
        }
    }

    void Wireframe(bool plans) const {
        for (std::size_t i = 0; i < map.wall.runs.size(); ++i) {
            if (plans || !map.wall.runs[i].planned) Line(WallLine(map, i), wallInk, false);
        }
        for (const auto& [id, item] : map.wall.towers) {
            if (plans || !item.planned) Handle(item.at, wallInk, 4, true);
        }
    }

    std::optional<unsigned> NearTower(bool plans) const {
        std::optional<unsigned> nearest;
        float radius = 10;  // Picking radii are screen-space pixels.
        for (const auto& [id, item] : map.wall.towers) {
            if (item.planned && !plans) continue;
            auto p = Project(item.at);
            if (!p || Gap(mouse, *p) >= radius) continue;
            radius = Gap(mouse, *p);
            nearest = id;
        }
        return nearest;
    }

    void Measure(WallPick& pick, float& radius, std::size_t index) const {
        const auto line = WallLine(map, index);
        if (line.size() < 2) return;
        auto prev = Project(line.front());
        for (std::size_t i = 1; i < line.size(); ++i) {
            const auto p = Project(line[i]);
            if (p && prev) Segment(pick, radius, index, i, *prev, *p);
            prev = p;
        }
    }

    void Segment(WallPick& pick, float& radius, std::size_t index, std::size_t i, ImVec2 a, ImVec2 b) const {
        const auto distance = WallGap(mouse, a, b);
        if (distance >= radius) return;
        radius = distance;
        const auto nearest = Gap(mouse, a) < Gap(mouse, b) ? i - 1 : i;
        const auto count = map.wall.runs[index].points.size();
        const auto point = count ? std::clamp(nearest, std::size_t{1}, count) - 1 : 0;
        pick = {{}, index, point};
    }

    WallPick Pick(bool plans, bool runs) const {
        const auto tower = NearTower(plans);
        if (tower || !runs) return {tower, {}};
        WallPick pick;
        float radius = 8;
        for (std::size_t i = 0; i < map.wall.runs.size(); ++i) {
            if (map.wall.runs[i].planned && !plans) continue;
            Measure(pick, radius, i);
        }
        return pick;
    }
};
}  // namespace detail
}  // namespace studio::land
